// Shared helpers of the real-time engine (header-only, double precision, no
// allocation outside setup). Every signal of the engine is a voltage.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace serge
{

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kVt = 0.025865;      // kT/q at 27 C, the temperature of the ngspice references
constexpr double kLn2 = 0.6931471805599453;
constexpr double kRail = 10.5;        // output swing of a JFET op-amp on +-12 V

inline double clampd(double x, double lo, double hi) { return x < lo ? lo : (x > hi ? hi : x); }

// exp by 2^k * polynomial: relative error < 2e-8, inputs clamped to +-200
inline double fastExp(double x)
{
  x = clampd(x, -200.0, 200.0) * 1.4426950408889634;
  const double k = std::floor(x + 0.5);
  const double f = (x - k) * kLn2;   // |f| <= 0.3466
  const double p = 1.0 + f * (1.0 + f * (0.5 + f * (1.0 / 6.0 + f * (1.0 / 24.0 + f * (1.0 / 120.0 + f * (1.0 / 720.0))))));
  const uint64_t bits = uint64_t(int64_t(k) + 1023) << 52;
  double s;
  std::memcpy(&s, &bits, 8);
  return p * s;
}
inline double fastExp2(double x) { return fastExp(x * kLn2); }

// tanh, [7/6] Pade, |error| < 1e-4 (the differential pairs of the CA3080)
inline double fastTanh(double x)
{
  x = clampd(x, -4.97, 4.97);
  const double x2 = x * x;
  return x * (135135.0 + x2 * (17325.0 + x2 * (378.0 + x2))) / (135135.0 + x2 * (62370.0 + x2 * (3150.0 + 28.0 * x2)));
}

// ln(1 + e^x): a junction turning on into a resistor, in units of its slope
inline double softplus(double x) { return x > 20.0 ? x : (x < -20.0 ? 0.0 : std::log1p(fastExp(x))); }

// op-amp output swing: linear almost up to the rail, short knee
inline double opClip(double x, double rail = kRail)
{
  const double lin = rail - 0.5, a = std::abs(x);
  if (a <= lin) return x;
  const double d = a - lin, y = lin + 0.5 * d / (d + 0.5);
  return x < 0 ? -y : y;
}

// One-pole sections, trapezoidal.
struct OnePole
{
  double a = 1.0, z = 0.0;
  void set(double tau, double fs) { a = 1.0 / (1.0 + 2.0 * tau * fs); }
  double lp(double x)
  {
    const double y = a * x + z;
    z = a * x + (1.0 - 2.0 * a) * y;
    return y;
  }
  double hp(double x) { return x - lp(x); }
  void reset(double v = 0.0) { z = v * (1.0 - a); }
};

// Component tolerances and slow processes (per instance, from the unit number)
struct Rng
{
  uint64_t s = 1;
  bool nominal = false;     // unit 0: every part at its marked value
  explicit Rng(uint64_t seed = 1) { reseed(seed); }
  void reseed(uint64_t seed)
  {
    uint64_t z = seed + 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    s = (z ^ (z >> 31)) | 1ull;
  }
  uint64_t next()
  {
    s ^= s >> 12;
    s ^= s << 25;
    s ^= s >> 27;
    return s * 2685821657736338717ull;
  }
  double uniform() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }
  double gauss()
  {
    if (nominal) return 0.0;
    const double u = std::max(1e-300, uniform());
    return std::sqrt(-2.0 * std::log(u)) * std::cos(kTwoPi * uniform());
  }
  // a part of tolerance t: gaussian, 3 sigma at the limit, truncated to it
  double tol(double t) { return 1.0 + t * clampd(gauss() / 3.0, -1.0, 1.0); }
};

// White noise of one circuit: uniform distribution, unit variance. The gains
// given by the modules are densities in V/sqrt(Hz) times sqrt(fs / 2).
struct NoiseGen
{
  uint32_t s = 0x1234567u;
  double next()
  {
    s = s * 1664525u + 1013904223u;
    return double(int32_t(s)) * (1.7320508075688772 / 2147483648.0);
  }
  double gauss()   // sum of four, for the avalanche source
  {
    return 0.5 * (next() + next() + next() + next());
  }
};

// Static non-linearity with its exact antiderivative (first-order ADAA). The
// function is piecewise linear between the nodes, its integral is therefore
// piecewise quadratic and the two always agree.
struct AdaaTable
{
  double lo = -1, hi = 1, inv = 1, step = 1;
  int n = 0;
  std::vector<double> f, F;

  template <class Fn> void build(double lo_, double hi_, int points, Fn&& fn)
  {
    lo = lo_;
    hi = hi_;
    n = points;
    step = (hi - lo) / (n - 1);
    inv = 1.0 / step;
    f.resize(size_t(n));
    F.resize(size_t(n));
    for (int i = 0; i < n; ++i) f[size_t(i)] = fn(lo + step * i);
    F[0] = 0.0;
    for (int i = 1; i < n; ++i) F[size_t(i)] = F[size_t(i - 1)] + 0.5 * step * (f[size_t(i)] + f[size_t(i - 1)]);
  }
  double eval(double x) const
  {
    const double p = clampd((x - lo) * inv, 0.0, n - 1.000001);
    const int i = int(p);
    return f[size_t(i)] + (p - i) * (f[size_t(i + 1)] - f[size_t(i)]);
  }
  double integral(double x) const
  {
    const double p = clampd((x - lo) * inv, 0.0, n - 1.000001);
    const int i = int(p);
    const double t = p - i, a = f[size_t(i)];
    return F[size_t(i)] + step * t * (a + 0.5 * t * (f[size_t(i + 1)] - a));
  }
};
struct AdaaState
{
  double x = 0.0, F = 0.0;
  bool init = false;
  double process(const AdaaTable& t, double x1)
  {
    x1 = clampd(x1, t.lo + t.step, t.hi - t.step);
    const double F1 = t.integral(x1);
    if (!init) { x = x1; F = F1; init = true; }
    const double dx = x1 - x;
    const double y = std::abs(dx) > 1e-6 ? (F1 - F) / dx : t.eval(0.5 * (x1 + x));
    x = x1;
    F = F1;
    return y;
  }
};

// y' = S tanh(a (x - y)): an OTA charging a capacitor inside a follower loop
// (SSG, portamento). One implicit Euler step, Newton on the pair's input.
inline double otaSlewStep(double y0, double x, double a, double Sh)
{
  const double r = a * (x - y0), K = a * Sh;
  if (K < 1e-12) return y0;
  double e;
  if (std::abs(r) > K + 5.0)
    e = r - (r > 0 ? K : -K);
  else
  {
    const double q = r / (1.0 + K);
    e = std::abs(q) < 0.6 ? q : (q > 0 ? 1.0 : -1.0) * std::min(std::abs(r), 0.5 * std::log((1.0 + std::min(std::abs(q), 0.999)) / (1.0 - std::min(std::abs(q), 0.999))));
    for (int it = 0; it < 4; ++it)
    {
      const double t = fastTanh(e);
      const double f = e + K * t - r;
      e -= f / (1.0 + K * std::max(1.0 - t * t, 1e-4));
      if (std::abs(f) < 1e-7 * (1.0 + K)) break;
    }
  }
  return x - e / a;
}

// Band-limited output for signals with steps and corners at known sub-sample
// times (2-point polyBLEP / polyBLAMP). One sample of delay.
struct BlepOut
{
  double prev = 0.0, carry = 0.0;
  // a step of height `h` (or slope change `m` per sample) that happened `d`
  // samples before the current sample, 0 <= d < 1
  void step(double h, double d)
  {
    const double t = 1.0 - d;            // position after the previous sample
    prev += h * 0.5 * (1.0 - t) * (1.0 - t);
    carry -= h * 0.5 * t * t;
  }
  void corner(double m, double d)
  {
    const double t = 1.0 - d;
    prev += m * (1.0 - t) * (1.0 - t) * (1.0 - t) / 6.0;
    carry += m * t * t * t / 6.0;
  }
  double process(double x)
  {
    const double y = prev;
    prev = x + carry;
    carry = 0.0;
    return y;
  }
};

// asymmetric slew limit (LM3900: +0.5 V/us, -20 V/us; 741: 0.5 V/us)
struct Slew
{
  double y = 0.0, up = 1e9, down = 1e9;
  void set(double upVs, double downVs, double fs) { up = upVs / fs; down = downVs / fs; }
  double process(double x) { return y = clampd(x, y - down, y + up); }
};

} // namespace serge
