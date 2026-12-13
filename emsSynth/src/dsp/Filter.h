// Real-time model of the filter / oscillator (board B, filter.cir).
//
// Reduction (docs/03): the diode ladder in the form of Civolani & Fontana
// ("A nonlinear digital model of the EMS VCS3 voltage-controlled filter",
// DAFx-08) - four rung voltages, tanh currents of the diode pairs, three
// pull-up diodes on the top rung - with the AKS feedback network kept as
// components: output -> R88 22k -> base of Q25, R87 100k, C37 100 uF in series
// with the channel of Q26 (2N5163) // R288 1M. Response moves the gate of Q26
// (-0.45 V per division through R89 / R90); the channel is the ohmic law of
// the JFET card.
//
// Fitted to filter.cir (tools/fit_filter.py): the loop gain P = Ao*rho and the
// frequency scale are fitted on 12 AC responses (0.15 dB rms); the channel
// resistance found at each Response point is the card's ohmic law with
// Vto = -3.015 V (card -3.0) within 1 %. Diode slope: N = 1.752 of the D1N4148
// card. Frequency: the extracted self-oscillation law against the dial.
// Control: C31 10 uF on the expo base (R_th 0.88k): the frequency control,
// dial and column N, is low-passed at 18 Hz, in the voltage (log) domain.
//
// Integration: trapezoidal, Newton on the five states (4 rungs + C37).
#pragma once

#include "Common.h"
#include "Profile.h"
#include "tables/FilterTables.h"

namespace ems
{

struct FilterParams
{
  double N = 1.752;                 // D1N4148 emission coefficient (ladder diodes); with P fixed the
                                    // model is invariant in N (ladder voltages ~ N, Ao = P m / N)
  double m = 1.043;                 // input pair slope tanh(e / (2 m VT)), sets the signal scale: fitted on
                                    // the self-oscillation amplitude at F 5 (1.889 V p-p)
  double P = tables::kFltLoopP;     // Ao * rho
  double wScale = tables::kFltWScale;
  double alpha = 0.196560;          // R84 8k2 / (R85 2k2 // R82 150k // R83 27k)
  double c2 = 0.0587;               // output amplifier curvature (1/V): out = y + c2 y^2, fitted on H2
                                    // of the overdrive test (SPICE H2/H1 grows with the output level)
  double delta = 0.0;               // input pair offset (V) (nulled by the DC loop through R88)
  double outDc = -0.395;            // 'out' at rest (docs/02, Q31 emitter)
  double R88 = 22e3, R87 = 100e3, C37 = 100e-6, R288 = 1e6;
  double jBeta = 1.304e-3, jVto = -3.015, jRdRs = 2.0;
  double gatePerDiv = -0.45;        // V of Q26 gate per Response division
  double tauIn = 16e-6 * (22.88e3 + 1.74e3);   // C32 into the bias network
  double tauOut = 16e-6 * (5e3 + 50.0);        // C39 into VR1 (5k)
  double tauCtl = 10e-6 * 0.88e3;              // C31 on the expo base
  double dither = 1e-7;             // V rms on the pair: starts the oscillation (circuit noise)
  // profile (Profile.h): log2 f deviation of the law and Response shift
  // equivalent to the damping change, at tables::kSensFltDial
  double devOct[tables::kSensFltN] = {}, respShift[tables::kSensFltN] = {};
};

class Filter
{
public:
  FilterParams p;

  void prepare(double sampleRate)
  {
    fs = sampleRate;
    h = 1.0 / fs;
    for (int i = 0; i < tables::kFltDials; ++i)
      hz[i] = tables::kFltOscHz[i] * std::exp2(devAt(tables::kSensFltDial, p.devOct, tables::kSensFltN, 0.5 * i));
    hpIn.set(p.tauIn, fs);
    hpOut.set(p.tauOut, fs);
    ctl.set(p.tauCtl, fs);
    reset();
  }
  void reset()
  {
    for (double& v : x) v = 0.0;
    q = 0.0;
    hpIn.reset();
    hpOut.reset(p.outDc);
    ctlInit = false;
    rng.seed(1234);
    fPrev = 0.0;
    havePrev = false;
  }
  void seed(uint64_t s) { rng.seed(s); }
  const double* law() const { return hz; }

  // Channel of Q26 // R288 for a Response dial position.
  double channel(double resp) const
  {
    const double vgs = p.gatePerDiv * resp;
    const double ov = vgs - p.jVto;
    double r = ov > 1e-4 ? 1.0 / (2.0 * p.jBeta * ov) + p.jRdRs : 1e12;
    return 1.0 / (1.0 / r + 1.0 / p.R288);
  }

  // u: column H voltage; fDial: F dial + column N shift (dial divisions);
  // resp: Response dial. Returns the filter output at 'out' (before C39) and
  // writes the row source (after C39, unloaded) to rowOut.
  double process(double u, double fDial, double resp, double& rowOut)
  {
    if (!ctlInit) { ctl.reset(fDial); ctlInit = true; }
    const double fd = ctl.process(fDial);
    const double fosc = dialTableLog(hz, tables::kFltDials, fd);
    resp += devAt(tables::kSensFltDial, p.respShift, tables::kSensFltN, fd);
    const double w = p.wScale * kTwoPi * std::min(fosc, 0.45 * fs);
    const double gam = p.N * kVt;
    const double k = 2.0 * gam * w;
    const double Ao = p.P * p.m / p.N;
    const double rch = channel(resp);
    const double G = 1.0 / p.R88 + 1.0 / p.R87 + 1.0 / rch;
    const double ein = p.alpha * hpIn.process(u) + p.delta + p.dither * rng.gauss();

    // derivatives at the start of the step
    double f0[5];
    deriv(x, q, ein, k, gam, Ao, rch, G, f0, nullptr);
    double X[5] = {x[0], x[1], x[2], x[3], q};
    // predictor: explicit Euler
    for (int i = 0; i < 5; ++i) X[i] += h * f0[i];
    for (int it = 0; it < 4; ++it)
    {
      double f1[5], J[5][5];
      deriv(X, X[4], ein, k, gam, Ao, rch, G, f1, J);
      double A[5][5], r[5];
      double rn = 0.0;
      for (int i = 0; i < 5; ++i)
      {
        const double xi = i < 4 ? x[i] : q;
        r[i] = -(X[i] - xi - 0.5 * h * (f0[i] + f1[i]));
        for (int j = 0; j < 5; ++j) A[i][j] = (i == j ? 1.0 : 0.0) - 0.5 * h * J[i][j];
        rn = std::max(rn, std::abs(r[i]));
      }
      if (!solveDense(A, r)) break;
      double dn = 0.0;
      for (int i = 0; i < 5; ++i) { X[i] += r[i]; dn = std::max(dn, std::abs(r[i])); }
      if (dn < 1e-9) break;
    }
    for (int i = 0; i < 4; ++i) x[i] = std::isfinite(X[i]) ? X[i] : 0.0;
    q = std::isfinite(X[4]) ? X[4] : 0.0;
    const double ya = Ao * x[3];
    const double y = ya + p.c2 * ya * ya + p.outDc;
    rowOut = hpOut.process(y);
    return y;
  }

private:
  void deriv(const double* X, double qq, double ein, double k, double gam, double Ao, double rch,
             double G, double* f, double (*J)[5]) const
  {
    const double ya = Ao * X[3];
    const double y = ya + p.c2 * ya * ya;
    const double v25 = (y / p.R88 + qq / rch) / G;
    const double e = ein - v25;
    const double a = fastTanh(e / (2.0 * p.m * kVt));
    const double i21 = fastTanh((X[1] - X[0]) / (2.0 * gam));
    const double i32 = fastTanh((X[2] - X[1]) / (2.0 * gam));
    const double i43 = fastTanh((X[3] - X[2]) / (2.0 * gam));
    const double i4 = fastTanh(X[3] / (6.0 * gam));
    f[0] = k * (a + i21);
    f[1] = k * (i32 - i21);
    f[2] = k * (i43 - i32);
    f[3] = k * (-i4 - i43);
    f[4] = (v25 - qq) / (rch * p.C37);
    if (!J) return;
    for (int i = 0; i < 5; ++i)
      for (int j = 0; j < 5; ++j) J[i][j] = 0.0;
    const double da = (1.0 - a * a) / (2.0 * p.m * kVt);
    const double d21 = (1.0 - i21 * i21) / (2.0 * gam);
    const double d32 = (1.0 - i32 * i32) / (2.0 * gam);
    const double d43 = (1.0 - i43 * i43) / (2.0 * gam);
    const double d4 = (1.0 - i4 * i4) / (6.0 * gam);
    const double dv_dx4 = Ao * (1.0 + 2.0 * p.c2 * ya) / (p.R88 * G), dv_dq = 1.0 / (rch * G);
    J[0][0] = -k * d21; J[0][1] = k * d21; J[0][3] = -k * da * dv_dx4; J[0][4] = -k * da * dv_dq;
    J[1][0] = k * d21; J[1][1] = -k * (d32 + d21); J[1][2] = k * d32;
    J[2][1] = k * d32; J[2][2] = -k * (d43 + d32); J[2][3] = k * d43;
    J[3][2] = k * d43; J[3][3] = -k * (d4 + d43);
    J[4][3] = dv_dx4 / (rch * p.C37); J[4][4] = (dv_dq - 1.0) / (rch * p.C37);
  }

  double fs = 48000.0, h = 1.0 / 48000.0;
  double x[4] = {0, 0, 0, 0}, q = 0.0;
  double hz[tables::kFltDials] = {};
  OnePoleHP hpIn, hpOut;
  OnePoleLP ctl;
  bool ctlInit = false;
  Rng rng;
  double fPrev = 0.0;
  bool havePrev = false;
};

} // namespace ems
