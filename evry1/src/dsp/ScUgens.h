// SuperCollider unit generators used by the MPE SynthDefs of the studio
// (studio/modules/synths/mpe_synths.scd), ported from the SC 3.14 sources
// (OscUGens, LFUGens, FilterUGens, DelayUGens, NoiseUGens, ChaosUGens,
// PanUGens, EnvGen) and the sc3-plugins (BlackrainUGens BMoog, MCLDUGens
// Friction, SLUGens Oregonator, NCAnalysisUGens WaveletDaub).
//
// EVRY-1 voices run at 96 kHz in blocks of 128 (the studio server: 48 kHz / 64, same 750 Hz control rate),
// control rate 750 Hz. Conventions of the server reproduced here:
//  - a control (kr) input of an audio UGen is read once per block (ZIN0);
//  - a kr signal multiplied / added to an audio signal (BinaryOpUGen) is
//    ramped linearly across the block from its previous value (Kr::at);
//  - Lag on a control runs at the control rate and starts at its input;
//  - EnvGen.kr gives one level per block, segments counted in blocks.
// The table lookups of SC (sine, cosecant, pan) are computed exactly in
// double; everything else follows the SC code line by line.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "Ugens.h"

namespace evry
{

constexpr int kB = 128;              // 64 at 48 kHz in the studio: same control rate
constexpr double kSR = 96000.0;      // internal rate (the studio server runs at 48 kHz)
constexpr double kKR = kSR / kB;     // control rate (750 Hz)
constexpr double kRadPerSample = kTwoPiD / kSR;

inline double sc_wrap(double x, double lo, double hi)
{
  const double r = hi - lo;
  if (x >= hi || x < lo) x -= r * std::floor((x - lo) / r);
  return x;
}
inline double fold2(double x, double b)
{
  // SC fold2: fold into [-b, b]
  if (x >= -b && x <= b) return x;
  const double r = 4.0 * b;
  double t = std::fmod(x + b, r);
  if (t < 0) t += r;
  return t <= 2.0 * b ? t - b : 3.0 * b - t;
}
inline double midiratio(double s) { return std::pow(2.0, s / 12.0); }
inline double cpsmidi(double f) { return 69.0 + 12.0 * std::log2(f / 440.0); }

// ---------------------------------------------------------------------------
// A control signal: value of this block and of the previous one. at(i) is
// what a BinaryOpUGen sees at sample i (ramp reaching the new value on the
// last sample of the block).
struct Kr
{
  double prev = 0.0, cur = 0.0;
  bool init = false;
  void set(double v)
  {
    if (!init)
    {
      prev = cur = v;
      init = true;
      return;
    }
    prev = cur;
    cur = v;
  }
  double at(int i) const { return prev + (cur - prev) * double(i + 1) * (1.0 / kB); }
  operator double() const { return cur; }
};

// Lag.kr(in, time): one-pole at the control rate, starts at its input
struct LagK
{
  // float state and output like the SC wire buffers: a lag converges
  // exactly (UGens that react to a changed input, HenonL, see the same)
  float y = 0.f;
  double lastTime = -1.0, b1 = 0.0;
  bool init = false;
  double next(double x, double time)
  {
    if (!init)
    {
      init = true;
      y = float(x);
      lastTime = time;
      b1 = time == 0.0 ? 0.0 : std::exp(kLog001 / (time * kKR));
      return y;
    }
    if (time != lastTime)
    {
      // SC ramps b1 when the lag time changes; one block is close enough
      lastTime = time;
      b1 = time == 0.0 ? 0.0 : std::exp(kLog001 / (time * kKR));
    }
    const float xf = float(x);
    y = xf + float(b1) * (y - xf);
    return y;
  }
};

// Lag.ar(in, time) on an audio rate input
struct LagA
{
  double y = 0.0, b1 = 0.0, lastTime = -1.0;
  bool init = false;
  double next(double x, double time)
  {
    if (!init)
    {
      init = true;
      y = x;
    }
    if (time != lastTime)
    {
      lastTime = time;
      b1 = time == 0.0 ? 0.0 : std::exp(kLog001 / (time * kSR));
    }
    y = x + b1 * (y - x);
    return y;
  }
};

// ---------------------------------------------------------------------------
// EnvGen shape: curve segment from a to b, position 0..1
inline double envShape(double a, double b, double pos, double curve)
{
  if (std::abs(curve) < 0.001) return a + (b - a) * pos;
  return a + (b - a) * (1.0 - std::exp(curve * pos)) / (1.0 - std::exp(curve));
}

// EnvGen.kr(Env.adsr(atk, dec, sus, rel, 1, curve), gate, doneAction: 2)
// One level per block. Times are read when their segment starts (the
// segment durations of EnvGen), the release starts from the level reached.
class KrAdsr
{
public:
  void start()
  {
    stage = kAttack;
    pos = 0;
    count = -1;
    level = 0.0;
    from = 0.0;
    done = false;
    first = true;
  }
  void release()
  {
    if (stage == kRelease || stage == kDone) return;
    gateOff = true;
  }
  bool finished() const { return done; }
  // next block level. tScale: time factor (analog tolerance)
  double next(double atk, double dec, double sus, double rel, double curve = -4.0)
  {
    if (first)
    {
      // EnvGen_Ctor computes the first block: level 0 at the start
      first = false;
      beginSegment(atk);
      return level = 0.0;
    }
    if (gateOff && stage != kRelease && stage != kDone)
    {
      gateOff = false;
      stage = kRelease;
      from = level;
      pos = 0;
      count = segBlocks(rel);
    }
    switch (stage)
    {
      case kAttack:
        ++pos;
        level = envShape(0.0, 1.0, std::min(1.0, double(pos) / double(count)), curve);
        if (pos >= count)
        {
          stage = kDecay;
          pos = 0;
          count = segBlocks(dec);
        }
        break;
      case kDecay:
        ++pos;
        level = envShape(1.0, sus, std::min(1.0, double(pos) / double(count)), curve);
        if (pos >= count)
        {
          stage = kSustain;
          level = sus;
        }
        break;
      case kSustain: level = sus; break;
      case kRelease:
        ++pos;
        level = envShape(from, 0.0, std::min(1.0, double(pos) / double(count)), curve);
        if (pos >= count)
        {
          stage = kDone;
          level = 0.0;
          done = true;
        }
        break;
      case kDone: level = 0.0; break;
    }
    return level;
  }
  double value() const { return level; }

private:
  static int segBlocks(double t) { return std::max(1, int(t * kKR)); }
  void beginSegment(double t)
  {
    pos = 0;
    count = segBlocks(t);
  }
  enum Stage { kAttack, kDecay, kSustain, kRelease, kDone };
  Stage stage = kAttack;
  int pos = 0, count = 1;
  double level = 0.0, from = 0.0;
  bool done = false, gateOff = false, first = true;
};

// EnvGen.kr / .ar(Env.perc(atk, dec, 1, curve)): not gated. Rate: blocks
// (kr) or samples (ar). The decay time is read when the decay starts.
class PercEnv
{
public:
  void start(double rate)
  {
    r = rate;
    stage = 0;
    pos = 0;
    first = true;
    level = 0.0;
  }
  double next(double atk, double dec, double curve = -4.0)
  {
    if (first)
    {
      first = false;
      count = std::max(1, int(atk * r));
      return level = 0.0;
    }
    if (stage == 0)
    {
      ++pos;
      level = envShape(0.0, 1.0, std::min(1.0, double(pos) / count), curve);
      if (pos >= count)
      {
        stage = 1;
        pos = 0;
        count = std::max(1, int(dec * r));
      }
    }
    else if (stage == 1)
    {
      ++pos;
      level = envShape(1.0, 0.0, std::min(1.0, double(pos) / count), curve);
      if (pos >= count) stage = 2;
    }
    else
      level = 0.0;
    return level;
  }

private:
  double r = kKR, level = 0.0;
  int stage = 0, pos = 0, count = 1;
  bool first = true;
};

// Line.kr(start, end, dur)
struct LineK
{
  double level = 0.0, slope = 0.0;
  int counter = 0;
  double end = 0.0;
  void start(double a, double b, double dur)
  {
    counter = std::max(1, int(dur * kKR + 0.5));
    slope = (b - a) / counter;
    level = a;
    end = b;
  }
  double next()
  {
    const double v = level;
    if (counter > 0)
    {
      --counter;
      level += slope;
      if (counter == 0) level = end;
    }
    return v;
  }
};

// Trig1.kr(in, dur): 1 for dur after a rising edge (counted in blocks)
struct Trig1K
{
  double prev = 0.0;
  long counter = 0;
  double next(double in, double dur)
  {
    double out;
    if (counter > 0) out = --counter ? 1.0 : 0.0;
    else
    {
      if (in > 0.0 && prev <= 0.0)
      {
        counter = long(dur * kKR + 0.5);
        out = 1.0;
      }
      else
        out = 0.0;
    }
    prev = in;
    return out;
  }
};

// Impulse.kr(freq): 1 on the block where the phase wraps (first block too)
struct ImpulseK
{
  double phase = 1.0;
  double next(double freq)
  {
    double out = 0.0;
    if (phase >= 1.0)
    {
      phase -= 1.0;
      out = 1.0;
    }
    phase += freq / kKR;
    if (phase >= 2.0) phase = 1.0; // faster than the control rate: every block
    return out;
  }
};

// ---------------------------------------------------------------------------
// The random generator of SC (taus88) for the noises
struct Taus
{
  uint32_t s1 = 1243598713u, s2 = 3093459404u, s3 = 1821928721u;
  void seed(uint32_t seed)
  {
    // SC RGen::init: hash of the seed
    auto hash = [](uint32_t k) {
      k += ~(k << 15);
      k ^= (k >> 10);
      k += (k << 3);
      k ^= (k >> 6);
      k += ~(k << 11);
      k ^= (k >> 16);
      return k;
    };
    seed = hash(seed);
    s1 = 1243598713u ^ seed;
    if (s1 < 2) s1 = 1243598713u;
    s2 = 3093459404u ^ seed;
    if (s2 < 8) s2 = 3093459404u;
    s3 = 1821928721u ^ seed;
    if (s3 < 16) s3 = 1821928721u;
  }
  uint32_t trand()
  {
    s1 = ((s1 & (uint32_t)-2) << 12) ^ (((s1 << 13) ^ s1) >> 19);
    s2 = ((s2 & (uint32_t)-8) << 4) ^ (((s2 << 2) ^ s2) >> 25);
    s3 = ((s3 & (uint32_t)-16) << 17) ^ (((s3 << 3) ^ s3) >> 11);
    return s1 ^ s2 ^ s3;
  }
  // frand2: -1..1
  double frand2()
  {
    union { uint32_t i; float f; } u;
    u.i = 0x40000000 | (trand() >> 9);
    return double(u.f - 3.f);
  }
  double frand()
  {
    union { uint32_t i; float f; } u;
    u.i = 0x3F800000 | (trand() >> 9);
    return double(u.f - 1.f);
  }
  double rand(double lo, double hi) { return lo + (hi - lo) * frand(); }
};

struct WhiteNoise
{
  double next(Taus& r) { return r.frand2(); }
};

// BrownNoise.ar: SC random walk, steps of 1/8, folded at +-1
struct BrownNoise
{
  double level = 0.0;
  bool init = false;
  double next(Taus& r)
  {
    if (!init)
    {
      init = true;
      level = r.frand2();
    }
    double z = level + r.frand2() * 0.125; // frand8
    if (z > 1.0) z = 2.0 - z;
    else if (z < -1.0) z = -2.0 - z;
    level = z;
    return z;
  }
};

// PinkNoise.ar: Voss-McCartney with 16 dice (SC)
struct PinkNoise
{
  uint32_t dice[16]{};
  uint32_t total = 0;
  bool init = false;
  double next(Taus& r)
  {
    if (!init)
    {
      init = true;
      total = 0;
      for (auto& d : dice)
      {
        const uint32_t nr = r.trand() >> 13;
        total += nr;
        d = nr;
      }
    }
    const uint32_t counter = r.trand();
    uint32_t newrand = counter >> 13;
    const int k = counter ? (__builtin_ctz(counter) & 15) : 0;
    const uint32_t prevrand = dice[k];
    dice[k] = newrand;
    total += (newrand - prevrand);
    newrand = r.trand() >> 13;
    union { uint32_t i; float f; } u;
    u.i = (total + newrand) | 0x40000000;
    return double(u.f - 3.0f);
  }
};

// LFNoise1.kr(freq): ramps between random values, counter in blocks
struct LFNoise1K
{
  double level = 0.0, slope = 0.0;
  int counter = 0;
  bool init = false;
  double next(double freq, Taus& r)
  {
    if (!init)
    {
      init = true;
      level = r.frand2();
    }
    if (counter <= 0)
    {
      counter = std::max(1, int(kKR / std::max(freq, 0.001)));
      const double nextLevel = r.frand2();
      slope = (nextLevel - level) / counter;
    }
    const double out = level;
    level += slope;
    --counter;
    return out;
  }
};

// ---------------------------------------------------------------------------
// SinOsc.ar(freq, phase): phase accumulator in radians, initial phase 0.
// The phase input (radians) is added at audio rate.
struct SinOscA
{
  double phase = 0.0; // radians
  double next(double hz, double phaseIn = 0.0)
  {
    const double y = std::sin(phase + phaseIn);
    phase += hz * kRadPerSample;
    if (phase >= kTwoPiD || phase < 0.0) phase = sc_wrap(phase, 0.0, kTwoPiD);
    return y;
  }
};

// SinOsc.kr(freq): one value per block
struct SinOscK
{
  double phase = 0.0;
  double next(double hz)
  {
    const double y = std::sin(phase);
    phase += hz * kTwoPiD / kKR;
    if (phase >= kTwoPiD || phase < 0.0) phase = sc_wrap(phase, 0.0, kTwoPiD);
    return y;
  }
};

// The band-limited oscillators of SC (Blip / Saw / Pulse): Dirichlet kernel
//   sin((2N+1) x) / sin(x), N = harmonics below Nyquist, phase x in [0, pi)
// (the 32-bit phase of SC: 2^32 = pi). Saw and Pulse integrate it with a
// leak of 0.999 per sample. The frequency is read once per block; when the
// number of harmonics changes, the old and new kernels are crossfaded over
// the block like SC does.
class BlitCore
{
public:
  void ctor(double freq, int numharm = -1)
  {
    freqin = freq;
    const int maxN = std::max(1, int((kSR * 0.5) / std::max(freq, 1e-6)));
    N = numharm < 0 ? maxN : std::clamp(numharm, 1, maxN);
    scale = 0.5 / N;
    phase = 0.0;
    numharmIn = numharm;
  }
  // per block. numharm < 0: Saw / Pulse (all harmonics)
  void block(double freq, int numharm = -1)
  {
    crossfade = false;
    if (freq != freqin || numharm != numharmIn)
    {
      int nN;
      if (numharm < 0) nN = std::max(1, int((kSR * 0.5) / std::max(freq, 1e-6)));
      else
      {
        nN = numharm;
        const int maxN = int((kSR * 0.5) / std::max(freq, 1e-6));
        if (nN > maxN) nN = maxN;
        if (nN < 1) nN = 1;
      }
      const bool changedN = nN != N;
      incF = (changedN ? std::max(freqin, freq) : freq);
      crossfade = changedN;
      prevN = N;
      prevScale = scale;
      N = nN;
      scale = 0.5 / N;
    }
    else
      incF = freq;
    inc = incF * kPi / kSR; // phase step in radians (SC phase covers pi)
    freqin = freq;
    numharmIn = numharm;
    xfade = 0.0;
  }
  // kernel value at a phase (radians in [0, pi) after wrap), harmonic count n
  static double kernel(double x, int n, double sc)
  {
    const double s = std::sin(x);
    if (std::abs(s) < 1e-6)
    {
      // SC: when the cosecant table is bad, numerator / denominator, or 1
      return 1.0;
    }
    return (std::sin(double(2 * n + 1) * x) / s - 1.0) * sc;
  }
  double value(double x) const
  {
    if (!crossfade) return kernel(x, N, scale);
    const double a = kernel(x, prevN, prevScale), b = kernel(x, N, scale);
    return a + xfade * (b - a);
  }
  void advance()
  {
    phase += inc;
    if (phase >= kPi) phase -= kPi * std::floor(phase / kPi);
    if (crossfade) xfade += 1.0 / kB;
  }
  double phase = 0.0;
  int N = 1, prevN = 1;
  double scale = 0.5, prevScale = 0.5;

private:
  double freqin = 0.0, incF = 0.0, inc = 0.0, xfade = 0.0;
  int numharmIn = -1;
  bool crossfade = false;
};

// Blip.ar(freq, numharm)
struct Blip
{
  BlitCore c;
  bool init = false;
  void block(double freq, int numharm)
  {
    if (!init)
    {
      init = true;
      c.ctor(freq, numharm);
    }
    c.block(freq, numharm);
  }
  double next()
  {
    const double v = c.value(c.phase);
    c.advance();
    return v;
  }
};

// Saw.ar(freq): leaky integrated Dirichlet kernel, starts at -0.46
struct Saw
{
  BlitCore c;
  double y1 = -0.46;
  bool init = false;
  void block(double freq)
  {
    if (!init)
    {
      init = true;
      c.ctor(freq);
    }
    c.block(freq);
  }
  double next()
  {
    y1 = c.value(c.phase) + 0.999 * y1;
    c.advance();
    return y1;
  }
};

// Pulse.ar(freq, width): difference of two kernels a width apart, leaky
// integrated. The width is ramped across the block (phaseoff slope of SC).
struct Pulse
{
  BlitCore c;
  double y1 = 0.0, phaseoff = 0.0, slope = 0.0;
  bool init = false;
  void block(double freq, double width)
  {
    if (!init)
    {
      init = true;
      c.ctor(freq);
      phaseoff = 0.0; // SC starts the offset at 0 and ramps it in
    }
    c.block(freq);
    const double next = width * kPi;
    slope = (next - phaseoff) / kB;
  }
  double next()
  {
    const double p1 = c.phase;
    double p2 = p1 + phaseoff;
    if (p2 >= kPi) p2 -= kPi * std::floor(p2 / kPi);
    // the plain (non crossfade) loop of SC: pul1 / pul2 = numer / denom
    double pul1, pul2;
    {
      const double s = std::sin(p1);
      pul1 = std::abs(s) < 1e-6 ? 1.0 / c.scale + 1.0 : std::sin(double(2 * c.N + 1) * p1) / s;
      const double s2 = std::sin(p2);
      pul2 = std::abs(s2) < 1e-6 ? 1.0 / c.scale + 1.0 : std::sin(double(2 * c.N + 1) * p2) / s2;
    }
    y1 = (pul1 - pul2) * c.scale + 0.999 * y1;
    c.advance();
    phaseoff += slope;
    return y1;
  }
};

// LFTri.ar(freq): phase 0..4, read freq per sample (audio rate input) or
// per block (pass the same value)
struct LFTri
{
  double phase = 0.0;
  double next(double freq)
  {
    const double z = phase > 1.0 ? 2.0 - phase : phase;
    phase += freq * 4.0 / kSR;
    if (phase >= 3.0) phase -= 4.0;
    return z;
  }
};

// VarSaw.ar(freq, 0, width): the width changes on a cycle start
struct VarSaw
{
  double phase = 0.0, duty = 0.5, invduty = 4.0, inv1duty = 4.0;
  bool init = false;
  double next(double freq, double width)
  {
    if (!init)
    {
      init = true;
      duty = std::clamp(width, 0.001, 0.999);
      invduty = 2.0 / duty;
      inv1duty = 2.0 / (1.0 - duty);
    }
    if (phase >= 1.0)
    {
      phase -= 1.0;
      duty = std::clamp(width, 0.001, 0.999);
      invduty = 2.0 / duty;
      inv1duty = 2.0 / (1.0 - duty);
    }
    const double z = phase < duty ? phase * invduty : (1.0 - phase) * inv1duty;
    phase += freq / kSR;
    return z - 1.0;
  }
};

// SyncSaw.ar(syncFreq, sawFreq)
struct SyncSaw
{
  double phase1 = 0.0, phase2 = 0.0;
  double next(double f1, double f2)
  {
    const double freq1x = f1 * 2.0 / kSR, freq2x = f2 * 2.0 / kSR;
    const double z = phase2;
    phase2 += freq2x;
    if (phase2 >= 1.0) phase2 -= 2.0;
    phase1 += freq1x;
    if (phase1 >= 1.0)
    {
      phase1 -= 2.0;
      phase2 = (phase1 + 1.0) * freq2x / freq1x - 1.0;
    }
    return z;
  }
};

// ---------------------------------------------------------------------------
// FBSineC.ar(freq, im, fb, a, c, xi = 0.1, yi = 0.1): cubic interpolated
// feedback sine map, parameters read once per block
class FBSineC
{
public:
  void ctor(double xi = 0.1, double yi = 0.1)
  {
    x0 = xi;
    y0 = yi;
    xn = x0;
    yn = y0;
    xnm1 = xnm2 = xnm3 = x0;
    counter = 0.0f;
    frac = 0.0;
    c0 = c1 = c2 = c3 = 0.0;
    primed = false;
  }
  // parameters of the block (im = a, fb = b, a = c, c = d of the SC code)
  void block(double freq, double im, double fb, double a, double c)
  {
    pa = im;
    pb = fb;
    pc = a;
    pd = c;
    if (freq < kSR)
    {
      spc = float(kSR / std::max(freq, 0.001));
      slope = 1.0f / spc;
    }
    else
      spc = slope = 1.0f;
    if (!primed)
    {
      // FBSineC_Ctor computes one sample with the first parameters and keeps
      // the state it leaves (counter, frac)
      primed = true;
      next();
    }
  }
  double next()
  {
    if (counter >= spc)
    {
      counter -= spc;
      frac = 0.0;
      xnm3 = xnm2;
      xnm2 = xnm1;
      xnm1 = xn;
      xn = std::sin(pa * yn + pb * xn);
      yn = pc * yn + pd;
      yn = mod2pi(yn);
      c0 = xnm2;
      c1 = 0.5 * (xnm1 - xnm3);
      c2 = xnm3 - (2.5 * xnm2) + xnm1 + xnm1 - 0.5 * xn;
      c3 = 0.5 * (xn - xnm3) + 1.5 * (xnm2 - xnm1);
    }
    counter += 1.0f;
    const double y = ((c3 * float(frac) + c2) * float(frac) + c1) * float(frac) + c0;
    frac += slope;
    return y;
  }

private:
  static double mod2pi(double in)
  {
    if (in >= kTwoPiD)
    {
      in -= kTwoPiD;
      if (in < kTwoPiD) return in;
    }
    else if (in < 0.0)
    {
      in += kTwoPiD;
      if (in >= 0.0) return in;
    }
    else
      return in;
    return in - kTwoPiD * std::floor(in / kTwoPiD);
  }
  double x0 = 0.1, y0 = 0.1, xn = 0.1, yn = 0.1, xnm1 = 0.1, xnm2 = 0.1, xnm3 = 0.1;
  double c0 = 0, c1 = 0, c2 = 0, c3 = 0, frac = 0.0;
  double pa = 1, pb = 0.1, pc = 1.1, pd = 0.5;
  float counter = 0.0f, spc = 1.0f, slope = 1.0f;
  bool primed = false;
};

// HenonL.ar(freq, a, b, x0 = 0, x1 = 0)
class HenonL
{
public:
  void ctor(double a, double b, double x0in = 0.0, double x1in = 0.0)
  {
    x0 = x0in;
    x1 = x1in;
    xn = x1;
    xnm1 = x0;
    xnm2 = x1;
    pa = a;
    pb = b;
    counter = 0.0f;
    stable = true;
    frac = 0.0;
  }
  void block(double freq, double a, double b)
  {
    if (freq < kSR)
    {
      spc = float(kSR / std::max(freq, 0.001));
      slope = 1.0 / spc;
    }
    else
    {
      spc = 1.0f;
      slope = 1.0;
    }
    if (pa != a || pb != b)
    {
      if (!stable)
      {
        xnm2 = x0;
        xnm1 = x0;
        xn = x1;
      }
      stable = true;
      pa = a;
      pb = b;
    }
    diff = xnm1 - xnm2;
  }
  double next()
  {
    if (counter >= spc)
    {
      counter -= spc;
      if (stable)
      {
        xn = 1.0 - (pa * xnm1 * xnm1) + (pb * xnm2);
        if (xn > 1.5 || xn < -1.5)
        {
          stable = false;
          diff = 0.0;
          xn = 1.0;
          xnm1 = 0.0;
          xnm2 = 0.0;
        }
        else
        {
          xnm2 = xnm1;
          xnm1 = xn;
          diff = xnm1 - xnm2;
        }
        frac = 0.0;
      }
    }
    counter += 1.0f;
    const double y = xnm2 + diff * frac;
    frac += slope;
    return y;
  }

private:
  double x0 = 0, x1 = 0, xn = 0, xnm1 = 0, xnm2 = 0, pa = 1.4, pb = 0.3, frac = 0.0, diff = 0.0, slope = 1.0;
  float counter = 0.0f, spc = 1.0f;
  bool stable = true;
};

// Oregonator.ar(reset, rate, epsilon, mu, q, initx, inity, initz):
// Euler steps of the Oregonator ODE, one per sample. Returns y (output 1).
struct Oregonator
{
  float x = 0.5f, y = 0.5f, z = 0.5f;
  float delta = 0.01f, epsilon = 1.f, mu = 1.f, q = 1.f;
  void block(double trig, double rate, double eps, double m, double qq, double ix, double iy, double iz)
  {
    delta = float(rate);
    epsilon = float(eps);
    mu = float(m);
    q = float(qq);
    if (trig > 0.0)
    {
      x = float(ix);
      y = float(iy);
      z = float(iz);
    }
  }
  double next()
  {
    const float dx = epsilon * ((q * y) - (x * y) + (x * (1 - x)));
    const float dy = mu * (-(q * y) - (x * y) + z);
    const float dz = x - y;
    x += delta * dx;
    y += delta * dy;
    z += delta * dz;
    if (!std::isfinite(y)) x = y = z = 0.f; // a diverging map stays silent
    return double(y);
  }
};

// ---------------------------------------------------------------------------
// BMoog.ar(in, freq, q, mode): 24 dB ladder with hard clipped stages
// (BlackrainUGens). Parameters read once per block; the feedback gain q of
// a changed resonance only applies from the next block (a shadowed local in
// the SC code).
class BMoog
{
public:
  void block(double freq, double res, double mode)
  {
    curQ = q; // the q used during this block (unit->q before the update)
    if (freq != cutoff || res != resIn)
    {
      const float fc = float(2.0 * freq / kSR);
      const float fc2 = fc * fc, fc3 = fc * fc2;
      p = -0.69346f * fc3 - 0.59515f * fc2 + 3.2937f * fc - 1.0072f;
      const float ix = p * 99.f;
      int ixint = int(std::floor(ix));
      const float ixfrac = ix - float(ixint);
      ixint = std::clamp(ixint, -99, 98);
      q = float(res) * ((1.f - ixfrac) * gain(ixint + 99) + ixfrac * gain(ixint + 100));
      cutoff = freq;
      resIn = res;
    }
    m = mode;
  }
  double next(double in)
  {
    const float input = float(in);
    output = 0.25f * (input - output);
    for (int pole = 0; pole < 4; ++pole)
    {
      const float temp = state[pole];
      output = sat(output + p * (output - temp));
      state[pole] = output;
      output = sat(output + temp);
    }
    float o;
    if (m < 1.0) o = output;
    else if (m < 2.0) o = input - output;
    else if (m < 3.0) o = 3.f * state[2] - output;
    else o = output;
    output *= curQ;
    return double(o);
  }

private:
  static float sat(float x)
  {
    const float limit = 0.95f;
    return 0.5f * (std::fabs(x + limit) - std::fabs(x - limit));
  }
  static float gain(int i);
  double cutoff = 0.0, resIn = 0.0, m = 0.0;
  float p = 0.f, q = 0.f, curQ = 0.f, output = 0.f, state[4]{};
};

// Friction.ar(in, friction, spring = 0.414, damp = 0.313, mass, beltmass = 1)
struct Friction
{
  float V = 0.f, beltpos = 0.f, x = 0.f, dx = 0.f;
  float friction = 0.5f, spring = 0.414f, damp = 0.313f, mass = 0.1f, beltmass = 1.f;
  void block(double fr, double ms, double sp = 0.414, double dm = 0.313, double bm = 1.0)
  {
    friction = float(fr);
    mass = float(ms);
    spring = float(sp);
    damp = float(dm);
    beltmass = float(bm);
  }
  double next(double in)
  {
    const float F_N = mass * 9.81f;
    const float frictimesF_N = friction * F_N;
    const float oldbeltpos = beltpos, oldV = V;
    beltpos = float(in);
    V = beltpos - oldbeltpos;
    const float beltaccn = V - oldV;
    const float relspeed = dx - V;
    float F_f;
    if (relspeed == 0.f) F_f = 0.f;
    else if (relspeed > 0.f) F_f = frictimesF_N;
    else F_f = -frictimesF_N;
    const float drivingforce = beltaccn * beltmass;
    const float F_s = drivingforce - (damp * V) - (spring * x);
    const bool sticking = std::fabs(F_s) < frictimesF_N;
    if (sticking) dx = V;
    else
    {
      const float F = F_s - F_f;
      dx += F / mass;
    }
    x += dx;
    if (!std::isfinite(x)) x = dx = 0.f;
    return double(x);
  }
};

// WaveletDaub.ar(in, n, which): Daubechies D4 transform of blocks of n
// samples, the first `which` coefficients zeroed, inverse transform. One
// window of latency.
class WaveletDaub
{
public:
  static constexpr int kMax = 512;
  void ctor(int n)
  {
    size = (n % 64 != 0) ? 64 : std::min(n, kMax);
    count = 0;
    std::fill(std::begin(store), std::end(store), 0.f);
  }
  // one sample; `which` is read when a window completes
  double next(double in, double which)
  {
    data[count] = float(in);
    const double out = store[count];
    if (++count >= size)
    {
      forward(data, size);
      const int w = int(which);
      for (int j = 0; j < w && j < size; ++j) data[j] = 0.f;
      inverse(data, size);
      std::copy(data, data + size, store);
      count = 0;
    }
    return out;
  }

private:
  static void transform(float* a, int n, float* tmp);
  static void invTransform(float* a, int n, float* tmp);
  static void forward(float* ts, int N)
  {
    float tmp[kMax];
    for (int n = N; n >= 4; n >>= 1) transform(ts, n, tmp);
  }
  static void inverse(float* c, int N)
  {
    float tmp[kMax];
    for (int n = 4; n <= N; n <<= 1) invTransform(c, n, tmp);
  }
  int size = 512, count = 0;
  float data[kMax]{}, store[kMax]{};
};

// ---------------------------------------------------------------------------
// RLPF.ar(in, freq, rq) / LPF.ar(in, freq): coefficients computed per
// block and ramped across it when they change (SC filter slope)
class Sos2
{
public:
  void rlpf(double freq, double rq)
  {
    if (freq == lastF && rq == lastQ && inited) return;
    const double qres = std::max(0.001, rq);
    const double pfreq = freq * kRadPerSample;
    const double D = std::tan(pfreq * qres * 0.5);
    const double C = (1.0 - D) / (1.0 + D);
    const double cosf = std::cos(pfreq);
    const double nb1 = (1.0 + C) * cosf, nb2 = -C, na0 = (1.0 + C - nb1) * 0.25;
    target(na0, nb1, nb2, freq, rq, 2.0);
  }
  void lpf(double freq)
  {
    if (freq == lastF && inited) return;
    const double pfreq = freq * kRadPerSample * 0.5;
    const double C = 1.0 / std::tan(pfreq), C2 = C * C, sqrt2C = C * 1.4142135623730951;
    const double na0 = 1.0 / (1.0 + sqrt2C + C2);
    const double nb1 = -2.0 * (1.0 - C2) * na0, nb2 = -(1.0 - sqrt2C + C2) * na0;
    target(na0, nb1, nb2, freq, 0.0, 2.0);
  }
  // both: y0 = a0 in + b1 y1 + b2 y2 (RLPF), out = y0 + 2 y1 + y2
  // LPF: y0 = in + b1 y1 + b2 y2, out = a0 (y0 + 2 y1 + y2)
  double nextRlpf(double in)
  {
    step();
    const double y0 = a0 * in + b1 * y1 + b2 * y2;
    const double out = y0 + 2.0 * y1 + y2;
    y2 = y1;
    y1 = y0;
    return out;
  }
  double nextLpf(double in)
  {
    step();
    const double y0 = in + b1 * y1 + b2 * y2;
    const double out = a0 * (y0 + 2.0 * y1 + y2);
    y2 = y1;
    y1 = y0;
    return out;
  }

private:
  void target(double na0, double nb1, double nb2, double f, double q, double)
  {
    if (!inited)
    {
      a0 = na0;
      b1 = nb1;
      b2 = nb2;
      sa0 = sb1 = sb2 = 0.0;
      inited = true;
    }
    else
    {
      sa0 = (na0 - a0) / kB;
      sb1 = (nb1 - b1) / kB;
      sb2 = (nb2 - b2) / kB;
      left = kB;
    }
    lastF = f;
    lastQ = q;
  }
  void step()
  {
    if (left > 0)
    {
      // SC updates the coefficients every 3 samples; per sample is close
      a0 += sa0;
      b1 += sb1;
      b2 += sb2;
      --left;
    }
  }
  double a0 = 0, b1 = 0, b2 = 0, sa0 = 0, sb1 = 0, sb2 = 0, y1 = 0, y2 = 0, lastF = -1, lastQ = -1;
  int left = 0;
  bool inited = false;
};

// BPF.ar(in, freq kr, rq kr), coefficients ramped across the block
struct BpfA
{
  double a0 = 0, b1 = 0, b2 = 0, sa0 = 0, sb1 = 0, sb2 = 0, y1 = 0, y2 = 0, lastF = -1, lastQ = -1;
  int left = 0;
  bool inited = false;
  void block(double freq, double rq)
  {
    if (inited && freq == lastF && rq == lastQ) return;
    const double pfreq = freq * kRadPerSample;
    const double pbw = rq * pfreq * 0.5;
    const double C = 1.0 / std::tan(pbw);
    const double D = 2.0 * std::cos(pfreq);
    const double na0 = 1.0 / (1.0 + C), nb1 = C * D * na0, nb2 = (1.0 - C) * na0;
    if (!inited)
    {
      a0 = na0;
      b1 = nb1;
      b2 = nb2;
      inited = true;
    }
    else
    {
      sa0 = (na0 - a0) / kB;
      sb1 = (nb1 - b1) / kB;
      sb2 = (nb2 - b2) / kB;
      left = kB;
    }
    lastF = freq;
    lastQ = rq;
  }
  double next(double in)
  {
    if (left > 0)
    {
      a0 += sa0;
      b1 += sb1;
      b2 += sb2;
      --left;
    }
    const double y0 = in + b1 * y1 + b2 * y2;
    const double out = a0 * (y0 - y2);
    y2 = y1;
    y1 = y0;
    return out;
  }
};

// Impulse.ar(freq): 1 on the sample where the phase wraps (the first too)
struct ImpulseA
{
  double phase = 1.0;
  double next(double freq)
  {
    double out = 0.0;
    if (phase >= 1.0)
    {
      phase -= 1.0;
      out = 1.0;
    }
    phase += freq / kSR;
    return out;
  }
};

// Dust.ar(density): random impulses of random amplitude
struct DustA
{
  double next(double density, Taus& r)
  {
    const double thresh = density / kSR;
    const double scale = thresh > 0.0 ? 1.0 / thresh : 0.0;
    const double z = r.frand();
    return z < thresh ? z * scale : 0.0;
  }
};

// TRand.ar(lo, hi, trig): a new value on every rising trigger
struct TRandA
{
  double value = 0.0, prev = 0.0;
  bool init = false;
  double next(double lo, double hi, double trig, Taus& r)
  {
    if (!init)
    {
      init = true;
      value = lo + r.frand() * (hi - lo);
    }
    if (trig > 0.0 && prev <= 0.0) value = lo + r.frand() * (hi - lo);
    prev = trig;
    return value;
  }
};

// GrainFM.ar(2, trig, dur, carfreq, modfreq, index, pan, -1, maxGrains):
// FM grains with the built-in sine window (recursive sin^2), equal power pan
// over two outputs
class GrainFM
{
public:
  static constexpr int kMax = 512;
  // one sample: a rising trigger starts a grain with the given parameters
  void next(double trig, double dur, double carfreq, double modfreq, double index, double pan, double& L,
            double& R)
  {
    if (cur <= 0.0 && trig > 0.0 && n + 1 < kMax)
    {
      G& g = grains[n++];
      g.deviation = index * modfreq;
      g.mfreq = modfreq;
      g.carbase = carfreq;
      g.cph = g.mph = 0.0;
      const double counter = std::max(4.0, dur * kSR);
      g.counter = int(counter);
      const double w = kPi / counter;
      g.b1 = 2.0 * std::cos(w);
      g.y1 = std::sin(w);
      g.y2 = 0.0;
      g.amp = g.y1 * g.y1;
      const double p = std::clamp(pan * 0.5 + 0.5, 0.0, 1.0) * kPi * 0.5;
      g.pan1 = std::cos(p);
      g.pan2 = std::sin(p);
    }
    cur = trig;
    L = R = 0.0;
    for (int i = 0; i < n;)
    {
      G& g = grains[i];
      const double thismod = std::sin(kTwoPiD * g.mph) * g.deviation;
      const double out = g.amp * std::sin(kTwoPiD * g.cph);
      L += out * g.pan1;
      R += out * g.pan2;
      const double y0 = g.b1 * g.y1 - g.y2;
      g.y2 = g.y1;
      g.y1 = y0;
      g.amp = g.y1 * g.y1;
      g.cph += (g.carbase + thismod) / kSR;
      g.cph -= std::floor(g.cph);
      g.mph += g.mfreq / kSR;
      g.mph -= std::floor(g.mph);
      if (--g.counter <= 0) g = grains[--n];
      else ++i;
    }
  }

private:
  struct G
  {
    double cph, mph, mfreq, deviation, carbase, b1, y1, y2, amp, pan1, pan2;
    int counter;
  };
  G grains[kMax];
  int n = 0;
  double cur = 0.0;
};

// Ringz.ar(in, freq kr, decay kr) with the coefficient ramp of SC
struct RingzA
{
  double y1 = 0, y2 = 0, b1 = 0, b2 = 0, s1 = 0, s2 = 0, lastF = -1, lastD = -1;
  int left = 0;
  bool inited = false;
  void block(double freq, double decay)
  {
    if (inited && freq == lastF && decay == lastD) return;
    const double ff = freq * kRadPerSample;
    const double R = decay == 0.0 ? 0.0 : std::exp(kLog001 / (decay * kSR));
    const double twoR = 2.0 * R, R2 = R * R;
    const double cost = (twoR * std::cos(ff)) / (1.0 + R2);
    const double nb1 = twoR * cost, nb2 = -R2;
    if (!inited)
    {
      b1 = nb1;
      b2 = nb2;
      inited = true;
    }
    else
    {
      s1 = (nb1 - b1) / kB;
      s2 = (nb2 - b2) / kB;
      left = kB;
    }
    lastF = freq;
    lastD = decay;
  }
  double next(double in)
  {
    if (left > 0)
    {
      b1 += s1;
      b2 += s2;
      --left;
    }
    const double y0 = in + b1 * y1 + b2 * y2;
    const double out = 0.5 * (y0 - y2);
    y2 = y1;
    y1 = y0;
    return out;
  }
};

// Klank.ar(`[freqs, amps, rings], in): fixed bank, set at the start
template <int N>
struct Klank
{
  double b1[N]{}, b2[N]{}, a0[N]{}, y1[N]{}, y2[N]{};
  double x1 = 0, x2 = 0;
  void set(const double* f, const double* amp, const double* ring)
  {
    for (int i = 0; i < N; ++i)
    {
      const double w = f[i] * kRadPerSample;
      const double R = ring[i] == 0.0 ? 0.0 : std::exp(kLog001 / (ring[i] * kSR));
      const double twoR = 2.0 * R, R2 = R * R;
      const double cost = (twoR * std::cos(w)) / (1.0 + R2);
      b1[i] = twoR * cost;
      b2[i] = -R2;
      a0[i] = amp[i] * 0.25;
    }
  }
  double next(double in)
  {
    double s = 0.0;
    for (int i = 0; i < N; ++i)
    {
      const double y0 = in + b1[i] * y1[i] + b2[i] * y2[i];
      s += a0[i] * y0;
      y2[i] = y1[i];
      y1[i] = y0;
    }
    const double out = s - x2;
    x2 = x1;
    x1 = s;
    return out;
  }
};

// ---------------------------------------------------------------------------
// Delay lines of SC (cubic / linear interpolation), sized for 0.1 s at
// 48 kHz. Delay times are ramped across the block when they change.
inline double cubicinterp(double x, double y0, double y1, double y2, double y3)
{
  const double c0 = y1, c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3,
               c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
  return ((c3 * x + c2) * x + c1) * x + c0;
}
inline double calcFeedback(double delay, double decay)
{
  if (delay == 0.0 || decay == 0.0) return 0.0;
  const double absret = std::exp(kLog001 * delay / std::abs(decay));
  return std::copysign(absret, decay);
}

template <int SIZE = 16384>
class DelayLine
{
public:
  static constexpr int kMask = SIZE - 1;
  void clear()
  {
    std::memset(buf, 0, sizeof(buf));
    wr = 0;
    inited = false;
  }
  // per block: delay time (s), max delay (s)
  void block(double delay, double maxDelay)
  {
    const double next = std::clamp(delay * kSR, 1.0, std::min(maxDelay * kSR, double(SIZE - 4)));
    if (!inited)
    {
      dsamp = next;
      slope = 0.0;
      inited = true;
    }
    else
      slope = (next - dsamp) / kB;
  }
  double readCubic()
  {
    dsamp += slope;
    const long id = long(dsamp);
    const double frac = dsamp - double(id);
    const long r1 = wr - id;
    return cubicinterp(frac, at(r1 + 1), at(r1), at(r1 - 1), at(r1 - 2));
  }
  double readLinear()
  {
    dsamp += slope;
    const long id = long(dsamp);
    const double frac = dsamp - double(id);
    const long r1 = wr - id;
    const double d1 = at(r1), d2 = at(r1 - 1);
    return d1 + frac * (d2 - d1);
  }
  void write(double v)
  {
    buf[wr & kMask] = v;
    ++wr;
  }
  double delaySamples() const { return dsamp; }

private:
  double at(long i) const { return buf[i & kMask]; }
  double buf[SIZE]{};
  long wr = 0;
  double dsamp = 1.0, slope = 0.0;
  bool inited = false;
};

// DelayC.ar(in, max, delay)
template <int SIZE = 8192>
struct DelayC
{
  DelayLine<SIZE> d;
  void block(double delay, double maxDelay) { d.block(delay, maxDelay); }
  double next(double in)
  {
    const double v = d.readCubic();
    d.write(in);
    return v;
  }
};

// CombC / CombL.ar(in, max, delay, decay): output = delayed signal
template <int SIZE = 16384, bool CUBIC = true>
struct Comb
{
  DelayLine<SIZE> d;
  double fb = 0.0, fbSlope = 0.0;
  bool inited = false;
  void block(double delay, double maxDelay, double decay)
  {
    d.block(delay, maxDelay);
    const double nfb = calcFeedback(delay, decay);
    if (!inited)
    {
      fb = nfb;
      fbSlope = 0.0;
      inited = true;
    }
    else
      fbSlope = (nfb - fb) / kB;
  }
  double next(double in)
  {
    const double v = CUBIC ? d.readCubic() : d.readLinear();
    fb += fbSlope;
    d.write(in + fb * v);
    return v;
  }
};

// Pluck.ar(in, trig, max, delay, decay, coef): Karplus-Strong, the input
// let in for one delay after a trigger
template <int SIZE = 8192>
class Pluck
{
public:
  void block(double delay, double maxDelay, double decay, double c)
  {
    d.block(delay, maxDelay);
    const double nfb = calcFeedback(delay, decay);
    if (!inited)
    {
      fb = nfb;
      fbSlope = 0.0;
      inited = true;
    }
    else
      fbSlope = (nfb - fb) / kB;
    delaytime = delay;
    coef = c;
  }
  double next(double in, double trig)
  {
    if (prevtrig <= 0.0 && trig > 0.0) inputsamps = long(delaytime * kSR + 0.5);
    prevtrig = trig;
    double thisin = 0.0;
    if (inputsamps > 0)
    {
      thisin = in;
      --inputsamps;
    }
    const double value = d.readCubic();
    fb += fbSlope;
    const double onepole = ((1.0 - std::abs(coef)) * value) + (coef * lastsamp);
    d.write(thisin + fb * onepole);
    lastsamp = onepole;
    return onepole;
  }

private:
  DelayLine<SIZE> d;
  double fb = 0.0, fbSlope = 0.0, delaytime = 0.0, coef = 0.0, lastsamp = 0.0, prevtrig = 0.0;
  long inputsamps = 0;
  bool inited = false;
};

// LeakDC.ar(in, 0.995) at 48 kHz
struct LeakDCA
{
  double x1 = 0, y1 = 0;
  double next(double x, double coef = 0.995)
  {
    const double y = x - x1 + coef * y1;
    x1 = x;
    y1 = y;
    return y;
  }
};

// ---------------------------------------------------------------------------
// Pan2.ar(in, pos, level) / XFade2: equal power gains from the SC sine table
// (2048 steps over the quarter circle), ramped across the block
struct PanGains
{
  double l = 0, r = 0, pl = 0, pr = 0;
  bool init = false;
  static void gains(double pos, double level, double& gl, double& gr)
  {
    int ipos = int(1024.0 * pos + 1024.0 + 0.5);
    ipos = std::clamp(ipos, 0, 2048);
    gl = level * std::sin(kPi * 0.5 * double(2048 - ipos) / 2048.0 + 0.0) ;
    gr = level * std::sin(kPi * 0.5 * double(ipos) / 2048.0);
  }
  void block(double pos, double level)
  {
    double gl, gr;
    gains(pos, level, gl, gr);
    if (!init)
    {
      pl = l = gl;
      pr = r = gr;
      init = true;
      return;
    }
    pl = l;
    pr = r;
    l = gl;
    r = gr;
  }
  double left(int i) const { return pl + (l - pl) * double(i + 1) / kB; }
  double right(int i) const { return pr + (r - pr) * double(i + 1) / kB; }
};

// SelectX.ar(which, [a, b, ...]) = XFade2(Select(which.round(2)),
// Select(which.trunc(2) + 1), (which * 2 - 1).fold2(1)); indexes clipped
struct SelectXIdx
{
  int a = 0, b = 1;
  double pan = -1.0;
  void set(double which, int n)
  {
    a = std::clamp(int(std::round(which / 2.0) * 2.0), 0, n - 1);
    b = std::clamp(int(std::floor(which / 2.0) * 2.0) + 1, 0, n - 1);
    pan = fold2(which * 2.0 - 1.0, 1.0);
  }
};

} // namespace evry
