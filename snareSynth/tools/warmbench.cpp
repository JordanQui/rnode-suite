// Analog warmth bench of the snare.
//   snr_warmbench cpu [seconds] [runs]
//     CPU of the engine (average and worst 64-sample block, best of <runs>)
//     for every factory sound played in 16ths at 140 BPM with accents, 4x,
//     Analog Character 0 and 100, in % of one core in real time at 48 kHz.
//   snr_warmbench hash <analog>
//     a checksum of the raw 64-bit output of every factory sound (bit-exact
//     comparisons between two builds).
//   snr_warmbench raw <preset> <out> <analog>
//     raw interleaved doubles of one hit pattern (A/B measurements).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/FactoryPresets.h"

namespace
{

struct Cost
{
  double avg = 0, worst = 0;
};

void setup(snr::Engine& e, size_t preset, float analog)
{
  for (auto [id, v] : snr::factoryPresets()[preset].values) e.setParam(id, v);
  e.setParam(snr::analog, analog);
  e.prepare(48000.0);
}

Cost runCpu(size_t preset, float analog, double seconds, int runs)
{
  constexpr int sr = 48000, block = 64;
  const int total = int(seconds * sr);
  Cost best{1e9, 1e9};
  std::vector<snr::real> L(block), R(block);
  for (int r = 0; r < runs; ++r)
  {
    snr::Engine e;
    setup(e, preset, analog);
    e.setParam(snr::oversampling, 2.f);
    e.prepare(sr);
    const int step = int(0.107 * sr);
    double sum = 0, worst = 0;
    int next = 0, hits = 0;
    for (int pos = 0; pos < total; pos += block)
    {
      const auto t0 = std::chrono::steady_clock::now();
      if (pos >= next)
      {
        e.noteOn(60, hits % 4 == 0 ? 1.f : 0.7f);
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

std::vector<snr::real> pattern(size_t preset, float analog)
{
  snr::Engine e;
  setup(e, preset, analog);
  const int total = 48000 * 3 / 2;
  std::vector<snr::real> L(static_cast<size_t>(total)), R(static_cast<size_t>(total)), out;
  const int hits[3] = {960, 19200, 21600}; // a hit, then a flam-like pair
  const float vel[3] = {1.f, 0.6f, 0.9f};
  int h = 0;
  for (int pos = 0; pos < total; pos += 32)
  {
    while (h < 3 && hits[h] < pos + 32)
    {
      e.noteOn(60, vel[h]);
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
  const auto& ps = snr::factoryPresets();
  if (std::strcmp(mode, "cpu") == 0)
  {
    const double seconds = argc > 2 ? std::atof(argv[2]) : 6.0;
    const int runs = argc > 3 ? std::atoi(argv[3]) : 3;
    std::printf("%-22s %10s %10s %10s %10s\n", "preset", "avg A0 %", "avg A100 %", "max A0 %", "max A100 %");
    double s0 = 0, s1 = 0;
    for (size_t i = 0; i < ps.size(); ++i)
    {
      const Cost c0 = runCpu(i, 0.f, seconds, runs), c1 = runCpu(i, 100.f, seconds, runs);
      s0 += c0.avg;
      s1 += c1.avg;
      std::printf("%-22s %10.3f %10.3f %10.2f %10.2f\n", ps[i].name, c0.avg, c1.avg, c0.worst, c1.worst);
    }
    std::printf("%-22s %10.3f %10.3f\n", "TOTAL", s0, s1);
    return 0;
  }
  if (std::strcmp(mode, "hash") == 0 && argc > 2)
  {
    const float an = float(std::atof(argv[2]));
    for (size_t i = 0; i < ps.size(); ++i)
    {
      const auto x = pattern(i, an);
      uint64_t hsh = 1469598103934665603ull;
      for (snr::real v : x)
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
    const auto x = pattern(size_t(std::atoi(argv[2])) % ps.size(), float(std::atof(argv[4])));
    FILE* f = std::fopen(argv[3], "wb");
    if (!f) return 1;
    std::fwrite(x.data(), sizeof(snr::real), x.size(), f);
    std::fclose(f);
    return 0;
  }
  std::fprintf(stderr, "usage: snr_warmbench cpu [seconds] [runs] | hash <analog> | raw <preset> <out> <analog>\n");
  return 1;
}
