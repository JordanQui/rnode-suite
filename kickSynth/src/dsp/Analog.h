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
//  - the line output amplifier of the track (LineAmp.h): a discrete class-A
//    stage with its coupling capacitor, the warming circuit of engines that
//    model no circuit. It replaces evoPlugin's output EQ (+0.6 dB at 90 Hz,
//    -1 dB above 14 kHz), which no circuit of this chain justified.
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

} // namespace kck
