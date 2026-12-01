// Offline renderer: plays every factory program with a few notes and
// writes WAV files, with level / NaN / CPU checks.
//   meta_render <outdir> [seconds] [samplerate]
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/Presets.h"

using namespace meta;

static void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  const uint32_t n = uint32_t(L.size());
  const uint32_t dataBytes = n * 4;
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f);
  u32(36 + dataBytes);
  std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16);
  u16(1);
  u16(2);
  u32(uint32_t(sr));
  u32(uint32_t(sr) * 4);
  u16(4);
  u16(16);
  std::fwrite("data", 1, 4, f);
  u32(dataBytes);
  for (uint32_t i = 0; i < n; ++i)
  {
    const int16_t l = int16_t(std::lround(std::fmax(-1.f, std::fmin(1.f, L[i])) * 32767.f));
    const int16_t r = int16_t(std::lround(std::fmax(-1.f, std::fmin(1.f, R[i])) * 32767.f));
    std::fwrite(&l, 2, 1, f);
    std::fwrite(&r, 2, 1, f);
  }
  std::fclose(f);
}

int main(int argc, char** argv)
{
  const std::string out = argc > 1 ? argv[1] : ".";
  const float seconds = argc > 2 ? float(std::atof(argv[2])) : 12.f;
  const int sr = argc > 3 ? std::atoi(argv[3]) : 48000;
  auto tables = std::make_unique<CurveTables>();
  int failures = 0;

  for (const auto& pr : factoryPresets())
  {
    auto eng = std::make_unique<Engine>();
    float tab[kCurveTable + 1];
    for (int f = 0; f < kNumFaders; ++f)
    {
      renderTable(defaultCurve(f), tab);
      tables->store(f, tab);
    }
    for (auto& [f, pts] : pr.curves)
    {
      renderTable(pts, tab);
      tables->store(f, tab);
    }
    for (auto& [id, v] : pr.values) eng->setParam(id, v);
    eng->setCurves(tables.get());
    eng->prepare(sr);

    const int total = int(seconds * float(sr));
    std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
    const int chunk = 256;
    const int notes[4] = {48, 55, 60, 63};
    const auto t0 = std::chrono::steady_clock::now();
    // a note every 1.5 s, released before the end so the tails are rendered
    int step = 0, playing = -1;
    float nextEvent = 0.f;
    for (int pos = 0; pos < total; pos += chunk)
    {
      const float t = float(pos) / float(sr);
      if (t >= nextEvent)
      {
        if (playing >= 0) eng->noteOff(playing);
        playing = -1;
        if (t < seconds - 3.f)
        {
          playing = notes[step % 4];
          eng->noteOn(playing, 0.8f);
        }
        ++step;
        nextEvent += 1.5f;
      }
      const int n = std::min(chunk, total - pos);
      eng->process(L.data() + pos, R.data() + pos, n);
    }
    const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    double sum = 0.0;
    float peak = 0.f;
    bool nan = false;
    for (int i = 0; i < total; ++i)
    {
      if (!std::isfinite(L[size_t(i)]) || !std::isfinite(R[size_t(i)])) nan = true;
      peak = std::max(peak, std::max(std::abs(L[size_t(i)]), std::abs(R[size_t(i)])));
      sum += double(L[size_t(i)]) * L[size_t(i)] + double(R[size_t(i)]) * R[size_t(i)];
    }
    const double rms = std::sqrt(sum / (2.0 * total));
    std::string file = out + "/" + pr.name + ".wav";
    for (auto& c : file)
      if (c == ' ') c = '_';
    writeWav(file, L, R, sr);
    const bool bad = nan || rms < 1e-3 || peak > 0.999f;
    failures += bad ? 1 : 0;
    std::printf("%-14s peak %6.3f  rms %6.4f (%5.1f dBFS)  %s  cpu %.1f%% realtime%s\n", pr.name.c_str(), peak, rms,
                20.0 * std::log10(std::max(rms, 1e-9)), nan ? "NaN!" : "ok", 100.0 * cpu / seconds,
                bad ? "   <-- check" : "");
  }
  return failures;
}
