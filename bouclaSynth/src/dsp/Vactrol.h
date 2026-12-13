// VTL5C3/2 vactrol: LED + two CdS photocells, physical carrier model.
//
// Photocell internal dynamics: homogeneous Iverson model with Shockley-Read-
// Hall recombination through one trap level (Najnudel et al., DAFx-23, eq. 4):
//   dq-/dt = g - nu- (q- - q+) q-          (free electrons, trapped via ionised defects)
//   dq+/dt = g - nu+ (qt + q+ - q-) q+     (free holes, trapped by bound defects)
//   R = 1 / (mu+ q+ + mu- q-),  R_LDR = Rd (R + Rl) / (Rd + R + Rl)
// nu+, nu-, qt, mu+, mu-, Rd: table 1 of that paper (identified on a measured
// VTL5C3/2). This is what produces, without any added envelope:
//   - attack faster than release, attack faster for stronger light,
//   - release delayed after strong / long excitation (trap filling = memory),
//   - different responses for isolated hits and rapid successive hits.
//
// Optical coupling g(I_LED): the published f(P_D) is printed with two-digit
// exponents (0.54 / 0.55) that make it negative below ~56 mW, so it cannot be
// used. It is re-identified here against the VTL5C3/2 static curve of the
// PerkinElmer datasheet as fitted by Parker & D'Angelo (DAFx-13, eq. 39:
// R = 3.464/I^1.4 + 1136 ohm): g = k * (I/1 mA)^gamma, plus the light-floor
// resistance Rl. Least squares over 0.3..40 mA (spice/../docs/02): k, gamma, Rl.
// Max error 1.4 dB. See tools/validate.cpp ("vactrol static").
#pragma once

#include "Components.h"

namespace boucla
{

struct PhotocellParams
{
  // Najnudel et al. DAFx-23 table 1 (given + estimated)
  double muP = 4.0, muN = 35.0; // surface mobilities, 1/(V s)
  double Rd = 10e6;             // dark resistance (datasheet min. after 10 s)
  double qt = 9.77e-1;          // trap charge, C (reduced units, C+ = C- = 1 F)
  double nuP = 1.35e2, nuN = 1.79e8;
  // optical coupling, re-identified on the VTL5C3/2 static curve (this project)
  double k = 2.1664e-05, gamma = 2.0394, Rl = 1533.1;
};

class Photocell
{
public:
  void setParams(const PhotocellParams& p) { P = p; }
  const PhotocellParams& params() const { return P; }

  void reset() // dark adapted
  {
    n = 0.0;
    p = 0.0;
  }

  // Steady state for a constant generation rate (used to start "lit" and in tests).
  void setSteady(double g)
  {
    if (g <= 0.0)
    {
      reset();
      return;
    }
    // t = n - p in (0, qt): g/(nuN t) - g/(nuP (qt - t)) = t
    double lo = 1e-300, hi = P.qt * (1.0 - 1e-15);
    for (int it = 0; it < 300; ++it)
    {
      const double t = std::sqrt(lo * hi);
      const double f = g / (P.nuN * t) - g / (P.nuP * (P.qt - t)) - t;
      (f > 0 ? lo : hi) = t;
      if (hi / lo < 1.0 + 1e-14) break;
    }
    const double t = std::sqrt(lo * hi);
    n = g / (P.nuN * t);
    p = g / (P.nuP * (P.qt - t));
  }

  // One implicit trapezoidal step with constant generation g over dt.
  void step(double g0, double g1, double dt)
  {
    const double h = 0.5 * dt;
    const double f0n = g0 - P.nuN * (n - p) * n;
    const double f0p = g0 - P.nuP * (P.qt + p - n) * p;
    double xn = n + dt * f0n, xp = p + dt * f0p; // explicit predictor
    if (!(xn > 0.0) || !std::isfinite(xn)) xn = n;
    if (!(xp > 0.0) || !std::isfinite(xp)) xp = p;
    bool ok = false;
    for (int it = 0; it < 40; ++it)
    {
      const double fn = g1 - P.nuN * (xn - xp) * xn;
      const double fp = g1 - P.nuP * (P.qt + xp - xn) * xp;
      const double Fn = xn - n - h * (f0n + fn);
      const double Fp = xp - p - h * (f0p + fp);
      const double a = 1.0 + h * P.nuN * (2.0 * xn - xp), b = -h * P.nuN * xn;
      const double c = -h * P.nuP * xp, d = 1.0 + h * P.nuP * (P.qt + 2.0 * xp - xn);
      const double det = a * d - b * c;
      double dn = (Fn * d - b * Fp) / det, dp = (a * Fp - c * Fn) / det;
      // keep the carrier densities positive (damped step)
      double lam = 1.0;
      if (xn - dn <= 0.0) lam = std::min(lam, 0.9 * xn / dn);
      if (xp - dp <= 0.0) lam = std::min(lam, 0.9 * xp / dp);
      xn -= lam * dn;
      xp -= lam * dp;
      if (std::abs(dn) <= 1e-13 * xn + 1e-40 && std::abs(dp) <= 1e-13 * xp + 1e-40)
      {
        ok = true;
        break;
      }
    }
    if (!ok)
    {
      // fall back to 8 backward-Euler sub-steps (always stable)
      const double hs = dt / 8.0;
      xn = n;
      xp = p;
      for (int s = 0; s < 8; ++s)
      {
        const double g = g0 + (g1 - g0) * (s + 1) / 8.0;
        const double on = xn, op = xp;
        for (int it = 0; it < 60; ++it)
        {
          const double Fn = xn - on - hs * (g - P.nuN * (xn - xp) * xn);
          const double Fp = xp - op - hs * (g - P.nuP * (P.qt + xp - xn) * xp);
          const double a = 1.0 + hs * P.nuN * (2.0 * xn - xp), b = -hs * P.nuN * xn;
          const double c = -hs * P.nuP * xp, d = 1.0 + hs * P.nuP * (P.qt + 2.0 * xp - xn);
          const double det = a * d - b * c;
          double dn = (Fn * d - b * Fp) / det, dp = (a * Fp - c * Fn) / det;
          double lam = 1.0;
          if (xn - dn <= 0.0) lam = std::min(lam, 0.9 * xn / dn);
          if (xp - dp <= 0.0) lam = std::min(lam, 0.9 * xp / dp);
          xn -= lam * dn;
          xp -= lam * dp;
          if (std::abs(dn) <= 1e-13 * xn + 1e-40 && std::abs(dp) <= 1e-13 * xp + 1e-40) break;
        }
      }
      ++fallbacks;
    }
    // below ~1e-300 C nothing is left: flush (no denormals)
    n = xn < 1e-280 ? 0.0 : xn;
    p = xp < 1e-280 ? 0.0 : xp;
  }

  double resistance() const
  {
    const double G = P.muP * p + P.muN * n; // = 1/R
    return P.Rd * (1.0 + P.Rl * G) / (1.0 + (P.Rd + P.Rl) * G);
  }

  double electrons() const { return n; }
  double holes() const { return p; }
  long fallbacks = 0;

private:
  PhotocellParams P;
  double n = 0.0, p = 0.0;
};

// LED + two cells (VTL5C3/2). The LED current is the input; the light reaches
// both cells, which are never perfectly matched.
class Vactrol
{
public:
  void setup(const PhotocellParams& base, Rng* rng = nullptr)
  {
    PhotocellParams a = base, b = base;
    if (rng)
    {
      // Unit-to-unit spread. The datasheet gives typical values only and warns
      // that units "may have substantially higher resistance" at <= 1 mA; the
      // spreads below are assumptions (docs/02, "tolerances"): optical
      // coupling +-25 % (log-normal), light floor +-10 %, recombination +-10 %;
      // the two cells of one unit share the LED and differ by +-5 %.
      const double unitK = std::exp(0.22 * rng->gauss());
      const double unitRl = 1.0 + 0.10 * rng->gauss() * 0.5;
      const double unitNu = 1.0 + 0.10 * rng->gauss() * 0.5;
      a.k *= unitK * (1.0 + 0.05 * rng->gauss() * 0.5);
      b.k *= unitK * (1.0 + 0.05 * rng->gauss() * 0.5);
      a.Rl *= unitRl;
      b.Rl *= unitRl * (1.0 + 0.03 * rng->gauss() * 0.5);
      a.nuN *= unitNu;
      b.nuN *= unitNu;
      a.nuP *= unitNu;
      b.nuP *= unitNu;
    }
    c1.setParams(a);
    c2.setParams(b);
    reset();
  }
  void reset()
  {
    c1.reset();
    c2.reset();
    lastI = 0.0;
  }
  double generation(const Photocell& c, double iLed) const
  {
    if (iLed <= 0.0) return 0.0;
    return c.params().k * std::pow(iLed * 1e3, c.params().gamma);
  }
  // Advance by dt with the LED current going linearly from the last value to iLed.
  void step(double iLed, double dt)
  {
    c1.step(generation(c1, lastI), generation(c1, iLed), dt);
    c2.step(generation(c2, lastI), generation(c2, iLed), dt);
    lastI = iLed;
  }
  void setSteady(double iLed)
  {
    c1.setSteady(generation(c1, iLed));
    c2.setSteady(generation(c2, iLed));
    lastI = iLed;
  }
  double r1() const { return c1.resistance(); }
  double r2() const { return c2.resistance(); }
  const Photocell& cell1() const { return c1; }
  const Photocell& cell2() const { return c2; }

private:
  Photocell c1, c2;
  double lastI = 0.0;
};

} // namespace boucla
