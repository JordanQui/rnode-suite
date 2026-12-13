// Offline renderer: a stereo WAV file (or a built-in test phrase) through
// every factory program, written as 32-bit float WAV files at the input
// rate, latency compensated, with level / NaN / CPU figures.
//   cld_render <outdir> [input.wav]
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/FactoryPresets.h"

using namespace cld;

namespace
{
bool readWav(const std::string& path, std::vector<float>& L, std::vector<float>& R, int& sr)
{
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  std::vector<uint8_t> d;
  uint8_t buf[65536];
  size_t got;
  while ((got = std::fread(buf, 1, sizeof(buf), f)) > 0) d.insert(d.end(), buf, buf + got);
  std::fclose(f);
  if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) return false;
  auto u16 = [&](size_t o) { return uint32_t(d[o]) | uint32_t(d[o + 1]) << 8; };
  auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
  int fmt = 0, ch = 0, bits = 0;
  size_t pos = 12;
  while (pos + 8 <= d.size())
  {
    const uint32_t len = u32(pos + 4);
    const size_t body = pos + 8;
    if (std::memcmp(d.data() + pos, "fmt ", 4) == 0)
    {
      fmt = int(u16(body));
      ch = int(u16(body + 2));
      sr = int(u32(body + 4));
      bits = int(u16(body + 14));
      if (fmt == 0xFFFE && len >= 26) fmt = int(u16(body + 24)); // extensible: sub format
    }
    else if (std::memcmp(d.data() + pos, "data", 4) == 0 && ch > 0)
    {
      const int bps = bits / 8;
      const size_t frames = std::min<size_t>(len, d.size() - body) / size_t(bps * ch);
      L.resize(frames);
      R.resize(frames);
      for (size_t i = 0; i < frames; ++i)
        for (int c = 0; c < std::min(ch, 2); ++c)
        {
          const size_t o = body + (i * size_t(ch) + size_t(c)) * size_t(bps);
          float v = 0.f;
          if (fmt == 3 && bits == 32) std::memcpy(&v, d.data() + o, 4);
          else if (bits == 16) v = float(int16_t(u16(o))) / 32768.f;
          else if (bits == 24) v = float(int32_t(u32(o) << 8 & 0xFFFFFF00u) >> 8) / 8388608.f;
          else if (bits == 32) v = float(int32_t(u32(o))) / 2147483648.f;
          (c == 0 ? L : R)[i] = v;
        }
      if (ch == 1) R = L;
      return true;
    }
    pos = body + len + (len & 1);
  }
  return false;
}

void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  const uint32_t n = uint32_t(L.size()), dataBytes = n * 8;
  auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f);
  w32(36 + dataBytes);
  std::fwrite("WAVEfmt ", 1, 8, f);
  w32(16);
  w16(3); // IEEE float
  w16(2);
  w32(uint32_t(sr));
  w32(uint32_t(sr) * 8);
  w16(8);
  w16(32);
  std::fwrite("data", 1, 4, f);
  w32(dataBytes);
  for (uint32_t i = 0; i < n; ++i)
  {
    std::fwrite(&L[i], 4, 1, f);
    std::fwrite(&R[i], 4, 1, f);
  }
  std::fclose(f);
}

// 12 s of a small phrase at 48 kHz: plucked notes and a chord, stereo
void testPhrase(std::vector<float>& L, std::vector<float>& R, int sr)
{
  const int n = sr * 12;
  L.assign(size_t(n), 0.f);
  R.assign(size_t(n), 0.f);
  const double notes[8] = {220.0, 261.6, 329.6, 392.0, 329.6, 293.7, 246.9, 196.0};
  for (int i = 0; i < n; ++i)
  {
    const double t = double(i) / sr;
    const int k = int(t / 0.375);
    const double tn = std::fmod(t, 0.375);
    const double f = notes[k % 8];
    const double env = std::exp(-tn * 7.0);
    double s = 0.35 * env * (std::sin(2.0 * M_PI * f * t) + 0.3 * std::sin(4.0 * M_PI * f * t));
    // a pad chord every 3 s
    const double tc = std::fmod(t, 3.0);
    const double ce = tc < 1.5 ? std::sin(M_PI * tc / 1.5) : 0.0;
    s += 0.08 * ce * (std::sin(2.0 * M_PI * 110.0 * t) + std::sin(2.0 * M_PI * 164.8 * t));
    L[size_t(i)] = float(s);
    R[size_t(i)] = float(0.9 * s + 0.1 * std::sin(2.0 * M_PI * f * 1.004 * t) * env * 0.35);
  }
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::printf("usage: cld_render <outdir> [input.wav]\n");
    return 1;
  }
  const std::string outDir = argv[1];
  std::vector<float> inL, inR;
  int sr = 48000;
  if (argc > 2)
  {
    if (!readWav(argv[2], inL, inR, sr))
    {
      std::printf("cannot read %s\n", argv[2]);
      return 1;
    }
  }
  else
    testPhrase(inL, inR, sr);
  // 4 s of tail
  const size_t tail = size_t(sr) * 4;
  inL.resize(inL.size() + tail, 0.f);
  inR.resize(inR.size() + tail, 0.f);
  writeWav(outDir + "/00_input.wav", inL, inR, sr);

  const auto& presets = factoryPresets();
  int bad = 0;
  for (size_t k = 0; k < presets.size(); ++k)
  {
    auto e = std::make_unique<Engine>();
    e->prepare(double(sr));
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i) e->setParam(int(i), defs[i].def);
    for (auto [id, v] : presets[k].values) e->setParam(id, v);
    e->reset();
    const int lat = e->latencySamples();
    std::vector<float> L(inL.size() + size_t(lat)), R(inR.size() + size_t(lat));
    std::copy(inL.begin(), inL.end(), L.begin());
    std::copy(inR.begin(), inR.end(), R.begin());
    const auto t0 = std::chrono::steady_clock::now();
    constexpr int kBlockHost = 256;
    for (size_t pos = 0; pos < L.size(); pos += kBlockHost)
    {
      const int m = int(std::min<size_t>(kBlockHost, L.size() - pos));
      e->process(&L[pos], &R[pos], &L[pos], &R[pos], m);
    }
    const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() /
                       (double(L.size()) / sr);
    L.erase(L.begin(), L.begin() + lat);
    R.erase(R.begin(), R.begin() + lat);
    double peak = 0.0, sum = 0.0;
    bool finite = true;
    for (size_t i = 0; i < L.size(); ++i)
    {
      if (!std::isfinite(L[i]) || !std::isfinite(R[i])) finite = false;
      peak = std::max(peak, double(std::max(std::abs(L[i]), std::abs(R[i]))));
      sum += double(L[i]) * L[i] + double(R[i]) * R[i];
    }
    const double rms = std::sqrt(sum / double(2 * L.size()));
    char name[256];
    std::snprintf(name, sizeof(name), "%s/%02zu_%s.wav", outDir.c_str(), k + 1, presets[k].name.c_str());
    for (char* c = name + outDir.size() + 1; *c; ++c)
      if (*c == ' ' || *c == '/') *c = '_';
    writeWav(name, L, R, sr);
    std::printf("%2zu %-20s peak %6.1f dBFS  rms %6.1f dBFS  cpu %5.2f %%%s\n", k + 1, presets[k].name.c_str(),
                20.0 * std::log10(peak + 1e-12), 20.0 * std::log10(rms + 1e-12), 100.0 * cpu, finite ? "" : "  NaN!");
    if (!finite || peak > 4.0 || rms < 1e-4) ++bad;
  }
  return bad ? 1 : 0;
}
