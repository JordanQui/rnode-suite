// Analog warmth bench of the granular engine.
//   granu_warmbench cpu [seconds] [runs]
//     CPU of the engine (average and worst 64-sample block, best of <runs>)
//     for every factory program, a 4-note chord struck every 0.5 s (held
//     0.4 s), Analog Character 0 and 100, in % of one core in real time at
//     48 kHz.
//   granu_warmbench hash <analog>
//     a checksum of the raw 64-bit output of every program (bit-exact
//     comparisons between two builds).
//   granu_warmbench level <analog>
//     rms and peak (dBFS) of every sound: index|name|rms|peak.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/Presets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include "SampleLibrary.h"

using namespace granu;

namespace
{

constexpr int kSr = 48000, kBlock = 64;
constexpr int kChord[4] = {48, 55, 63, 67};

// the first sample of the default folder longer than ~2 MB (as granu_render)
const SampleData* theSample()
{
  static std::unique_ptr<SampleData> s = [] {
    juce::String err;
    for (const auto& e : juce::RangedDirectoryIterator(juce::File(GRANU_DEFAULT_SAMPLE_DIR), false, "*.aif"))
      if (e.getFile().getSize() > 2000000) return SampleLibrary::load(e.getFile(), err);
    return std::unique_ptr<SampleData>{};
  }();
  return s.get();
}

struct Setup
{
  std::unique_ptr<Engine> e = std::make_unique<Engine>();
};

Setup setup(size_t preset, double analog)
{
  Setup s;
  for (auto& [id, v] : factoryPresets()[preset].values) s.e->setParam(id, v);
  s.e->setParam(granu::analog, analog);
  s.e->prepare(kSr);
  s.e->setSample(theSample());
  return s;
}

template <class F>
void play(Engine& e, int total, F&& f)
{
  std::vector<double> L(kBlock), R(kBlock);
  const int period = kSr / 2, hold = kSr * 2 / 5;
  for (int pos = 0; pos < total; pos += kBlock)
  {
    const int ph = pos % period;
    if (ph < kBlock)
      for (int n : kChord) e.noteOn(1, n, 0.85);
    if (ph >= hold && ph < hold + kBlock)
      for (int n : kChord) e.noteOff(1, n);
    f(L.data(), R.data());
  }
}

struct Cost
{
  double avg = 0, worst = 0;
};

Cost runCpu(size_t preset, double analog, double seconds, int runs)
{
  Cost best{1e9, 1e9};
  for (int r = 0; r < runs; ++r)
  {
    auto s = setup(preset, analog);
    double sum = 0, worst = 0;
    play(*s.e, int(seconds * kSr), [&](double* L, double* R) {
      const auto t0 = std::chrono::steady_clock::now();
      s.e->process(L, R, kBlock);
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
  juce::ScopedJuceInitialiser_GUI gui;
  if (theSample() == nullptr) { std::fprintf(stderr, "no sample in GRANU_DEFAULT_SAMPLE_DIR\n"); return 1; }
  const char* mode = argc > 1 ? argv[1] : "cpu";
  const auto& ps = factoryPresets();
  if (std::strcmp(mode, "cpu") == 0)
  {
    const double seconds = argc > 2 ? std::atof(argv[2]) : 4.0;
    const int runs = argc > 3 ? std::atoi(argv[3]) : 3;
    std::printf("%-22s %10s %10s %10s %10s\n", "program", "avg A0 %", "avg A100 %", "max A0 %", "max A100 %");
    double s0 = 0, s1 = 0;
    for (size_t i = 0; i < ps.size(); ++i)
    {
      const Cost c0 = runCpu(i, 0.0, seconds, runs), c1 = runCpu(i, 100.0, seconds, runs);
      s0 += c0.avg;
      s1 += c1.avg;
      std::printf("%-22s %10.3f %10.3f %10.2f %10.2f\n", ps[i].name.c_str(), c0.avg, c1.avg, c0.worst, c1.worst);
    }
    std::printf("%-22s %10.3f %10.3f\n", "TOTAL", s0, s1);
    return 0;
  }
  if (std::strcmp(mode, "hash") == 0 && argc > 2)
  {
    const double an = std::atof(argv[2]);
    for (size_t i = 0; i < ps.size(); ++i)
    {
      auto s = setup(i, an);
      uint64_t h = 1469598103934665603ull;
      play(*s.e, kSr * 3, [&](double* L, double* R) {
        s.e->process(L, R, kBlock);
        for (int k = 0; k < kBlock; ++k)
          for (double v : {L[k], R[k]})
          {
            uint64_t b;
            std::memcpy(&b, &v, 8);
            h = (h ^ b) * 1099511628211ull;
          }
      });
      std::printf("%2zu %016llx %s\n", i, (unsigned long long)h, ps[i].name.c_str());
    }
    return 0;
  }
  if (std::strcmp(mode, "level") == 0 && argc > 2)
  {
    const double an = std::atof(argv[2]);
    for (size_t i = 0; i < ps.size(); ++i)
    {
      auto s = setup(i, an);
      double sum = 0, peak = 0;
      play(*s.e, kSr * 3, [&](double* L, double* R) {
        s.e->process(L, R, kBlock);
        for (int k = 0; k < kBlock; ++k)
          for (double v : {double(L[k]), double(R[k])})
          {
            sum += v * v;
            peak = std::max(peak, std::abs(v));
          }
      });
      std::printf("%zu|%s|%.3f|%.3f\n", i, ps[i].name.c_str(), 10 * std::log10(sum / (kSr * 6.0) + 1e-20),
                  20 * std::log10(peak + 1e-10));
    }
    return 0;
  }
  std::fprintf(stderr, "usage: granu_warmbench cpu [seconds] [runs] | hash <analog> | level <analog>\n");
  return 1;
}
