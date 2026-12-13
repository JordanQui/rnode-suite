// Buchla 266 Source of Uncertainty.
//
// Source drawings: the 266C 5U v1.1 schematics (Noise & FRV, QRV, SRV,
// S&H, Integrator) as annotated by D. Brown (2013). The black/grey values
// are the circuit; the red changes (5 V ranges, CMOS clamps, SRV binary
// weights, narrower S&H pulse, integrator DC path) are NOT applied. Traced
// topology, every value and every assumption: docs/07-analyse-266.md.
//
// Rates: the noise network runs on the MM5837's own clock grid (exact
// discretisation of the linear network, the noise being piecewise constant
// between clock edges) and is read at any output rate by exact-derivative
// Hermite interpolation; everything else (FRV, QRV, SRV, S&H, integrator)
// runs at the host rate: their bandwidths are below 100 Hz except the
// switching edges, which are located inside the host sample where it
// matters (556 astable, sample pulse).
#pragma once

#include "Components.h"
#include "Vactrol.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace boucla
{

// ---------------------------------------------------------------------------
// Dense helpers (small fixed sizes, setup or rare events only)

// Gaussian elimination with partial pivoting, row-major a[n*n], b[n] -> x in b.
inline bool solveDense(double* a, double* b, int n)
{
  for (int c = 0; c < n; ++c)
  {
    int p = c;
    for (int r = c + 1; r < n; ++r)
      if (std::abs(a[r * n + c]) > std::abs(a[p * n + c])) p = r;
    if (std::abs(a[p * n + c]) < 1e-300) return false;
    if (p != c)
    {
      for (int k = 0; k < n; ++k) std::swap(a[c * n + k], a[p * n + k]);
      std::swap(b[c], b[p]);
    }
    for (int r = c + 1; r < n; ++r)
    {
      const double f = a[r * n + c] / a[c * n + c];
      if (f == 0.0) continue;
      for (int k = c; k < n; ++k) a[r * n + k] -= f * a[c * n + k];
      b[r] -= f * b[c];
    }
  }
  for (int r = n - 1; r >= 0; --r)
  {
    double s = b[r];
    for (int k = r + 1; k < n; ++k) s -= a[r * n + k] * b[k];
    b[r] = s / a[r * n + r];
  }
  return true;
}

// Matrix exponential of an n x n matrix (row-major), scaling and squaring
// with a Taylor series (the scaled norm is <= 1/4, 24 terms: below 1e-30).
inline void expmDense(const double* m, double* e, int n)
{
  double norm = 0.0;
  for (int r = 0; r < n; ++r)
  {
    double s = 0.0;
    for (int c = 0; c < n; ++c) s += std::abs(m[r * n + c]);
    norm = std::max(norm, s);
  }
  int sq = 0;
  while (norm > 0.25)
  {
    norm *= 0.5;
    ++sq;
  }
  const double scale = std::ldexp(1.0, -sq);
  double term[32 * 32], tmp[32 * 32];
  for (int i = 0; i < n * n; ++i)
  {
    e[i] = 0.0;
    term[i] = 0.0;
  }
  for (int i = 0; i < n; ++i) e[i * n + i] = term[i * n + i] = 1.0;
  for (int k = 1; k <= 24; ++k)
  {
    for (int r = 0; r < n; ++r)
      for (int c = 0; c < n; ++c)
      {
        double s = 0.0;
        for (int j = 0; j < n; ++j) s += term[r * n + j] * m[j * n + c];
        tmp[r * n + c] = s * scale / k;
      }
    for (int i = 0; i < n * n; ++i)
    {
      term[i] = tmp[i];
      e[i] += tmp[i];
    }
  }
  for (int s = 0; s < sq; ++s)
  {
    for (int r = 0; r < n; ++r)
      for (int c = 0; c < n; ++c)
      {
        double v = 0.0;
        for (int j = 0; j < n; ++j) v += e[r * n + j] * e[j * n + c];
        tmp[r * n + c] = v;
      }
    for (int i = 0; i < n * n; ++i) e[i] = tmp[i];
  }
}

// Inverse of the LED law: forward voltage for a current (closed form).
inline double ledVoltage(const LedLaw& l, double i)
{
  if (i <= 0.0) return 0.0;
  const double y = i / l.Is + softplus(-l.Vt / l.Vs);
  return l.Vt + l.Vs * std::log(std::expm1(y));
}

// Inverse of the diode law: forward voltage for a current (closed form).
inline double diodeVoltage(const DiodeLaw& d, double i)
{
  if (i <= 0.0) return 0.0;
  return d.N * kVt * std::log1p(i / d.Is) + d.Rs * i;
}

// Output through a series diode into a resistive load to ground:
// Vj + vd(Vj / Rl) = vs, solved for Vj (0 when vs <= 0).
inline double diodeToLoad(const DiodeLaw& d, double vs, double Rl, double Rsrc = 0.0)
{
  if (vs <= 0.0) return 0.0;
  double lo = 0.0, hi = vs;
  double v = std::max(0.0, vs - 0.55);
  for (int it = 0; it < 60; ++it)
  {
    const double i = v / Rl;
    const double f = v + i * Rsrc + diodeVoltage(d, i) - vs;
    if (f > 0.0)
      hi = v;
    else
      lo = v;
    const double df = 1.0 + Rsrc / Rl + (d.N * kVt / (d.Is + i) + d.Rs) / Rl;
    double nv = v - f / df;
    if (nv <= lo || nv >= hi) nv = 0.5 * (lo + hi);
    if (std::abs(nv - v) < 1e-12) return nv;
    v = nv;
  }
  return v;
}

// RC4136 (TI datasheet): VOM +-14 V typ at RL 10 k on +-15 V, SR 1.7 V/us.
constexpr double kRc4136Swing = 14.0;
// CD4016B on 15 V: ron 280 ohm typ. (TI product data).
constexpr double kCd4016Ron = 280.0;
// CD40xxB output resistance on 10 V: 0.5 V at 2.6 mA sink (TI datasheet
// IOL min) -> <= 190 ohm.
constexpr double kCmosRout10 = 190.0;

// ---------------------------------------------------------------------------
// Noise source: MM5837 + spectral network (IC1A..C) + noisy triangle (IC1D,
// IC3C, IC3D).
//
// MM5837: 17-bit LFSR, feedback = stage 14 xor stage 17 (MAME, from a chip
// reverse-engineering), internal clock 198.8 kHz and output 4.0 / 13.5 V on a
// 15 V supply (measurements by Couriersud, 2020, quoted in the MAME source).
// Both vary from chip to chip: fclk is a parameter.
class Noise266
{
public:
  // network (drawing)
  double C22 = 1e-6, R69 = 39e3, C24 = 2e-9, R76 = 10e3, R70 = 4.7e3, R73 = 12e3, C26 = 100e-12, C20 = 10e-9;
  double C27 = 1e-6, R83 = 27e3, R74 = 470e3, C25 = 10e-9;
  double R67 = 220e3, R75 = 470e3, R84 = 100e3, C28 = 22e-9, R68 = 47e3, C21 = 470e-12, C23 = 220e-12, R78 = 180e3;
  // noisy triangle
  double gain1D = 1.0 + 100e3 / 10e3; // IC1D: R77 / R85
  double R72 = 150e3, R80 = 120e3, C19 = 47e-9, R81 = 10e3, R86 = 33e3;
  double vth3D = 15.0 * 10e3 / (33e3 + 10e3); // R88 33K / R91 10K
  double vsat = kRc4136Swing, slew = 1.7e6;
  // MM5837
  double fclk = 198.8e3, vLo = 4.0, vHi = 13.5;

  static constexpr int N = 9; // states: vC22, a, vC20, d(=white), vC27, g(=brown), q, vC21, f(=pink)

  void setup(Rng* rng)
  {
    if (rng)
    {
      // 5 % film capacitors, 1 % resistors (BOM class), electrolytics 20 %
      C24 *= rng->tol(0.05);
      C20 *= rng->tol(0.05);
      C26 *= rng->tol(0.05);
      C25 *= rng->tol(0.05);
      C28 *= rng->tol(0.05);
      C19 *= rng->tol(0.05);
      C22 *= rng->tol(0.2);
      C27 *= rng->tol(0.2);
      seed = uint32_t(rng->next() & 0x1ffff) | 1u;
    }
    buildModel();
    reset();
  }

  void reset()
  {
    sr = seed;
    for (double& v : x0) v = 0.0;
    for (double& v : x1) v = 0.0;
    // C22 at the mean chip output (its DC operating point), the rest at 0
    x0[0] = x1[0] = 0.5 * (vLo + vHi);
    u = level(clockLfsr());
    stepNetwork();
    pos = 0.0;
    tri0 = tri1 = 0.5 * (triLo() + triHi());
    sq = -vsat;
    sqTarget = -vsat;
  }

  // Continuous-time model: x' = A x + B u (for the validation tools)
  void continuous(double (&A)[N][N], double (&B)[N]) const
  {
    for (int j = 0; j < N; ++j)
    {
      double e[N] = {}, d[N];
      e[j] = 1.0;
      deriv(e, 0.0, d);
      for (int i = 0; i < N; ++i) A[i][j] = d[i];
    }
    double z[N] = {};
    deriv(z, 1.0, B);
  }

  // Advance the output time by dt (any rate). Outputs are then read with
  // white() / pink() / brown() / triangle().
  void advance(double dt)
  {
    pos += dt * fclk;
    while (pos >= 1.0)
    {
      pos -= 1.0;
      clockStep();
    }
    // exact-derivative cubic Hermite on [t_n, t_n+1]
    const double t = pos, t2 = t * t, t3 = t2 * t;
    const double h00 = 2 * t3 - 3 * t2 + 1, h10 = t3 - 2 * t2 + t, h01 = -2 * t3 + 3 * t2, h11 = t3 - t2;
    const int idx[3] = {3, 8, 5};
    for (int k = 0; k < 3; ++k)
    {
      const int i = idx[k];
      double d0 = B_[i] * u, d1 = B_[i] * u;
      for (int j = 0; j < N; ++j)
      {
        d0 += A_[i][j] * x0[j];
        d1 += A_[i][j] * x1[j];
      }
      out[k] = h00 * x0[i] + h10 * d0 * hc + h01 * x1[i] + h11 * d1 * hc;
    }
    triOut = tri0 + (tri1 - tri0) * t;
  }

  double white() const { return out[0]; } // "+3 dB/octave" jack (IC1A)
  double pink() const { return out[1]; }  // "flat" jack (IC1C)
  double brown() const { return out[2]; } // "-3 dB/octave" jack (IC1B)
  double triangle() const { return triOut; }
  double triLo() const { return vth3D * (1.0 + R81 / R86) - vsat * R81 / R86; }
  double triHi() const { return vth3D * (1.0 + R81 / R86) + vsat * R81 / R86; }
  double clockPeriod() const { return hc; }
  // raw clock-grid access (validation)
  void clockStep()
  {
    for (int i = 0; i < N; ++i) x0[i] = x1[i];
    u = level(clockLfsr());
    stepNetwork();
    stepTriangle();
  }
  double state(int i) const { return x1[i]; }
  void setInput(int bit) { forced = bit; }
  void setState(const double* x)
  {
    for (int i = 0; i < N; ++i) x0[i] = x1[i] = x[i];
  }
  void setTriangle(double t, double s)
  {
    tri0 = tri1 = t;
    sq = sqTarget = s;
  }

private:
  void deriv(const double* x, double uin, double* d) const
  {
    const double a = x[1], d26 = x[3], g = x[5], q = x[6], f = x[8];
    const double p = uin - x[0];
    const double i69 = (p - a) / R69;
    const double b = x[2] + d26;
    const double i70 = (a - b) / R70;
    const double c = d26; // IC1A follower
    const double e = c - x[4];
    const double m = x[7] + f;
    d[0] = i69 / C22;
    d[1] = (i69 - a / R76 - i70) / C24;
    d[2] = (i70 - x[2] / R73) / C20;
    d[3] = (x[2] / R73) / C26;
    d[4] = (e / R83 + (e - g) / R74) / C27;
    d[5] = -e / (R83 * C25);
    d[6] = (g - q) / (R84 * C28);
    d[7] = -m / (R68 * C21);
    d[8] = -(c / R67 + g / R75 + (g - q) / R84 + f / R78 + m / R68) / C23;
  }

  void buildModel()
  {
    hc = 1.0 / fclk;
    double A[N][N], B[N];
    continuous(A, B);
    for (int i = 0; i < N; ++i)
    {
      B_[i] = B[i];
      for (int j = 0; j < N; ++j) A_[i][j] = A[i][j];
    }
    // augmented exponential: [[A, B], [0, 0]] * hc -> [[Phi, Gamma], [0, 1]]
    constexpr int M = N + 1;
    double m[M * M] = {}, e[M * M];
    for (int i = 0; i < N; ++i)
    {
      for (int j = 0; j < N; ++j) m[i * M + j] = A[i][j] * hc;
      m[i * M + N] = B[i] * hc;
    }
    expmDense(m, e, M);
    for (int i = 0; i < N; ++i)
    {
      for (int j = 0; j < N; ++j) Phi[i][j] = e[i * M + j];
      Gam[i] = e[i * M + N];
    }
  }

  int clockLfsr()
  {
    if (forced >= 0) return forced;
    const uint32_t t14 = (sr >> 13) & 1u, t17 = (sr >> 16) & 1u, z = sr == 0 ? 1u : 0u;
    sr = ((sr << 1) | (t14 ^ t17 ^ z)) & 0x1ffffu;
    return int((sr >> 16) & 1u);
  }
  double level(int bit) const { return bit ? vHi : vLo; }

  void stepNetwork()
  {
    double n[N];
    for (int i = 0; i < N; ++i)
    {
      double s = Gam[i] * u;
      for (int j = 0; j < N; ++j) s += Phi[i][j] * x0[j];
      n[i] = s;
    }
    for (int i = 0; i < N; ++i) x1[i] = n[i];
  }

  // IC1D (x11 of the brown output) and the IC3C integrator / IC3D Schmitt
  // trigger, on the clock grid. The comparator output slews at SR; its
  // switching instant is located inside the clock period.
  void stepTriangle()
  {
    tri0 = tri1;
    const double gA = x0[5], gB = x1[5];
    const double v1 = tl082Swing(gain1D * 0.5 * (gA + gB), vsat);
    // comparator output over the period (slew-limited ramp toward target)
    const double sq0 = sq;
    const double maxStep = slew * hc;
    double sq1 = sq0 + std::clamp(sqTarget - sq0, -maxStep, maxStep);
    const double sqAvg = 0.5 * (sq0 + sq1); // exact for a ramp not reaching the target mid-period; error < SR*hc/8
    double t1 = tri0 - (v1 / R72 + sqAvg / R80) / C19 * hc;
    t1 = std::clamp(t1, -vsat, vsat);
    // Schmitt decision at the end of the period: IN+ = R81/R86 mix of the
    // triangle and the comparator output, IN- = R88/R91 divider
    const double mNode = (t1 / R81 + sq1 / R86) / (1.0 / R81 + 1.0 / R86);
    sqTarget = mNode > vth3D ? vsat : -vsat;
    sq = sq1;
    tri1 = t1;
  }

  double A_[N][N] = {}, B_[N] = {}, Phi[N][N] = {}, Gam[N] = {};
  double x0[N] = {}, x1[N] = {};
  double u = 0.0, hc = 1.0 / 198.8e3, pos = 0.0;
  double out[3] = {};
  double tri0 = 0.0, tri1 = 0.0, triOut = 0.0, sq = 0.0, sqTarget = 0.0;
  uint32_t sr = 0x1ffff, seed = 0x1ffff;
  int forced = -1;
};

// ---------------------------------------------------------------------------
// Fluctuating random voltage (one of two identical channels).
//   Control: rate pot (R93 150K) + CV (R90 100K) into IC4C, which forces the
//   LED string V1 + V2 (+ R94 1K) to carry the current of R95 3K3 (feedback
//   R92 33K from that node), the 3.9 V zener Z1 clamping the node.
//   Clock: NE556 astable, Ra = V1 cell || R97 10M, Rb = R100 4K7, C52 2.2 uF.
//   Sample: output rise -> C33 910 pF / R111 1M spike -> CD4016 on while the
//   spike exceeds its control threshold -> C36 1 uF charges from the noisy
//   triangle through Ron + R102 100R. IC4D: x(1 + R101/R109) = x1.33.
//   Smoothing: Sallen-Key, R = V2 cells || 10M (R98, R99), C31 + C32 10 uF in
//   series (R106 22M from their junction to ground) bootstrapped from the
//   LF356 input, C37 1 uF to ground; LF356 gain 1 + R103/R105 = 1.001; D6
//   1N457 to the jack (R108 100K).
class Frv266
{
public:
  double R90 = 100e3, R93 = 150e3, R92 = 33e3, R94 = 1e3, R95 = 3.3e3;
  double R97 = 10e6, R100 = 4.7e3, C52 = 2.2e-6;
  double C33 = 910e-12, R111 = 1e6, Ron = kCd4016Ron, R102 = 100.0, C36 = 1e-6;
  double gainBuf = 1.0 + 33e3 / 100e3;
  double R98 = 10e6, R99 = 10e6, C31 = 10e-6, C32 = 10e-6, R106 = 22e6, C37 = 1e-6;
  double gainOut = 1.0 + 10.0 / 10e3, R108 = 100e3;
  double vcc = 15.0, vOH = 13.3;      // NE556 VOH typ. at VCC 15 V (datasheet)
  double vCtlTh = 7.5;                // CD4016 control threshold: VDD/2 (assumption, docs/07)
  double vsat = kRc4136Swing, lf356Swing = 13.0;
  LedLaw led;
  ZenerLaw zener; // 1N5228B
  DiodeLaw diode; // 1N457 (1N4148-class parameters)

  void setup(Rng* rng)
  {
    v1.setup(PhotocellParams{}, rng);
    v2.setup(PhotocellParams{}, rng);
    if (rng)
    {
      C52 *= rng->tol(0.2);
      C36 *= rng->tol(0.2);
      C31 *= rng->tol(0.2);
      C32 *= rng->tol(0.2);
      C37 *= rng->tol(0.2);
      C33 *= rng->tol(0.05);
      phase0 = rng->uniform();
    }
    reset();
  }

  void reset()
  {
    v1.reset();
    v2.reset();
    vc = vcc / 3.0 + phase0 * vcc / 3.0; // C52 somewhere in its cycle
    charging = true;
    sinceRise = 1.0;
    vs = 5.0;
    s31 = s32 = 0.0;
    s37 = 0.0;
    jack = 0.0;
    iLed = 0.0;
    clocks = 0;
  }

  // LED string current for a pot voltage (0..15 V) and a CV (V).
  double ledCurrent(double vpot, double vcv) const
  {
    const double xt = -R92 * (vpot / R93 + vcv / R90); // virtual-ground target of the R95 node
    if (xt >= 0.0) return 0.0;
    auto iOf = [&](double x) {
      double iz, gz;
      zener.eval(x, iz, gz); // anode = node, cathode = ground
      return -x / R95 - iz;
    };
    const double it = iOf(xt);
    const double vo = xt - 2.0 * ledVoltage(led, it) - it * R94;
    if (vo >= -vsat) return std::max(it, 0.0);
    // op-amp at its negative swing: find the node voltage (monotonic)
    double lo = xt, hi = 0.0;
    for (int k = 0; k < 80; ++k)
    {
      const double x = 0.5 * (lo + hi);
      const double i = iOf(x);
      const double g = x - 2.0 * ledVoltage(led, i) - i * R94 + vsat;
      if (g < 0.0)
        lo = x;
      else
        hi = x;
    }
    return std::max(iOf(0.5 * (lo + hi)), 0.0);
  }

  // One host sample. tri: noisy triangle (V) over this sample.
  double step(double vpot, double vcv, double tri, double dt)
  {
    iLed = ledCurrent(vpot, vcv);
    v1.step(iLed, dt);
    v2.step(iLed, dt);
    const double ra = 1.0 / (1.0 / v1.r1() + 1.0 / R97);
    // --- NE556 astable, exact exponentials with event location ------------
    double t = 0.0;
    double onTime = 0.0; // time the sampling switch is on in this sample
    const double tauC = (ra + R100) * C52, tauD = R100 * C52;
    const double tauSpike = R111 * C33, tOn = tauSpike * std::log(vOH / vCtlTh);
    auto addOn = [&](double from, double to) {
      // switch on during [sinceRise .. tOn] relative to the last rise
      onTime += std::max(0.0, std::min(to, tOn) - std::max(from, 0.0));
    };
    while (t < dt)
    {
      const double left = dt - t;
      if (charging)
      {
        const double target = vcc, th = 2.0 / 3.0 * vcc;
        const double tHit = vc < th ? tauC * std::log((target - vc) / (target - th)) : 0.0;
        if (tHit >= left)
        {
          addOn(sinceRise, sinceRise + left);
          vc = target - (target - vc) * std::exp(-left / tauC);
          sinceRise += left;
          t = dt;
        }
        else
        {
          addOn(sinceRise, sinceRise + tHit);
          vc = th;
          sinceRise += tHit;
          t += tHit;
          charging = false;
        }
      }
      else
      {
        const double th = vcc / 3.0;
        const double tHit = vc > th ? tauD * std::log(vc / th) : 0.0;
        if (tHit >= left)
        {
          addOn(sinceRise, sinceRise + left);
          vc *= std::exp(-left / tauD);
          sinceRise += left;
          t = dt;
        }
        else
        {
          addOn(sinceRise, sinceRise + tHit);
          vc = th;
          t += tHit;
          charging = true;
          sinceRise = 0.0; // output rises: new spike
          ++clocks;
        }
      }
    }
    // --- sample onto C36 -------------------------------------------------
    if (onTime > 0.0) vs += (tri - vs) * (1.0 - std::exp(-onTime / ((Ron + R102) * C36)));
    const double u = tl082Swing(gainBuf * vs, vsat);
    const double ga = 1.0 / v2.r1() + 1.0 / R98, gb = 1.0 / v2.r2() + 1.0 / R99;
    filterStep(u, ga, gb, dt);
    const double amp = std::clamp(gainOut * s37, -lf356Swing, lf356Swing);
    jack = diodeToLoad(diode, amp, R108);
    return jack;
  }

  // Sallen-Key smoothing filter, one trapezoidal step with the cell
  // conductances ga, gb of this sample; returns the LF356 output
  double filterStep(double u, double ga, double gb, double dt)
  {
    // --- Sallen-Key, trapezoidal (3 states, conductances of this sample) --
    const double gq = 1.0 / R106;
    // states s31 = P - Q, s32 = Q - R, s37 = R ; P = s31 + s32 + s37, Q = s32 + s37
    // C31 s31' = ga (u - P) - gb (P - R) ; C32 s32' = C31 s31' - gq Q ;
    // C37 s37' = gb (P - R) + C32 s32' (current through C32 enters R).
    auto f = [&](const double* s, double* d) {
      const double R = s[2], Q = s[1] + R, P = s[0] + Q;
      const double i31 = ga * (u - P) - gb * (P - R);
      d[0] = i31 / C31;
      d[1] = (i31 - gq * Q) / C32;
      d[2] = (gb * (P - R) + C32 * d[1]) / C37;
    };
    double s[3] = {s31, s32, s37}, d0[3];
    f(s, d0);
    // linear system: (I - dt/2 J) s1 = s + dt/2 (d0 + c), J constant in this sample
    double J[9], cvec[3];
    {
      double z[3] = {0, 0, 0}, dz[3];
      f(z, dz); // affine part (u terms)
      for (int k = 0; k < 3; ++k) cvec[k] = dz[k];
      for (int j = 0; j < 3; ++j)
      {
        double e[3] = {0, 0, 0}, de[3];
        e[j] = 1.0;
        f(e, de);
        for (int i = 0; i < 3; ++i) J[i * 3 + j] = de[i] - dz[i];
      }
    }
    double M[9], rhs[3];
    for (int i = 0; i < 3; ++i)
    {
      for (int j = 0; j < 3; ++j) M[i * 3 + j] = (i == j ? 1.0 : 0.0) - 0.5 * dt * J[i * 3 + j];
      rhs[i] = s[i] + 0.5 * dt * (d0[i] + cvec[i]);
    }
    solveDense(M, rhs, 3);
    s31 = rhs[0];
    s32 = rhs[1];
    s37 = rhs[2];
    return gainOut * s37;
  }

  double output() const { return jack; }
  double ledNow() const { return iLed; }
  double sampled() const { return vs; }
  long clockCount() const { return clocks; }
  const Vactrol& vactrol1() const { return v1; }
  const Vactrol& vactrol2() const { return v2; }

private:
  Vactrol v1, v2;
  double vc = 5.0, sinceRise = 1.0, vs = 0.0, s31 = 0.0, s32 = 0.0, s37 = 0.0, jack = 0.0, iLed = 0.0;
  double phase0 = 0.5;
  bool charging = true;
  long clocks = 0;
};

// ---------------------------------------------------------------------------
// Pulse-input comparator used by QRV and SRV (identical networks):
// IN- = input * R53/(R52+R53) (QRV: 47K/150K), IN+ = R43 120K / R48 15K
// divider of +15 V with R40 2M2 positive feedback. Output low while the input
// is above the threshold.
struct PulseComparator
{
  double Rin = 47e3, Rgnd = 150e3, Rtop = 120e3, Rbot = 15e3, Rfb = 2.2e6, vsat = kRc4136Swing;
  bool high = true;
  bool step(double vin)
  {
    const double vn = vin * Rgnd / (Rin + Rgnd);
    const double vo = high ? vsat : -vsat;
    const double vp = (15.0 / Rtop + vo / Rfb) / (1.0 / Rtop + 1.0 / Rbot + 1.0 / Rfb);
    high = vp > vn;
    return high;
  }
};

// ---------------------------------------------------------------------------
// Quantized random voltages. CD4006 (18 stages) wired as a 17-bit LFSR:
// D4 <- (D1+4 xor D4+5), D3 <- D4+5, D2 <- D3+4, D1 <- D2+4; it shifts on
// the falling edge of its clock, i.e. on the rising edge of the input pulse.
// Taps to the ladders, counted from D4 (stage 1): L1 = D1+4 (s17),
// L2 = D2+5 (s14), L3 = D2+4 (s13), L4 = D3+4 (s9), L5 = D4+5 (s5),
// L6 = D4+4 (s4). Quantization control IC10D (-R59/R54, -R59/R57) against
// the R10..R46 threshold ladder (IC13A-D, IC10C) enables the CD4016 pairs.
class Qrv266
{
public:
  double R54 = 150e3, R57 = 100e3, R59 = 60.1e3;
  double Rth[6] = {680.0, 10e3, 10e3, 10e3, 10e3, 68.1e3}; // R10 R17 R25 R31 R38 R46 (0 V -> -15 V)
  // 2^n ladder: R11 (L1 always), R18 (L2), R26 (L3), R33 (L4), R39 (L5), R47 (L6)
  double R2n[6] = {24.9e3, 49.9e3, 100e3, 200e3, 402e3, 820e3};
  // n+1 ladder: R16 (L1), R21 (L2), R28 (L3), R35 (L4), R41 (L5), R49 (L6 always)
  double Rn1[6] = {100e3, 100e3, 100e3, 100e3, 100e3, 100e3};
  double vdd = 10.0;
  PulseComparator cmp;

  void setup(Rng* rng)
  {
    if (rng)
    {
      for (double& r : R2n) r *= rng->tol(0.01);
      for (double& r : Rn1) r *= rng->tol(0.01);
      init = uint32_t(rng->next() & 0x3ffffu);
    }
    reset();
  }
  void reset()
  {
    reg = init ? init : 0x3ffffu; // power-on set circuit (IC9A/IC10B) guarantees ones
    cmp.high = true;
    enabled = -1;
    update(0);
  }

  // thresholds of the quantization comparators (V)
  double threshold(int k) const
  {
    double tot = 0.0;
    for (double r : Rth) tot += r;
    double acc = 0.0;
    for (int j = 0; j <= k; ++j) acc += Rth[j];
    return -15.0 * acc / tot;
  }

  // pulse: input jack (V); vpot 0..15 V; vcv (V)
  void step(double pulse, double vpot, double vcv)
  {
    const bool before = cmp.high;
    const bool now = cmp.step(pulse);
    if (before && !now) shift(); // CD4006: falling clock edge
    const double vq = std::clamp(-R59 * (vpot / R54 + vcv / R57), -kRc4136Swing, kRc4136Swing);
    int n = 0;
    for (int k = 0; k < 5; ++k)
      if (threshold(k) > vq) n = k + 1;
    if (n != enabled || dirty) update(n);
  }

  int bits() const { return enabled + 1; }
  double out2n() const { return v2n; }
  double outN1() const { return vn1; }
  uint32_t registerState() const { return reg; }
  bool stage(int s) const { return (reg >> (s - 1)) & 1u; } // s = 1..18 from D4

  void shift()
  {
    const uint32_t fb = (stage(17) ? 1u : 0u) ^ (stage(5) ? 1u : 0u);
    reg = ((reg << 1) | fb) & 0x3ffffu;
    dirty = true;
  }

private:
  // ladders: six CMOS outputs (Rout) feeding two floating summing nodes
  // through the enabled switches: exact linear solve (8 unknowns)
  void update(int n)
  {
    enabled = n;
    dirty = false;
    static const int tapStage[6] = {17, 14, 13, 9, 5, 4};
    // which ladder resistors are connected: 2^n: L1 always, L(k+2) by comparator k
    bool on2n[6], onN1[6];
    for (int l = 0; l < 6; ++l)
    {
      on2n[l] = l == 0 || l - 1 < n;
      onN1[l] = l == 5 || l < n;
    }
    constexpr int M = 8; // 6 line nodes, node 2^n, node n+1
    double a[M * M] = {}, b[M] = {};
    const double gout = 1.0 / kCmosRout10;
    for (int l = 0; l < 6; ++l)
    {
      const double vsrc = stage(tapStage[l]) ? vdd : 0.0;
      a[l * M + l] += gout;
      b[l] += gout * vsrc;
      if (on2n[l]) stamp(a, M, l, 6, 1.0 / (R2n[l] + (l == 0 ? 0.0 : kCd4016Ron)));
      if (onN1[l]) stamp(a, M, l, 7, 1.0 / (Rn1[l] + (l == 5 ? 0.0 : kCd4016Ron)));
    }
    solveDense(a, b, M);
    v2n = b[6];
    vn1 = b[7];
  }
  static void stamp(double* a, int M, int i, int j, double g)
  {
    a[i * M + i] += g;
    a[j * M + j] += g;
    a[i * M + j] -= g;
    a[j * M + i] -= g;
  }

  uint32_t reg = 0x3ffff, init = 0;
  int enabled = -1;
  bool dirty = true;
  double v2n = 0.0, vn1 = 0.0;
};

// ---------------------------------------------------------------------------
// Stored random voltages. Two CD4015 (16 stages) as a 15-bit LFSR:
// stage 1 <- stage 1 xor stage 15 (IC9A); shifts on the rising clock edge,
// i.e. on the falling edge of the input pulse (comparator IC10A inverts,
// IC9B buffers: its pin 6 grounded in the original).
//   SRV1 ("even distribution"): stages 1..8 through R84..R91 into the
//     floating IN+ node of IC10D, read through the matched D4/D5 pair.
//   SRV2 ("probability"): stages 1..15 through R69..R83 into the virtual
//     ground of IC13A, with the probability control (IC13D x11) and
//     -15 V / R116; IC13B dead-zone inverter (R107 15K, diode bridge
//     D8..D11 biased by R119 / R124 47K, R125 15K); IC13C sums
//     -R113 (V13B/R106 + V13A/R103 - 15/R112): the result folds at 0 and
//     10 V. D6 / D7 (1N457) to the jack (R102 100K) and to R113.
class Srv266
{
public:
  double R105 = 150e3, R109 = 100e3, R115 = 10e3, gainP = 1.0 + 100e3 / 10e3;
  double R110 = 18e3, R114 = 18e3, R116 = 18e3;
  double R107 = 15e3, R125 = 15e3, R119 = 47e3, R124 = 47e3;
  double R103 = 30e3, R106 = 15e3, R112 = 100e3, R113 = 33e3, R102 = 100e3;
  double Rs1[8] = {100e3, 200e3, 820e3, 390e3, 1.5e6, 47e3, 3.3e6, 24e3}; // R84..R91, stages 1..8
  double Rs2[15] = {120e3, 130e3, 120e3, 180e3, 120e3, 180e3, 200e3, 150e3,
                    200e3, 130e3, 200e3, 130e3, 180e3, 150e3, 150e3}; // R69..R83, stages 1..15
  double vdd = 10.0, vsat = kRc4136Swing;
  PulseComparator cmp{47e3, 150e3, 120e3, 15e3, 2.2e6, kRc4136Swing}; // R66 R68 R60 R64 R59
  DiodeLaw diode;

  void setup(Rng* rng)
  {
    if (rng)
    {
      for (double& r : Rs1) r *= rng->tol(0.05);
      for (double& r : Rs2) r *= rng->tol(0.05);
      init = uint32_t(rng->next() & 0xffffu);
    }
    reset();
  }
  void reset()
  {
    reg = init | 1u; // IC10B power-on circuit forces a 1 into stage 1
    cmp.high = true;
    solveLadders();
    lastP = 1e9;
  }

  void step(double pulse, double vpot, double vcv)
  {
    const bool before = cmp.high;
    const bool now = cmp.step(pulse);
    if (!before && now) shift(); // CD4015: rising clock edge
    const double vp = (vpot / R105 + vcv / R109) / (1.0 / R105 + 1.0 / R109 + 1.0 / R115);
    if (vp != lastP || dirty)
    {
      lastP = vp;
      dirty = false;
      vOut2 = srv2(vp);
    }
  }

  // SRV2 transfer for a probability-node voltage (V at IC13D IN+) and the
  // present ladder current
  double srv2(double vp)
  {
    const double v13d = tl082Swing(gainP * vp, vsat);
    const double v13a = tl082Swing(15.0 * R114 / R116 - R114 * ibus - v13d * R114 / R110, vsat);
    return fold(v13a);
  }
  // IC13B + IC13C + output diodes, for an IC13A output voltage
  double fold(double v13a)
  {
    v13b = bridgeStage(v13a);
    const double vfb = std::clamp(-R113 * (v13b / R106 + v13a / R103 - 15.0 / R112), -vsat, vsat);
    if (vfb <= 0.0) return 0.0;
    const double h = vfb + diodeVoltage(diode, vfb / R113);
    return diodeToLoad(diode, h, R102);
  }

  double out1() const { return v1; }
  double out2() const { return vOut2; }
  double ladderCurrent() const { return ibus; }
  uint16_t registerState() const { return uint16_t(reg); }
  bool stage(int s) const { return (reg >> (s - 1)) & 1u; }

  void shift()
  {
    const uint32_t fb = (stage(1) ? 1u : 0u) ^ (stage(15) ? 1u : 0u);
    reg = ((reg << 1) | fb) & 0xffffu;
    solveLadders();
    dirty = true;
  }

private:
  // 15 CMOS outputs (Rout) -> SRV1 floating node (stages 1..8) and the IC13A
  // virtual ground (stages 1..15): exact linear solve (16 unknowns)
  void solveLadders()
  {
    constexpr int M = 16;
    double a[M * M] = {}, b[M] = {};
    const double gout = 1.0 / kCmosRout10;
    for (int s = 0; s < 15; ++s)
    {
      a[s * M + s] += gout + 1.0 / Rs2[s];
      b[s] += gout * (stage(s + 1) ? vdd : 0.0);
      if (s < 8)
      {
        const double g = 1.0 / Rs1[s];
        a[s * M + s] += g;
        a[15 * M + 15] += g;
        a[s * M + 15] -= g;
        a[15 * M + s] -= g;
      }
    }
    solveDense(a, b, M);
    v1 = b[15];
    ibus = 0.0;
    for (int s = 0; s < 15; ++s) ibus += b[s] / Rs2[s];
  }

  // virtual-ground inverter with the biased diode bridge in its feedback:
  // unknowns T (top), B (bottom), Vo; Newton on the exact diode laws
  double bridgeStage(double vin)
  {
    double T = bridgeT, B = bridgeB, Vo = bridgeVo;
    for (int it = 0; it < 100; ++it)
    {
      double i8, g8, i9, g9, i10, g10, i11, g11;
      diode.eval(T, i8, g8);          // D8: T -> F (0)
      diode.eval(T - Vo, i9, g9);     // D9: T -> out
      diode.eval(-B, i10, g10);       // D10: F (0) -> B
      diode.eval(Vo - B, i11, g11);   // D11: out -> B
      double F[3], Jm[9];
      F[0] = (15.0 - T) / R119 - i8 - i9;
      F[1] = i10 + i11 - (B + 15.0) / R124;
      F[2] = vin / R107 + Vo / R125 + i8 - i10;
      Jm[0] = -1.0 / R119 - g8 - g9;
      Jm[1] = 0.0;
      Jm[2] = g9;
      Jm[3] = 0.0;
      Jm[4] = -g10 - g11 - 1.0 / R124;
      Jm[5] = g11;
      Jm[6] = g8;
      Jm[7] = g10;
      Jm[8] = 1.0 / R125;
      double d[3] = {-F[0], -F[1], -F[2]};
      solveDense(Jm, d, 3);
      // junction limiting: at most 0.1 V on T / B per iteration, 2 V on Vo
      double s = 1.0;
      if (std::abs(d[0]) > 0.1) s = std::min(s, 0.1 / std::abs(d[0]));
      if (std::abs(d[1]) > 0.1) s = std::min(s, 0.1 / std::abs(d[1]));
      if (std::abs(d[2]) > 2.0) s = std::min(s, 2.0 / std::abs(d[2]));
      T += s * d[0];
      B += s * d[1];
      Vo += s * d[2];
      if (std::abs(d[0]) + std::abs(d[1]) + std::abs(d[2]) < 1e-10) break;
    }
    Vo = std::clamp(Vo, -vsat, vsat);
    bridgeT = T;
    bridgeB = B;
    bridgeVo = Vo;
    return Vo;
  }

  uint32_t reg = 0xffff, init = 0xace1;
  double v1 = 0.0, vOut2 = 0.0, ibus = 0.0, lastP = 1e9, v13b = 0.0;
  double bridgeT = 0.6, bridgeB = -0.6, bridgeVo = 0.0;
  bool dirty = true;
};

// ---------------------------------------------------------------------------
// Sample & hold ("polyphonic"): pulse comparator IC4C (R13 47K, R17 2M2,
// IN- = R21 120K / R22 47K divider: 4.22 V), CD4013 toggle IC2B, one-shot
// IC2A (R4 1M / C1 10 nF on its reset), two LF398 (C2 / C6 180 nF) whose
// logic inputs (R7 22K / R9 10K of Q2-bar, R14 / R18 of Q2) are compared with
// the logic reference (R5 / R6 100K of Q1-bar): the selected one tracks
// during the one-shot. CD4016 mux (Q2-bar -> IC1, Q2 -> IC5) into IC4A.
// Pulse outputs: IC6B / IC6A set by the rise of Q2-bar / Q2, reset by IC4B
// (input below R24 220K / R27 15K: 0.957 V).
class SampleHold266
{
public:
  double R13 = 47e3, R17 = 2.2e6, vref = 15.0 * 47e3 / (120e3 + 47e3);
  double R4 = 1e6, C1 = 10e-9, vddLogic = 15.0, vResetTh = 7.5; // CD4013 input threshold VDD/2 (assumption)
  double logicHi = 15.0 * 10e3 / 32e3, logicRef = 15.0 * 0.5, lf398Th = 1.4;
  double Ch = 180e-9, rAcq = 290.0; // LF398: 20 us to 0.1 % at 10 nF (datasheet) -> 290 ohm
  double vrefB = 15.0 * 15e3 / (220e3 + 15e3);
  double pulseLevel = 7.5, R23 = 10e3, R25 = 10e3, R26 = 100e3;
  double vsat = kRc4136Swing;
  DiodeLaw diode;

  void reset()
  {
    q2 = false;
    q1 = false;
    vc1 = 0.0;
    held[0] = held[1] = 0.0;
    p1 = p2 = false;
    cmpHigh = false;
  }

  void step(double pulse, double vin, double dt)
  {
    // IC4C with hysteresis (R13 / R17)
    const double vo = cmpHigh ? vsat : -vsat;
    const double vp = (pulse / R13 + vo / R17) / (1.0 / R13 + 1.0 / R17);
    const bool now = vp > vref;
    const bool rise = now && !cmpHigh;
    cmpHigh = now;
    // one-shot reset level and clocking
    const bool resetActive = vc1 > vResetTh;
    if (rise)
    {
      q2 = !q2; // IC2B toggle
      if (q2) p2 = true;   // IC6A clocked by the rise of Q2
      else p1 = true;      // IC6B clocked by the rise of Q2-bar
      if (!resetActive) q1 = true;
    }
    if (resetActive) q1 = false;
    // C1 through R4 from Q1
    const double target = q1 ? vddLogic : 0.0;
    vc1 = target + (vc1 - target) * std::exp(-dt / (R4 * C1));
    // IC4B: input below 0.957 V resets the pulse outputs
    if (pulse < vrefB) p1 = p2 = false;
    // LF398 tracking
    const double ref = q1 ? 0.0 : logicRef;
    for (int k = 0; k < 2; ++k)
    {
      const bool sel = k == 0 ? !q2 : q2;
      const double logic = sel ? logicHi : 0.0;
      if (logic - ref > lf398Th) held[k] += (vin - held[k]) * (1.0 - std::exp(-dt / (rAcq * Ch)));
    }
  }

  double out1() const { return held[0]; }
  double out2() const { return held[1]; }
  double outMix() const { return q2 ? held[1] : held[0]; }
  bool tracking() const { return q1; }
  double pulse1() const { return p1 ? pulseJack() : 0.0; }
  double pulse2() const { return p2 ? pulseJack() : 0.0; }

private:
  double pulseJack() const
  {
    // 15 V via R23 / R25 divider (Thevenin 7.5 V, 5 k) then D1 into R26
    return diodeToLoad(diode, 15.0 * R25 / (R23 + R25), R26, R23 * R25 / (R23 + R25));
  }
  bool q1 = false, q2 = false, p1 = false, p2 = false, cmpHigh = false;
  double vc1 = 0.0, held[2] = {0.0, 0.0};
};

// ---------------------------------------------------------------------------
// Voltage-controlled integrator (lag): CA3080 comparing out/11 (R43/R42)
// with in/11 (R45/R48), its current integrated by the LF356 / C19 1 uF
// (inverting, no DC path in the original). Iabc from the 2N3906 pair (Q4
// base: R38 150K pot, R37 100K CV, R41 120K + VR1 to -15 V, R40 2K to
// ground), reference current regulated by Q5 J202 / Z1. VR1 is set, as
// documented, for 1 V/s with the pot at its top and no CV.
class Integrator266
{
public:
  double R38 = 150e3, R37 = 100e3, R41v = 120e3 + 50e3, R40 = 2e3;
  double C19 = 1e-6, k = 10e3 / 110e3;
  double Itail = (15.0 - 0.7) / 10e3; // R36
  double slowRate = 1.0;               // V/s at pot max, CV 0 (trim)
  double swing = 13.0;                 // LF356 typ.

  void setup(Rng* rng)
  {
    if (rng) C19 *= rng->tol(0.1);
    const double vbMax = baseVoltage(15.0, 0.0);
    const double target = C19 * slowRate;
    const double ie = target * Itail / (Itail - target);
    i0 = ie * std::exp(vbMax / kVt);
    reset();
  }
  void reset() { vout = 0.0; }

  double baseVoltage(double vpot, double vcv) const
  {
    return (vpot / R38 + vcv / R37 - 15.0 / R41v) / (1.0 / R38 + 1.0 / R37 + 1.0 / R41v + 1.0 / R40);
  }
  double iabc(double vpot, double vcv) const
  {
    const double ie = i0 * std::exp(-baseVoltage(vpot, vcv) / kVt);
    return ie * Itail / (ie + Itail);
  }

  double step(double vin, double vpot, double vcv, double dt) { return stepI(vin, iabc(vpot, vcv), dt); }
  double stepI(double vin, double I, double dt)
  {
    auto f = [&](double v, double& df) {
      const double a = k * (v - vin) / (2.0 * kVt);
      const double ta = std::tanh(a);
      df = -I / C19 * (1.0 - ta * ta) * k / (2.0 * kVt);
      return -I / C19 * ta;
    };
    double d0;
    const double f0 = f(vout, d0);
    double v = vout;
    for (int it = 0; it < 30; ++it)
    {
      double d;
      const double fv = f(v, d);
      const double F = v - vout - 0.5 * dt * (f0 + fv);
      const double st = F / (1.0 - 0.5 * dt * d);
      v -= std::clamp(st, -2.0, 2.0);
      if (std::abs(st) < 1e-12) break;
    }
    vout = std::clamp(v, -swing, swing);
    return vout;
  }
  double output() const { return vout; }

private:
  double i0 = 1e-6, vout = 0.0;
};

// ---------------------------------------------------------------------------
// The whole module (one per voice in Boucla: each voice has its own
// uncertainty; the hardware is a single module).
struct Sou266Inputs
{
  double frvPot[2] = {7.5, 7.5}, frvCv[2] = {0.0, 0.0};
  double qrvPulse = 0.0, qrvPot = 7.5, qrvCv = 0.0;
  double srvPulse = 0.0, srvPot = 7.5, srvCv = 0.0;
  double shPulse = 0.0, shIn = 0.0;
  double intIn = 0.0, intPot = 7.5, intCv = 0.0;
};

class Sou266
{
public:
  Noise266 noise;
  Frv266 frv[2];
  Qrv266 qrv;
  Srv266 srv;
  SampleHold266 sh;
  Integrator266 integ;

  void setup(Rng* rng)
  {
    noise.setup(rng);
    frv[0].setup(rng);
    frv[1].setup(rng);
    qrv.setup(rng);
    srv.setup(rng);
    sh.reset();
    integ.setup(rng);
  }
  void reset()
  {
    noise.reset();
    frv[0].reset();
    frv[1].reset();
    qrv.reset();
    srv.reset();
    sh.reset();
    integ.reset();
  }
  // host-rate sections (the noise is advanced by the caller)
  void stepControl(const Sou266Inputs& in, double dt)
  {
    const double tri = noise.triangle();
    for (int k = 0; k < 2; ++k) frv[k].step(in.frvPot[k], in.frvCv[k], tri, dt);
    qrv.step(in.qrvPulse, in.qrvPot, in.qrvCv);
    srv.step(in.srvPulse, in.srvPot, in.srvCv);
    sh.step(in.shPulse, in.shIn, dt);
    integ.step(in.intIn, in.intPot, in.intCv, dt);
  }
};

} // namespace boucla
