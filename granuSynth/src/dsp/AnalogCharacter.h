// Analog character, ported from evoPlugin (Modules.h / Effects.h, "Analog
// Character" parameter): what separates a real circuit from the ideal one.
// Amount an: 0 = ideal circuit (every stage bypassed, the engine is unchanged),
// 1 = nominal (parameter 50, the default), 2 = worn (parameter 100).
// Same scales as evoPlugin:
//  - per voice component tolerances (fixed random values of each voice):
//    tuning +-2.5 cents, times +-4 %, cutoffs +-2 %, resonance +-2 %,
//    VCA gain +-3 %;
//  - VCO jitter: the core's noise moves the pitch (~0.4 + 0.2 cent rms);
//  - asymmetric saturating stages, tanh(x + b) - tanh(b): mixer in front of
//    the filter (even harmonics, no DC at rest) and OTA VCA (compresses loud
//    peaks a little, 2nd harmonic);
//  - analog stage in front of a converter: soft knee instead of a hard clamp;
//  - output op-amps / coupling caps: ~+0.6 dB around 90 Hz, ~-1 dB shelf from
//    14 kHz.
// Everything lives in namespace ac inside the plug-in's namespace.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace granu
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

// Output op-amps / coupling caps: slight lift around 90 Hz (+0.6 dB per unit
// of amount), gentle high shelf (-1 dB from 14 kHz per unit). an 0 = bypass.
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
  double lastAmount = -1.0, lastSr = 0.0;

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
  template <class T>
  void process(T* l, T* r, int n, double amount, double sr)
  {
    if (amount <= 0.0)
    {
      if (lastAmount != 0.0) reset();
      lastAmount = 0.0;
      return;
    }
    if (amount != lastAmount || sr != lastSr)
    {
      lastAmount = amount;
      lastSr = sr;
      peak(low, sr, 90.0, 0.7, 0.6 * amount);
      highShelf(high, sr, std::min(14000.0, 0.4 * sr), -1.0 * amount);
    }
    for (int i = 0; i < n; ++i)
    {
      l[i] = T(high.process(low.process(double(l[i]), 0), 0));
      if (r) r[i] = T(high.process(low.process(double(r[i]), 1), 1));
    }
  }
};

} // namespace ac
} // namespace granu
