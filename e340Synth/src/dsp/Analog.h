// The circuits around the digital core, left and right in one register.
//
//   Bessel    the two 3rd-order low passes of the module, behind its DACs
//   Coupled   mixer op-amp > coupling capacitor > input pair of the gate:
//             the warm stage of the suite (evoPlugin, ppgSynth, granuSynth)
//   Gate      vactrol low pass gate: one photocell moves the filter and the level
//   Body      eight resonances behind the gate
//   Shifter   Bode frequency shifter (Hilbert pair + quadrature oscillator)
//   LineAmp   class-A line amplifier of the suite (kickSynth / LineAmp.h), on
//             the sum of the voices: one circuit per side
// All of them keep their state between notes or between cycles: the colour
// depends on what was played before, not only on the level.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "Params.h"
#include "Simd.h"

namespace e340
{

constexpr double kPi = 3.14159265358979323846;

// tan(pi f / fs) for a frequency that moves at audio rate
E340_INLINE float tanWarp(float f, float piOverSr)
{
  const float x = std::min(f * piOverSr, 1.25f), s = x * x;
  return x * (1.f + s * (0.33333333f + s * (0.13333333f + s * (0.05396825f + s * 0.0301f))));
}

// ---------------------------------------------------------------------------
// 3rd-order Bessel, -3 dB at 10 kHz ("Outputs: DC to 10 KHz"), component
// tolerance of each voice
class Bessel
{
public:
  static constexpr double kHz = 10000.;
  void setRate(double sr, double tolerance)
  {
    const double f = kHz * (1. + 0.02 * tolerance);
    const double g1 = std::tan(kPi * std::min(0.45, 1.3226758 * f / sr));
    a0 = float(g1 / (1. + g1));
    const double g = std::tan(kPi * std::min(0.45, 1.4475995 * f / sr)), k = 2. * 1.0474092 / 1.4475995;
    const double d = 1. / (1. + g * (g + k));
    c1 = float(d);
    c2 = float(g * d);
    c3 = float(g * g * d);
    reset();
  }
  void reset() { z = s1 = s2 = (f2)0.f; }
  E340_INLINE f2 process(f2 x)
  {
    const f2 v = a0 * (x - z), y = v + z;
    z = y + v;
    const f2 v3 = y - s2, v1 = c1 * s1 + c2 * v3, v2 = s2 + c2 * s1 + c3 * v3;
    s1 = 2.f * v1 - s1;
    s2 = 2.f * v2 - s2;
    return v2;
  }

private:
  float a0 = 1.f, c1 = 1.f, c2 = 0.f, c3 = 0.f;
  f2 z{}, s1{}, s2{};
};

// ---------------------------------------------------------------------------
// Two stages that are not symmetric, with a capacitor between them (1 uF into
// 47 k, 3.4 Hz). A loud cloud leans on one side of the first stage, the
// capacitor charges, and the second stage works around another point until
// it has discharged (47 ms): even harmonics and compression that follow the
// playing.
class Coupled
{
public:
  void setRate(double sr) { kc = float(1. - std::exp(-2. * kPi * 3.4 / sr)); }
  void setTolerance(double t1, double t2)
  {
    b1 = float(0.13 + 0.05 * t1);
    tb1 = tanhP(b1);
    b2 = float(0.06 + 0.05 * t2);
    tb2 = tanhP(b2);
    norm2 = 1.f / (1.f - tb2 * tb2);
  }
  void reset() { q = (f2)0.f; }
  // gain: Gate Drive (linear), undo: what is taken back afterwards
  E340_INLINE f2 process(f2 x, float gain, float undo)
  {
    const f2 s = kH1 * (tanhP(x * (gain / kH1) + b1) - tb1);
    q += kc * (s - q);
    return kH2 * (tanhP((s - q) * (1.f / kH2) + b2) - tb2) * (norm2 * undo);
  }
  f2 charge() const { return q; }

private:
  static constexpr float kH1 = 2.8f, kH2 = 2.f; // headroom of the op-amp and of the input pair
  static E340_INLINE float tanhP(float x) { return e340::tanhP((f2)x).x; }
  static E340_INLINE f2 tanhP(f2 x) { return e340::tanhP(x); }
  float kc = 0.f, b1 = 0.f, tb1 = 0.f, b2 = 0.f, tb2 = 0.f, norm2 = 1.f;
  f2 q{};
};

// ---------------------------------------------------------------------------
// Low pass gate. The light follows the envelope; the photocell follows the
// light quickly when it comes, slowly when it goes, and more and more slowly
// in the dark. Its conductance moves the cutoff of two poles (Q 0.8) and,
// in Both and VCA, the level.
class Gate
{
public:
  void setRate(double sr)
  {
    rate = float(1. / sr);
    piSr = float(kPi / sr);
    fMax = float(std::min(19000., 0.42 * sr));
  }
  void setVactrol(double v01, double tolerance)
  {
    const double v = v01 * v01, t = 1. + 0.12 * tolerance;
    up = 1.f - std::exp(-rate / float(0.00004 + 0.006 * v * t));
    down = v01 < 0.004 ? 1.f : rate / float(0.0004 + 0.16 * v * t);
  }
  void reset() { s1 = s2 = (f2)0.f; cell = 0.f; }
  float level() const { return cell; }
  void open(float l) { cell = l; }

  // light 0 .. 1, hz: cutoff when fully lit
  E340_INLINE f2 process(f2 x, float light, float hz, int mode)
  {
    const float d = light - cell;
    cell += d > 0.f ? up * d : std::min(1.f, down / (1.f + 3.f * (1.f - cell) * (1.f - cell))) * d;
    const float c = cell;
    if (mode == kGateVca) return x * c;
    const float open = mode == kGateLp ? c * c : c; // alone, the filter has to close further
    const float g = tanWarp(std::min(18.f + hz * open, fMax), piSr);
    const float k = 1.25f, a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const f2 v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
    s1 = 2.f * v1 - s1;
    s2 = 2.f * v2 - s2;
    return mode == kGateLp ? v2 * std::min(1.f, c * 40.f) : v2 * c;
  }

private:
  float rate = 1.f / 96000.f, piSr = 3.3e-5f, fMax = 19000.f, up = 1.f, down = 1.f, cell = 0.f;
  f2 s1{}, s2{};
};

// ---------------------------------------------------------------------------
// Eight modes (rotating phasors). In shape Cloud they sit on the frequencies
// of the oscillators themselves: the body rings with the current spread.
// The more they move, the more they lose (a driven plate compresses).
class Body
{
public:
  void reset() { for (int r = 0; r < 2; ++r) re[r] = im[r] = (f4)0.f; energy = 0.f; }

  static double ratio(int shape, int i)
  {
    static const double k[5][8] = {
        {1, 1.730, 2.328, 3.910, 4.110, 6.300, 6.710, 8.610},  // plate, free edge
        {0.5, 1, 1.183, 1.506, 2, 2.514, 2.662, 3.011},        // bell: hum, prime, tierce, quint, nominal ...
        {1, 1.594, 2.136, 2.296, 2.653, 2.918, 3.156, 3.501},  // circular membrane
        {1, 3.01, 5.03, 7.07, 9.12, 11.2, 13.3, 15.4},         // tube closed at one end
        {1, 2.757, 5.404, 8.933, 13.34, 18.64, 24.81, 31.87}}; // free bar
    return k[shape - 1][i];
  }

  // f: frequencies in cycles per sample
  void set(const double* f, double decay, double damp, double sr, double width, int n)
  {
    static const float pan[8] = {0.f, 0.7f, -0.7f, -0.45f, 0.5f, 0.9f, -0.9f, 0.25f};
    const double f0 = std::max(std::abs(f[0]), 1e-5);
    // a driven body loses more: |c| goes down with the energy
    // (per sample at 96 kHz, 2x at a 48 kHz host: carried to the other rates)
    const double nl = std::pow(1. - std::min(0.004, 0.00025 * double(energy)), 96000. / sr);
    const double level = 0.42 * std::sqrt(96000. / sr); // 1 - r goes as 1 / sr: +3 dB per doubling without it
    for (int i = 0; i < 8; ++i)
    {
      const double fi = std::abs(f[i]);
      const double t = std::clamp(decay * std::pow(std::clamp(fi / f0, 0.5, 40.), -1.6 * damp), 0.004, 60.);
      const double r = std::exp(-6.9 / (t * sr));
      const int a = i >> 2, b = i & 3;
      const bool on = fi < 0.42 && fi > 1e-5;
      const double ang = 2. * kPi * fi;
      cr[a][b] = on ? float(r * nl * std::cos(ang)) : 0.f;
      ci[a][b] = on ? float(r * nl * std::sin(ang)) : 0.f;
      // about the same loudness for short and long decays
      const float g = on ? float(level * std::sqrt(1. - r)) : 0.f;
      gain[a][b] = g;
      gl[a][b] = 1.f - float(width) * pan[i];
      gr[a][b] = 1.f + float(width) * pan[i];
    }
    (void) n;
  }

  E340_INLINE f2 process(float x)
  {
    f4 yl = (f4)0.f, yr = (f4)0.f;
    for (int r = 0; r < 2; ++r)
    {
      const f4 a = cr[r] * re[r] - ci[r] * im[r] + gain[r] * x;
      const f4 b = ci[r] * re[r] + cr[r] * im[r];
      re[r] = a;
      im[r] = b;
      yl += b * gl[r];
      yr += b * gr[r];
    }
    return (f2){hsum(yl), hsum(yr)};
  }
  float measure()
  {
    energy = hsum(re[0] * re[0] + im[0] * im[0] + re[1] * re[1] + im[1] * im[1]);
    if (!(energy < 1e6f)) reset();
    return energy;
  }

private:
  f4 re[2]{}, im[2]{}, cr[2]{}, ci[2]{}, gain[2]{}, gl[2]{}, gr[2]{};
  float energy = 0.f;
};

// ---------------------------------------------------------------------------
// Single side band shifter: two chains of four allpasses in z^2 (Niemitalo's
// coefficients, 90 degrees within 1 degree over the band), L and R in one register
class Shifter
{
public:
  void reset()
  {
    for (auto& s : st) s = {};
    delay = (f2)0.f;
    c = 1.f;
    s = 0.f;
  }
  void set(double hz, double sr)
  {
    const double a = 2. * kPi * hz / sr;
    rc = float(std::cos(a));
    rs = float(std::sin(a));
    const float m = 1.5f - 0.5f * (c * c + s * s); // keeps the oscillator on its circle
    c *= m;
    s *= m;
  }
  E340_INLINE f2 process(f2 x)
  {
    f4 v = (f4){x.x, x.y, x.x, x.y};
    for (int i = 0; i < 4; ++i)
    {
      const f4 y = kA[i] * (v + st[i].y2) - st[i].x2;
      st[i].x2 = st[i].x1;
      st[i].x1 = v;
      st[i].y2 = st[i].y1;
      st[i].y1 = y;
      v = y;
    }
    const f2 i = delay, q = v.hi;
    delay = v.lo;
    const f2 y = i * c + q * s;
    const float nc = c * rc - s * rs;
    s = s * rc + c * rs;
    c = nc;
    return y;
  }

private:
  struct Stage { f4 x1{}, x2{}, y1{}, y2{}; };
  // squares of Niemitalo's coefficients: in-phase chain (L, R), quadrature chain (L, R)
  const f4 kA[4] = {(f4){0.479400866f, 0.479400866f, 0.161758498f, 0.161758498f},
                    (f4){0.876218494f, 0.876218494f, 0.733028932f, 0.733028932f},
                    (f4){0.976597590f, 0.976597590f, 0.945349700f, 0.945349700f},
                    (f4){0.997499256f, 0.997499256f, 0.990599157f, 0.990599157f}};
  Stage st[4];
  f2 delay{};
  float c = 1.f, s = 0.f, rc = 1.f, rs = 0.f;
};

// ---------------------------------------------------------------------------
// Sine folder with exact first-order anti-aliasing: the mean of sin over the
// segment between two samples is sin(middle) x sinc(half the distance), which
// needs no division by a difference that vanishes.
class Folder
{
public:
  void reset() { x1 = (f2)0.f; }
  // g: gain in radians per unit, bias: symmetry in radians
  E340_INLINE f2 process(f2 in, float g, float bias)
  {
    const f2 x = in * g + bias;
    const f2 mid = 0.5f * (x + x1);
    const f2 h = 0.5f * (x - x1), hh = h * h;
    x1 = x;
    // sinc: series for the usual small steps, the real thing for the jumps
    f2 sc = 1.f - hh * (1.f / 6.f) * (1.f - hh * (1.f / 20.f) * (1.f - hh * (1.f / 42.f)));
    if (__builtin_expect(hh.x > 4.f || hh.y > 4.f, 0))
    {
      if (hh.x > 4.f) sc.x = std::sin(h.x) / h.x;
      if (hh.y > 4.f) sc.y = std::sin(h.y) / h.y;
    }
    return sinRad(mid) * sc;
  }

private:
  f2 x1{};
};

// ---------------------------------------------------------------------------
// Line amplifier of the suite: discrete class-A stage, Iq 1 mA, Re 1 k,
// Rc 4.3 k, 12 V, beta 200, Cin 1 uF, Rb 47 k, Rs 1 k. The derivation and the
// multirate integration are those of kickSynth/src/dsp/LineAmp.h, the two
// sides are computed together here. It carries the SUM of the voices:
// intermodulation and bias memory from one note to the next.
class LineAmp
{
public:
  static constexpr double kVcc = 12, kVceSat = 0.2, kG = 4.3, kVT = 0.025852;
  static constexpr double kWRb = 1.0 / (47e3 * 1e-6), kWBeta = 1e-3 / (200.0 * 1e-6), kWSat = 1.0 / (1e3 * 1e-6);
  static constexpr double kDrive = 0.65; // volts at the base per unit: one voice barely moves it, a chord does
  static constexpr int kBlock = 16;

  LineAmp() { design(); }
  void setRate(double sr) { dt = 1. / sr; reset(); }
  void reset() { ql = qn = dqn = (d2)0.; }
  d2 bias() const { return ql + qn; }

  void process(d2* x, int n)
  {
    for (int k = 0; k < n; k += kBlock) run(x + k, std::min(kBlock, n - k));
  }

  E340_INLINE d2 current(d2 vb, d2& excess) const
  {
    vb = vclamp(vb, (d2)-4., (d2)4.);
    const d2 z = 1. + vb * a1 + c2 * vb * vb;
    const d2 ic = 0.5 * (z + vsqrt(z * z + kc2));
    const d2 d = isat - ic;
    const d2 is = isat - 0.5 * (d + vsqrt(d * d + ks2));
    excess = vmax(ic - is - excessRest, (d2)0.);
    return is;
  }

private:
  void design()
  {
    const double r = kVT;
    a1 = 1. / (1. + r);
    c2 = r / (2. * (1. + r) * (1. + r) * (1. + r));
    double i0 = 0.07;
    for (int k = 0; k < 40; ++k) i0 -= (i0 + r * std::log(i0)) / (1. + r / i0);
    kc2 = 4. * i0 * i0;
    isat = (kVcc - kVceSat) / (kG + 1.);
    const double ksat = 0.1 / (kG + 1.);
    ks2 = ksat * ksat;
    d2 e;
    excessRest = 0.;
    current((d2)0., e);
    excessRest = e.x;
    irest = current((d2)0., e).x;
    const double h = 1e-4;
    slope = (current((d2)h, e).x - current((d2)-h, e).x) / (2. * h);
  }

  void run(d2* x, int n)
  {
    const double wL = kWRb + kWBeta * slope, cL = dt * wL, gout = 1. / (slope * kDrive);
    const d2 qn0 = qn;
    d2 l = ql, acc = (d2)0., sumQn = (d2)0., q = qn0;
    for (int i = 0; i < n; ++i)
    {
      const d2 u = kDrive * x[i];
      const d2 vb = u - l - q;
      l += cL * (u - l);
      d2 excess;
      const d2 is = current(vb, excess);
      acc += kWBeta * (is - irest - slope * vb) + kWSat * excess;
      sumQn += q;
      q += dqn;
      x[i] = (is - irest) * gout;
    }
    const d2 qn1 = qn0 + dt * (acc - wL * sumQn);
    dqn = (qn1 - qn0) / double(n);
    qn = qn1;
    ql = l;
  }

  double a1 = 1, c2 = 0, kc2 = 0, isat = 2, ks2 = 0, excessRest = 0, irest = 1, slope = 1, dt = 1. / 96000.;
  d2 ql{}, qn{}, dqn{};
};

// ---------------------------------------------------------------------------
// Halfband decimator of the suite, both sides in one register
class Halfband
{
public:
  void design(int halfLen, double beta)
  {
    M = halfLen;
    N = 2 * M + 1;
    auto i0 = [](double x) {
      double sum = 1., term = 1.;
      for (int k = 1; k < 40; ++k) { term *= (x / (2. * k)) * (x / (2. * k)); sum += term; }
      return sum;
    };
    taps.clear();
    double side = 0.;
    for (int k = 1; k <= M; k += 2) // symmetric: one side is enough
    {
      const double r = double(k) / double(M + 1);
      taps.push_back(std::sin(kPi * k / 2.) / (kPi * k) * i0(beta * std::sqrt(std::max(0., 1. - r * r))) / i0(beta));
      side += 2. * taps.back();
    }
    for (auto& t : taps) t *= 0.5 / side;
    hist.assign(size_t(2 * N), (d2)0.);
    pos = 0;
  }
  void reset() { std::fill(hist.begin(), hist.end(), (d2)0.); }
  double delay() const { return double(M); } // input samples
  void process(const d2* in, d2* out, int n)
  {
    for (int i = 0; i < n; ++i)
    {
      push(in[2 * i]);
      push(in[2 * i + 1]);
      const d2* c = hist.data() + pos + N - M;
      d2 y = 0.5 * c[0];
      const int m = int(taps.size());
      const double* t = taps.data();
      for (int k = 0; k < m; ++k) y += t[k] * (c[2 * k + 1] + c[-2 * k - 1]);
      out[i] = y;
    }
  }

private:
  void push(d2 x)
  {
    pos = pos + 1 >= N ? 0 : pos + 1;
    hist[size_t(pos)] = x;
    hist[size_t(pos + N)] = x;
  }
  int M = 1, N = 3, pos = 0;
  std::vector<double> taps;
  std::vector<d2> hist;
};

} // namespace e340
