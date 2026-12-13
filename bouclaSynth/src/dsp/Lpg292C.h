// One channel of the Buchla 292C Quad Lopass Gate (drawing B2920C, 9/25/77).
//
// Control path (op-amp 9, TL082):
//   CV in -> R6 100k || (R5 470k + C2 2 nF)  ---+
//   offset pot 10k (+15..0) -> R2 150k ----------+--> summing node S (inverting input)
//   + input to ground through R7 10k
//   output -> R11 470 -> LED cathode ; LED anode = node K
//   K -> R9 33k + R8 (20k trim, set to 10k) -> S       (feedback through the LED)
//   K -> R10 4.7k || D1 1N5228B (3.9 V, cathode to ground)
// Below the zener knee the LED current is ~ (1 + Rfb/R10) times the input
// current; once K reaches -3.9 V the loop opens and the op-amp swings to its
// negative limit: the LED is slammed to ~10.7 mA (TL082 output loading).
// Solved every sample: 3 unknowns (V_S, V_K, V_LEDcathode), Newton-Raphson
// with analytic Jacobian, trapezoidal companion for C2.
//
// Audio path (op-amps 7, 8):
//   in -> 1 uF / 100k (AC coupling) -> op-amp 7 (gain 1, or 2 in GATE: R14=R15=15k)
//   -> LDR cell 1 -> node X -> LDR cell 2 -> node P -> op-amp 8 follower -> out
//   X: C3 220 pF to ground; C4 4.7 nF to the output in LOPASS (switch IC2)
//   P: C5 910 pF || R26 4.7 MOhm to ground; R16 10k to ground in GATE (IC2)
// Parker & D'Angelo (DAFx-13) use 1 nF / 5 MOhm / 5 kOhm; the drawing says
// 910 pF / 4.7 MOhm / 10 kOhm: the drawing wins.
// Modified nodal analysis on X and P, trapezoidal capacitor companions,
// time-varying LDR conductances; C4 keeps its charge while switched out.
#pragma once

#include "Components.h"
#include "Vactrol.h"

namespace boucla
{

enum class LpgMode
{
  Gate = 0,   // "VCA"
  Both = 1,   // combined
  Lowpass = 2 // lopass
};

struct Lpg292CControl
{
  // component values (B2920C)
  double R6 = 100e3, R5 = 470e3, C2 = 2e-9, R2 = 150e3, Rpot = 10e3, Vpot = 15.0;
  double R9 = 33e3, R8 = 10e3, R10 = 4.7e3, R11 = 470.0;
  OpAmpStatic op = tl082Static();
  LedLaw led;
  ZenerLaw zen;

  // state
  double vs = 0.0, vk = 0.0, v4 = 0.0;
  double vC2 = 0.0, iB2 = 0.0; // C2 branch: capacitor voltage, branch current
  long newtonIters = 0, newtonCalls = 0, newtonFailures = 0;

  void reset()
  {
    vs = vk = v4 = 0.0;
    vC2 = iB2 = 0.0;
  }

  // Returns the LED current (A) after one step of dt with CV `vcv` and the
  // offset knob `pos` in [0, 1]. dt <= 0: DC solution (C2 open).
  double step(double vcv, double pos, double dt)
  {
    pos = std::clamp(pos, 0.0, 1.0);
    const double Vw = Vpot * pos;
    const double Rw = Rpot * pos * (1.0 - pos);
    const double Goff = 1.0 / (Rw + R2);
    const double Gcv = 1.0 / R6;
    const double Gfb = 1.0 / (R9 + R8);
    const double G10 = 1.0 / R10;
    const double Rser = R11 + op.Rout;
    // C2 branch (R5 in series with C2), trapezoidal: i = G5*(Vcv - Vs) - I5
    double G5 = 0.0, I5 = 0.0, a = 0.0;
    if (dt > 0.0)
    {
      a = dt / (2.0 * C2 * R5);
      G5 = 1.0 / (R5 * (1.0 + a));
      I5 = (vC2 + a * R5 * iB2) * G5;
    }

    double x0 = vs, x1 = vk, x2 = v4;
    bool ok = false;
    int it = 0;
    for (; it < 200; ++it)
    {
      double iL = led.current(x1 - x2), gL = led.conductance(x1 - x2);
      double iZ, gZ;
      zen.eval(x1, iZ, gZ); // anode K, cathode ground
      const double vi = op.vi(-x0), dvi = -op.dvi(-x0);
      const double F0 = Gcv * (vcv - x0) + G5 * (vcv - x0) - I5 + Goff * (Vw - x0) + Gfb * (x1 - x0);
      const double F1 = Gfb * (x0 - x1) - G10 * x1 - iL - iZ;
      const double F2 = iL - (x2 - vi) / Rser;
      // Jacobian
      const double J00 = -(Gcv + G5 + Goff + Gfb), J01 = Gfb, J02 = 0.0;
      const double J10 = Gfb, J11 = -(Gfb + G10 + gL + gZ), J12 = gL;
      const double J20 = dvi / Rser, J21 = gL, J22 = -gL - 1.0 / Rser;
      double d0, d1, d2;
      solve3(J00, J01, J02, J10, J11, J12, J20, J21, J22, F0, F1, F2, d0, d1, d2);
      // junction-voltage limiting
      // junction limiting (SPICE pnjlim-like): only where the junction would
      // conduct; a reverse-biased LED or zener may move freely
      double s = 1.0;
      {
        const double vL = x1 - x2, vLn = vL - (d1 - d2), dL = std::abs(d1 - d2);
        if (vLn > 1.3 && dL > 0.1) s = std::min(s, 0.1 / dL);
        const double vZn = x1 - d1; // zener: anode K, cathode ground
        if ((vZn > 0.6 || vZn < -3.0) && std::abs(d1) > 0.1) s = std::min(s, 0.1 / std::abs(d1));
      }
      // op-amp input limiting: the tanh argument u = A*vd/Vsat may move by at
      // most 2 per iteration while either end is in the linear region, and the
      // summing node by at most 0.5 V otherwise (a saturated tanh is flat: an
      // unlimited step can park Newton on the wrong rail)
      {
        const double k = op.A / op.Vsat;
        const double u0 = -k * x0, u1 = -k * (x0 - d0);
        const double du = std::abs(u1 - u0);
        const bool crosses = (u0 > 0.0) != (u1 > 0.0);
        if ((std::abs(u0) < 4.0 || std::abs(u1) < 4.0 || crosses) && du > 2.0)
        {
          // land at the edge of the linear region first
          const double target = std::abs(u0) > 4.0 ? std::abs(u0) - 3.0 : 2.0;
          s = std::min(s, std::max(target, 2.0) / du);
        }
        else if (std::abs(d0) > 0.5) s = std::min(s, 0.5 / std::abs(d0));
      }
      x0 -= s * d0;
      x1 -= s * d1;
      x2 -= s * d2;
      if (s == 1.0 && std::abs(d0) < 1e-13 && std::abs(d1) < 1e-11 && std::abs(d2) < 1e-11)
      {
        ok = true;
        break;
      }
    }
    newtonIters += it + 1;
    ++newtonCalls;
    if (!ok || !std::isfinite(x0 + x1 + x2))
    {
      ++newtonFailures;
      if (!std::isfinite(x0 + x1 + x2)) x0 = x1 = x2 = 0.0;
    }
    vs = x0;
    vk = x1;
    v4 = x2;
    if (dt > 0.0)
    {
      const double vC2n = (vC2 + a * R5 * iB2 + a * (vcv - vs)) / (1.0 + a);
      iB2 = (vcv - vs - vC2n) / R5;
      vC2 = vC2n;
    }
    return led.current(vk - v4);
  }

  static void solve3(double a00, double a01, double a02, double a10, double a11, double a12, double a20,
                     double a21, double a22, double b0, double b1, double b2, double& x0, double& x1, double& x2)
  {
    // Gaussian elimination with partial pivoting on a 3x3 system
    double M[3][4] = {{a00, a01, a02, b0}, {a10, a11, a12, b1}, {a20, a21, a22, b2}};
    for (int c = 0; c < 3; ++c)
    {
      int piv = c;
      for (int r = c + 1; r < 3; ++r)
        if (std::abs(M[r][c]) > std::abs(M[piv][c])) piv = r;
      if (piv != c)
        for (int k = 0; k < 4; ++k) std::swap(M[c][k], M[piv][k]);
      for (int r = c + 1; r < 3; ++r)
      {
        const double f = M[r][c] / M[c][c];
        for (int k = c; k < 4; ++k) M[r][k] -= f * M[c][k];
      }
    }
    x2 = M[2][3] / M[2][2];
    x1 = (M[1][3] - M[1][2] * x2) / M[1][1];
    x0 = (M[0][3] - M[0][1] * x1 - M[0][2] * x2) / M[0][0];
  }
};

struct Lpg292CAudio
{
  double Cin = 1e-6, Rin = 100e3;
  double C3 = 220e-12, C4 = 4.7e-9, C5 = 910e-12, R26 = 4.7e6, R16 = 10e3, Ron = 150.0; // LF13331 Ron
  LpgMode mode = LpgMode::Both;

  // state
  double hpX = 0.0, hpY = 0.0;           // input coupling (bilinear = trapezoidal of the RC)
  double vX = 0.0, vP = 0.0;              // node voltages
  double i3 = 0.0, i4 = 0.0, i5 = 0.0;    // capacitor currents
  double v4 = 0.0;                        // C4 voltage (X - out), held when switched out
  bool beNext = true;                     // one backward-Euler step after a topology change

  void reset()
  {
    hpX = hpY = vX = vP = i3 = i4 = i5 = v4 = 0.0;
    beNext = true;
  }
  void setMode(LpgMode m)
  {
    if (m != mode) beNext = true;
    mode = m;
  }

  double step(double vin, double rf1, double rf2, double dt)
  {
    // input AC coupling: y = x - vC, RC = Cin*Rin (trapezoidal)
    const double k = dt / (2.0 * Rin * Cin);
    const double y = (hpY * (1.0 - k) + vin - hpX) / (1.0 + k);
    hpX = vin;
    hpY = y;
    const bool gate = mode == LpgMode::Gate, lp = mode == LpgMode::Lowpass;
    const double va = tl082Swing((gate ? 2.0 : 1.0) * y);

    const double G1 = 1.0 / rf1, G2 = 1.0 / rf2;
    const double Ga = 1.0 / R26 + (gate ? 1.0 / (R16 + Ron) : 0.0);
    const bool be = beNext;
    const double m = be ? 1.0 : 2.0;
    const double Gc3 = m * C3 / dt, Gc4 = m * C4 / dt, Gc5 = m * C5 / dt;
    // companion sources J = Gc*v_n + i_n (trapezoidal) or Gc*v_n (backward Euler)
    const double J3 = Gc3 * vX + (be ? 0.0 : i3);
    const double J5 = Gc5 * vP + (be ? 0.0 : i5);
    const double J4 = Gc4 * v4 + (be ? 0.0 : i4);
    const double L = lp ? 1.0 : 0.0;
    // C4 sits between X and the op-amp output, which equals P: in LOPASS the
    // capacitor current is supplied by op-amp 8, not drawn from node P.
    const double a00 = G1 + G2 + Gc3 + L * Gc4, a01 = -G2 - L * Gc4;
    const double a10 = -G2, a11 = G2 + Ga + Gc5;
    const double b0 = G1 * va + J3 + L * J4, b1 = J5;
    const double det = a00 * a11 - a01 * a10;
    const double X = (b0 * a11 - a01 * b1) / det;
    const double P = (a00 * b1 - a10 * b0) / det;
    i3 = Gc3 * X - J3;
    i5 = Gc5 * P - J5;
    if (lp)
    {
      i4 = Gc4 * (X - P) - J4;
      v4 = X - P;
    }
    else
      i4 = 0.0; // switched out: charge held
    vX = X;
    vP = P;
    beNext = false;
    return tl082Swing(P);
  }
};

class Lpg292C
{
public:
  void setup(const PhotocellParams& cell, Rng* rng)
  {
    vac.setup(cell, rng);
    if (rng)
    {
      // 5 % carbon resistors / 10 % caps of the era are an assumption; the 1 %
      // parts are not in this channel. Spread applied once per unit.
      ctl.R10 *= rng->tol(0.05);
      ctl.R9 *= rng->tol(0.05);
      ctl.R6 *= rng->tol(0.05);
      ctl.R2 *= rng->tol(0.05);
      aud.C3 *= rng->tol(0.10);
      aud.C5 *= rng->tol(0.05);
      aud.C4 *= rng->tol(0.10);
    }
    reset();
  }
  void reset()
  {
    ctl.reset();
    aud.reset();
    vac.reset();
  }
  void setMode(LpgMode m) { aud.setMode(m); }
  void setOffset(double pos) { offset = pos; }

  // Control rate step (LED + vactrol), dt seconds
  void controlStep(double vcv, double dt)
  {
    iLed = ctl.step(vcv, offset, dt);
    vac.step(iLed, dt);
  }
  // Audio rate step
  double audioStep(double vin, double dt) { return aud.step(vin, vac.r1(), vac.r2(), dt); }

  double ledCurrent() const { return iLed; }
  const Vactrol& vactrol() const { return vac; }
  Lpg292CControl ctl;
  Lpg292CAudio aud;

private:
  Vactrol vac;
  double offset = 0.0, iLed = 0.0;
};

} // namespace boucla
