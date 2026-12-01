// Analog character, taken from evoPlugin (Modules.h / Effects.h, "Analog
// Character" parameter): what separates a real circuit from the ideal one.
// Amount an: 0 = ideal circuit (bypass, identical to the sample), 1 = nominal
// (parameter 50), 2 = worn (parameter 100, the default of the suite). Same scales as evoPlugin:
//  - per voice component tolerances (fixed random values of each voice of
//    the pool, so successive hits differ a little): tuning +-2.5 cents,
//    times +-4 %, frequencies +-2 %, VCA gain +-3 %,
//  - VCO jitter: the core's noise moves the pitch (~0.4 + 0.2 cent rms),
//  - OTA VCA: differential pair = tanh with an offset, compresses the peaks
//    of loud hits and adds a little 2nd harmonic,
//  - analog stage in front of the Evolver's A/D (soft knee instead of the
//    hard clamp), in front of the distortion,
//  - output op-amps / coupling caps: ~+0.6 dB around 90 Hz, ~-1 dB shelf
//    from 14 kHz.
// In double, like the rest of the engine.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Ugens.h"

namespace kck
{

// fixed random values of one voice, -1..1 (unit tolerances)
struct AnalogTolerance
{
  real tune = 0, vcaGain = 0, vcaBias = 0;
  real slot[10]{}; // one RC / one frequency per engine fader

  void draw(uint32_t seed)
  {
    uint32_t t = seed * 2654435761u + 12345u;
    auto rnd = [&t] {
      t = t * 1664525u + 1013904223u;
      return real(int32_t(t)) * real(4.6566129e-10);
    };
    tune = rnd();
    vcaGain = rnd();
    vcaBias = rnd();
    for (real& s : slot) s = rnd();
  }
};

// Pitch jitter of a VCO: a 1/f-like noise made of two lowpassed noises
// (~25 Hz and ~250 Hz), updated at control rate. Semitones for amount 1.
struct VcoJitter
{
  real slow = 0, fast = 0;
  uint32_t seed = 0x6C8E9CF5u;

  real white()
  {
    seed = seed * 1664525u + 1013904223u;
    return real(int32_t(seed)) * real(4.6566129e-10);
  }
  // dt: control period in seconds
  real process(real dt)
  {
    const real aS = 1 - std::exp(-kTwoPi * 25 * dt);
    const real aF = 1 - std::exp(-kTwoPi * 250 * dt);
    // the gains keep each band at a unit-ish rms whatever the control rate
    slow += aS * (white() * real(1.7) / std::sqrt(aS) - slow);
    fast += aF * (white() * real(1.7) / std::sqrt(aF) - fast);
    return real(0.006) * slow + real(0.003) * fast;
  }
};

// tanh(x + b) - tanh(b), scaled to a headroom h (linear for |x| << h)
inline real asymSat(real x, real h, real b, real tb) { return h * (softSat(x / h + b) - tb); }

// OTA VCA (CA3080 / SSM-like), see evoPlugin
struct VcaOta
{
  real h = 1, b = 0, tb = 0, norm = 1;
  bool on = false;

  void set(real analog, real bias)
  {
    on = analog > 0;
    if (!on) return;
    // headroom: from very large (linear) to ~1.6 at analog 1, ~1.1 at 2
    h = std::min(1 + real(0.6) / std::max(analog, real(1e-3)), real(50));
    b = real(0.08) * std::min(analog, real(2)) * bias;
    tb = softSat(b);
    norm = 1 / (1 - tb * tb); // unit small-signal gain
  }
  real process(real y) const { return on ? asymSat(y, h, b, tb) * norm : y; }
};

// Analog stage in front of the A/D converter: op-amp soft clipping before
// the converter's hard limit.
inline real adcFront(real x)
{
  const real a = std::abs(x);
  constexpr real knee = real(0.7);
  if (a <= knee) return x;
  const real y = knee + (1 - knee) * softSat((a - knee) / (1 - knee));
  return x < 0 ? -y : y;
}

// Output op-amps / coupling caps (stereo), scaled by the amount. 0 = bypass.
struct AnalogOutput
{
  struct Biquad
  {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1[2]{}, z2[2]{};
    double process(double x, int c)
    {
      const double y = b0 * x + z1[c];
      z1[c] = b1 * x - a1 * y + z2[c];
      z2[c] = b2 * x - a2 * y;
      return y;
    }
    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }
  };
  Biquad low, high;
  real lastAmount = -1, lastSr = 0;

  // RBJ cookbook peaking / high shelf (S = 1)
  static void peak(Biquad& q, double sr, double f, double Q, double dB)
  {
    const double A = std::pow(10.0, dB / 40.0), w = 6.283185307179586 * f / sr;
    const double al = std::sin(w) / (2.0 * Q), cw = std::cos(w), a0 = 1.0 + al / A;
    q.b0 = (1.0 + al * A) / a0;
    q.b1 = -2.0 * cw / a0;
    q.b2 = (1.0 - al * A) / a0;
    q.a1 = -2.0 * cw / a0;
    q.a2 = (1.0 - al / A) / a0;
  }
  static void highShelf(Biquad& q, double sr, double f, double dB)
  {
    const double A = std::pow(10.0, dB / 40.0), w = 6.283185307179586 * f / sr;
    const double cw = std::cos(w), al = std::sin(w) / 2.0 * std::sqrt(2.0), sA = 2.0 * std::sqrt(A) * al;
    const double a0 = (A + 1.0) - (A - 1.0) * cw + sA;
    q.b0 = A * ((A + 1.0) + (A - 1.0) * cw + sA) / a0;
    q.b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw) / a0;
    q.b2 = A * ((A + 1.0) + (A - 1.0) * cw - sA) / a0;
    q.a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw) / a0;
    q.a2 = ((A + 1.0) - (A - 1.0) * cw - sA) / a0;
  }

  void reset()
  {
    low.reset();
    high.reset();
  }

  // amount: 0..2 (1 = nominal), sr: the rate the stage runs at
  void process(real* l, real* r, int n, real amount, real sr)
  {
    if (amount <= 0)
    {
      if (lastAmount != 0) reset();
      lastAmount = 0;
      return;
    }
    if (amount != lastAmount || sr != lastSr)
    {
      lastAmount = amount;
      lastSr = sr;
      peak(low, double(sr), 90.0, 0.7, 0.6 * double(amount));
      highShelf(high, double(sr), 14000.0, -1.0 * double(amount));
    }
    for (int i = 0; i < n; ++i)
    {
      l[i] = real(high.process(low.process(double(l[i]), 0), 0));
      r[i] = real(high.process(low.process(double(r[i]), 1), 1));
    }
  }
};

} // namespace kck
