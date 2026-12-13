// Real-time model of the envelope shaper (board B, env.cir).
//
// Reduction (docs/03), component values of the netlist, static laws from
// ngspice (tables/EnvTables.h):
//  - clamped integrator C46 1 uF: 'int' rests at the top rail and goes DOWN
//    during the envelope; Q40 clamps it at the bottom (end of attack);
//  - attack: current SW -> VR10 (1M log rheostat) -> D25 -> R135 2k2 -> virtual
//    ground, while the switch is on;
//  - decay: anti-log pair Q38 / Q39, Q39 sinks I_tail / (1 + exp(V(n38) / VT))
//    from the virtual ground while the switch is off; n38 is the Thevenin sum of
//    PR12 (47k), VR8 Decay (56k), column L (R132 10k) and R130 1k; the tail is
//    R134 2k7 to -9 V and R133 2k7 to SW (SW high cuts the pair);
//  - on / off timer: C48 2.5 uF from +12 V to g45, R143 1M; Off: trapezoid ->
//    R306 1k -> VR7 -> D50 (DK10) charges g45 while the trapezoid is high; On:
//    g45 -> D51 -> VR9 -> R306 discharges it while the trapezoid is low; the
//    Attack button ties g45 to +12 V through R146 1k. Solved implicitly (VR at
//    0 is 1 ohm: the time constant is far below a sample);
//  - hysteretic switch Q45 .. Q47: Schmitt trigger on g45 with the thresholds
//    extracted from the circuit (1.625 V up, 0.19 V down);
//  - trapezoid out = 0.7885 int - 2.53 V (Q44), row 11 through VR12;
//  - linear modulator (Q48 P-JFET): o50 = G(int) * column D + D(int) (gain and
//    control feedthrough tabulated against int), C51 16 uF into VR11 -> row 12.
#pragma once

#include "Common.h"
#include "tables/EnvTables.h"

namespace ems
{

struct EnvParams
{
  double C46 = 1e-6, R135 = 2.2e3, C48 = 2.5e-6, R143 = 1e6, R306 = 1e3, R146 = 1e3;
  double R129 = 47e3, R130 = 1e3, R131 = 56e3, R132 = 10e3, R134 = 2.7e3, R133 = 2.7e3;
  double VR7 = 1e6, VR9 = 1e6, VR10 = 1e6;   // 1M log rheostats (Off, On, Attack), total track
  double pr12 = 0.5;               // decay scale trim (mid; aligned by the alignment tool, 05)
  double vbe = 0.68;               // Q38 / Q39 at ~3 mA
  double dIs = 2.52e-9, dN = 1.752;            // D25 (1N4148 card)
  double gIs = 1.24e-6, gN = 1.6753, gRs = 2.42; // D50 / D51 (DK10 card)
  double iLeak = 0.0;              // base current of Q41 at the virtual ground (A)
  double C51 = 16e-6, VR11 = 5e3;
  double tauOut() const { return C51 * (VR11 + 220.0 + 50.0); }   // C51 into VR11
};

class Envelope
{
public:
  EnvParams p;

  void prepare(double sampleRate)
  {
    fs = sampleRate;
    h = 1.0 / fs;
    hpSig.set(p.tauOut(), fs);
    reset();
  }
  void reset()
  {
    vint = intPrev = tables::kEnvIntHi;
    trapPrev = trapCur = tables::kEnvTrapSlope * vint + tables::kEnvTrapOffset;
    g = 0.0;
    subPos = 0;
    sw = false;
    hpSig.reset(dcAt(vint));
  }

  // Two rates: control() integrates the integrator, the timer and the switch
  // (slow: attack >= 2.4 ms) at the rate given to prepareControl(); vca()
  // runs the linear modulator at the audio rate, 'int' interpolated linearly
  // over the control step.
  void prepareControl(double fsCtl, int ratio)
  {
    fs = fsCtl;
    h = 1.0 / fsCtl;
    sub = std::max(1, ratio);
  }
  // audio rate: interpolated trapezoid and the modulator output
  void audio(double colD, double& trap, double& sig)
  {
    if (subPos < sub) ++subPos;
    const double f = double(subPos) / sub;
    const double v = intPrev + (vint - intPrev) * f;
    trap = trapPrev + (trapCur - trapPrev) * f;
    sig = hpSig.process(gainAt(v) * colD + dcAt(v));
  }
  void control(double attack, double on, double decay, double off, double colL, bool button)
  {
    intPrev = vint;
    trapPrev = trapCur;
    subPos = 0;
    double sig;
    step(attack, on, decay, off, colL, 0.0, button, trapCur, sig, false);
  }

  // single-rate version (tools/env_sim): dials attack, on, decay, off (0..10;
  // off >= 10 = the off switch); colL / colD: columns L / D; button: Attack held.
  // Outputs: trapezoid (before VR12) and signal (after C51, before VR11).
  void process(double attack, double on, double decay, double off, double colL, double colD, bool button,
               double& trap, double& sig)
  {
    step(attack, on, decay, off, colL, colD, button, trap, sig, true);
  }

private:
  void step(double attack, double on, double decay, double off, double colL, double colD, bool button,
            double& trap, double& sig, bool withVca)
  {
    const double vsw = sw ? tables::kEnvSwHi : tables::kEnvSwLo;
    // ---- integrator
    double i = 0.0;   // current into the virtual ground (A): attack positive -> int falls
    if (sw)
    {
      const double r = rheo(attack, p.VR10) + p.R135;
      double ia = std::max(0.0, (vsw - 0.6) / r);
      for (int k = 0; k < 3; ++k)
      {
        const double vd = p.dN * kVt * std::log1p(ia / p.dIs);
        ia = std::max(0.0, (vsw - vd) / r);
      }
      i += ia;
    }
    else
    {
      const double w12 = -9.0 + 21.0 * p.pr12, r12 = 10e3 * p.pr12 * (1 - p.pr12);
      const double pd = clampd(decay / 10.0, 0.0, 1.0);
      const double w8 = -9.0 + 21.0 * pd, r8 = 10e3 * pd * (1 - pd);
      const double ga = 1.0 / (p.R129 + r12), gb = 1.0 / (p.R131 + r8), gc = 1.0 / p.R132, gd = 1.0 / p.R130;
      const double vn = (w12 * ga + w8 * gb + colL * gc) / (ga + gb + gc + gd);
      const double e38 = std::max(vn, 0.0) - p.vbe;
      const double tail = std::max(0.0, (e38 + 9.0) / p.R134 + (e38 - vsw) / p.R133);
      const double frac = 1.0 / (1.0 + std::exp(clampd(vn / kVt, -80.0, 80.0)));
      i -= tail * frac;
    }
    i -= p.iLeak;
    vint = clampd(vint - h * i / p.C46, tables::kEnvIntLo, tables::kEnvIntHi);
    const double tf = tables::kEnvTrapSlope * vint + tables::kEnvTrapOffset;   // follower value

    // ---- timer (backward Euler on g45, Newton with the analytic slope: the
    // trapezoid node enters through dT/dg = gOn / (gl + gOn) when it is lifted)
    const double roff = off >= 10.0 ? -1.0 : rheo(off, p.VR7) + p.R306;
    const double ron = rheo(on, p.VR9) + p.R306;
    const double c0 = -p.C48 / h - 1.0 / p.R143 - (button ? 1.0 / p.R146 : 0.0);
    auto resid = [&](double gn, double& tr, double& df) {
      double dT;
      tr = trapNode(tf, gn, ron, dT);
      double f = -p.C48 * (gn - g) / h - gn / p.R143;
      if (button) f += (12.0 - gn) / p.R146;
      df = c0;
      double di;
      if (roff > 0.0)
      {
        f += diode(tr - gn, roff, di, 0);
        df += di * (dT - 1.0);
      }
      f -= diode(gn - tr, ron, di, 1);
      df -= di * (1.0 - dT);
      return f;
    };
    double gn = g, tr = tf, gt = g;
    for (int it = 0; it < 12; ++it)
    {
      double df;
      gt = gn;
      const double f = resid(gn, tr, df);
      const double step = df < 0.0 ? -f / df : 0.0;
      gn += clampd(step, -2.0, 2.0);
      if (std::abs(step) < 1e-7) break;
    }
    g = gn;
    double dT;
    trap = std::abs(gn - gt) < 1e-6 ? tr : trapNode(tf, g, ron, dT);
    if (!sw && g > tables::kEnvGUp) sw = true;
    else if (sw && g < tables::kEnvGDn) sw = false;

    // ---- linear modulator
    if (withVca) sig = hpSig.process(gainAt(vint) * colD + dcAt(vint));
    else sig = 0.0;
  }

public:
  bool switchOn() const { return sw; }
  double integrator() const { return vint; }
  double timer() const { return g; }

  // 1M log rheostat (VR7 / VR9 / VR10), same law as the other log pots (H-POT1)
  static double rheo(double dial, double total) { return total * (std::pow(81.0, clampd(dial, 0, 10) / 10.0) - 1.0) / 80.0 + 1.0; }

private:
  // Trapezoid node: Q44 can only source. Current injected from g45 through D51,
  // VR9 and R306 (On branch) lifts the node when it exceeds what R141 (to -9 V)
  // and VR12 sink at the follower voltage (the Attack button held with On at 0
  // holds the trapezoid near +2.3 V instead of -3.1 V, as in env.cir).
  double trapNode(double tf, double gn, double ron, double& dT) const
  {
    const double gl = 1.0 / tables::kEnvR141 + 1.0 / tables::kEnvTrapLoad;
    double di = 0.0;
    auto hfun = [&](double T, double& dh) {
      const double i = diode(gn - T, ron, di, 1);
      dh = gl + di;
      return (T + 9.0) / tables::kEnvR141 + T / tables::kEnvTrapLoad - i;
    };
    double dh;
    dT = 0.0;
    if (gn <= tf || hfun(tf, dh) >= 0.0) return tf;
    double lo = tf, hi = gn, T = (trapWarm > tf && trapWarm < gn) ? trapWarm : 0.5 * (tf + gn);
    for (int k = 0; k < 40; ++k)
    {
      const double v = hfun(T, dh);
      if (v > 0) hi = T; else lo = T;
      double nt = T - v / dh;
      if (!(nt > lo && nt < hi)) nt = 0.5 * (lo + hi);
      if (std::abs(nt - T) < 1e-9) { T = nt; break; }
      T = nt;
    }
    dT = di / (gl + di);
    trapWarm = T;
    return T;
  }

  // current of a DK10 diode in series with r for a total voltage v, and di/dv.
  // Closed form (Shockley diode + series resistance): with a = Is rt / nvt,
  // i = nvt / rt * W(a exp((v + Is rt) / nvt)) - Is, W the Lambert function,
  // evaluated in the log domain (the argument overflows for v > ~20 nvt).
  double diode(double v, double r, double& di, int) const
  {
    const double nvt = p.gN * kVt, rt = r + p.gRs;
    if (v <= 0.0) { di = 1e-12; return 0.0; }
    const double L = std::log(p.gIs * rt / nvt) + (v + p.gIs * rt) / nvt;   // log of the W argument
    const double w = lambertWexp(L);
    const double i = nvt / rt * w - p.gIs;
    di = w / (rt * (1.0 + w));   // dW/dx = W / (x (1 + W))  ->  di/dv
    return i;
  }
  // W(exp(L)) by Newton on u = ln W: e^u + u = L. The function is convex and
  // increasing, so Newton from a point where it is >= 0 converges
  // monotonically (u0 = ln L for L >= e, u0 = L below).
  static double lambertWexp(double L)
  {
    double u = L >= 2.718281828459045 ? std::log(L) : L;
    for (int k = 0; k < 40; ++k)
    {
      const double e = std::exp(u);
      const double s = (e + u - L) / (e + 1.0);
      u -= s;
      if (s < 1e-13 * std::max(1.0, std::abs(u))) break;
    }
    return std::exp(u);
  }
  static double gridAt(const double* t, double v)
  {
    const double x = (clampd(v, tables::kEnvGridLo, tables::kEnvGridHi) - tables::kEnvGridLo) /
                     (tables::kEnvGridHi - tables::kEnvGridLo) * (tables::kEnvGrid - 1);
    const int i = std::min(int(x), tables::kEnvGrid - 2);
    return t[i] + (x - i) * (t[i + 1] - t[i]);
  }
  static double gainAt(double v) { return gridAt(tables::kEnvVcaGain, v); }
  static double dcAt(double v) { return gridAt(tables::kEnvVcaDc, v); }

  double fs = 48000.0, h = 1.0 / 48000.0;
  double vint = 11.9, g = 0.0, intPrev = 11.9;
  double trapPrev = 0.0, trapCur = 0.0;
  mutable double trapWarm = 0.0;
  int sub = 1, subPos = 0;
  bool sw = false;
  OnePoleHP hpSig;
};

} // namespace ems
