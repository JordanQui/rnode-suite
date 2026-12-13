// The building blocks of the MDM1 clap engines, i.e. the SuperCollider UGens
// they are written with, ported so that the engines sound the same at any
// engine rate (48 kHz like the studio, or oversampled in HD). Each one was
// checked against offline scsynth renders (README, "Vérification"):
//  - filters with the exact SC formulas (BPF, HPF / LPF Butterworth, Ringz).
//    Their frequency inputs are read once per 64-sample block and the
//    coefficients glide over the block: ScGlide does the same, it is audible
//    on modulated filters (Swirl, the grains, the vowels),
//  - CombC / AllpassC (cubic, 2 samples at least, AllpassC silent until its
//    line holds something), the morphing LFO of the claps, Latch,
//  - HenonC, Logistic,
//  - oscillators band limited with polyBLEP (LFPulse is naive in SC),
//  - white noise whose level in the audio band does not depend on the engine
//    rate (sqrt(rate / 48k)), Impulse scaled so the resonators ring alike,
//  - EnvGen (SC curve segments, release node, gate), the MDM1 gate envelope
//    with its aftertouch VCA (~drumGateEnv), LeakDC.
// Everything in 64-bit float (double): phases, coefficients, states, signals.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <vector>

namespace clp
{

constexpr double kPi = 3.14159265358979;
constexpr double kTwoPi = 6.28318530717959;
constexpr double kLog001 = -6.907755278982137; // log(0.001)

inline double clampd(double x, double a, double b) { return std::min(std::max(x, a), b); }
// SC linlin / linexp (clipped)
inline double linlin(double x, double a, double b) { return a + clampd(x, 0., 1.) * (b - a); }
inline double linexp(double x, double a, double b) { return a * std::pow(b / a, clampd(x, 0., 1.)); }

// tanh, rational approximation (13/6), |error| < 3e-7 (evoPlugin)
inline double fastTanh(double x)
{
  const double c = 7.90531110763549805;
  x = x > c ? c : (x < -c ? -c : x);
  const double x2 = x * x;
  double p = -2.76076847742355e-16;
  p = p * x2 + 2.00018790482477e-13;
  p = p * x2 - 8.60467152213735e-11;
  p = p * x2 + 5.12229709037114e-08;
  p = p * x2 + 1.48572235717979e-05;
  p = p * x2 + 6.37261928875436e-04;
  p = p * x2 + 4.89352455891786e-03;
  double q = 1.19825839466702e-06;
  q = q * x2 + 1.18534705686654e-04;
  q = q * x2 + 2.26843463243900e-03;
  q = q * x2 + 4.89352518554385e-03;
  return x * p / q;
}

// bounded tanh (Pade), used by the output stage
inline double softSat(double x)
{
  x = clampd(x, -3., 3.);
  const double x2 = x * x;
  return x * (27. + x2) / (27. + 9. * x2);
}

struct Rate
{
  double sr = 48000.;
  double inv = 1. / 48000.;
  double ref = 1.;   // sr / 48000: Impulse.ar scaling
  double noise = 1.; // sqrt(sr / 48000): white noise in-band level
  double nyq = 0.45 * 48000.;
  void set(double rate)
  {
    sr = rate;
    inv = 1. / rate;
    ref = rate / 48000.;
    noise = std::sqrt(ref);
    nyq = 0.45 * rate;
  }
};

// ---------------------------------------------------------------------------
// Random / noise
struct Rng
{
  // xorshift64*: 53-bit uniform doubles for the 64-bit noise
  uint64_t s = 0x1234567ull;
  void seed(uint64_t v) { s = v ? (v * 0x9E3779B97F4A7C15ull) | 1ull : 0x9E3779B97F4A7C15ull; }
  uint64_t next()
  {
    s ^= s >> 12;
    s ^= s << 25;
    s ^= s >> 27;
    return s * 0x2545F4914F6CDD1Dull;
  }
  double uni() { return double(next() >> 11) * (1.0 / 9007199254740992.0); } // 0..1
  double bi() { return uni() * 2.0 - 1.0; }                                // -1..1 (WhiteNoise)
};

// ---------------------------------------------------------------------------
// Oscillators

inline double polyBlep(double t, double dt)
{
  if (t < dt)
  {
    t /= dt;
    return t + t - t * t - 1.0;
  }
  if (t > 1.0 - dt)
  {
    t = (t - 1.0) / dt;
    return t * t + t + t + 1.0;
  }
  return 0.;
}

// LFPulse.ar(freq, 0, duty): unipolar 0 / 1, starts high
struct Pulse
{
  double phase = 0.0;
  void reset(double p = 0.0) { phase = p; }
  double next(double hz, double duty, double inv)
  {
    const double dt = std::min(0.49, std::abs(hz * inv));
    phase += dt;
    if (phase >= 1.0) phase -= 1.0;
    double y = phase < duty ? 1. : 0.;
    // rising edge at 0, falling edge at duty (unit steps: half the bipolar blep)
    y += 0.5 * polyBlep(phase, dt);
    double tf = phase - duty;
    if (tf < 0.0) tf += 1.0;
    y -= 0.5 * polyBlep(tf, dt);
    return y;
  }
};

// SinOsc.ar (phase accumulator, table with linear interpolation)
struct SineTable
{
  static constexpr int kSize = 4096;
  double t[kSize + 1];
  SineTable()
  {
    for (int i = 0; i <= kSize; ++i) t[i] = std::sin(2.0 * 3.141592653589793 * double(i) / kSize);
  }
  static const SineTable& get()
  {
    static const SineTable s;
    return s;
  }
  double at(double phase01) const
  {
    const double p = phase01 * kSize;
    const int i = int(p);
    const double f = p - double(i);
    return t[i] + f * (t[i + 1] - t[i]);
  }
};

struct SinOsc
{
  double phase = 0.0;
  void reset() { phase = 0.0; }
  double value() const { return SineTable::get().at(phase); }
  double next(double hz, double inv)
  {
    const double y = SineTable::get().at(phase);
    phase += hz * inv;
    phase -= std::floor(phase);
    return y;
  }
};

// ---------------------------------------------------------------------------
// SC filters (exact formulas, double, coefficients on change)

struct Biquad
{
  double y1 = 0.0, y2 = 0.0;
  void clear() { y1 = y2 = 0.0; }
};

// BPF.ar(in, freq, rq)
struct ScBpf : Biquad
{
  double a0 = 0.0, b1 = 0.0, b2 = 0.0;
  double lf = -1., lq = -1.;
  void set(double f, double rq, const Rate& r)
  {
    if (f == lf && rq == lq) return;
    lf = f;
    lq = rq;
    const double pfreq = std::min(f, 0.49 * r.sr) * 2.0 * 3.141592653589793 / r.sr;
    const double pbw = std::min(rq * pfreq * 0.5, 1.55);
    const double C = 1.0 / std::tan(pbw);
    const double D = 2.0 * std::cos(pfreq);
    a0 = 1.0 / (1.0 + C);
    b1 = C * D * a0;
    b2 = (1.0 - C) * a0;
  }
  double process(double x)
  {
    const double y0 = x + b1 * y1 + b2 * y2;
    const double y = a0 * (y0 - y2);
    y2 = y1;
    y1 = y0;
    return y;
  }
};

// HPF.ar / LPF.ar: 2nd order Butterworth
template <bool High>
struct ScButter : Biquad
{
  double a0 = 0.0, b1 = 0.0, b2 = 0.0;
  double lf = -1.;
  void set(double f, const Rate& r)
  {
    if (f == lf) return;
    lf = f;
    const double pfreq = std::min(f, 0.49 * r.sr) * 3.141592653589793 / r.sr;
    const double sqrt2 = 1.4142135623730951;
    if (High)
    {
      const double C = std::tan(pfreq), C2 = C * C, s2C = C * sqrt2;
      a0 = 1.0 / (1.0 + s2C + C2);
      b1 = 2.0 * (1.0 - C2) * a0;
      b2 = -(1.0 - s2C + C2) * a0;
    }
    else
    {
      const double C = 1.0 / std::tan(pfreq), C2 = C * C, s2C = C * sqrt2;
      a0 = 1.0 / (1.0 + s2C + C2);
      b1 = -2.0 * (1.0 - C2) * a0;
      b2 = -(1.0 - s2C + C2) * a0;
    }
  }
  double process(double x)
  {
    const double y0 = x + b1 * y1 + b2 * y2;
    const double y = High ? a0 * (y0 - 2.0 * y1 + y2) : a0 * (y0 + 2.0 * y1 + y2);
    y2 = y1;
    y1 = y0;
    return y;
  }
};
using ScHpf = ScButter<true>;
using ScLpf = ScButter<false>;

// Ringz.ar(in, freq, decayTime)
struct ScRingz : Biquad
{
  double a0 = 0.0, b1 = 0.0, b2 = 0.0;
  double lf = -1., ld = -1.;
  void set(double f, double decay, const Rate& r)
  {
    if (f == lf && decay == ld) return;
    lf = f;
    ld = decay;
    const double ff = std::min(f, 0.49 * r.sr) * 2.0 * 3.141592653589793 / r.sr;
    const double R = decay <= 0. ? 0.0 : std::exp(kLog001 / (decay * r.sr));
    const double twoR = 2.0 * R, R2 = R * R;
    const double cost = (twoR * std::cos(ff)) / (1.0 + R2);
    b1 = twoR * cost;
    b2 = -R2;
    a0 = 0.5 / r.ref; // SC: 0.5 at 48 kHz (unit impulse -> unit ringing), same level at any rate
  }
  double process(double x)
  {
    const double y0 = x + b1 * y1 + b2 * y2;
    const double y = a0 * (y0 - y2);
    y2 = y1;
    y1 = y0;
    return y;
  }
};

// LeakDC.ar (coefficient 0.995 at 48 kHz, same corner at any rate)
struct LeakDc
{
  double x1 = 0.0, y1 = 0.0, c = 0.995;
  void prepare(const Rate& r) { c = std::pow(0.995, 48000.0 / r.sr); }
  void clear() { x1 = y1 = 0.0; }
  void preroll(double x) { x1 = x; } // SC: the first input is the resting point
  double process(double x)
  {
    const double y = x - x1 + c * y1;
    x1 = x;
    y1 = y;
    return y;
  }
};

// ---------------------------------------------------------------------------
// EnvGen: segments with SC curves (number, or sine), optional release node.
// The levels / times are read from the spec when a segment starts, like SC
// reads its envelope inputs.
struct EnvSpec
{
  int n = 2;                  // segments
  double lv[5]{0, 1, 0, 0, 0}; // n + 1 levels
  double t[4]{0, 0, 0, 0};     // segment durations, s
  double c[4]{0, 0, 0, 0};     // curves
  bool sine[4]{false, false, false, false};
  int releaseNode = -1;
  double releaseTime() const
  {
    if (releaseNode < 0) return 0.;
    double s = 0.;
    for (int i = releaseNode; i < n; ++i) s += t[i];
    return s;
  }
  static EnvSpec perc(double atk, double rel, double level, double curve)
  {
    EnvSpec e;
    e.n = 2;
    e.lv[0] = 0.; e.lv[1] = level; e.lv[2] = 0.;
    e.t[0] = atk; e.t[1] = rel;
    e.c[0] = e.c[1] = curve;
    return e;
  }
  static EnvSpec adsr(double a, double d, double s, double r, double peak, double curve)
  {
    EnvSpec e;
    e.n = 3;
    e.lv[0] = 0.; e.lv[1] = peak; e.lv[2] = peak * s; e.lv[3] = 0.;
    e.t[0] = a; e.t[1] = d; e.t[2] = r;
    e.c[0] = e.c[1] = e.c[2] = curve;
    e.releaseNode = 2;
    return e;
  }
  static EnvSpec asr(double a, double s, double r, double curve)
  {
    EnvSpec e;
    e.n = 2;
    e.lv[0] = 0.; e.lv[1] = s; e.lv[2] = 0.;
    e.t[0] = a; e.t[1] = r;
    e.c[0] = e.c[1] = curve;
    e.releaseNode = 1;
    return e;
  }
};

class ScEnv
{
public:
  void start(const EnvSpec& s, double sr)
  {
    rate = sr;
    level = s.lv[0];
    seg = -1;
    holding = released = finished = false;
    begin(s, 0);
  }
  bool done() const { return finished; }
  double value() const { return level; }

  double next(const EnvSpec& s, bool gate)
  {
    if (finished) return level;
    if (!gate && !released && s.releaseNode >= 0)
    {
      released = true;
      holding = false;
      // gate closed before the release node: jump to the release segment
      if (seg <= s.releaseNode) begin(s, s.releaseNode);
    }
    if (holding) return level;
    if (counter <= 0)
    {
      level = target;
      const int nx = seg + 1;
      if (nx >= s.n)
      {
        finished = true;
        return level;
      }
      if (nx == s.releaseNode && !released)
      {
        holding = true;
        seg = nx;
        return level;
      }
      begin(s, nx);
    }
    // SC outputs the level, then moves it: an envelope without attack is
    // silent on its very first sample
    const double y = level;
    --counter;
    if (sine)
    {
      ++step;
      level = start0 + (target - start0) * 0.5 * (1.0 - std::cos(3.141592653589793 * double(step) / double(total)));
    }
    else if (linear)
      level += slope;
    else
    {
      a2 *= grow;
      level = b1 - a2;
    }
    return y;
  }

private:
  void begin(const EnvSpec& s, int i)
  {
    seg = i;
    target = s.lv[i + 1];
    total = std::max(1, int(std::lround(s.t[i] * rate)));
    counter = total;
    step = 0;
    start0 = level;
    sine = s.sine[i];
    const double c = s.c[i];
    linear = !sine && std::abs(c) < 0.001;
    if (linear) slope = (target - level) / double(total);
    else if (!sine)
    {
      a2 = (target - level) / (1.0 - std::exp(c));
      b1 = level + a2;
      grow = std::exp(c / double(total));
    }
  }

  double rate = 48000.0, level = 0.0, target = 0.0, slope = 0.0, a2 = 0.0, b1 = 0.0, grow = 1.0, start0 = 0.0;
  int seg = -1, counter = 0, total = 1, step = 0;
  bool holding = false, released = false, finished = true, linear = true, sine = false;
};

// Lag with separate up / down times (SC lagud: 60 dB convergence times)
struct LagUD
{
  double y = 0., up = 0., dn = 0.;
  void prepare(double tUp, double tDn, double sr)
  {
    up = std::exp(kLog001 / (tUp * sr));
    dn = std::exp(kLog001 / (tDn * sr));
  }
  double next(double x)
  {
    const double c = x > y ? up : dn;
    y = x + c * (y - x);
    return y;
  }
};

// ~drumGateEnv: the VCA envelope of every engine, with the aftertouch VCA
//   depth > 0: the hit is the engine envelope shortened to touchTime, then the
//              pressure holds the level (whatever the engine sustain)
//   depth < 0: the pressure chokes the sound
struct GateEnv
{
  ScEnv env, hitEnv, heldEnv;
  EnvSpec hitSpec, heldSpec;
  LagUD touch;
  void start(const EnvSpec& s, double touchTime, double sr)
  {
    env.start(s, sr);
    hitSpec = EnvSpec::perc(0., std::max(0.00001, touchTime), 1., -4.);
    hitSpec.lv[0] = 1.; // Env([1, 0], [touchTime], -4): one segment from 1 to 0
    hitSpec.lv[1] = 0.;
    hitSpec.t[0] = std::max(0.00001, touchTime);
    hitSpec.n = 1;
    hitEnv.start(hitSpec, sr);
    heldSpec = EnvSpec::asr(0., 1., s.releaseTime(), -4.);
    heldEnv.start(heldSpec, sr);
    touch.prepare(0.01, 0.06, sr);
  }
  bool done() const { return env.done(); }
  double next(const EnvSpec& s, bool gate, double pressure, double depth)
  {
    const double e = env.next(s, gate);
    const double open = std::max(depth, 0.), choke = std::max(-depth, 0.);
    const double t = touch.next(clampd(pressure, 0., 1.));
    const double hit = hitEnv.next(hitSpec, true);
    const double held = t * heldEnv.next(heldSpec, gate);
    const double played = std::max(e * hit, held);
    return e * (1. - open) + played * open - e * choke * t;
  }
};

// ---------------------------------------------------------------------------
// A filter whose frequency is an audio signal. SC reads it once per 64-sample
// block, the coefficients then glide in 21 steps of 3 samples to the new ones.
// F: ScBpf or ScRingz; design(F&) sets the coefficients for the current value.
template <class F>
struct ScGlide
{
  F f, to;
  double da0 = 0.0, db1 = 0.0, db2 = 0.0;
  int n = 0, block = 64, step = 3, stepLeft = 3, steps = 0;
  bool first = true;
  void prepare(const Rate& r)
  {
    block = std::max(1, int(std::lround(64. * r.ref)));
    step = std::max(1, int(std::lround(3. * r.ref)));
  }
  void clear()
  {
    f.clear();
    n = 0;
    first = true;
  }
  template <class D>
  double process(double x, D&& design)
  {
    if (n == 0)
    {
      const F old = to;
      design(to);
      const F& from = first ? to : old;
      first = false;
      f.a0 = from.a0;
      f.b1 = from.b1;
      f.b2 = from.b2;
      da0 = (to.a0 - from.a0) / 21.;
      db1 = (to.b1 - from.b1) / 21.;
      db2 = (to.b2 - from.b2) / 21.;
      stepLeft = step;
      steps = 21;
      n = block;
    }
    --n;
    const double y = f.process(x);
    if (--stepLeft == 0 && steps > 0)
    {
      f.a0 += da0;
      f.b1 += db1;
      f.b2 += db2;
      --steps;
      stepLeft = step;
    }
    return y;
  }
};

// ---------------------------------------------------------------------------
// CombC.ar / AllpassC.ar: cubic interpolation, at least 2 samples (at 48 kHz)
// of delay. The line is allocated for the highest engine rate (message
// thread); a new hit only resets the write position: what was not written
// since reads as silence, nothing to clear on the audio thread.
class ScDelay
{
public:
  void allocate(double seconds, double maxRate)
  {
    int n = 16;
    while (n < int(seconds * maxRate) + 8) n *= 2;
    line.assign(size_t(n), 0.);
    mask = n - 1;
  }
  void prepare(const Rate& r)
  {
    sr = r.sr;
    minD = 2. * r.ref;
  }
  void clear() { w = 0; }

  // delay (s), feedback (SC: exp(log(0.001) delay / decay))
  double comb(double x, double delay, double fb)
  {
    const double v = read(delay);
    line[size_t(w & mask)] = x + fb * v;
    ++w;
    return v;
  }
  double allpass(double x, double delay, double fb)
  {
    if (double(w) + 1. < std::floor(std::max(delay * sr, minD)))
    {
      line[size_t(w & mask)] = x; // SC: no direct path until the line is filled
      ++w;
      return 0.;
    }
    const double d = x + fb * read(delay);
    const double v = last;
    line[size_t(w & mask)] = d;
    ++w;
    return v - fb * d;
  }

private:
  double at(int64_t i) const { return i < 0 || i >= w ? 0. : line[size_t(i & mask)]; }
  double read(double delay)
  {
    const double d = clampd(delay * sr, minD, double(mask - 4));
    const int64_t i = int64_t(d);
    const double t = d - double(i);
    const int64_t r = w - i;
    const double y0 = at(r + 1), y1 = at(r), y2 = at(r - 1), y3 = at(r - 2);
    const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2. * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return last = ((c3 * t + c2) * t + c1) * t + y1;
  }
  std::vector<double> line = std::vector<double>(16, 0.);
  int64_t w = 0;
  int mask = 15;
  double sr = 48000., minD = 2., last = 0.;
};

// ---------------------------------------------------------------------------
// LFTri.ar for a phase 0..1 (starts at 0, rises)
inline double triAt(double p) { return p < 0.25 ? 4. * p : (p < 0.75 ? 2. - 4. * p : 4. * p - 4.); }

// ~clapLfo: sine > triangle > ramp > square > sample & hold, neighbours mixed
// by SelectX (equal power: up to x1.41 half way between two shapes)
struct ClapLfo
{
  double phase = 0., held = 0., g0 = 1., g1 = 0.;
  int shape0 = 0, left = 0;
  // start 0..1 (iphase)
  void reset(double start) 
  {
    phase = start;
    left = 0;
  }
  void setShape(double shape)
  {
    const double w = clampd(shape, 0., 1.) * 4.;
    shape0 = std::min(int(w), 3);
    const double a = (w - double(shape0)) * 0.5 * kPi;
    g0 = std::cos(a);
    g1 = std::sin(a);
  }
  double wave(int s) const
  {
    switch (s)
    {
      case 0: return SineTable::get().at(phase);
      case 1: return triAt(phase);
      case 2: return phase < 0.5 ? 2. * phase : 2. * phase - 2.;
      case 3: return phase < 0.5 ? 1. : -1.;
      default: return held;
    }
  }
  double next(double hz, const Rate& r, Rng& rng)
  {
    if (--left <= 0) // LFNoise0
    {
      left = std::max(1, int(r.sr / std::max(hz, 0.001)));
      held = rng.bi();
    }
    double y = g0 * wave(shape0);
    if (g1 > 1e-9) y += g1 * wave(shape0 + 1);
    phase += hz * r.inv;
    phase -= std::floor(phase);
    return y;
  }
};

// Logistic.ar(chaos, freq, init): y = chaos y (1 - y), held for a whole number
// of 48 kHz samples (the constructor has already done one step)
struct ScLogistic
{
  double y = 0.5, left = 0.;
  void reset(double chaos, double init)
  {
    y = chaos * init * (1. - init);
    left = 0.;
  }
  double next(double chaos, double hz, const Rate& r)
  {
    if (left <= 0.)
    {
      y = chaos * y * (1. - y);
      left += std::max(1., std::floor(48000. / std::max(hz, 0.001))) * r.ref;
    }
    left -= 1.;
    return y;
  }
};

// HenonC.ar(48000, a, b, 0, 0): one step per 48 kHz sample, cubic in between.
// Past +-1.5 the attractor has escaped: SC then outputs 0 until the end.
struct ScHenon
{
  double x[4]{}, counter = 1e9;
  bool dead = false;
  void reset()
  {
    x[0] = x[1] = x[2] = x[3] = 0.;
    counter = 1e9;
    dead = false;
  }
  double next(double a, double b, const Rate& r)
  {
    if (dead) return 0.;
    if (counter >= r.ref)
    {
      counter = counter > 1e8 ? 0. : counter - r.ref;
      const double v = 1. - a * x[3] * x[3] + b * x[2];
      x[0] = x[1];
      x[1] = x[2];
      x[2] = x[3];
      x[3] = v;
      if (v > 1.5 || v < -1.5)
      {
        dead = true;
        return 0.;
      }
    }
    const double t = counter / r.ref;
    counter += 1.;
    const double c1 = 0.5 * (x[2] - x[0]), c2 = x[0] - 2.5 * x[1] + 2. * x[2] - 0.5 * x[3],
                 c3 = 0.5 * (x[3] - x[0]) + 1.5 * (x[1] - x[2]);
    return ((c3 * t + c2) * t + c1) * t + x[1];
  }
};

} // namespace clp
