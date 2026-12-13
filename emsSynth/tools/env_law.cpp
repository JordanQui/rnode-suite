// env_law: time laws of the envelope dials, measured on the real-time model
// (src/dsp/Envelope.h, validated against env.cir: tools/env_check.py).
// Writes JSON to stdout (spice/data/env_law.json): for dial 0, 0.5 .. 10
//   attack: trigger -> trapezoid at 90 % of its swing (On 0, Decay 0)
//   on:     time the trapezoid stays within 10 % of its peak (Attack 0, Decay 0)
//   decay:  trigger -> envelope signal 40 dB under its peak (Attack 0, On 0;
//           1 V 2 kHz into column D)
//   off:    recycle period with Attack, On and Decay at 0
// Trigger: a 3 ms press of the Attack button (trigMode 2 of the engine).
#include "dsp/Envelope.h"

#include <cstdio>
#include <vector>

using namespace ems;

static constexpr double kFs = 48000.0;

struct Run
{
  std::vector<double> trap, sig;
  std::vector<bool> sw;
};

static Run run(double a, double on, double dec, double off, double secs, bool trigger)
{
  Envelope e;
  e.prepare(kFs);
  // settle at rest (off switch open: no recycle) before the measurement
  double t, s;
  for (int i = 0; i < int(0.2 * kFs); ++i) e.process(a, on, dec, off >= 10 ? 10 : off, 0, 0, false, t, s);
  Run r;
  const int n = int(secs * kFs), press = int(0.003 * kFs);
  r.trap.resize(size_t(n)); r.sig.resize(size_t(n)); r.sw.resize(size_t(n));
  for (int i = 0; i < n; ++i)
  {
    const double colD = std::sin(kTwoPi * 2000.0 * i / kFs);
    e.process(a, on, dec, off, 0, colD, trigger && i < press, t, s);
    r.trap[size_t(i)] = t; r.sig[size_t(i)] = s; r.sw[size_t(i)] = e.switchOn();
  }
  return r;
}

int main()
{
  std::printf("{\n  \"note\": \"tools/env_law.cpp on src/dsp/Envelope.h, fs 48 kHz, 3 ms button\",\n");
  std::printf("  \"dial\": [");
  for (int k = 0; k <= 20; ++k) std::printf("%s%g", k ? ", " : "", 0.5 * k);
  std::printf("],\n");

  auto emit = [](const char* name, const std::vector<double>& v, bool last) {
    std::printf("  \"%s\": [", name);
    for (size_t i = 0; i < v.size(); ++i) std::printf("%s%.6g", i ? ", " : "", v[i]);
    std::printf("]%s\n", last ? "" : ",");
  };
  std::vector<double> att, on, dec, off;
  for (int k = 0; k <= 20; ++k)
  {
    const double d = 0.5 * k;
    // attack
    {
      const Run r = run(d, 0, 0, 10, 3.0 + 6.0 * d / 10.0, true);
      const double rest = r.trap[0];
      double mn = rest;
      for (double v : r.trap) mn = std::min(mn, v);
      const double lvl = rest - 0.9 * (rest - mn);
      size_t i = 0;
      while (i < r.trap.size() && r.trap[i] > lvl) ++i;
      att.push_back(double(i) / kFs);
    }
    // on
    {
      const Run r = run(0, d, 0, 10, 1.0 + 4.0 * d / 10.0, true);
      const double rest = r.trap[0];
      double mn = rest;
      for (double v : r.trap) mn = std::min(mn, v);
      const double lvl = mn + 0.1 * (rest - mn);
      size_t i0 = 0;
      while (i0 < r.trap.size() && r.trap[i0] > lvl) ++i0;
      size_t i1 = i0;
      while (i1 < r.trap.size() && r.trap[i1] <= lvl) ++i1;
      on.push_back(double(i1 - i0) / kFs);
    }
    // decay: peak envelope of the signal in 1 ms frames
    {
      const double secs = 0.5 + 40.0 * std::pow(d / 10.0, 2.0);
      const Run r = run(0, 0, d, 10, secs, true);
      const int fr = int(0.001 * kFs);
      std::vector<double> env;
      for (size_t i = 0; i + size_t(fr) <= r.sig.size(); i += size_t(fr))
      {
        double m = 0;
        for (int j = 0; j < fr; ++j) m = std::max(m, std::abs(r.sig[i + size_t(j)]));
        env.push_back(m);
      }
      size_t ip = 0;
      for (size_t i = 0; i < env.size(); ++i)
        if (env[i] > env[ip]) ip = i;
      const double thr = env[ip] * 0.01;
      size_t i = ip;
      while (i < env.size() && env[i] > thr) ++i;
      dec.push_back(i < env.size() ? double(i) * 0.001 : -1.0);
    }
    // off: free-running period
    {
      if (d >= 10.0) { off.push_back(-1.0); continue; }
      const double secs = 1.0 + 20.0 * std::pow(d / 10.0, 2.0);
      const Run r = run(0, 0, 0, d, secs, false);
      std::vector<double> rises;
      for (size_t i = 1; i < r.sw.size(); ++i)
        if (r.sw[i] && !r.sw[i - 1]) rises.push_back(double(i) / kFs);
      off.push_back(rises.size() >= 3 ? rises[2] - rises[1] : -1.0);
    }
  }
  emit("attack", att, false);
  emit("on", on, false);
  emit("decay", dec, false);
  emit("off", off, true);
  std::printf("}\n");
}
