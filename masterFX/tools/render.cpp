// Offline renderer: a stereo WAV file (or a built-in test mix) through every
// factory program, written as 32-bit float WAV files, with level / reduction
// / NaN / CPU figures.
//   mfx_render <outdir> [input.wav] [oversampling 0|1|2]
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/Presets.h"

using namespace mfx;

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

// 8 bars of a small mix at 120 BPM: kick, snare, hats, bass, chords
void testMix(std::vector<float>& L, std::vector<float>& R, int sr)
{
  const int n = sr * 16;
  L.assign(size_t(n), 0.f);
  R.assign(size_t(n), 0.f);
  const double beat = 0.5;
  uint32_t s = 12345;
  auto rnd = [&] {
    s = s * 1664525u + 1013904223u;
    return double(int32_t(s)) / 2147483648.0;
  };
  const double bassNotes[4] = {41.2, 41.2, 49.0, 36.7};
  const double chords[4][3] = {{220.0, 261.6, 329.6}, {220.0, 261.6, 329.6}, {196.0, 246.9, 293.7}, {174.6, 220.0, 261.6}};
  double lp1 = 0.0, lp2 = 0.0, hp = 0.0, prevN = 0.0;
  for (int i = 0; i < n; ++i)
  {
    const double t = double(i) / sr;
    const double tb = std::fmod(t, beat);
    const int beatIdx = int(t / beat);
    const int bar = (beatIdx / 4) % 4;
    // kick on every beat
    const double kick = 0.9 * std::exp(-tb * 14.0) * std::sin(2.0 * M_PI * 52.0 * tb * (1.0 + 3.0 * std::exp(-tb * 35.0)));
    // snare on 2 and 4
    double snare = 0.0;
    if (beatIdx % 2 == 1)
      snare = std::exp(-tb * 22.0) * (0.45 * rnd() + 0.3 * std::sin(2.0 * M_PI * 190.0 * tb));
    // hats on eighths
    const double te = std::fmod(t, beat / 2.0);
    const double nz = rnd();
    hp = 0.6 * (hp + nz - prevN);
    prevN = nz;
    const double hat = 0.18 * std::exp(-te * 70.0) * hp;
    // bass
    const double bf = bassNotes[bar];
    const double ph = std::fmod(t * bf, 1.0);
    lp1 += 0.02 * ((2.0 * ph - 1.0) - lp1);
    const double bass = 0.55 * lp1 * (0.6 + 0.4 * std::exp(-tb * 4.0));
    // chords (detuned saws, left / right)
    double cl = 0.0, cr = 0.0;
    for (int k = 0; k < 3; ++k)
    {
      cl += 2.0 * std::fmod(t * chords[bar][k] * 1.003, 1.0) - 1.0;
      cr += 2.0 * std::fmod(t * chords[bar][k] * 0.997, 1.0) - 1.0;
    }
    lp2 += 0.05 * (0.5 * (cl + cr) - lp2);
    const double pad = 0.08 * lp2;
    L[size_t(i)] = float(kick + snare * 0.9 + hat * 1.1 + bass + pad + 0.04 * (cl - cr) * 0.3);
    R[size_t(i)] = float(kick + snare + hat * 0.8 + bass + pad - 0.04 * (cl - cr) * 0.3);
  }
  float pk = 0.f;
  for (int i = 0; i < n; ++i) pk = std::max(pk, std::max(std::abs(L[size_t(i)]), std::abs(R[size_t(i)])));
  const float g = std::pow(10.f, -3.f / 20.f) / pk; // peaks at -3 dBFS
  for (int i = 0; i < n; ++i)
  {
    L[size_t(i)] *= g;
    R[size_t(i)] *= g;
  }
}

double dbOf(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }
} // namespace

int main(int argc, char** argv)
{
  const std::string out = argc > 1 ? argv[1] : ".";
  std::vector<float> inL, inR;
  int sr = 48000;
  if (argc > 2 && std::string(argv[2]) != "-")
  {
    if (!readWav(argv[2], inL, inR, sr))
    {
      std::printf("cannot read %s\n", argv[2]);
      return 1;
    }
  }
  else testMix(inL, inR, sr);
  const int os = argc > 3 ? std::atoi(argv[3]) : 1;
  writeWav(out + "/00_input.wav", inL, inR, sr);

  auto stats = [&](const std::vector<float>& l, const std::vector<float>& r, double& peak, double& rms) {
    double s = 0.0;
    peak = 0.0;
    for (size_t i = 0; i < l.size(); ++i)
    {
      peak = std::max(peak, double(std::max(std::abs(l[i]), std::abs(r[i]))));
      s += 0.5 * (double(l[i]) * l[i] + double(r[i]) * r[i]);
    }
    rms = std::sqrt(s / double(std::max<size_t>(1, l.size())));
  };
  double ip, ir;
  stats(inL, inR, ip, ir);
  std::printf("input: %zu samples at %d Hz, peak %.1f dBFS, rms %.1f dBFS, oversampling %dx\n", inL.size(), sr, dbOf(ip),
              dbOf(ir), 1 << os);

  int failures = 0;
  const auto& progs = factoryPrograms();
  for (size_t p = 0; p < progs.size(); ++p)
  {
    Engine e;
    const auto vals = programValues(int(p));
    for (int i = 0; i < kNumParams; ++i) e.setParam(i, vals[size_t(i)]);
    e.setParam(oversampling, float(os));
    e.prepare(double(sr));
    std::vector<float> l = inL, r = inR;
    float grMax = 0.f;
    double grSum = 0.0;
    int grN = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t pos = 0; pos < l.size(); pos += 256)
    {
      const int m = int(std::min<size_t>(256, l.size() - pos));
      e.process(l.data() + pos, r.data() + pos, m);
      const float gr = e.live.grDb.load();
      grMax = std::max(grMax, gr);
      grSum += gr;
      ++grN;
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    // compensate the latency in the written file
    const int lat = e.latencySamples();
    l.erase(l.begin(), l.begin() + lat);
    r.erase(r.begin(), r.begin() + lat);
    l.resize(inL.size(), 0.f);
    r.resize(inR.size(), 0.f);
    bool finite = true;
    for (size_t i = 0; i < l.size(); ++i) finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
    double op, orms;
    stats(l, r, op, orms);
    char name[256];
    std::snprintf(name, sizeof(name), "%s/%02zu_%s.wav", out.c_str(), p + 1, progs[p].name);
    std::string fn = name;
    for (auto& c : fn)
      if (c == ' ' || c == ':') c = '_';
    writeWav(fn, l, r, sr);
    std::printf("  %-22s peak %6.1f  rms %6.1f dBFS  GR avg %4.1f max %4.1f dB  CPU %5.2f %%  %s\n", progs[p].name,
                dbOf(op), dbOf(orms), grSum / std::max(1, grN), grMax, 100.0 * secs / (double(inL.size()) / sr),
                finite ? "" : "NaN!");
    failures += finite ? 0 : 1;
  }
  return failures;
}
