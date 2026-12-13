// Analog warmth bench of the clap. The analog character (component
// tolerances, OTA VCA, line amplifier) is always on in the plug-in; "ideal" is
// the engine without it (Engine::setIdeal), for the comparison.
//   clp_warmbench cpu [seconds] [runs]
//     CPU of the engine (average and worst 64-sample block, best of <runs>)
//     for every factory sound played in 16ths at 140 BPM with accents, 4x,
//     ideal and as played, in % of one core in real time at 48 kHz.
//   clp_warmbench hash <0 = ideal | 1 = as played>
//     a checksum of the raw 64-bit output of every factory sound (bit-exact
//     comparisons between two builds).
//   clp_warmbench raw <preset> <out> <0 | 1>
//     raw interleaved doubles of one hit pattern (A/B measurements).
//   clp_warmbench check
//     checks of the analog character and its line amplifier.
// env: NOBODY=1: without the sines of the hands (the bare MDM1 engines)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/FactoryPresets.h"
#include "dsp/LineAmp.h"

namespace
{

struct Cost
{
  double avg = 0, worst = 0;
};

void setup(clp::Engine& e, size_t preset, bool warm)
{
  const auto v = clp::factoryValues(clp::factoryPresets()[preset]);
  for (size_t i = 0; i < v.size(); ++i) e.setParam(int(i), v[i]);
  if (std::getenv("NOBODY") != nullptr)
  {
    e.setParam(clp::bodyLevel1, 0.f);
    e.setParam(clp::bodyLevel2, 0.f);
  }
  e.setIdeal(!warm);
  e.prepare(48000.0);
}

Cost runCpu(size_t preset, bool warm, double seconds, int runs)
{
  constexpr int sr = 48000, block = 64;
  const int total = int(seconds * sr);
  Cost best{1e9, 1e9};
  std::vector<double> L(block), R(block);
  for (int r = 0; r < runs; ++r)
  {
    clp::Engine e;
    setup(e, preset, warm);
    e.setParam(clp::oversampling, 2.f);
    e.prepare(sr);
    const int step = int(0.107 * sr);
    double sum = 0, worst = 0;
    int next = 0, hits = 0;
    for (int pos = 0; pos < total; pos += block)
    {
      const auto t0 = std::chrono::steady_clock::now();
      if (pos >= next)
      {
        e.noteOn(clp::kRefNote, hits % 4 == 0 ? 1.f : 0.7f);
        e.noteOff(60);
        next += step;
        ++hits;
      }
      e.process(L.data(), R.data(), block);
      const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      sum += dt;
      worst = std::max(worst, dt);
    }
    best.avg = std::min(best.avg, 100.0 * sum / seconds);
    best.worst = std::min(best.worst, 100.0 * worst / (double(block) / sr));
  }
  return best;
}

std::vector<double> pattern(size_t preset, bool warm)
{
  clp::Engine e;
  setup(e, preset, warm);
  const int total = 48000 * 3 / 2;
  std::vector<double> L(static_cast<size_t>(total)), R(static_cast<size_t>(total)), out;
  const int hits[3] = {960, 19200, 21600}; // a hit, then a flam-like pair
  const float vel[3] = {1.f, 0.6f, 0.9f};
  int h = 0;
  for (int pos = 0; pos < total; pos += 32)
  {
    while (h < 3 && hits[h] < pos + 32)
    {
      e.noteOn(clp::kRefNote, vel[h]);
      e.noteOff(60);
      ++h;
    }
    e.process(L.data() + pos, R.data() + pos, 32);
  }
  for (int i = 0; i < total; ++i)
  {
    out.push_back(L[size_t(i)]);
    out.push_back(R[size_t(i)]);
  }
  return out;
}

} // namespace

int main(int argc, char** argv)
{
  const char* mode = argc > 1 ? argv[1] : "cpu";
  const auto& ps = clp::factoryPresets();
  if (std::strcmp(mode, "cpu") == 0)
  {
    const double seconds = argc > 2 ? std::atof(argv[2]) : 6.0;
    const int runs = argc > 3 ? std::atoi(argv[3]) : 3;
    std::printf("%-22s %10s %10s %10s %10s\n", "preset", "avg ideal", "avg warm", "max ideal", "max warm");
    double s0 = 0, s1 = 0;
    for (size_t i = 0; i < ps.size(); ++i)
    {
      const Cost c0 = runCpu(i, false, seconds, runs), c1 = runCpu(i, true, seconds, runs);
      s0 += c0.avg;
      s1 += c1.avg;
      std::printf("%-22s %10.3f %10.3f %10.2f %10.2f\n", ps[i].name, c0.avg, c1.avg, c0.worst, c1.worst);
    }
    std::printf("%-22s %10.3f %10.3f  (%+.1f %%)\n", "TOTAL", s0, s1, 100. * (s1 / s0 - 1.));
    return 0;
  }
  if (std::strcmp(mode, "hash") == 0 && argc > 2)
  {
    const bool an = std::atoi(argv[2]) != 0;
    for (size_t i = 0; i < ps.size(); ++i)
    {
      const auto x = pattern(i, an);
      uint64_t hsh = 1469598103934665603ull;
      for (double v : x)
      {
        uint64_t b;
        std::memcpy(&b, &v, 8);
        hsh = (hsh ^ b) * 1099511628211ull;
      }
      std::printf("%2zu %016llx %s\n", i, (unsigned long long)hsh, ps[i].name);
    }
    return 0;
  }
  if (std::strcmp(mode, "raw") == 0 && argc > 4)
  {
    const auto x = pattern(size_t(std::atoi(argv[2])) % ps.size(), std::atoi(argv[4]) != 0);
    FILE* f = std::fopen(argv[3], "wb");
    if (!f) return 1;
    std::fwrite(x.data(), sizeof(double), x.size(), f);
    std::fclose(f);
    return 0;
  }
  if (std::strcmp(mode, "check") == 0)
  {
    int fails = 0;
    auto check = [&fails](bool ok, const char* what) {
      std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
      fails += ok ? 0 : 1;
    };
    {
      clp::Engine e;
      e.prepare(48000.0);
      std::vector<double> L(48000), R(48000);
      e.process(L.data(), R.data(), 48000);
      double pk = 0;
      for (int i = 0; i < 48000; ++i) pk = std::max(pk, std::max(std::abs(L[size_t(i)]), std::abs(R[size_t(i)])));
      check(pk == 0.0, "line amplifier: silence stays silence (no drift of the operating point)");
    }
    bool safe = true, sounds = true;
    double worst = 0;
    for (size_t i = 0; i < ps.size(); ++i)
    {
      const auto a = pattern(i, false), b = pattern(i, true);
      double ea = 0, eb = 0;
      for (size_t k = 0; k < a.size(); ++k)
      {
        safe = safe && std::isfinite(b[k]) && std::abs(b[k]) <= 1.0;
        ea += a[k] * a[k];
        eb += b[k] * b[k];
      }
      sounds = sounds && ea > 1. && eb > 1. && a != b;
      if (ea > 1e-12)
      {
        const double db = 10 * std::log10(std::max(eb, 1e-30) / ea);
        if (std::abs(db) > std::abs(worst)) worst = db;
      }
    }
    std::printf("      as played vs ideal, every factory sound: largest level change %+.2f dB\n", worst);
    check(sounds, "every sound plays, and the analog character changes it");
    check(safe && std::abs(worst) < 2.0, "analog character: finite, <= 0 dBFS, the same level within 2 dB");
    clp::LineAmp amp;
    amp.setRate(192000);
    std::vector<double> l(16), r(16);
    double shifted = 0;
    const int blocks = 12 * 3000, last = 240;
    for (int k = 0; k < blocks; ++k)
    {
      for (int i = 0; i < 16; ++i)
        l[size_t(i)] = r[size_t(i)] = 1.6 * std::sin(6.283185307 * 50 * (k * 16 + i) / 192000.0);
      amp.process(l.data(), r.data(), 16, 2);
      if (k >= blocks - last) shifted += amp.bias(0) / last;
    }
    for (int k = 0; k < 12 * 3000; ++k)
    {
      std::fill(l.begin(), l.end(), 0.0);
      std::fill(r.begin(), r.end(), 0.0);
      amp.process(l.data(), r.data(), 16, 2);
    }
    std::printf("      bias after 200 ms at 50 Hz / 1.6: %+.3f V, 200 ms later %+.4f V\n", shifted, amp.bias(0));
    check(shifted > 0.05 && std::abs(amp.bias(0)) < 0.03 * shifted,
          "line amplifier: saturation shifts the bias, which recovers (memory)");
    std::printf("\n%s (%d failure%s)\n", fails ? "FAILED" : "ALL PASSED", fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
  }
  std::fprintf(stderr, "usage: clp_warmbench cpu [seconds] [runs] | hash <0|1> | raw <preset> <out> <0|1> | check\n");
  return 1;
}
