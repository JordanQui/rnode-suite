// Component laws shared by every circuit model (double precision).
//
// Each law cites where its parameters come from. Keep the numbers in sync
// with spice/run_refs.py: the SPICE references use the same laws so that
// they check the network algebra and the solvers, not the laws themselves.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace boucla
{

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kVt = 0.025852; // kT/q at 300 K, volts

inline double softplus(double x) { return x > 30.0 ? x : (x < -30.0 ? std::exp(x) : std::log1p(std::exp(x))); }
inline double sigmoid(double x) { return x >= 0.0 ? 1.0 / (1.0 + std::exp(-x)) : std::exp(x) / (1.0 + std::exp(x)); }
// exp with a linear continuation above `lim` (keeps Newton iterations finite)
inline double limexp(double x, double lim = 80.0)
{
  if (x < lim) return std::exp(x);
  return std::exp(lim) * (1.0 + (x - lim));
}
inline double dlimexp(double x, double lim = 80.0) { return x < lim ? std::exp(x) : std::exp(lim); }

// ---------------------------------------------------------------------------
// LED of the VTL5C3/2 vactrol: Najnudel, Mueller, Helie, Roze, "Power-balanced
// dynamic modeling of vactrols: application to a VTL5C3/2", DAFx-23, eq. (13),
// table 1 (identified on a measured part). Passive, smooth, threshold explicit.
struct LedLaw
{
  double Is = 5.65e-3, Vt = 1.52, Vs = 23.16e-3;
  double current(double v) const { return Is * (softplus((v - Vt) / Vs) - softplus(-Vt / Vs)); }
  double conductance(double v) const { return Is / Vs * sigmoid((v - Vt) / Vs); }
};

// ---------------------------------------------------------------------------
// 1N5228B, 3.9 V zener (292C D1, 259 timbre limiter). Forward: Shockley.
// Breakdown: I = IBV*exp((Vr - Rs*I - BV)/Nz), with Nz and Rs chosen so the
// dynamic impedance meets the datasheet maxima Zzt <= 23 ohm at 20 mA and
// Zzk <= 1900 ohm at 0.25 mA (Nz = 0.15 V, Rs = 15 ohm -> 22.5 ohm / 615 ohm).
struct ZenerLaw
{
  double BV = 3.9, IBV = 20e-3, Nz = 0.15, Rs = 15.0, Is = 1e-14, N = 1.0;
  // Current flowing anode -> cathode for a voltage v = Va - Vc (positive forward).
  // The breakdown branch has a series resistance: solved by a scalar Newton.
  void eval(double v, double& i, double& g) const
  {
    const double vf = std::min(v, 1.2);
    const double ef = std::exp(vf / (N * kVt));
    double iF = Is * (ef - 1.0), gF = v < 1.2 ? Is * ef / (N * kVt) : Is * ef / (N * kVt);
    // breakdown, reverse voltage vr = -v, current ir (cathode -> anode) >= 0
    const double vr = -v;
    const double off = IBV * std::exp(-BV / Nz);
    double ir = 0.0, gr = 0.0;
    const double x0 = IBV * std::exp(std::min(vr - BV, 3.0) / Nz);
    if (Rs * x0 / Nz < 0.01)
    {
      // below the knee: one fixed-point correction for the series drop is
      // exact to (Rs*i/Nz)^2/2 < 5e-5 relative
      const double c = Rs * x0 / Nz;
      const double e = x0 * std::exp(-c);
      ir = e - off;
      gr = (e / Nz) / (1.0 + c);
    }
    else
    {
      // solve ir = IBV*exp((vr - Rs*ir - BV)/Nz) - off
      double x = std::max(0.0, (vr - BV) / Rs); // start from the resistive asymptote
      if (vr < BV) x = IBV * std::exp((vr - BV) / Nz) - off;
      for (int it = 0; it < 60; ++it)
      {
        const double e = IBV * limexp((vr - Rs * (x) - BV) / Nz, 60.0);
        const double f = x - e + off;
        const double df = 1.0 + e * Rs / Nz;
        const double dx = f / df;
        x -= dx;
        if (std::abs(dx) <= 1e-15 + 1e-12 * std::abs(x)) break;
      }
      ir = x;
      const double e = IBV * limexp((vr - Rs * ir - BV) / Nz, 60.0);
      gr = (e / Nz) / (1.0 + e * Rs / Nz); // d ir / d vr
    }
    i = iF - ir;
    g = gF + gr;
  }
};

// ---------------------------------------------------------------------------
// Small-signal silicon diode with series resistance (1N457/1N4148 class).
// Parameters: standard 1N4148 SPICE model (Is, N, Rs). Used in the 259
// timbre limiter bridge, whose diode type is not marked on B2590-3A.
struct DiodeLaw
{
  double Is = 2.52e-9, N = 1.752, Rs = 0.568;
  void eval(double v, double& i, double& g) const
  {
    // i = Is*(exp((v - Rs i)/(N Vt)) - 1), scalar Newton
    const double nvt = N * kVt;
    if (v < 0.3)
    {
      // below 0.3 V: i < 2 uA, Rs*i < 1.2 uV << N*Vt: series drop negligible
      // (relative error < 3e-5), closed form
      const double e = std::exp(v / nvt);
      i = Is * (e - 1.0);
      g = Is * e / nvt;
      return;
    }
    double x = 0.0;
    if (v > 0.3) x = std::max(0.0, (v - 0.6) / Rs);
    for (int it = 0; it < 80; ++it)
    {
      const double arg = (v - Rs * x) / nvt;
      const double e = limexp(arg, 60.0);
      const double f = x - Is * (e - 1.0);
      const double df = 1.0 + Is * dlimexp(arg, 60.0) * Rs / nvt;
      const double dx = f / df;
      x -= dx;
      if (std::abs(dx) <= 1e-18 + 1e-12 * std::abs(x)) break;
    }
    i = x;
    const double gd = Is * dlimexp((v - Rs * x) / nvt, 60.0) / nvt;
    g = gd / (1.0 + gd * Rs);
  }
};

// ---------------------------------------------------------------------------
// Static op-amp: finite open-loop gain, saturating internal node, output
// resistance. TL082 (TI datasheet): Aol 200 V/mV, VOM +-13.5 V at 10k and
// +-12 V at 2k on +-15 V -> Vsat 13.93 V, Rout 320 ohm (fitted to those two
// datasheet points). CA3160 (Intersil FN976): Aol 320 kV/V, CMOS output to
// within 10 mV of the rails on +-6 V, Rout 250 ohm (VOM+ 13.3 V at 2k, 15 V).
struct OpAmpStatic
{
  double A = 2e5, Vsat = 13.93, Rout = 320.0;
  double vi(double vd) const { return Vsat * std::tanh(A * vd / Vsat); }
  double dvi(double vd) const
  {
    const double t = std::tanh(A * vd / Vsat);
    return A * (1.0 - t * t);
  }
};
inline OpAmpStatic tl082Static() { return {2e5, 13.93, 320.0}; }
inline OpAmpStatic ca3160Static() { return {3.2e5, 6.0, 250.0}; }

// Closed-loop output swing of a TL082 stage: linear up to the rails, then a
// smooth but steep limit (the open-loop gain keeps the stage linear almost up
// to VOM). x is the ideal output voltage.
inline double tl082Swing(double x, double vsat = 13.5)
{
  const double r = x / vsat;
  return vsat * r / std::pow(1.0 + std::pow(std::abs(r), 8.0), 1.0 / 8.0);
}

// ---------------------------------------------------------------------------
// Dynamic op-amp macromodel: transconductance into a Miller node.
//   dw/dt = SR*tanh(wt*vd/SR) - (wt/A)*w,   |w| <= Vrail,   vo = w (Rout apart)
// small signal: GBW = wt/2pi, DC gain A; large signal: slew rate SR.
struct OpAmpDynParams
{
  double fT, SR, A, Vrail, Rout;
};
// CA3160 on +-6 V with the 47 pF supplementary compensation of the 259 folding
// cells (B2590-3A). Intersil FN976 gives fT 4 MHz / SR 10 V/us with the
// internal network (described as ~30 pF + 2k). Adding 47 pF in parallel scales
// both by ~30/77: fT ~1.6 MHz, SR ~3.9 V/us. ESTIMATE, see docs/03.
inline OpAmpDynParams ca3160Dyn() { return {1.6e6, 3.9e6, 3.2e5, 6.0, 250.0}; }
inline OpAmpDynParams tl082Dyn() { return {3.0e6, 13e6, 2e5, 13.93, 320.0}; }

// ---------------------------------------------------------------------------
// Deterministic RNG for component tolerances (per voice / per unit).
struct Rng
{
  uint64_t s;
  explicit Rng(uint64_t seed = 0x9E3779B97F4A7C15ull) : s(seed ? seed : 1) {}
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
    double u1 = std::max(1e-300, uniform()), u2 = uniform();
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(kTwoPi * u2);
  }
  // multiplicative tolerance: resistor of tolerance `tol` (uniform +-tol)
  double tol(double t) { return 1.0 + t * (2.0 * uniform() - 1.0); }
};

} // namespace boucla
