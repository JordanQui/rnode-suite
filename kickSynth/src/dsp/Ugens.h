// The SuperCollider unit generators used by the MDM1 kick SynthDefs
// (studio/modules/drums.scd), ported sample for sample from the SC sources
// (OscUGens, FilterUGens, NoiseUGens, EnvGen):
//   SinOsc, Env.perc / Env.asr (EnvGen curve segments), BPF, LPF, HPF (the SC
//   2nd order Butterworth), Ringz, WhiteNoise, BrownNoise, Impulse.ar(0),
//   LagUD.
// They run at the oversampled engine rate, in 64-bit floating point (see
// Real.h). What depends on the rate is made independent of it (the noises
// keep the level per Hz they have at 48 kHz, the studio rate), the rest is
// the same equation at any rate.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Real.h"

namespace kck
{

constexpr real kPi = real(3.14159265358979323846);
constexpr real kTwoPi = real(6.28318530717958647692);
constexpr double kTwoPiD = 6.28318530717958647692;
constexpr real kStudioRate = 48000; // rate the MDM1 was voiced at
constexpr real kLog001 = real(-6.90775527898213705205); // log(0.001): -60 dB

inline real clampr(real x, real a, real b) { return std::min(std::max(x, a), b); }
// parameter values (UI / host side) stay in 32 bits
inline float clampf(float x, float a, float b) { return std::min(std::max(x, a), b); }

// SC .linlin / .linexp (clipped, the SC default)
inline real linlin(real x, real a, real b, real c, real d)
{
  if (x <= a) return c;
  if (x >= b) return d;
  return c + (x - a) / (b - a) * (d - c);
}
inline real linexp(real x, real a, real b, real c, real d)
{
  if (x <= a) return c;
  if (x >= b) return d;
  return c * std::pow(d / c, (x - a) / (b - a));
}

// output amplifier of our synths: transparent below -2 dBFS, then a soft knee
// that never lets the plug-in go over 0 dBFS (evoPlugin / PearlSynth)
inline real softSat(real x)
{
  x = clampr(x, -3, 3);
  const real x2 = x * x;
  return x * (27 + x2) / (27 + 9 * x2);
}

// ---------------------------------------------------------------------------
struct Rng
{
  uint32_t s = 0x2545F491u;
  void seed(uint32_t v) { s = v ? v : 0x2545F491u; }
  uint32_t next()
  {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }
  real bipolar() { return real(int32_t(next())) * real(1.0 / 2147483648.0); } // [-1, 1)
};

// Everything a kick needs to know about the engine rate
struct Ctx
{
  real sr = 48000, dt = real(1.0 / 48000.0);
  real noiseGain = 1;  // WhiteNoise: same level per Hz as at 48 kHz
  real brownStep = real(0.125);
  void setRate(real rate)
  {
    sr = rate;
    dt = 1 / rate;
    noiseGain = std::sqrt(rate / kStudioRate);
    brownStep = real(0.125) * std::sqrt(kStudioRate / rate); // same random walk per second
  }
};

// ---------------------------------------------------------------------------
// SinOsc.ar(freq): phase accumulator from 0, through-zero FM allowed
struct SinOsc
{
  double phase = 0.0;
  void reset() { phase = 0.0; }
  real next(real hz, real dt)
  {
    const real y = real(std::sin(kTwoPiD * phase));
    phase += double(hz) * double(dt);
    phase -= std::floor(phase);
    return y;
  }
};

// EnvGen segment shape of a numeric curve: 0..1 over pos 0..1
inline real curveShape(real pos, real c)
{
  if (std::abs(c) < real(0.001)) return pos;
  return (1 - std::exp(c * pos)) / (1 - std::exp(c));
}
// the same with exp(c) computed once per curve (identical values)
struct CurveCache
{
  real c = 0, denom = 1;
  bool valid = false;
  real shape(real pos, real curve)
  {
    if (std::abs(curve) < real(0.001)) return pos;
    if (!valid || std::abs(curve - c) > 0)
    {
      c = curve;
      denom = 1 - std::exp(curve);
      valid = true;
    }
    return (1 - std::exp(curve * pos)) / denom;
  }
};

// EnvGen.ar(Env.perc(atk, dec, 1, curve)), started at the hit, not gated.
// The times are read every block (live), the segment keeps its progress.
class Perc
{
public:
  void reset()
  {
    stage = 0;
    pos = 0;
  }
  bool done() const { return stage >= 2; }
  real next(real atk, real dec, real curve, real dt)
  {
    if (stage == 0)
    {
      if (atk <= 0) stage = 1; // no attack: the first sample is the peak
      else
      {
        const real v = cache.shape(pos, curve);
        pos += dt / atk;
        if (pos >= 1)
        {
          stage = 1;
          pos = 0;
        }
        return v;
      }
    }
    if (stage == 1)
    {
      const real v = 1 - cache.shape(pos, curve);
      pos += dt / std::max(dec, real(1e-6));
      if (pos >= 1)
      {
        stage = 2;
        pos = 1;
      }
      return v;
    }
    return 0;
  }

private:
  int stage = 0;
  real pos = 0;
  CurveCache cache;
};

// EnvGen.ar(Env.asr(0, 1, release, curve), gate): 1 while the gate is open,
// then the release from 1 to 0. done() = doneAction 2.
class Asr
{
public:
  void reset()
  {
    stage = 0;
    pos = 0;
  }
  void release()
  {
    if (stage == 0)
    {
      stage = 1;
      pos = 0;
    }
  }
  bool done() const { return stage >= 2; }
  bool releasing() const { return stage == 1; }
  real next(real rel, real curve, real dt)
  {
    if (stage == 0) return 1;
    if (stage == 1)
    {
      const real v = 1 - cache.shape(pos, curve);
      pos += dt / std::max(rel, real(1e-5));
      if (pos >= 1) stage = 2;
      return v;
    }
    return 0;
  }

private:
  int stage = 0;
  real pos = 0;
  CurveCache cache;
};

// ---------------------------------------------------------------------------
// 2-pole filters of SC: coefficients set once per block
struct Sos
{
  real y1 = 0, y2 = 0;
  real a0 = 1, b1 = 0, b2 = 0;
  void reset() { y1 = y2 = 0; }

  // BPF.ar(in, freq, rq)
  void setBpf(real freq, real rq, real sr)
  {
    const double pfreq = double(clampr(freq, 1, real(0.49) * sr)) * kTwoPiD / double(sr);
    const double pbw = double(rq) * pfreq * 0.5;
    const double C = 1.0 / std::tan(pbw);
    const double D = 2.0 * std::cos(pfreq);
    a0 = real(1.0 / (1.0 + C));
    b1 = real(C * D / (1.0 + C));
    b2 = real((1.0 - C) / (1.0 + C));
  }
  real bpf(real in)
  {
    const real y0 = in + b1 * y1 + b2 * y2;
    const real out = a0 * (y0 - y2);
    y2 = y1;
    y1 = y0;
    return out;
  }

  // LPF.ar(in, freq): 2nd order Butterworth
  void setLpf(real freq, real sr)
  {
    const double pfreq = double(clampr(freq, 1, real(0.49) * sr)) * kTwoPiD / double(sr) * 0.5;
    const double C = 1.0 / std::tan(pfreq), C2 = C * C, s2C = C * 1.4142135623730951;
    const double n = 1.0 / (1.0 + s2C + C2);
    a0 = real(n);
    b1 = real(-2.0 * (1.0 - C2) * n);
    b2 = real(-(1.0 - s2C + C2) * n);
  }
  real lpf(real in)
  {
    const real y0 = in + b1 * y1 + b2 * y2;
    const real out = a0 * (y0 + 2 * y1 + y2);
    y2 = y1;
    y1 = y0;
    return out;
  }

  // HPF.ar(in, freq): 2nd order Butterworth
  void setHpf(real freq, real sr)
  {
    const double pfreq = double(clampr(freq, 1, real(0.49) * sr)) * kTwoPiD / double(sr) * 0.5;
    const double C = std::tan(pfreq), C2 = C * C, s2C = C * 1.4142135623730951;
    const double n = 1.0 / (1.0 + s2C + C2);
    a0 = real(n);
    b1 = real(2.0 * (1.0 - C2) * n);
    b2 = real(-(1.0 - s2C + C2) * n);
  }
  real hpf(real in)
  {
    const real y0 = in + b1 * y1 + b2 * y2;
    const real out = a0 * (y0 - 2 * y1 + y2);
    y2 = y1;
    y1 = y0;
    return out;
  }
};

// Ringz.ar(in, freq, decayTime): resonator ringing to -60 dB in decayTime
struct Ringz
{
  real y1 = 0, y2 = 0, b1 = 0, b2 = 0;
  void reset() { y1 = y2 = 0; }
  void set(real freq, real decay, real sr)
  {
    const double ff = double(clampr(freq, 1, real(0.49) * sr)) * kTwoPiD / double(sr);
    const double R = decay <= 0 ? 0.0 : std::exp(double(kLog001) / (double(decay) * double(sr)));
    const double twoR = 2.0 * R, R2 = R * R;
    const double cost = (twoR * std::cos(ff)) / (1.0 + R2);
    b1 = real(twoR * cost);
    b2 = real(-R2);
  }
  real next(real in)
  {
    const real y0 = in + b1 * y1 + b2 * y2;
    const real out = real(0.5) * (y0 - y2);
    y2 = y1;
    y1 = y0;
    return out;
  }
};

// BrownNoise.ar: random walk folded at +-1
struct Brown
{
  real z = 0;
  real next(Rng& r, real step)
  {
    z += r.bipolar() * step;
    if (z > 1) z = 2 - z;
    else if (z < -1) z = -2 - z;
    return z;
  }
};

// LagUD: exponential lag, separate -60 dB times up and down
struct LagUD
{
  real y = 0;
  real next(real x, real up, real down, real sr)
  {
    const bool rising = x > y;
    const real t = rising ? up : down;
    Coef& k = coef[rising ? 0 : 1];
    if (!k.valid || std::abs(k.t - t) > 0 || std::abs(k.sr - sr) > 0)
    {
      k = {t, sr, std::exp(kLog001 / (std::max(t, real(1e-5)) * sr)), true};
    }
    y = x + k.c * (y - x);
    return y;
  }

private:
  // exp() once per time / rate instead of every sample (identical values)
  struct Coef
  {
    real t = 0, sr = 0, c = 0;
    bool valid = false;
  };
  Coef coef[2];
};

// DC blocker (output coupling capacitor): y = x - x1 + R y1
struct DcBlock
{
  real x1 = 0, y1 = 0, R = real(0.999);
  void clear() { x1 = y1 = 0; }
  void setCutoff(real hz, real sr) { R = 1 - kTwoPi * hz / sr; }
  real next(real x)
  {
    const real y = x - x1 + R * y1;
    x1 = x;
    y1 = y;
    return y;
  }
};

} // namespace kck
