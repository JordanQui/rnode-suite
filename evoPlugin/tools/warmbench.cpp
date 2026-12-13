// Analog warmth bench of the Evolver engine.
//   evo_warmbench cpu [seconds] [runs]
//     CPU of the engine (average and worst 64-sample block, best of <runs>)
//     for every development patch, a 6-note chord struck every 0.5 s (held
//     0.4 s), Analog Character 0 and 100, in % of one core in real time at
//     48 kHz.
//   evo_warmbench hash <analog>
//     a checksum of the raw float output of every patch (bit-exact
//     comparisons between two builds).
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "dsp/EvolverEngine.h"
#include "dsp/Presets.h"

namespace
{

constexpr int kSr = 48000, kBlock = 64;
constexpr int kChord[6] = {48, 55, 60, 64, 67, 72};

void setup(evo::EvolverEngine& e, size_t preset, float analog)
{
  e.prepare(kSr);
  for (auto [id, v] : evo::factoryPresets()[preset].values) e.setParam(id, float(v));
  e.setParam(evo::analog, analog);
}

// plays the pattern; f(pos) is called after each block
template <class F>
void play(evo::EvolverEngine& e, int total, F&& f)
{
  std::vector<float> L(kBlock), R(kBlock);
  const int period = kSr / 2, hold = kSr * 2 / 5;
  for (int pos = 0; pos < total; pos += kBlock)
  {
    const int ph = pos % period;
    if (ph < kBlock)
      for (int n : kChord) e.noteOn(0, n, 0.8f);
    if (ph >= hold && ph < hold + kBlock)
      for (int n : kChord) e.noteOff(0, n);
    f(pos, L.data(), R.data());
  }
}

struct Cost
{
  double avg = 0, worst = 0;
};

Cost runCpu(size_t preset, float analog, double seconds, int runs)
{
  Cost best{1e9, 1e9};
  for (int r = 0; r < runs; ++r)
  {
    evo::EvolverEngine e;
    setup(e, preset, analog);
    double sum = 0, worst = 0;
    play(e, int(seconds * kSr), [&](int, float* L, float* R) {
      const auto t0 = std::chrono::steady_clock::now();
      e.process(L, R, kBlock);
      const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      sum += dt;
      worst = std::max(worst, dt);
    });
    best.avg = std::min(best.avg, 100.0 * sum / seconds);
    best.worst = std::min(best.worst, 100.0 * worst / (double(kBlock) / kSr));
  }
  return best;
}

} // namespace

int main(int argc, char** argv)
{
  const char* mode = argc > 1 ? argv[1] : "cpu";
  const auto& ps = evo::factoryPresets();
  if (std::strcmp(mode, "cpu") == 0)
  {
    const double seconds = argc > 2 ? std::atof(argv[2]) : 4.0;
    const int runs = argc > 3 ? std::atoi(argv[3]) : 3;
    std::printf("%-24s %10s %10s %10s %10s\n", "patch", "avg A0 %", "avg A100 %", "max A0 %", "max A100 %");
    double s0 = 0, s1 = 0;
    for (size_t i = 0; i < ps.size(); ++i)
    {
      const Cost c0 = runCpu(i, 0.f, seconds, runs), c1 = runCpu(i, 100.f, seconds, runs);
      s0 += c0.avg;
      s1 += c1.avg;
      std::printf("%-24s %10.3f %10.3f %10.2f %10.2f\n", ps[i].name, c0.avg, c1.avg, c0.worst, c1.worst);
    }
    std::printf("%-24s %10.3f %10.3f\n", "TOTAL", s0, s1);
    return 0;
  }
  if (std::strcmp(mode, "hash") == 0 && argc > 2)
  {
    const float an = float(std::atof(argv[2]));
    for (size_t i = 0; i < ps.size(); ++i)
    {
      evo::EvolverEngine e;
      setup(e, i, an);
      uint64_t h = 1469598103934665603ull;
      play(e, kSr * 3, [&](int, float* L, float* R) {
        e.process(L, R, kBlock);
        for (int k = 0; k < kBlock; ++k)
          for (float v : {L[k], R[k]})
          {
            uint32_t b;
            std::memcpy(&b, &v, 4);
            h = (h ^ b) * 1099511628211ull;
          }
      });
      std::printf("%2zu %016llx %s\n", i, (unsigned long long)h, ps[i].name);
    }
    return 0;
  }
  std::fprintf(stderr, "usage: evo_warmbench cpu [seconds] [runs] | hash <analog>\n");
  return 1;
}
