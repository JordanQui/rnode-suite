// Deterministic chaos.
//
// Ring: the Lorenz-96 system with eight variables, one per oscillator of the
// cloud: dx[i]/dt = (x[i+1] - x[i-2]) x[i-1] - x[i] + F.
// Each oscillator is pushed by its neighbours on the ring, so their movements
// are correlated and waves travel round the cloud. F (Ring Force) goes from
// rest (F < 8/9: everything settles) to waves that repeat, then to chaos.
//
// Orbit: the Lorenz-63 system, a modulation source and a wave of the second
// oscillator. Below rho = 24 it spirals into rest, above it never repeats.
#pragma once

#include <algorithm>

#include "Simd.h"

namespace e340
{

struct Ring96
{
  f4 a{}, b{};           // state
  f4 na{}, nb{};         // normalised output at the end of the step
  f4 pa{}, pb{};         // and at its beginning
  static constexpr int kStep = 4; // samples per integration step, interpolated
  int count = kStep;

  static double forceOf(double knob01) { return 0.5 + 9.5 * knob01; }

  void seed(uint32_t s)
  {
    Rng r;
    r.seed(s);
    for (int i = 0; i < 4; ++i) { a[i] = 2.f + 0.6f * r.bi(); b[i] = 2.f + 0.6f * r.bi(); }
    na = nb = pa = pb = (f4)0.f;
    count = kStep;
  }

  static E340_INLINE void slope(f4 x, f4 y, float F, f4& dx, f4& dy)
  {
    const f4 px = __builtin_shufflevector(x, y, 1, 2, 3, 4), py = __builtin_shufflevector(y, x, 1, 2, 3, 4);
    const f4 m1x = __builtin_shufflevector(y, x, 3, 4, 5, 6), m1y = __builtin_shufflevector(x, y, 3, 4, 5, 6);
    const f4 m2x = __builtin_shufflevector(y, x, 2, 3, 4, 5), m2y = __builtin_shufflevector(x, y, 2, 3, 4, 5);
    dx = (px - m2x) * m1x - x + F;
    dy = (py - m2y) * m1y - y + F;
  }

  // dt: time of the system per sample. out: about unit rms for F = 8
  E340_INLINE void tick(float dt, float F, f4& outA, f4& outB)
  {
    if (count >= kStep)
    {
      count = 0;
      step(std::min(dt * float(kStep), 0.06f), F);
    }
    const float u = float(count++) * (1.f / float(kStep));
    outA = pa + (na - pa) * u;
    outB = pb + (nb - pb) * u;
  }

  void step(float h, float F) // Runge-Kutta 4
  {
    f4 k1a, k1b, k2a, k2b, k3a, k3b, k4a, k4b;
    slope(a, b, F, k1a, k1b);
    slope(a + 0.5f * h * k1a, b + 0.5f * h * k1b, F, k2a, k2b);
    slope(a + 0.5f * h * k2a, b + 0.5f * h * k2b, F, k3a, k3b);
    slope(a + h * k3a, b + h * k3b, F, k4a, k4b);
    a += (h / 6.f) * (k1a + 2.f * k2a + 2.f * k3a + k4a);
    b += (h / 6.f) * (k1b + 2.f * k2b + 2.f * k3b + k4b);
    a = vclamp(a, (f4)-40.f, (f4)40.f);
    b = vclamp(b, (f4)-40.f, (f4)40.f);
    pa = na;
    pb = nb;
    // around the mean of the ring: the centre of the cloud does not move
    const float m = 0.125f * hsum(a + b);
    na = (a - m) * 0.29f;
    nb = (b - m) * 0.29f;
  }
};

struct Orbit
{
  float x = 1.f, y = 1.f, z = 20.f;
  static constexpr float kTurn = 1.4f; // turns round a wing per unit of time (rho = 28)

  static float rhoOf(double knob01) { return float(8. + 30. * knob01); }

  // a key strikes the system: always from the same point, give or take
  // almost nothing, so that every note starts alike and then goes its own way
  void strike(float perturb)
  {
    x = 6.f + 0.02f * perturb;
    y = 1.f;
    z = 16.f;
  }

  E340_INLINE void step(float h, float rho) // midpoint
  {
    const float dx = 10.f * (y - x), dy = x * (rho - z) - y, dz = x * y - 2.6666667f * z;
    const float mx = x + 0.5f * h * dx, my = y + 0.5f * h * dy, mz = z + 0.5f * h * dz;
    x += h * 10.f * (my - mx);
    y += h * (mx * (rho - mz) - my);
    z += h * (mx * my - 2.6666667f * mz);
  }
  // advance by `turns` turns of the attractor
  E340_INLINE void advance(float turns, float rho)
  {
    const float t = std::min(turns / kTurn, 0.5f);
    const int n = 1 + int(t * 83.f);
    const float h = t / float(n);
    for (int i = 0; i < n; ++i) step(h, rho);
    if (!(std::abs(x) < 100.f && std::abs(y) < 200.f && std::abs(z) < 200.f)) { x = y = 1.f; z = 20.f; }
  }
  float outX() const { return x * 0.055f; }
  float outZ(float rho) const { return (z - rho + 1.f) * 0.05f; }
};

} // namespace e340
