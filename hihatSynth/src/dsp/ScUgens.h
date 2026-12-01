// The building blocks of the MDM1 engines, i.e. the SuperCollider UGens they
// are written with, ported so that the engines sound the same at any engine
// rate (the plug-in runs oversampled, the MDM1 ran at 48 kHz):
//  - filters with the exact SC formulas (BPF / HPF / LPF Butterworth, RLPF,
//    Ringz), computed in double at the engine rate,
//  - the hat filter (~drumHatFilter: RHPF > RLPF, shared resonance) as a
//    trapezoidal SVF (the analog prototype of RHPF / RLPF, no warping),
//  - oscillators band limited with polyBLEP (LFPulse / Saw were naive in SC),
//  - white / pink noise whose level in the audio band does not depend on the
//    engine rate (sqrt(rate / 48k)), Impulse scaled by rate / 48k so the
//    resonators ring with the same amplitude,
//  - EnvGen (SC curve segments, release node, gate), the MDM1 gate envelope
//    with its aftertouch VCA (~drumGateEnv), LeakDC, LorenzL.
// Everything in 64-bit float (double): phases, coefficients, states, signals.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace hht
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

// PinkNoise: Paul Kellet's filter on white noise, SC level (about -1..1).
// The poles are moved so that they sit at the same frequencies at any engine
// rate (designed for 48 kHz); fed with rate-scaled white noise, the audio band
// is the same as in the MDM1.
struct Pink
{
  double b[7]{};
  double p[5]{0.99886, 0.99332, 0.96900, 0.86650, 0.55000};
  double g[5]{0.0555179, 0.0750759, 0.1538520, 0.3104856, 0.5329522};
  void prepare(double sr)
  {
    static const double p48[5] = {0.99886, 0.99332, 0.96900, 0.86650, 0.55000};
    static const double g48[5] = {0.0555179, 0.0750759, 0.1538520, 0.3104856, 0.5329522};
    for (int i = 0; i < 5; ++i)
    {
      p[i] = std::pow(p48[i], 48000. / sr);
      g[i] = g48[i] * (1. - p[i]) / (1. - p48[i]); // same low frequency gain
    }
  }
  void reset() { std::fill(std::begin(b), std::end(b), 0.); }
  double next(double w)
  {
    double y = 0.;
    for (int i = 0; i < 5; ++i)
    {
      b[i] = p[i] * b[i] + w * g[i];
      y += b[i];
    }
    b[5] = -0.7616 * b[5] - w * 0.0168980;
    y += b[5] + b[6] + w * 0.5362;
    b[6] = w * 0.115926;
    return y * 0.0911; // SC PinkNoise level (rms 0.161, measured)
  }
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

// Saw.ar: band limited, +-0.5 (measured in scsynth: rms 0.289)
struct Saw
{
  double phase = 0.5;
  void reset(double p = 0.5) { phase = p; }
  double next(double hz, double inv)
  {
    const double dt = std::min(0.49, std::abs(hz * inv));
    phase += dt;
    if (phase >= 1.0) phase -= 1.0;
    return 0.5 * ((2.0 * phase - 1.0) - polyBlep(phase, dt));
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

// RLPF.ar / RHPF.ar (in, freq, rq). Not a prewarped design: at 48 kHz a high
// cutoff is far from where it is asked (RLPF 20 kHz, rq 1: -4.4 dB at 5 kHz,
// -10 dB at 10 kHz, measured in scsynth). The MDM1 hats all go through it.
template <bool High>
struct ScResonant : Biquad
{
  double a0 = 0.0, b1 = 0.0, b2 = 0.0;
  double lf = -1., lq = -1.;
  void set(double f, double rq, const Rate& r)
  {
    if (f == lf && rq == lq) return;
    lf = f;
    lq = rq;
    const double qres = std::max(0.001, rq);
    const double pfreq = std::min(f, 0.49 * r.sr) * 2.0 * 3.141592653589793 / r.sr;
    const double D = std::tan(pfreq * qres * 0.5);
    const double C = (1.0 - D) / (1.0 + D);
    const double cs = std::cos(pfreq);
    b1 = (1.0 + C) * cs;
    b2 = -C;
    a0 = High ? (1.0 + C + b1) * 0.25 : (1.0 + C - b1) * 0.25;
  }
  double process(double x)
  {
    const double y0 = a0 * x + b1 * y1 + b2 * y2;
    const double y = High ? y0 - 2.0 * y1 + y2 : y0 + 2.0 * y1 + y2;
    y2 = y1;
    y1 = y0;
    return y;
  }
};
using ScRlpf = ScResonant<false>;
using ScRhpf = ScResonant<true>;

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
  double process(double x)
  {
    const double y = x - x1 + c * y1;
    x1 = x;
    y1 = y;
    return y;
  }
};

// Trapezoidal state variable filter (Cytomic), double: the analog prototype
// of RLPF / RHPF (H = 1 / (s^2 + rq s + 1)), exact at any cutoff.
struct Svf
{
  double ic1 = 0.0, ic2 = 0.0, g = 0.0, k = 1.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;
  void clear() { ic1 = ic2 = 0.0; }
  void set(double fc, double rq, double sr)
  {
    g = std::tan(3.141592653589793 * fc / sr);
    k = rq;
    a1 = 1.0 / (1.0 + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
  }
  // returns lowpass, writes highpass
  double tick(double v0, double& hp)
  {
    const double v3 = v0 - ic2;
    const double v1 = a1 * ic1 + a2 * v3;
    const double v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0 * v1 - ic1;
    ic2 = 2.0 * v2 - ic2;
    hp = v0 - k * v1 - v2;
    return v2;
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
  // Env([0, 1, 0], [swell, decay], [up, down], releaseNode: 1)
  static EnvSpec swell(double sw, double decay, double up, double down)
  {
    EnvSpec e = asr(sw, 1., decay, up);
    e.c[1] = down;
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
    return level;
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
// LorenzL.ar(freq, s, r, b, h, xi, yi, zi): one RK4 step of h per cycle of
// freq (measured against scsynth: SC integrates with Runge-Kutta 4), linear
// interpolation, output x * 0.04. The MDM1 iterates at 48 kHz.
struct LorenzL
{
  double x = 0.1, y = 0.0, z = 0.05, xPrev = 0.1, dx = 0.0, counter = 0.0;
  void reset(double xi, double yi, double zi)
  {
    x = xPrev = xi;
    y = yi;
    z = zi;
    dx = 0.0;
    counter = 0.0;
  }
  double next(double stepRatio, double s, double r, double b, double h)
  {
    const double spc = 1.0 / stepRatio; // samples per cycle
    if (counter >= spc)
    {
      counter -= spc;
      xPrev = x;
      auto f = [&](double X, double Y, double Z, double& dX, double& dY, double& dZ) {
        dX = s * (Y - X);
        dY = r * X - X * Z - Y;
        dZ = X * Y - b * Z;
      };
      double k1x, k1y, k1z, k2x, k2y, k2z, k3x, k3y, k3z, k4x, k4y, k4z;
      f(x, y, z, k1x, k1y, k1z);
      f(x + 0.5 * h * k1x, y + 0.5 * h * k1y, z + 0.5 * h * k1z, k2x, k2y, k2z);
      f(x + 0.5 * h * k2x, y + 0.5 * h * k2y, z + 0.5 * h * k2z, k3x, k3y, k3z);
      f(x + h * k3x, y + h * k3y, z + h * k3z, k4x, k4y, k4z);
      x += h / 6.0 * (k1x + 2.0 * k2x + 2.0 * k3x + k4x);
      y += h / 6.0 * (k1y + 2.0 * k2y + 2.0 * k3y + k4y);
      z += h / 6.0 * (k1z + 2.0 * k2z + 2.0 * k3z + k4z);
      if (!std::isfinite(x) || std::abs(x) > 1e6) reset(0.1, 0.0, 0.05);
      dx = x - xPrev;
    }
    counter += 1.0;
    return (xPrev + dx * std::min(1.0, counter / spc)) * 0.04;
  }
};

} // namespace hht
