// The SuperCollider unit generators used by the MDM1 tom SynthDefs
// (studio/modules/drums.scd), ported sample for sample from the SC sources
// (OscUGens, FilterUGens, NoiseUGens, EnvGen):
//   SinOsc, Env.perc / Env.asr (EnvGen curve segments), BPF, LPF, HPF (the SC
//   2nd order Butterworth), Ringz, WhiteNoise, BrownNoise, Impulse.ar(0),
//   LagUD.
// They run at the oversampled engine rate. What depends on the rate is made
// independent of it (the noises keep the level per Hz they have at 48 kHz,
// the studio rate), the rest is the same equation at any rate.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Real.h"

namespace tom
{

constexpr Real kPi = 3.14159265358979;
constexpr Real kTwoPi = 6.28318530717959;
constexpr double kTwoPiD = 6.283185307179586;
constexpr Real kStudioRate = 48000.; // rate the MDM1 was voiced at
constexpr Real kLog001 = -6.907755279; // log(0.001): -60 dB

inline Real clampf(Real x, Real a, Real b) { return std::min(std::max(x, a), b); }

// SC .linlin / .linexp (clipped, the SC default)
inline Real linlin(Real x, Real a, Real b, Real c, Real d)
{
  if (x <= a) return c;
  if (x >= b) return d;
  return c + (x - a) / (b - a) * (d - c);
}
inline Real linexp(Real x, Real a, Real b, Real c, Real d)
{
  if (x <= a) return c;
  if (x >= b) return d;
  return c * std::pow(d / c, (x - a) / (b - a));
}

// output amplifier of our synths: transparent below -2 dBFS, then a soft knee
// that never lets the plug-in go over 0 dBFS (evoPlugin / PearlSynth)
inline Real softSat(Real x)
{
  x = clampf(x, -3., 3.);
  const Real x2 = x * x;
  return x * (27. + x2) / (27. + 9. * x2);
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
  Real bipolar() { return Real(int32_t(next())) * (1. / 2147483648.); } // [-1, 1)
  Real unit() { return Real(next() >> 8) * (1. / 16777216.); }         // [0, 1)
};

// Everything a tom needs to know about the engine rate
struct Ctx
{
  Real sr = 48000., dt = 1. / 48000.;
  Real noiseGain = 1.;  // WhiteNoise: same level per Hz as at 48 kHz
  Real brownStep = 0.125;
  Real r48 = 1.; // 48 kHz / rate: weight of a continuous signal into a Ringz
  void setRate(Real rate)
  {
    sr = rate;
    dt = 1. / rate;
    r48 = kStudioRate / rate;
    noiseGain = std::sqrt(rate / kStudioRate);
    brownStep = 0.125 * std::sqrt(kStudioRate / rate); // same random walk per second
  }
};

// ---------------------------------------------------------------------------
// SinOsc.ar(freq): phase accumulator from 0, through-zero FM allowed
struct SinOsc
{
  double phase = 0.0;
  void reset() { phase = 0.0; }
  Real next(Real hz, Real dt)
  {
    const Real y = std::sin(Real(kTwoPiD * phase));
    phase += double(hz) * double(dt);
    phase -= std::floor(phase);
    return y;
  }
};

// EnvGen segment shape of a numeric curve: 0..1 over pos 0..1
inline Real curveShape(Real pos, Real c)
{
  if (std::abs(c) < 0.001) return pos;
  return (1. - std::exp(c * pos)) / (1. - std::exp(c));
}
// the same with exp(c) computed once per curve (identical values)
struct CurveCache
{
  Real c = 0., denom = 1.;
  bool valid = false;
  Real shape(Real pos, Real curve)
  {
    if (std::abs(curve) < 0.001) return pos;
    if (!valid || std::abs(curve - c) > 0.)
    {
      c = curve;
      denom = 1. - std::exp(curve);
      valid = true;
    }
    return (1. - std::exp(curve * pos)) / denom;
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
    pos = 0.;
  }
  bool done() const { return stage >= 2; }
  Real next(Real atk, Real dec, Real curve, Real dt)
  {
    if (stage == 0)
    {
      if (atk <= 0.) stage = 1; // no attack: the first sample is the peak
      else
      {
        const Real v = cache.shape(pos, curve);
        pos += dt / atk;
        if (pos >= 1.)
        {
          stage = 1;
          pos = 0.;
        }
        return v;
      }
    }
    if (stage == 1)
    {
      const Real v = 1. - cache.shape(pos, curve);
      pos += dt / std::max(dec, 1e-6);
      if (pos >= 1.)
      {
        stage = 2;
        pos = 1.;
      }
      return v;
    }
    return 0.;
  }

private:
  int stage = 0;
  Real pos = 0.;
  CurveCache cache;
};

// EnvGen.ar(Env.asr(attack, 1, release, curve), gate): rises from 0 to 1 in
// attack (same curve), 1 while the gate is open, then the release to 0. A gate
// already closed during the attack (1 ms) lets it finish first: One Shot and the
// trigger pads (note on and note off at the same instant) close it on the first
// sample, and releasing from there meant releasing from 0, a silent hit.
// done() = doneAction 2.
class Asr
{
public:
  void reset()
  {
    stage = 0;
    pos = 0.;
    level = 0.;
    closing = false;
  }
  void release()
  {
    if (stage == 0) closing = true;
    else if (stage == 1)
    {
      from = level;
      stage = 2;
      pos = 0.;
    }
  }
  bool done() const { return stage >= 3; }
  bool releasing() const { return stage == 2; }
  Real next(Real atk, Real rel, Real curve, Real dt)
  {
    if (stage == 0)
    {
      if (atk <= 0.) stage = 1;
      else
      {
        level = cache.shape(pos, curve);
        pos += dt / atk;
        if (pos >= 1.)
        {
          stage = 1;
          pos = 0.;
          if (closing)
          {
            from = 1.;
            stage = 2;
          }
        }
        return level;
      }
    }
    if (stage == 1) return level = 1.;
    if (stage == 2)
    {
      level = from * (1. - cache.shape(pos, curve));
      pos += dt / std::max(rel, 1e-5);
      if (pos >= 1.) stage = 3;
      return level;
    }
    return level = 0.;
  }

private:
  int stage = 0;
  bool closing = false;
  Real pos = 0., level = 0., from = 1.;
  CurveCache cache;
};

// The control blocks of the studio server: 64 samples at 48 kHz (750 Hz),
// whatever the engine rate. tick() is true on the first sample of a block
// and gives its length in engine samples.
constexpr Real kControlRate = 750.;
struct KrClock
{
  int left = 0;
  double acc = 0.0;
  void reset()
  {
    left = 0;
    acc = 0.0;
  }
  bool tick(Real sr, int& len)
  {
    bool start = false;
    if (left <= 0)
    {
      acc += double(sr) / double(kControlRate);
      len = std::max(1, int(acc));
      acc -= double(len);
      left = len;
      start = true;
    }
    --left;
    return start;
  }
};

// EnvGen.kr(Env.perc(atk, dec, 1, curve)) multiplying an .ar signal: one
// level per control block, segments counted in whole blocks (SC EnvGen.kr),
// and the ramp of the BinaryOpUGen from the previous level across the block
// (mul_ak). The constructor of EnvGen already stepped once: block k ramps
// from level k to level k + 1.
class KrPerc
{
public:
  void reset()
  {
    block = 0;
    left = 0;
    acc = 0.0;
    a = b = 0.;
    latched = false;
  }
  Real next(Real atk, Real dec, Real curve, Real sr)
  {
    if (!latched)
    {
      nA = std::max(1, int(atk * kControlRate));
      nD = std::max(1, int(dec * kControlRate));
      c = curve;
      latched = true;
    }
    if (left <= 0)
    {
      a = level(block);
      b = level(block + 1);
      ++block;
      acc += double(sr) / double(kControlRate);
      len = std::max(1, int(acc));
      acc -= double(len);
      left = len;
    }
    const Real v = a + (b - a) * Real(len - left) / Real(len);
    --left;
    return v;
  }

private:
  Real level(int j) const
  {
    if (j <= 0) return 0.;
    if (j <= nA) return curveShape(Real(j) / Real(nA), c);
    if (j <= nA + nD) return 1. - curveShape(Real(j - nA) / Real(nD), c);
    return 0.;
  }
  int block = 0, left = 0, len = 1, nA = 1, nD = 1;
  double acc = 0.0;
  Real a = 0., b = 0., c = -4.;
  bool latched = false;
};

// ---------------------------------------------------------------------------
// 2-pole filters of SC: coefficients set once per block, double state
struct Sos
{
  double y1 = 0.0, y2 = 0.0;
  double a0 = 1.0, b1 = 0.0, b2 = 0.0;
  void reset() { y1 = y2 = 0.0; }

  // BPF.ar(in, freq, rq)
  void setBpf(Real freq, Real rq, Real sr)
  {
    const double pfreq = double(clampf(freq, 1., 0.49 * sr)) * kTwoPiD / sr;
    const double pbw = double(rq) * pfreq * 0.5;
    const double C = 1.0 / std::tan(pbw);
    const double D = 2.0 * std::cos(pfreq);
    a0 = 1.0 / (1.0 + C);
    b1 = C * D * a0;
    b2 = (1.0 - C) * a0;
  }
  Real bpf(Real in)
  {
    const double y0 = in + b1 * y1 + b2 * y2;
    const double out = a0 * (y0 - y2);
    y2 = y1;
    y1 = y0;
    return Real(out);
  }

  // LPF.ar(in, freq): 2nd order Butterworth
  void setLpf(Real freq, Real sr)
  {
    const double pfreq = double(clampf(freq, 1., 0.49 * sr)) * kTwoPiD / sr * 0.5;
    const double C = 1.0 / std::tan(pfreq), C2 = C * C, s2C = C * 1.4142135623730951;
    a0 = 1.0 / (1.0 + s2C + C2);
    b1 = -2.0 * (1.0 - C2) * a0;
    b2 = -(1.0 - s2C + C2) * a0;
  }
  Real lpf(Real in)
  {
    const double y0 = in + b1 * y1 + b2 * y2;
    const double out = a0 * (y0 + 2.0 * y1 + y2);
    y2 = y1;
    y1 = y0;
    return Real(out);
  }

  // HPF.ar(in, freq): 2nd order Butterworth
  void setHpf(Real freq, Real sr)
  {
    const double pfreq = double(clampf(freq, 1., 0.49 * sr)) * kTwoPiD / sr * 0.5;
    const double C = std::tan(pfreq), C2 = C * C, s2C = C * 1.4142135623730951;
    a0 = 1.0 / (1.0 + s2C + C2);
    b1 = 2.0 * (1.0 - C2) * a0;
    b2 = -(1.0 - s2C + C2) * a0;
  }
  Real hpf(Real in)
  {
    const double y0 = in + b1 * y1 + b2 * y2;
    const double out = a0 * (y0 - 2.0 * y1 + y2);
    y2 = y1;
    y1 = y0;
    return Real(out);
  }
};

// Ringz.ar(in, freq, decayTime): resonator ringing to -60 dB in decayTime
struct Ringz
{
  double y1 = 0.0, y2 = 0.0, b1 = 0.0, b2 = 0.0;
  void reset() { y1 = y2 = 0.0; }
  void set(Real freq, Real decay, Real sr)
  {
    const double ff = double(clampf(freq, 1., 0.49 * sr)) * kTwoPiD / sr;
    const double R = decay <= 0. ? 0.0 : std::exp(double(kLog001) / (double(decay) * sr));
    const double twoR = 2.0 * R, R2 = R * R;
    const double cost = (twoR * std::cos(ff)) / (1.0 + R2);
    b1 = twoR * cost;
    b2 = -R2;
  }
  Real next(Real in)
  {
    const double y0 = in + b1 * y1 + b2 * y2;
    const double out = 0.5 * (y0 - y2);
    y2 = y1;
    y1 = y0;
    return Real(out);
  }
};

// Ringz whose frequency / decay are read once per control block (SC reads
// ZIN0 of its inputs and ramps the coefficients across the block)
struct RingzK
{
  double y1 = 0.0, y2 = 0.0, b1 = 0.0, b2 = 0.0, s1 = 0.0, s2 = 0.0;
  int left = 0;
  void reset()
  {
    y1 = y2 = 0.0;
    left = 0;
    s1 = s2 = 0.0;
  }
  static void coefs(Real freq, Real decay, Real sr, double& c1, double& c2)
  {
    const double ff = double(clampf(freq, 1., 0.49 * sr)) * kTwoPiD / sr;
    const double R = decay <= 0. ? 0.0 : std::exp(double(kLog001) / (double(decay) * sr));
    c1 = 2.0 * R * (2.0 * R * std::cos(ff)) / (1.0 + R * R);
    c2 = -R * R;
  }
  void set(Real freq, Real decay, Real sr)
  {
    coefs(freq, decay, sr, b1, b2);
    left = 0;
  }
  void target(Real freq, Real decay, Real sr, int n)
  {
    double c1, c2;
    coefs(freq, decay, sr, c1, c2);
    s1 = (c1 - b1) / n;
    s2 = (c2 - b2) / n;
    left = n;
  }
  Real next(Real in)
  {
    const double y0 = in + b1 * y1 + b2 * y2;
    const double out = 0.5 * (y0 - y2);
    y2 = y1;
    y1 = y0;
    if (left > 0)
    {
      b1 += s1;
      b2 += s2;
      --left;
    }
    return Real(out);
  }
};

// CombC.ar(in, maxDelay, delay, decay): delay line with cubic interpolation
// (SC cubicinterp), feedback for -60 dB in decay; the output is the delayed
// signal only. The buffer covers 32 ms at up to 768 kHz.
class CombC
{
public:
  static constexpr int kSize = 32768, kMask = kSize - 1;
  CombC() : buf(kSize, 0.) {}
  void reset()
  {
    std::fill(buf.begin(), buf.end(), 0.);
    wr = 0;
  }
  Real next(Real in, Real delay, Real decay, Real sr)
  {
    const Real dsamp = clampf(delay * sr, 2., Real(kSize - 4));
    const int id = int(dsamp);
    const Real frac = dsamp - Real(id);
    const int r1 = wr - id;
    const Real d0 = buf[size_t((r1 + 1) & kMask)], d1 = buf[size_t(r1 & kMask)], d2 = buf[size_t((r1 - 1) & kMask)],
                d3 = buf[size_t((r1 - 2) & kMask)];
    const Real c0 = d1, c1 = 0.5 * (d2 - d0), c2 = d0 - 2.5 * d1 + 2. * d2 - 0.5 * d3,
                c3 = 0.5 * (d3 - d0) + 1.5 * (d1 - d2);
    const Real value = ((c3 * frac + c2) * frac + c1) * frac + c0;
    Real fb = 0.;
    if (delay > 0. && decay != 0.) fb = std::copysign(std::exp(kLog001 * delay / std::abs(decay)), decay);
    buf[size_t(wr & kMask)] = in + fb * value;
    ++wr;
    return value;
  }

private:
  std::vector<Real> buf;
  int wr = 0;
};

// LeakDC.ar(in, 0.995): the pole of 48 kHz, kept in Hz at any rate
struct LeakDC
{
  Real x1 = 0., y1 = 0., coef = 0.995;
  void setRate(Real sr) { coef = std::pow(0.995, kStudioRate / sr); }
  void reset() { x1 = y1 = 0.; }
  Real next(Real x)
  {
    const Real y = x - x1 + coef * y1;
    x1 = x;
    y1 = y;
    return y;
  }
};

// LFNoise2.kr(freq): quadratic interpolation between random midpoints,
// one value per control block
struct LFNoise2
{
  Real level = 0., slope = 0., curve = 0., nextValue = 0., nextMid = 0.;
  int counter = 0;
  void reset(Rng& r)
  {
    level = slope = curve = 0.;
    counter = 0;
    nextValue = r.bipolar();
    nextMid = 0.;
  }
  Real next(Real freq, Rng& r)
  {
    if (counter <= 0)
    {
      const Real value = nextValue;
      nextValue = r.bipolar();
      level = nextMid;
      nextMid = (nextValue + value) * 0.5;
      counter = std::max(2, int(kControlRate / std::max(freq, 0.001)));
      const Real seg = Real(counter);
      curve = 2. * (nextMid - level - seg * slope) / (seg * seg + seg);
    }
    const Real out = level;
    slope += curve;
    level += slope;
    --counter;
    return out;
  }
};

// BrownNoise.ar: random walk folded at +-1
struct Brown
{
  Real z = 0.;
  Real next(Rng& r, Real step)
  {
    z += r.bipolar() * step;
    if (z > 1.) z = 2. - z;
    else if (z < -1.) z = -2. - z;
    return z;
  }
};

// LagUD: exponential lag, separate -60 dB times up and down
struct LagUD
{
  Real y = 0.;
  Real next(Real x, Real up, Real down, Real sr)
  {
    const bool rising = x > y;
    const Real t = rising ? up : down;
    Coef& k = coef[rising ? 0 : 1];
    if (!k.valid || std::abs(k.t - t) > 0. || std::abs(k.sr - sr) > 0.)
      k = {t, sr, std::exp(kLog001 / (std::max(t, 1e-5) * sr)), true};
    y = x + k.c * (y - x);
    return y;
  }

private:
  // exp() once per time / rate instead of every sample (identical values)
  struct Coef
  {
    Real t = 0., sr = 0., c = 0.;
    bool valid = false;
  };
  Coef coef[2];
};

} // namespace tom
