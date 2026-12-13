// Analog character, ported from evoPlugin (Modules.h / Effects.h, "Analog
// Character" parameter): what separates a real circuit from the ideal one.
// Amount an: 0 = ideal circuit (every stage bypassed),
// 1 = nominal (evoPlugin 50), 2 = worn (evoPlugin 100). ClapSynth has no such
// parameter: it always runs at 2 (Engine::setIdeal is for the tests).
// Same scales as evoPlugin:
//  - per voice component tolerances (fixed random values of each voice):
//    tuning +-2.5 cents, times +-4 %, cutoffs +-2 %, resonance +-2 %,
//    VCA gain +-3 %;
//  - VCO jitter: the core's noise moves the pitch (~0.4 + 0.2 cent rms);
//  - asymmetric saturating stages, tanh(x + b) - tanh(b): mixer in front of
//    the filter (even harmonics, no DC at rest) and OTA VCA (compresses loud
//    peaks a little, 2nd harmonic);
//  - analog stage in front of a converter: soft knee instead of a hard clamp;
//  - the line output amplifier of the track (LineAmp.h): a discrete class-A
//    stage with its coupling capacitor (memory), the warming circuit of
//    engines that model no circuit. It replaces evoPlugin's output EQ
//    (+0.6 dB at 90 Hz, -1 dB above 14 kHz), which no circuit justified.
// Everything lives in namespace ac inside the plug-in's namespace.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace clp
{
namespace ac
{

// bounded tanh: Pade approximant, clamped where it reaches 1
inline double tanhP(double x)
{
  x = x < -3.0 ? -3.0 : (x > 3.0 ? 3.0 : x);
  const double x2 = x * x;
  return x * (27.0 + x2) / (27.0 + 9.0 * x2);
}

// Fixed random values of one voice in -1..1 (unit tolerances), scaled by the
// amount at render time.
struct Tolerances
{
  double tune[8]{}, cut[4]{}, res[4]{}, time[4]{}, gain = 0.0, bias[8]{};
  double slot[16]{}; // one RC / one frequency per engine fader (drum engines)

  void init(uint32_t seed)
  {
    uint32_t t = seed * 2654435761u + 0x51ED270Bu;
    auto rnd = [&t] {
      t = t * 1664525u + 1013904223u;
      return double(int32_t(t)) * 4.656612873077393e-10;
    };
    for (auto& v : tune) v = rnd();
    for (auto& v : cut) v = rnd();
    for (auto& v : res) v = rnd();
    for (auto& v : time) v = rnd();
    gain = rnd();
    for (auto& v : bias) v = rnd();
    for (auto& v : slot) v = rnd();
  }
  // scale factors / offsets for amount an
  double tuneSemis(double an, int i) const { return an * 0.025 * tune[i & 7]; }
  double cutFactor(double an, int i) const { return 1.0 + 0.02 * an * cut[i & 3]; }
  double resOffset(double an, int i) const { return 0.02 * an * res[i & 3]; } // on a 0..1 resonance
  double timeFactor(double an, int i) const { return 1.0 + 0.04 * an * time[i & 3]; }
  double gainFactor(double an) const { return 1.0 + 0.03 * an * gain; }
};

// Pitch jitter of a VCO: 1/f-like noise from two lowpassed noises (~25 Hz and
// ~250 Hz), updated at control rate. Returns semitones for amount 1.
struct VcoJitter
{
  double slow = 0.0, fast = 0.0;
  uint32_t seed = 0x6C8E9CF5u;

  double white()
  {
    seed = seed * 1664525u + 1013904223u;
    return double(int32_t(seed)) * 4.656612873077393e-10;
  }
  // dt: control period in seconds (any rate up to the sample rate)
  double process(double dt)
  {
    const double aS = 1.0 - std::exp(-6.283185307179586 * 25.0 * dt);
    const double aF = 1.0 - std::exp(-6.283185307179586 * 250.0 * dt);
    slow += aS * (white() * 1.7 / std::sqrt(aS) - slow);
    fast += aF * (white() * 1.7 / std::sqrt(aF) - fast);
    // each band ~0.7 rms: ~0.4 cent slow + ~0.2 cent fast
    return 0.006 * slow + 0.003 * fast;
  }
};

// h (tanh(x / h + b) - tanh(b)): linear for |x| << h, offset b -> asymmetric
struct AsymStage
{
  double h = 3.0, b = 0.0, tb = 0.0, norm = 1.0, gain = 1.0, makeup = 1.0;
  bool on = false;

  // Mixer in front of a filter: headroom 3 (op-amp rails), common offset so
  // the stage leans the same way on every voice. drive 0..1 = 0..+18 dB.
  void setMixer(double an, double bias, double drive = 0.0)
  {
    on = an > 0.0 || drive > 0.0;
    gain = std::pow(10.0, drive * 18.0 / 20.0);
    makeup = 1.0 / std::sqrt(gain);
    h = 3.0;
    b = an * (0.08 + 0.04 * bias);
    tb = tanhP(b);
    norm = 1.0;
  }
  // OTA VCA input pair: headroom from huge (linear) to ~1.6 at an = 1,
  // unit small-signal gain. level: the signal level the VCA sees at full
  // scale (1 = a 0 dBFS-ish voice).
  void setVca(double an, double bias, double level = 1.0)
  {
    on = an > 0.0;
    if (!on) return;
    h = std::min(1.0 + 0.6 / std::max(an, 1e-3), 50.0) * level;
    b = 0.08 * std::min(an, 2.0) * bias;
    tb = tanhP(b);
    norm = 1.0 / (1.0 - tb * tb);
    gain = makeup = 1.0;
  }
  double process(double x) const
  {
    if (!on) return x;
    return h * (tanhP(x * gain / h + b) - tb) * norm * makeup;
  }
};

// Analog stage in front of a converter (or of a clipping stage): soft knee
// from 0.7 of full scale fs instead of a hard limit at fs.
inline double softKnee(double x, double an, double fs = 1.0)
{
  if (an <= 0.0) return x;
  const double a = std::abs(x) / fs;
  constexpr double knee = 0.7;
  if (a <= knee) return x;
  const double y = (knee + (1.0 - knee) * tanhP((a - knee) / (1.0 - knee))) * fs;
  return x < 0.0 ? -y : y;
}

} // namespace ac
} // namespace clp
