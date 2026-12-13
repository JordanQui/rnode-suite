// Analog warmth bench.
//   kck_warmbench cpu [seconds] [runs]
//     CPU cost of the engine (average and worst block) on a dense pattern, per
//     engine, with the analog character off (0) and on (100). The time is the
//     best of <runs> runs (the least disturbed one), in % of one core in real
//     time at 48 kHz, 4x oversampling, 64-sample host blocks.
//   kck_warmbench stage
//     measurements of the line amplifier (LineAmp.h) alone: harmonics,
//     intermodulation, compression of the first cycles, recovery after
//     saturation, residual aliasing at 1x / 2x / 4x, cost per sample, and the
//     electrothermal estimate that justifies leaving temperature out.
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
#include "dsp/Oversampling.h"

namespace
{

struct Cost
{
  double avg = 0, worst = 0; // % of one core
};

// 16ths at 140 BPM with accents: 8 hits ring at once on the long engines
Cost runCpu(int engine, float analog, double seconds, int runs)
{
  constexpr int sr = 48000, block = 64;
  const int total = int(seconds * sr);
  const double blockSec = double(block) / sr;
  Cost best{1e9, 1e9};
  std::vector<kck::real> L(block), R(block);
  for (int r = 0; r < runs; ++r)
  {
    kck::Engine e;
    for (auto [id, v] : kck::kickPreset("bench", engine, {}).values) e.setParam(id, v);
    e.setParam(kck::analog, analog);
    e.prepare(sr);
    const int step = int(0.107 * sr);
    double sum = 0, worst = 0;
    int next = 0, hits = 0;
    for (int pos = 0; pos < total; pos += block)
    {
      const auto t0 = std::chrono::steady_clock::now();
      if (pos >= next)
      {
        e.noteOn(36 + (hits % 3), hits % 4 == 0 ? 1.f : 0.7f);
        e.noteOff(36 + (hits % 3));
        next += step;
        ++hits;
      }
      e.process(L.data(), R.data(), block);
      const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      sum += dt;
      worst = std::max(worst, dt);
    }
    best.avg = std::min(best.avg, 100.0 * sum / seconds);
    best.worst = std::min(best.worst, 100.0 * worst / blockSec);
  }
  return best;
}

using kck::real;
constexpr double kPiD = 3.14159265358979323846;

// amplitude of the component at f (Hz) of x (rate sr), Goertzel
double tone(const std::vector<real>& x, double f, double sr)
{
  const double w = 2 * kPiD * f / sr, c = 2 * std::cos(w);
  double s1 = 0, s2 = 0;
  for (real v : x)
  {
    const double s0 = double(v) + c * s1 - s2;
    s2 = s1;
    s1 = s0;
  }
  const double re = s1 - s2 * std::cos(w), im = s2 * std::sin(w);
  return 2 * std::sqrt(re * re + im * im) / double(x.size());
}
double db(double a) { return 20 * std::log10(std::max(a, 1e-30)); }

// a mono signal through one side of the amplifier (the left one)
std::vector<real> through(const std::vector<real>& in, double sr, real amount, std::vector<real>* bias = nullptr)
{
  kck::LineAmp amp;
  amp.setRate(real(sr));
  std::vector<real> out(in), r(in.size());
  // force the stereo path off: R gets the same signal
  const int blk = 16;
  for (size_t i = 0; i < in.size(); i += blk)
  {
    const int n = int(std::min<size_t>(blk, in.size() - i));
    std::copy(out.begin() + long(i), out.begin() + long(i) + n, r.begin() + long(i));
    amp.process(out.data() + i, r.data() + i, n, amount);
    if (bias)
      for (int k = 0; k < n; ++k) bias->push_back(amp.bias(0));
  }
  return out;
}

std::vector<real> sine(double f, double a, double sr, double sec)
{
  std::vector<real> x(size_t(sec * sr));
  for (size_t i = 0; i < x.size(); ++i) x[i] = real(a * std::sin(2 * kPiD * f * double(i) / sr));
  return x;
}

void stage()
{
  const double sr = 192000;
  std::printf("== harmonics (sine 1 s after 0.5 s, dB re fundamental)\n");
  std::printf("%-6s %-5s %-5s %7s %7s %7s %7s %7s %8s %7s\n", "analog", "f", "level", "H2", "H3", "H4", "H5", "H6",
              "THD %", "gain dB");
  for (real an : {real(1), real(2)})
    for (double f : {50.0, 1000.0})
      for (double a : {0.25, 0.5, 0.8, 1.0, 1.4})
      {
        auto y = through(sine(f, a, sr, 1.5), sr, an);
        std::vector<real> tail(y.begin() + long(0.5 * sr), y.end());
        const double h1 = tone(tail, f, sr);
        double thd = 0, h[7]{};
        for (int k = 2; k <= 7; ++k)
        {
          h[k - 1] = tone(tail, f * k, sr);
          thd += h[k - 1] * h[k - 1];
        }
        std::printf("%-6.0f %-5.0f %-5.2f %7.1f %7.1f %7.1f %7.1f %7.1f %8.3f %+7.2f\n", double(an) * 50, f, a,
                    db(h[1] / h1), db(h[2] / h1), db(h[3] / h1), db(h[4] / h1), db(h[5] / h1),
                    100 * std::sqrt(thd) / h1, db(h1 / a));
      }

  std::printf("\n== intermodulation: body 60 Hz + click 3 kHz (4:1), products 3k +- 60/120 Hz re 3 kHz\n");
  for (real an : {real(1), real(2)})
    for (double a : {0.5, 0.8, 1.2})
    {
      auto x = sine(60, a, sr, 1.5), c = sine(3000, a / 4, sr, 1.5);
      for (size_t i = 0; i < x.size(); ++i) x[i] += c[i];
      auto y = through(x, sr, an);
      std::vector<real> tail(y.begin() + long(0.5 * sr), y.end());
      const double c0 = tone(tail, 3000, sr);
      double imd = 0;
      for (double d : {60.0, 120.0})
        imd += std::pow(tone(tail, 3000 + d, sr), 2) + std::pow(tone(tail, 3000 - d, sr), 2);
      std::printf("analog %3.0f  body %.2f: IMD %.3f %% (%.1f dB)\n", double(an) * 50, a, 100 * std::sqrt(imd) / c0,
                  db(std::sqrt(imd) / c0));
    }

  std::printf("\n== memory: a 50 Hz tone at 1.4 starting cold (peak of each cycle, re cycle 1)\n");
  for (real an : {real(1), real(2)})
  {
    auto y = through(sine(50, 1.4, sr, 0.5), sr, an);
    const int per = int(sr / 50);
    std::printf("analog %3.0f:", double(an) * 50);
    double first = 0;
    for (int cyc : {0, 1, 2, 4, 8, 16, 24})
    {
      double pk = 0;
      for (int i = cyc * per; i < (cyc + 1) * per; ++i) pk = std::max(pk, double(std::abs(y[size_t(i)])));
      if (cyc == 0) first = pk;
      std::printf("  c%d %+.2f dB", cyc + 1, db(pk / first));
    }
    std::printf("\n");
  }

  std::printf("\n== recovery after saturation: 150 ms at 50 Hz / 1.6, then a 1 kHz probe at 0.05\n");
  for (real an : {real(1), real(2)})
  {
    auto x = sine(50, 1.6, sr, 0.15);
    const size_t burst = x.size();
    auto probe = sine(1000, 0.05, sr, 0.6);
    x.insert(x.end(), probe.begin(), probe.end());
    std::vector<real> bias;
    auto y = through(x, sr, an, &bias);
    auto ref = through(probe, sr, an);
    double mean = 0; // the bias also carries the 50 Hz: mean of the last cycle
    for (size_t i = burst - size_t(sr / 50); i < burst; ++i) mean += double(bias[i]) / (sr / 50);
    std::printf("analog %3.0f: bias shift over the last cycle of the burst %+.3f V (Vr = 1 V)\n", double(an) * 50,
                mean);
    for (double t : {0.002, 0.01, 0.025, 0.05, 0.1, 0.2, 0.4})
    {
      const size_t at = burst + size_t(t * sr), w = size_t(0.002 * sr);
      std::vector<real> a(y.begin() + long(at), y.begin() + long(at + w)),
          b(ref.begin() + long(at - burst), ref.begin() + long(at - burst + w));
      std::printf("    +%5.0f ms: bias %+.4f V, probe gain %+.3f dB, probe H2 %6.1f dB\n", t * 1000,
                  double(bias[at]), db(tone(a, 1000, sr) / tone(b, 1000, sr)),
                  db(tone(a, 2000, sr) / tone(a, 1000, sr)));
    }
  }

  std::printf("\n== residual aliasing: sine 7001 Hz at 1.0 (analog 100), 48 kHz out, non-harmonic energy re H1\n");
  for (int os : {1, 2, 4})
  {
    const double rate = 48000.0 * os;
    auto y = through(sine(7001, 1.0, rate, 1.5), rate, 2);
    std::vector<real> out;
    if (os == 1) out = y;
    else
    {
      kck::HalfbandDecimator dl, ds;
      dl.design(47, 9.0);
      ds.design(11, 8.0);
      std::vector<real> t(y.size() / 2);
      if (os == 4)
      {
        ds.process(y.data(), t.data(), int(t.size()));
        out.resize(t.size() / 2);
        dl.process(t.data(), out.data(), int(out.size()));
      }
      else
      {
        out.resize(y.size() / 2);
        dl.process(y.data(), out.data(), int(out.size()));
      }
    }
    std::vector<real> tail(out.begin() + 24000, out.begin() + 72000); // 1 s, integer cycles
    double total = 0, mean = 0;
    for (real v : tail) mean += double(v);
    mean /= double(tail.size());
    for (real v : tail) total += (double(v) - mean) * (double(v) - mean);
    total /= double(tail.size());
    double harm = 0;
    for (int k = 1; k * 7001 < 24000; ++k) harm += 0.5 * std::pow(tone(tail, 7001.0 * k, 48000), 2);
    const double h1 = 0.5 * std::pow(tone(tail, 7001, 48000), 2);
    std::printf("  %dx: aliasing %.1f dB re H1\n", os, 10 * std::log10(std::max(total - harm, 1e-30) / h1));
  }

  std::printf("\n== cost of the stage (192 kHz, one block of 16 per call)\n");
  for (bool mono : {true, false})
  {
    kck::LineAmp amp;
    amp.setRate(real(sr));
    std::vector<real> l(16), r(16);
    uint32_t seed = 1;
    const int blocks = int(sr * 10 / 16);
    const auto t0 = std::chrono::steady_clock::now();
    double sink = 0;
    for (int b = 0; b < blocks; ++b)
    {
      for (int i = 0; i < 16; ++i)
      {
        seed = seed * 1664525u + 1013904223u;
        l[size_t(i)] = real(int32_t(seed)) * real(4.6e-10);
        r[size_t(i)] = mono ? l[size_t(i)] : -l[size_t(i)];
      }
      amp.process(l.data(), r.data(), 16, 2);
      sink += double(l[0] + r[15]);
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  %s: %.2f ns per sample (both sides), %.3f %% of one core at 4x (%g)\n",
                mono ? "L = R (Spread 0)" : "L != R          ", 1e9 * s / (blocks * 16.0), 100 * s / 10, sink * 0);
  }

  std::printf("\n== electrothermal estimate (why temperature is left out)\n");
  {
    const double vcc = 12, rc = 4300, re = 1000, iq = 1e-3, rth = 200; // TO-92 junction-ambient K/W
    const double pq = (vcc - iq * (rc + re)) * iq;
    // average dissipation with a full swing (i = 1 + sin): Vce Ic averaged
    double pm = 0;
    for (int k = 0; k < 1000; ++k)
    {
      const double i = iq * (1 + 0.999 * std::sin(2 * kPiD * k / 1000));
      pm += (vcc - i * (rc + re)) * i / 1000;
    }
    const double dT = (pm - pq) * rth, dI = -0.002 / (iq * re) * dT; // Vbe -2 mV/K across Re
    std::printf("  rest %.2f mW, full swing %.2f mW: %+.2f K, Iq %+.3f %%, gain %+.4f dB\n", pq * 1e3, pm * 1e3, dT,
                100 * dI, 20 * std::log10(1 + dI));
  }
}

} // namespace

int main(int argc, char** argv)
{
  const char* mode = argc > 1 ? argv[1] : "cpu";
  if (std::strcmp(mode, "cpu") == 0)
  {
    const double seconds = argc > 2 ? std::atof(argv[2]) : 10.0;
    const int runs = argc > 3 ? std::atoi(argv[3]) : 5;
    double s0 = 0, s1 = 0;
    std::printf("%-12s %10s %10s %10s %10s %8s\n", "engine", "avg A0 %", "avg A100 %", "max A0 %", "max A100 %",
                "A100/A0");
    for (int en = 0; en < kck::kNumEngines; ++en)
    {
      const Cost c0 = runCpu(en, 0.f, seconds, runs), c1 = runCpu(en, 100.f, seconds, runs);
      s0 += c0.avg;
      s1 += c1.avg;
      std::printf("%-12s %10.3f %10.3f %10.2f %10.2f %8.3f\n", kck::engineSpec(en).name, c0.avg, c1.avg, c0.worst,
                  c1.worst, c1.avg / c0.avg);
    }
    std::printf("%-12s %10.3f %10.3f %21s %8.3f\n", "TOTAL", s0, s1, "", s1 / s0);
    return 0;
  }
  if (std::strcmp(mode, "stage") == 0)
  {
    stage();
    return 0;
  }
  std::fprintf(stderr, "usage: kck_warmbench cpu [seconds] [runs] | stage\n");
  return 1;
}
