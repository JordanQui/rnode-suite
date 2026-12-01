// Offline renderer: plays a factory sound with a note pattern and writes a
// 16-bit stereo WAV (no JUCE), to listen to / measure the model.
//   kck_render <preset index | -1 = list> <out.wav> [seconds] [note] [t0 t1 ...] [param=value ...]
// env: SR (default 48000), VEL (0.9), HOLD (key held time, 0.1 s), RAW (write
//      raw interleaved doubles instead of the WAV),
//      NOTES="t:note[:vel],..." explicit pattern (overrides times)
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <string>
#include <algorithm>
#include <tuple>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/FactoryPresets.h"

static void writeWav(const char* path, const std::vector<float>& x, int sr)
{
  FILE* f = std::fopen(path, "wb");
  if (!f) { std::perror(path); std::exit(1); }
  const uint32_t n = uint32_t(x.size()), data = n * 2; // interleaved stereo
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f); u32(36 + data); std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16); u16(1); u16(2); u32(uint32_t(sr)); u32(uint32_t(sr) * 4); u16(4); u16(16);
  std::fwrite("data", 1, 4, f); u32(data);
  for (float v : x)
  {
    v = v > 1.f ? 1.f : (v < -1.f ? -1.f : v);
    const int16_t s = int16_t(v * 32767.f);
    std::fwrite(&s, 2, 1, f);
  }
  std::fclose(f);
}

int main(int argc, char** argv)
{
  const auto& ps = kck::factoryPresets();
  if (argc < 3)
  {
    std::fprintf(stderr, "usage: kck_render <preset> <out.wav> [seconds] [note] [times...] [param=value...]\n");
    for (size_t i = 0; i < ps.size(); ++i) std::fprintf(stderr, "  %2zu %s\n", i, ps[i].name.c_str());
    return 1;
  }
  const int sr = std::getenv("SR") ? std::atoi(std::getenv("SR")) : 48000;
  const float vel = std::getenv("VEL") ? float(std::atof(std::getenv("VEL"))) : 0.9f;
  const float hold = std::getenv("HOLD") ? float(std::atof(std::getenv("HOLD"))) : 0.1f;
  const int preset = std::atoi(argv[1]);
  const float seconds = argc > 3 ? float(std::atof(argv[3])) : 2.f;
  const int note = argc > 4 ? std::atoi(argv[4]) : 36;
  std::vector<std::tuple<float, int, float>> events; // time, note, velocity
  std::vector<std::pair<int, float>> overrides;
  for (int i = 5; i < argc; ++i)
  {
    const std::string a = argv[i];
    const auto eq = a.find('=');
    if (eq == std::string::npos) { events.emplace_back(float(std::atof(argv[i])), note, vel); continue; }
    const auto& defs = kck::paramDefs();
    for (size_t k = 0; k < defs.size(); ++k)
      if (defs[k].id == a.substr(0, eq)) overrides.emplace_back(int(k), float(std::atof(a.substr(eq + 1).c_str())));
  }
  if (const char* spec = std::getenv("NOTES"))
  {
    events.clear();
    std::string s = spec;
    size_t start = 0;
    while (start < s.size())
    {
      size_t end = s.find(',', start);
      if (end == std::string::npos) end = s.size();
      const std::string item = s.substr(start, end - start);
      const size_t c1 = item.find(':'), c2 = item.find(':', c1 + 1);
      const float t = float(std::atof(item.substr(0, c1).c_str()));
      const int nn = std::atoi(item.substr(c1 + 1, c2 - c1 - 1).c_str());
      const float v = c2 == std::string::npos ? vel : float(std::atof(item.substr(c2 + 1).c_str()));
      events.emplace_back(t, nn, v);
      start = end + 1;
    }
  }
  if (events.empty()) events.emplace_back(0.05f, note, vel);

  kck::Engine e;
  for (auto [id, v] : ps[size_t(preset) % ps.size()].values) e.setParam(id, v);
  for (auto [id, v] : overrides) e.setParam(id, v);
  e.prepare(sr);
  std::fprintf(stderr, "preset: %s, %d Hz, oversampling %s\n", ps[size_t(preset) % ps.size()].name.c_str(), sr,
               kck::valueToText(kck::paramDefs()[kck::oversampling], e.getParam(kck::oversampling)).c_str());

  const int total = int(seconds * float(sr));
  std::vector<kck::real> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
  int pos = 0;
  const auto clock0 = std::chrono::steady_clock::now();
  while (pos < total)
  {
    const int n = std::min(32, total - pos);
    const float t0 = float(pos) / float(sr), t1 = float(pos + n) / float(sr);
    for (auto [t, nn, v] : events)
    {
      if (t >= t0 && t < t1) e.noteOn(nn, v);
      if (t + hold >= t0 && t + hold < t1) e.noteOff(nn);
    }
    e.process(L.data() + pos, R.data() + pos, n);
    pos += n;
  }
  const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - clock0).count();
  std::fprintf(stderr, "render: %.1f %% of one core in real time\n", 100.0 * elapsed / double(seconds));
  int bad = 0, first = -1;
  for (int i = 0; i < total; ++i)
    if (!std::isfinite(L[size_t(i)])) { if (first < 0) first = i; ++bad; }
  if (bad) std::fprintf(stderr, "WARNING: %d non-finite samples, first at %.4f s\n", bad, double(first) / sr);
  std::vector<float> inter(size_t(total) * 2);
  double peak = 0.0;
  for (int i = 0; i < total; ++i)
  {
    inter[size_t(2 * i)] = float(L[size_t(i)]);
    inter[size_t(2 * i + 1)] = float(R[size_t(i)]);
    peak = std::max(peak, double(std::max(std::abs(L[size_t(i)]), std::abs(R[size_t(i)]))));
  }
  std::fprintf(stderr, "peak: %.3f (%.1f dBFS), engine %d-bit\n", peak, 20.0 * std::log10(peak + 1e-9),
               int(sizeof(kck::real) * 8));
  if (std::getenv("RAW"))
  {
    // raw interleaved doubles, to compare the 32-bit and 64-bit engines
    FILE* f = std::fopen(argv[2], "wb");
    if (!f) { std::perror(argv[2]); return 1; }
    for (int i = 0; i < total; ++i)
    {
      const double lr[2] = {double(L[size_t(i)]), double(R[size_t(i)])};
      std::fwrite(lr, sizeof(double), 2, f);
    }
    std::fclose(f);
  }
  else
    writeWav(argv[2], inter, sr);
  return 0;
}
