// Buchla 281 Quad Function Generator, one section (drawing "SCH: Quad
// Function Generator Model 281A", 1/2 circuit shown, top section = A).
// Values: original drawing (black). The red modifications of the 2024
// annotated copy (D. Brown) are NOT applied; see docs/06-analyse-281.md.
//
// Time control (attack shown, decay identical):
//   panel pot R106 10k (+15..0) with R108 47k from +15 to the wiper,
//   wiper -R107 49.9k-> node 17 <-R109 49.9k- CV jack, node 17 -R9 1k-> 0
//   CD4016 switch (Ron) -> base of Q1a, base -R8 5.6k-> 0
// Exponential converter: AD821 PNP pair, emitters to +15 through R12 4.7k;
//   reference transistor biased by R13 47k + R14 20k trim / R15 680, its
//   collector current regulated by Q2 (2N4340) + D4 (1N5240, 10 V) + R11 4.7M;
//   the CV transistor's collector feeds the CA3080 bias (Iabc, via R17).
//   Iabc = Iref * exp((Vbref - Vb)/Vt): a higher CV gives a longer time.
// Integrator: CA3080 (IC4), + input to ground (R16 680), - input = IC1a output
//   through R19 47k / R18 680; output current into C1 0.18 uF around IC1b
//   (TL064). Vint is the function output.
// IC1a: inverting gain 47 (R24 10k, R23 470k) around a reference = the attack
//   latch output (CMOS, 0 / 10 V) through R21 4.7k (R22 not fitted):
//   Vamp = 48 L - 47 Vint, saturating at the TL064 swing. Attack: Vamp
//   saturated -> linear ramp; at the top the loop servoes Vint to 48*10/47 =
//   10.21 V (held while the latch stays in attack: sustain).
// IC1c: end-of-decay comparator, + input from R31 1M (+15) / R30 49.9k (0) and,
//   through R29 20k, the node D3 pulls to the CMOS clamp when the output is high:
//   thresholds 0.713 V (falling) / 7.67 V (rising).
// End pulse: C2 0.05 uF from IC1c output to node W (R27 22k to 0, R28 10k to
//   -15), D2 -> pulse output / cycle re-trigger: +16 V, ~150 us at mid-height.
// Trigger comparator IC1d: - input 15 V * R3/(R3+R4) = 0.673 V; + input from
//   the input through R1 47k (R101 100k in series in TRANSIENT) and R2 15k to 0:
//   thresholds 2.78 V (SUSTAIN), 7.27 V (TRANSIENT).
// Logic (CD4001B on 10 V): A = NOR(T, B), C = NOR(T, Y), B = NOR(A, C) with
//   T = trigger comparator, Y = IC1a output > CMOS threshold; B drives the
//   attack switch and IC1a's reference, A the decay switch.
#pragma once

#include "Components.h"

#include <algorithm>
#include <cmath>

namespace boucla
{

enum class FgMode
{
  Cycle = 0,
  Transient = 1,
  Sustain = 2
};

struct Fg281Params
{
  double attack = 0.5; // panel pot position 0..1
  double decay = 0.5;
  double attackCv = 0.0; // volts at the CV jack
  double decayCv = 0.0;
  FgMode mode = FgMode::Transient;
};

class Fg281
{
public:
  // --- component values (drawing) ---
  double R106 = 10e3, R108 = 47e3, R107 = 49.9e3, R109 = 49.9e3, R9 = 1e3, R8 = 5.6e3;
  double Ron = 280.0;            // CD4016B on 10 V (datasheet typ.)
  double C1 = 0.18e-6;
  double kOta = 680.0 / (47e3 + 680.0); // R18 / (R19 + R18)
  double gainAmp = 47.0;         // R23 / R24
  double Vsat = 13.5;            // TL064 swing on +-15 V
  double Vlogic = 10.0, VcmosTh = 5.0; // CD4001B on 10 V, switching threshold VDD/2
  double R1 = 47e3, R2 = 15e3, R101 = 100e3, Vref13 = 15.0 * 4.7e3 / (4.7e3 + 100e3);
  double R29 = 20e3, R30 = 49.9e3, R31 = 1e6;
  double C2 = 0.05e-6, R27 = 22e3, R28 = 10e3;
  double Itail = (15.0 - 0.75) / 4.7e3; // R12: available tail current
  double maxTime = 10.0;               // calibration: pot fully up, CV 0 -> 10 s ramp
  double scaleError = 0.0;             // per-unit residual (trim, Vbe matching)

  void setup(Rng* rng)
  {
    if (rng)
    {
      // 1 % resistors in the CV network; the trim leaves a residual on the
      // time scale; C1 polycarbonate-class 5 %
      R107 *= rng->tol(0.01);
      R109 *= rng->tol(0.01);
      R9 *= rng->tol(0.01);
      C1 *= rng->tol(0.05);
      scaleError = 0.02 * rng->gauss();
    }
    // calibrate Iref*exp(Vbref/Vt) so that the attack ramp 0 -> 10 V takes
    // maxTime with the pot fully up and no CV (the documented trim procedure)
    const double vbMax = baseVoltage(1.0, 0.0);
    i0 = C1 * 10.0 / maxTime * std::exp(vbMax / kVt) * (1.0 + scaleError);
    reset();
  }

  void reset()
  {
    vint = 0.0;
    A = true;
    B = false;
    eodHigh = true;  // Vint below the falling threshold at rest
    vW = -15.0 * R27 / (R27 + R28); // C2 node at rest
    v8 = Vsat;
    vC2 = v8 - vW;
    pulse = 0.0;
    started = false;
  }

  // Base voltage of the CV transistor for a pot position and a jack voltage
  // (linear network, switch closed)
  double baseVoltage(double pot, double cv) const
  {
    pot = std::clamp(pot, 0.0, 1.0);
    // pot as Thevenin: top part (1-pot)*R106 to +15, bottom part pot*R106 to 0,
    // R108 from +15 to the wiper
    const double Rtop = std::max((1.0 - pot) * R106, 1e-3), Rbot = std::max(pot * R106, 1e-3);
    const double Gw = 1.0 / Rtop + 1.0 / R108 + 1.0 / Rbot;
    const double Vw = (15.0 / Rtop + 15.0 / R108) / Gw, Rw = 1.0 / Gw;
    // node 17: from the wiper (Rw + R107), from the jack (R109), R9 to 0,
    // and the switch + R8 to 0
    const double g1 = 1.0 / (Rw + R107), g2 = 1.0 / R109, g9 = 1.0 / R9, gs = 1.0 / (Ron + R8);
    const double v17 = (Vw * g1 + cv * g2) / (g1 + g2 + g9 + gs);
    return v17 * R8 / (Ron + R8);
  }

  // OTA bias current for a base voltage, limited by the tail (R12): when the
  // CV transistor would take more than the tail, Q2 cuts off (behavioural
  // smooth limit of the regulation loop, see docs/06)
  double iabc(double vb) const
  {
    const double ie = i0 * std::exp(-vb / kVt);
    return ie * Itail / (ie + Itail);
  }

  // Input at the mode switch (volts at the jack). The function output is
  // returned (Vint, volts). dt: host sample period.
  double step(const Fg281Params& p, double vin, double dt)
  {
    // --- trigger comparator (IC1d) ------------------------------------------
    double v12 = 0.0;
    if (p.mode == FgMode::Sustain)
      v12 = std::max(vin, 0.0) * R2 / (R1 + R2);
    else if (p.mode == FgMode::Transient)
      v12 = std::max(vin, 0.0) * R2 / (R1 + R101 + R2);
    else
    {
      // cycle: own end pulse through D2 and the switch diode
      const double vp = std::max(vW - 2.0 * 0.6, 0.0);
      v12 = vp * R2 / (R1 + R2);
      if (!started)
      {
        // power-up / switch-over: the comparator edge of IC1c at the first
        // evaluation starts the cycle (see docs/06)
        v12 = 1.0;
        started = true;
      }
    }
    if (p.mode != FgMode::Cycle) started = false;
    const bool T = v12 > Vref13;
    if (!T && !B && p.mode != FgMode::Cycle && std::abs(vint) < 1e-12 && pulse <= 0.0)
    {
      vint = 0.0;
      return 0.0;
    }

    // --- integrator ---------------------------------------------------------
    const bool att = B;
    const double vb = baseVoltage(att ? p.attack : p.decay, att ? p.attackCv : p.decayCv);
    integrate(iabc(vb), att ? Vlogic : 0.0, dt);

    // --- logic (CD4001B), evaluated with the new analogue state ------------
    const bool Y = vamp > VcmosTh;
    for (int k = 0; k < 3; ++k) // settle the latch
    {
      const bool C = !(T || Y);
      const bool Bn = !(A || C);
      const bool An = !(T || Bn);
      A = An;
      B = Bn;
    }

    // --- end-of-decay comparator (IC1c) with hysteresis via D3 / R29 ------
    const double clampZ = Vlogic + 0.6;
    const double refHigh = (15.0 / R31 + clampZ / R29) / (1.0 / R31 + 1.0 / R30 + 1.0 / R29);
    const double refLow = 15.0 * R30 / (R30 + R31);
    eodHigh = eodHigh ? (vint < refHigh) : (vint < refLow);
    v8 = eodHigh ? Vsat : -Vsat;

    // --- C2 differentiator: node W (R27 to 0, R28 to -15), trapezoidal -----
    {
      const double G = 1.0 / R27 + 1.0 / R28, Ieq = -15.0 / R28;
      // C2 between v8 and W: i = C2 d(v8 - W)/dt ; KCL at W: i = G*W - Ieq
      const double gc = 2.0 * C2 / dt;
      const double iPrev = G * vW - Ieq;
      // trapezoidal: vC_n = vC_{n-1} + (dt/2C)(i_n + i_{n-1}), vC = v8 - W
      // => v8 - W = vC2 + (i_n + iPrev)/gc, i_n = G W - Ieq
      vW = (v8 - vC2 - (iPrev - Ieq) / gc) / (1.0 + G / gc);
      const double in = G * vW - Ieq;
      vC2 += (in + iPrev) / gc;
    }
    pulse = std::max(vW - 0.6, 0.0); // D2 into a high-impedance load
    return vint;
  }

  // Analogue core for one step: OTA bias current I, IC1a reference L (latch
  // level). Implicit trapezoidal rule, Newton on Vint.
  void integrate(double I, double L, double dt)
  {
    auto f = [&](double v, double& df) {
      const double u = (gainAmp + 1.0) * L - gainAmp * v;
      const double th = std::tanh(u / Vsat);
      const double va = Vsat * th;
      const double dva = -gainAmp * (1.0 - th * th);
      const double a = kOta * va / (2.0 * kVt);
      const double ta = std::tanh(a);
      df = I / C1 * (1.0 - ta * ta) * kOta / (2.0 * kVt) * dva;
      return I / C1 * ta;
    };
    double d0;
    const double f0 = f(vint, d0);
    double v = vint;
    for (int it = 0; it < 30; ++it)
    {
      double d;
      const double fv = f(v, d);
      const double F = v - vint - 0.5 * dt * (f0 + fv);
      const double st = F / (1.0 - 0.5 * dt * d);
      v -= std::clamp(st, -2.0, 2.0);
      if (std::abs(st) < 1e-10) break;
    }
    vint = std::clamp(v, -Vsat, Vsat);
    vamp = Vsat * std::tanh(((gainAmp + 1.0) * L - gainAmp * vint) / Vsat);
  }
  void setOutput(double v) { vint = v; }

  double output() const { return vint; }
  double pulseOut() const { return pulse; }
  bool attacking() const { return B; }
  double ampOut() const { return vamp; }

private:
  double i0 = 1e-6;
  double vint = 0.0, vamp = 0.0;
  bool A = true, B = false, eodHigh = true, started = false;
  double vW = 0.0, v8 = 0.0, vC2 = 0.0, pulse = 0.0;
};

} // namespace boucla
