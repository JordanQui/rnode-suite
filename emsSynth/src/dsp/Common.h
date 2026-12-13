// Shared helpers of the real-time engine (header-only, double precision,
// no allocation).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ems
{

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kVt = 0.0258649;   // kT/q at 27 C (300.15 K): the temperature of every ngspice reference

inline double clampd(double x, double lo, double hi) { return x < lo ? lo : (x > hi ? hi : x); }

// exact equality for change detection of cached inputs (knob values)
inline bool sameValue(double a, double b) { return !(a < b) && !(a > b); }

// tanh by its [7/6] Pade approximant, clamped to +-1: |error| < 1e-4 (largest
// near |x| = 5, where the approximant reaches 1)
inline double fastTanh(double x)
{
  if (x > 7.3) return 1.0;
  if (x < -7.3) return -1.0;
  const double x2 = x * x;
  const double y = x * (135135.0 + x2 * (17325.0 + x2 * (378.0 + x2))) / (135135.0 + x2 * (62370.0 + x2 * (3150.0 + 28.0 * x2)));
  return y > 1.0 ? 1.0 : (y < -1.0 ? -1.0 : y);
}

// Table over the dial 0, 0.5 .. 10 (21 points): linear interpolation of log(value),
// linear extrapolation of the log beyond the ends (expo laws).
inline double dialTableLog(const double* t, int n, double dial)
{
  const double step = 10.0 / (n - 1);
  double x = dial / step;
  int i = int(std::floor(x));
  i = std::clamp(i, 0, n - 2);
  const double f = x - i;
  return std::exp(std::log(t[i]) + f * (std::log(t[i + 1]) - std::log(t[i])));
}
inline double dialTableLin(const double* t, int n, double dial)
{
  const double step = 10.0 / (n - 1);
  double x = clampd(dial / step, 0.0, double(n - 1));
  int i = std::min(int(x), n - 2);
  const double f = x - i;
  return t[i] + f * (t[i + 1] - t[i]);
}

// One-pole sections, bilinear (trapezoidal) on a fixed rate.
struct OnePoleLP
{
  double a = 0.0, z = 0.0;
  void set(double tau, double fs) { a = 1.0 / (1.0 + 2.0 * tau * fs); }   // y' = (x - y) / tau
  double b() const { return 1.0 - 2.0 * a; }
  double process(double x)
  {
    // trapezoidal: y[n] = y[n-1] + a (x[n] + x[n-1] - 2 y[n-1])  (written with a state)
    const double y = a * x + z;
    z = a * x + (1.0 - 2.0 * a) * y;
    return y;
  }
  void reset(double v = 0.0) { z = v * (1.0 - a); }
};

// First-order high pass (coupling capacitor into a resistance): y = x - LP(x)
struct OnePoleHP
{
  OnePoleLP lp;
  void set(double tau, double fs) { lp.set(tau, fs); }
  double process(double x) { return x - lp.process(x); }
  void reset(double dc = 0.0) { lp.reset(dc); }
};

// Small dense solve (n <= 8), partial pivoting, in place: A x = b, b <- x.
template <int N>
inline bool solveDense(double (&A)[N][N], double (&b)[N])
{
  for (int k = 0; k < N; ++k)
  {
    int p = k;
    for (int i = k + 1; i < N; ++i)
      if (std::abs(A[i][k]) > std::abs(A[p][k])) p = i;
    if (std::abs(A[p][k]) < 1e-300) return false;
    if (p != k)
    {
      for (int j = 0; j < N; ++j) std::swap(A[k][j], A[p][j]);
      std::swap(b[k], b[p]);
    }
    const double inv = 1.0 / A[k][k];
    for (int i = k + 1; i < N; ++i)
    {
      const double m = A[i][k] * inv;
      if (m == 0.0) continue;
      for (int j = k; j < N; ++j) A[i][j] -= m * A[k][j];
      b[i] -= m * b[k];
    }
  }
  for (int k = N - 1; k >= 0; --k)
  {
    double s = b[k];
    for (int j = k + 1; j < N; ++j) s -= A[k][j] * b[j];
    b[k] = s / A[k][k];
  }
  return true;
}

// xorshift128+ -> uniform / gaussian (no allocation, per-instance state)
struct Rng
{
  uint64_t s0 = 0x9E3779B97F4A7C15ull, s1 = 0xD1B54A32D192ED03ull;
  // state from splitmix64 of the seed: nearby seeds give uncorrelated streams
  // (xorshift seeded directly with near values stays correlated for many steps)
  void seed(uint64_t s)
  {
    auto mix = [](uint64_t& x) {
      uint64_t z = (x += 0x9E3779B97F4A7C15ull);
      z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
      z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
      return z ^ (z >> 31);
    };
    uint64_t x = s;
    s0 = mix(x);
    s1 = mix(x);
    if ((s0 | s1) == 0) s1 = 1;
    hasSpare = false;
  }
  uint64_t next()
  {
    uint64_t x = s0, y = s1;
    s0 = y;
    x ^= x << 23;
    s1 = x ^ y ^ (x >> 17) ^ (y >> 26);
    return s1 + y;
  }
  double uniform() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }
  double gauss()
  {
    if (hasSpare) { hasSpare = false; return spare; }
    double u, v, s;
    do
    {
      u = 2.0 * uniform() - 1.0;
      v = 2.0 * uniform() - 1.0;
      s = u * u + v * v;
    } while (s >= 1.0 || s == 0.0);
    const double m = std::sqrt(-2.0 * std::log(s) / s);
    spare = v * m;
    hasSpare = true;
    return u * m;
  }
  bool hasSpare = false;
  double spare = 0.0;
};

} // namespace ems
