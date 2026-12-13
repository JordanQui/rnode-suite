// Extension modules (docs/05). None of them is a circuit model:
//  - HP filter, slew limiters: functions of the Synthi 100 whose schematics were
//    not found; functional models (H-EXT1).
//  - random voltage, comb resonator, wave folder, output drive: not EMS
//    (H-EXT1).
// Signal levels follow the AKS rows (volts, a few volts peak), control laws are
// stated on each module. Header-only, no allocation in process().
#pragma once

#include "Common.h"

#include <vector>

namespace ems
{

// functional dial law of the extension frequency controls: one octave per
// division, dial 6 = 261.63 Hz (the AKS oscillator reference)
inline double extHz(double dial) { return 261.63 * std::exp2(dial - 6.0); }

// ------------------------------------------------------------ HP filter
// 2-pole state variable high pass (TPT), damping 2 at Response 0, about 0 at
// Response 10, where it oscillates; the band state is limited (+-3 V) so the
// oscillation stays bounded. Frequency: extHz.
class HpFilter
{
public:
  void prepare(double sampleRate) { fs = sampleRate; s1 = s2 = 0.0; }
  double process(double x, double fDial, double resp)
  {
    const double f = clampd(extHz(fDial), 5.0, 0.45 * fs);
    const double g = std::tan(kPi * f / fs);
    const double k = 2.0 * (1.0 - clampd(resp, 0.0, 10.0) / 10.0) - 0.04;
    const double hp = (x - (k + g) * s1 - s2) / (1.0 + g * (g + k));
    double bp = g * hp + s1;
    bp = 3.0 * fastTanh(bp / 3.0);
    s1 = 2.0 * bp - s1;
    const double lp = g * bp + s2;
    s2 = 2.0 * lp - s2;
    return hp;
  }

private:
  double fs = 48000.0, s1 = 0.0, s2 = 0.0;
};

// ------------------------------------------------------------ slew limiter
// Linear rate limit: time per volt 0.2 ms (dial 0) .. 2 s (dial 10), log.
class Slew
{
public:
  void prepare(double sampleRate) { fs = sampleRate; y = 0.0; }
  double process(double x, double dial)
  {
    const double t = 0.2e-3 * std::pow(1e4, clampd(dial, 0.0, 10.0) / 10.0);
    const double step = 1.0 / (t * fs);
    y += clampd(x - y, -step, step);
    return y;
  }

private:
  double fs = 48000.0, y = 0.0;
};

// ------------------------------------------------------------ random voltage
// Sample-and-hold of a uniform draw, +-2.5 V. Clock: dial 0 = note-on only,
// else 0.05 Hz x 2^dial (to 51 Hz); every note-on draws too. Glide: one pole,
// 0 .. 1 s (log).
class Random
{
public:
  void prepare(double sampleRate) { fs = sampleRate; ph = 0.0; }
  void seed(uint64_t s) { rng.seed(s); }
  void trigger() { draw = true; }
  double process(double rateDial, double glide)
  {
    if (rateDial > 0.02)
    {
      ph += 0.05 * std::exp2(clampd(rateDial, 0.0, 12.0)) / fs;
      if (ph >= 1.0) { ph -= std::floor(ph); draw = true; }
    }
    if (draw) { held = 5.0 * rng.uniform() - 2.5; draw = false; }
    const double g = clampd(glide, 0.0, 10.0);
    if (g < 0.02) y = held;
    else
    {
      const double tau = 1e-3 * std::pow(1e3, g / 10.0);
      y += (held - y) / (1.0 + tau * fs);
    }
    return y;
  }

private:
  double fs = 48000.0, ph = 0.0, held = 0.0, y = 0.0;
  bool draw = true;
  Rng rng;
};

// ------------------------------------------------------------ comb resonator
// Feedback comb: v = x + g LP(v[n - D]), D = fs / f (f: extHz, KEY tracked),
// g = (Feedback - 5) / 5 x 0.998 (5 = no feedback; below 5 the loop inverts:
// odd harmonics, an octave lower), LP one pole in the loop (Damping), loop
// limited to +-8 V (high feedback on a sustained input saturates the loop).
class Comb
{
public:
  static constexpr int kLen = 1 << 16;
  void prepare(double sampleRate)
  {
    fs = sampleRate;
    buf.assign(kLen, 0.0f);
    w = 0; lp = 0.0;
  }
  double process(double x, double fDial, double fb, double damp)
  {
    const double f = clampd(extHz(fDial), fs / (kLen - 4), 0.25 * fs);
    const double d = fs / f;
    const int di = int(d);
    const double fr = d - di;
    const float a0 = buf[size_t((w - di) & (kLen - 1))], a1 = buf[size_t((w - di - 1) & (kLen - 1))];
    const double del = a0 + fr * (a1 - a0);
    const double c = 0.95 * clampd(damp, 0.0, 10.0) / 10.0;
    lp = (1.0 - c) * del + c * lp;
    const double g = 0.998 * clampd((fb - 5.0) / 5.0, -1.0, 1.0);
    const double v = 8.0 * fastTanh((x + g * lp) / 8.0);
    buf[size_t(w)] = float(v);
    w = (w + 1) & (kLen - 1);
    return v;
  }

private:
  std::vector<float> buf;
  int w = 0;
  double fs = 48000.0, lp = 0.0;
};

// ------------------------------------------------------------ wave folder
// y = 2.5 sin(pi / 4 (G x + B)) (first fold at 2 V), G = 1 + 39 (Gain / 10)^2,
// B = (Symmetry - 5) / 2 V; first-order antiderivative antialiasing; DC
// blocked (10 Hz).
class Folder
{
public:
  void prepare(double sampleRate)
  {
    hp.set(1.0 / (kTwoPi * 10.0), sampleRate);
    hp.reset();
    u0 = 0.0;
  }
  double process(double x, double gain, double sym)
  {
    const double gn = clampd(gain, 0.0, 10.0) / 10.0;
    const double G = 1.0 + 39.0 * gn * gn;
    const double B = 0.5 * (clampd(sym, 0.0, 10.0) - 5.0);
    const double k = kPi / 4.0;
    const double u1 = k * (G * x + B);
    const double du = u1 - u0;
    const double y = std::abs(du) > 1e-6 ? 2.5 * (std::cos(u0) - std::cos(u1)) / du : 2.5 * std::sin(0.5 * (u0 + u1));
    u0 = u1;
    return hp.process(y);
  }

private:
  OnePoleHP hp;
  double u0 = 0.0;
};

// ------------------------------------------------------------ output drive
// Asymmetric saturation at the host rate: tanh(G x + b) - tanh(b), first-order
// antiderivative antialiasing, G = 10^(Drive x 3.6 / 20) (0 .. 36 dB), b = (Bias
// - 5) / 10; output / G^0.3 (about level at full drive). Drive 0 = bypass.
class Drive
{
public:
  void reset() { x0 = 0.0; }
  double process(double x, double drive, double bias)
  {
    const double G = std::pow(10.0, clampd(drive, 0.0, 10.0) * 0.18);
    const double b = (clampd(bias, 0.0, 10.0) - 5.0) / 10.0;
    const double u1 = G * x + b;
    const double du = u1 - x0;
    const double y = std::abs(du) > 1e-6 ? (lcosh(u1) - lcosh(x0)) / du : std::tanh(0.5 * (u1 + x0));
    x0 = u1;
    return (y - std::tanh(b)) / std::pow(G, 0.3);
  }

private:
  static double lcosh(double u)   // log(cosh(u)) without overflow
  {
    const double a = std::abs(u);
    return a + std::log1p(std::exp(-2.0 * a)) - 0.69314718055994531;
  }
  double x0 = 0.0;
};

} // namespace ems
