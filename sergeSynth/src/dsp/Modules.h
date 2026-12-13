// Circuit models of the Serge modules. Each struct is one circuit:
//   setup(fs, rng)  component values with their tolerances, tables (allocates)
//   update(k, env)  once per sub-block: knob dials -> circuit values
//   step(in, out)   one sample at the internal rate, volts in, volts out
// Drawings and revisions: docs/01-recherche.md. Reductions, errors against
// ngspice and declared assumptions (H-...): docs/02-modeles.md.
#pragma once

#include "Common.h"

namespace serge
{

// slow state shared with every module at each sub-block
struct Env
{
  double vt = kVt;        // thermal voltage of this module's silicon (drifts)
  uint32_t patched = 0;   // bit i: input i has a cable
  uint32_t used = ~0u;    // bit i: output i feeds something (the rest is not computed)
  uint32_t keyed = 0;     // bit i: input i has a cable from the GATE or TRIG of the keyboard
};

// =========================================================== 114 DSG / DTG
// Rise / fall core of the Dual Universal Slope Generator: integrator (22 nF)
// fed by two complementary differential pairs whose tail is the output of the
// error amplifier (8.2k), which is at once comparator (envelope) and high gain
// follower (slew). The same circuit is therefore envelope, lag, LFO, VCO,
// filter, pulse delay... depending on the cables.
struct SlopeCore
{
  // components
  double C = 22e-9, Rt = 8200.0, betaN = 130.0, betaP = 180.0, peak = 5.0, isOff = 0.0;
  static constexpr double kRb = 2141.0;                      // 2.2k // 80k // ..., base node of rise / fall
  static constexpr double kRe = 1473.0;                      // 1.5k // 82k, base node of the 1 V/oct side
  static constexpr double kKnob = 2141.0 / (82e3 + 2141.0);  // 82k into the base node
  static constexpr double kCv = 2141.0 / (80e3 + 2141.0);    // 33k + 47k
  static constexpr double kOct = 1473.0 / (82e3 + 1473.0);
  static constexpr double kVd = 0.60;                        // junction of a pair in conduction
  static constexpr double kTrig = 1.57;                      // LM3900 latch: (V - 1.15) / 33k > 11 V / 820k
  static constexpr double kEndLow = 3.55, kEndHigh = 0.17;   // LM3900 end comparator (330k, 1M, 10M)
  static constexpr double kEndV = 5.6;
  double h = 0, hC = 0, aTrig = 0, capSat = 0, capLin = 0, endUp = 0, noise = 0;
  NoiseGen ng;
  // state
  double o = 0, vc = 0, trigZ = 0, trigPrev = 0, end = kEndV, pRise = 0.5, pFall = 0.5, thr = 5.0;
  bool attack = false, endHigh = true;
  // The latch ignores triggers until the fall is over: that makes the pulse
  // divider, and it would also swallow the notes of a fast phrase. A slope
  // triggered by the keyboard starts again from where it is (H-KEY-1).
  bool keyed = false;

  void setup(double fs, Rng& r)
  {
    C = 22e-9 * r.tol(0.05);
    Rt = 8200.0 * r.tol(0.05);
    betaN = 130.0 * r.tol(0.4);
    betaP = 180.0 * r.tol(0.4);
    peak = 5.0 * r.tol(0.02);       // trimmed
    isOff = 2e-3 * clampd(r.gauss() / 2.0, -1, 1);   // Vbe mismatch between unmatched 3904 / 3906
    ng.s = uint32_t(r.next());
    h = 1.0 / fs;
    hC = h / C;
    aTrig = std::exp(-h / 1e-4);    // 1 nF / 100k
    capSat = h / (10.1e6 * 47e-12);
    capLin = h / (100e3 * 47e-12);
    endUp = 0.5e6 * h;              // LM3900 slew
    thr = peak;
  }
  void reset() { o = vc = trigZ = trigPrev = 0; end = kEndV; attack = false; endHigh = true; }

  // Share of the tail current that reaches the integrator. d: (base - expo
  // base) in volts before the base currents load the dividers.
  double share(double d, double& p, double It, double beta, double vt) const
  {
    // the pair's base currents flow in the 2.1k / 1.5k divider resistances
    const double corr = It / beta * ((1.0 - p) * kRb - p * kRe);
    const double q = 1.0 / (1.0 + fastExp((d - corr) / vt));
    p += 0.5 * (q - p);             // one damped fixed-point pass per sample
    return p;
  }
  double share2(double d, double& p, double It, double beta, double vt) const
  {
    const double corr = It / beta * ((1.0 - p) * kRe - p * kRb);
    const double q = 1.0 / (1.0 + fastExp((d - corr) / vt));
    p += 0.5 * (q - p);
    return p;
  }

  // vr, vf: base voltages of the rise / fall side; ve: 1 V/oct base
  void step(double in, double trig, double vr, double vf, double ve, double vt)
  {
    // ---- latch input: 1 nF / 100k high pass, blocked while END is low
    trigZ = aTrig * (trigZ + trig - trigPrev);
    const double t1 = trigZ;
    double fracAttack = 0.0;        // part of this sample spent in a new attack
    const double t0 = t1 - (trig - trigPrev);
    if (!attack && t1 > kTrig && (endHigh || (keyed && t0 <= kTrig)))
    {
      attack = true;
      fracAttack = t1 - t0 > 1e-9 ? clampd((t1 - kTrig) / (t1 - t0), 0.0, 1.0) : 1.0;
      // comparator noise: the latch level moves by a few hundred uV from cycle to cycle
      thr = peak + 3e-4 * ng.next();
    }
    trigPrev = trig;

    const bool wasAttack = attack;
    const double o0 = o;
    integrate(in, vr, vf, ve, vt, fracAttack > 0.0 ? fracAttack : 1.0);

    if (wasAttack && o >= thr)
    {
      // peak inside the sample: the rest of the step already falls
      attack = false;
      const double f = o - o0 > 1e-12 ? clampd((o - thr) / (o - o0), 0.0, 1.0) : 0.0;
      o = thr;
      integrate(in, vr, vf, ve, vt, f);
    }
    o = clampd(o, -kRail, kRail);

    // ---- END comparator
    if (endHigh)
    {
      if (o > kEndLow) { endHigh = false; end = 0.15; }
      else end = std::min(kEndV, end + endUp);
    }
    else if (o < kEndHigh && !attack)
    {
      endHigh = true;
      const double f = o0 - o > 1e-12 ? clampd((kEndHigh - o) / (o0 - o), 0.0, 1.0) : 1.0;
      end = std::min(kEndV, 0.15 + endUp * f);
    }
  }

private:
  void integrate(double in, double vr, double vf, double ve, double vt, double frac)
  {
    if (frac <= 0.0) return;
    // error amplifier: + input is the output itself, or (attack) its half way
    // to -12 V; feedback 10M + 47 pF against 100k
    const double s = attack ? 0.5 : 1.0, e0 = attack ? -5.8 : 0.0;
    const double B = s * (101.0 + capLin * frac), A = 101.0 * e0 - 100.0 * in + vc + capLin * frac * (e0 - in);
    const double va = A + B * o;
    const double sat = kRail;
    double vOut = va;
    if (std::abs(va) > kVd)
    {
      const bool rising = va < 0;
      const double It = (std::min(std::abs(va), sat) - kVd) / Rt;
      const double p = rising ? share(vr - ve + isOff, pRise, It, betaN, vt) : share2(vf - ve - isOff, pFall, It, betaP, vt);
      const double k = hC * p * frac / Rt, sg = rising ? -1.0 : 1.0;
      const double dSat = -sg * k * (sat - kVd);                        // error amplifier on its rail
      const double dLin = (o - k * (A - sg * kVd)) / (1.0 + k * B) - o; // inside its linear range
      const double d = std::abs(dLin) < std::abs(dSat) ? dLin : dSat;
      o += d;
      vOut = A + B * o;
    }
    // charge of the 47 pF: follows the error in the linear range, and the rail
    // through 10.1M while the amplifier is saturated (recovery time 0.5 ms)
    if (std::abs(vOut) <= sat) vc += capLin * frac * (s * o + e0 - in);
    else vc += std::min(1.0, capSat * frac) * ((vOut < 0 ? -sat : sat) - in - vc);
  }
};

// CV amplifier of the DSG: knob -1 .. +1 gives -1.745 .. +1.82
inline double dsgCvGain(double x) { return x * (x < 0 ? 1.745 : 1.82); }

struct Dsg
{
  enum In { In_, Trig, Vc, Oct, kIn };
  enum Out { Out_, Bip, End, kOut };
  enum Knob { Rise, Fall, VcAmt, VcDest, kKnob };
  SlopeCore c;
  double vr = 0, vf = 0, gr = 0, gf = 0, vt = kVt;
  void setup(double fs, Rng& r) { c.setup(fs, r); }
  void reset() { c.reset(); }
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    c.keyed = (e.keyed >> Trig) & 1u;
    vr = k[Rise] * 1.2 * SlopeCore::kKnob;
    vf = k[Fall] * 1.2 * SlopeCore::kKnob;
    const double g = dsgCvGain(k[VcAmt]) * SlopeCore::kCv;
    const int d = int(k[VcDest] + 0.5);
    gr = d <= 1 ? g : 0.0;
    gf = d >= 1 ? g : 0.0;
  }
  void step(const double* in, double* out)
  {
    c.step(in[In_], in[Trig], vr + gr * in[Vc], vf + gf * in[Vc], in[Oct] * SlopeCore::kOct, vt);
    out[Out_] = c.o;
    out[Bip] = 2.553 - c.o;       // inverting, 470k to -12 V
    out[End] = c.end;
  }
};

// Dual Transient Generator: the same board with fewer panel features
struct Dtg
{
  enum In { Trig, Vc, kIn };
  enum Out { Out_, End, kOut };
  enum Knob { Rise, Fall, VcAmt, kKnob };
  SlopeCore c;
  double vr = 0, vf = 0, g = 0, vt = kVt;
  void setup(double fs, Rng& r) { c.setup(fs, r); }
  void reset() { c.reset(); }
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    c.keyed = (e.keyed >> Trig) & 1u;
    vr = k[Rise] * 1.2 * SlopeCore::kKnob;
    vf = k[Fall] * 1.2 * SlopeCore::kKnob;
    g = dsgCvGain(k[VcAmt]) * SlopeCore::kCv;
  }
  void step(const double* in, double* out)
  {
    const double v = g * in[Vc];
    c.step(0.0, in[Trig], vr + v, vf + v, 0.0, vt);
    out[Out_] = c.o;
    out[End] = c.end;
  }
};

// ============================================== 106B / 107A New Timbral Osc.
// Saw core (680 pF, 0 .. 8.12 V at the comparator), diode-minimum triangle,
// CA3080 sine shaper, Norton wave shaper (VARIABLE), OTA portamento, log /
// antilog FM depth cell, capacitive sync into the comparator's reference.
struct Nto
{
  enum In { Oct, Port, Vcf, Fm, VcFm, VcWave, Sync, VcPort, kIn };
  enum Out { Sine, Tri, Saw, Var, kOut };
  enum Knob { Freq, Fine, VcfAmt, FmDepth, Wave, WaveAmt, Porta, kKnob };
  static constexpr double kTop = 8.12, kBase = 130.8128;   // Hz at 0 V, dial 0
  static constexpr double kReset = 1.2e-6;                 // discharge time of Q4 (H-NTO-1)

  double h = 0, tune = 0, scale = 1, ref = kTop, sineGain = 2.34, sineOff = 0, sineK = 0.921, jit = 0, nzSine = 0, cellOff = 0;
  double aSync = 0, kPulse = 2.6;
  NoiseGen ng;
  AdaaTable shaper;                // Norton summing stage with its diode limiter
  OnePole fmHp, varHp, varLp;
  Slew varSlew, pulseSlew;
  BlepOut bTri, bSaw, bShape, bPulse;
  double x = 0, hold = 0, thr = kTop, syncZ = 0, syncPrev = 0, port = 0, Y = 0, vt = kVt;
  bool pulse = false, useVar = true, useSine = true, usePort = true;
  // controls
  double vKnob = 0, vcfG = 0, fmV = 0, w0 = 0, wG = 0, portV = 0, portS = 0;

  void setup(double fs, Rng& r)
  {
    h = 1.0 / fs;
    tune = 0.004 * r.gauss();        // octaves, after calibration (V/oct and oven trimmed)
    scale = 1.0 + 0.0007 * clampd(r.gauss(), -2, 2);
    ref = kTop * r.tol(0.01);
    sineOff = 0.035 * r.gauss() * 0.5;                  // no trimmer on the 4.64k / 82R offset
    sineGain = 2.34 * r.tol(0.05);
    cellOff = 0.004 * clampd(r.gauss(), -2, 2);
    ng.s = uint32_t(r.next());
    nzSine = 1.5e-7 * std::sqrt(fs * 0.5);              // shot noise of 23 uA in 100k
    aSync = std::exp(-h / 5.3e-6);
    fmHp.set(0.047, fs);             // 100 nF / 470k
    varHp.set(0.0104, fs);           // 47 nF / 222k
    varLp.set(4.1e-6, fs);           // 820k // 5 pF
    varSlew.set(0.5e6, 0.5e6, fs);   // 741 class
    pulseSlew.set(0.5e6, 20e6, fs);  // LM3900
    // (v - .55)/1.5M + Id((.2326 v - .55)) = i, the 33k / 10k divider feeding D3
    shaper.build(0.0, 14.0, 1025, [](double iu) {
      double lo = 0.1, hi = 12.0;
      for (int it = 0; it < 60; ++it)
      {
        const double v = 0.5 * (lo + hi), d = 0.2326 * v - 0.55;
        const double i = (v - 0.55) / 1.5 + 2.52e-3 * (std::exp(std::min(d / (1.752 * kVt), 40.0)) - 1.0);
        (i > iu ? hi : lo) = v;
      }
      return 0.5 * (lo + hi);
    });
  }
  void reset() { x = 0; hold = 0; }
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    useVar = e.used & (1u << Var);
    useSine = e.used & (1u << Sine);
    usePort = e.patched & (1u << Port);
    // the exponential pair sits in its oven: 1/300 of the drift of the panel
    const double ovenErr = (e.vt / kVt - 1.0) * 0.003;
    vKnob = (k[Freq] + k[Fine] / 12.0) * (1.0 - ovenErr) + tune;
    vcfG = k[VcfAmt];
    fmV = k[FmDepth] * 1.2 * 0.0208;
    w0 = -4.5 + 0.9 * k[Wave];
    wG = k[WaveAmt] * 1.8;
    portV = k[Porta];
  }
  double triOf(double v) const
  {
    const double a = v, b = ref - v, d = std::abs(a - b);
    const double m = std::min(a, b);
    // diode minimum: the two 1N4148 share the 170 uA of the 47k near the top
    return d > 0.6 ? m + 0.09 : m + 0.09 - 0.0453 * std::log1p(std::exp(-d / 0.0453));
  }
  double shapeOf(double v) const
  {
    // currents in uA: |saw - i6| - i5 through 1.5M
    const double is = (v - 0.5 * ref) / 1.5;
    const double i6 = Y < 0.1 ? (0.1 - Y) / 1.5 : 0.0, i5 = Y > 1.05 ? (Y - 1.05) / 1.5 : 0.0;
    return shaper.eval(std::max(0.0, std::abs(is - i6) - i5));
  }
  void step(const double* in, double* out)
  {
    // ---- portamento: 100 nF charged by a CA3080, PNP pair as rate control
    double vPort = in[Port];
    if (usePort)
    {
      const double pc = portV * 0.0255 + in[VcPort] * 0.0435 * 0.5;
      if (pc > 0.001 || std::abs(vPort - port) > 1e-9)
      {
        const double I = 1e-3 / (1.0 + fastExp((pc - 0.018) / vt));
        port = otaSlewStep(port, in[Port], 3.0, I / 100e-9 * h);
        vPort = portV < 0.02 && in[VcPort] < 0.02 ? in[Port] : port;
      }
    }
    // ---- frequency
    const double v = (in[Oct] + vPort + vcfG * in[Vcf]) * scale + vKnob;
    const double fm = fmHp.hp(in[Fm]);
    const double gFm = std::min(2.5, fastExp((fmV + 0.0435 * in[VcFm] - 0.215) / vt));
    // reference current Ref / 1M = 4.06 uA, FM enters through 470k; D4 blocks reversal
    const double lin = std::max(0.0, 1.0 + (gFm * fm + cellOff * gFm) * 0.524);
    const double f = std::min(kBase * fastExp2(clampd(v, -14.0, 9.5)) * lin, 0.22 / h);
    const double dx = f * kTop * h;                       // volts per sample

    // ---- sync: 220 pF into the comparator reference, only falling edges act
    syncZ = aSync * (syncZ + in[Sync] - syncPrev);
    syncPrev = in[Sync];
    const double limit = thr + 2.0 * 0.0909 * syncZ;

    // ---- waveshape control (collector of Q4 in the 107A drawing)
    const double Yn = clampd(w0 + wG * in[VcWave], -11.0, 11.0);

    // ---- ramp
    const double x0 = x;
    double adv = dx;
    if (hold > 0.0)
    {
      const double u = std::min(hold, h);
      hold -= u;
      adv *= 1.0 - u / h;
    }
    x += adv;
    Y = Yn;
    if (x >= limit)
    {
      const double xr = std::max(x0, std::min(x, limit));
      const double d = dx > 1e-12 ? clampd((x - xr) / dx, 0.0, 0.999999) : 0.0;   // samples since the event
      const double after = d * h;                                               // seconds
      hold = std::max(0.0, kReset - after);
      const double triBefore = triOf(xr);
      x = std::max(0.0, after - kReset) / h * dx;
      bSaw.step(-0.5 * xr, d);
      bTri.step(triOf(0.0) - triBefore, d);
      bTri.corner(2.0 * dx, d);
      if (useVar) bShape.step(shapeOf(0.0) - shapeOf(xr), d);
      thr = ref + 1.2e-4 * ng.next();                     // TL710 input noise: cycle jitter
    }
    else
    {
      const double mid = 0.5 * ref;
      if (dx > 0.08 && x0 < mid && x >= mid) bTri.corner(-2.0 * dx, (x - mid) / dx);
    }
    // ---- outputs
    const double triRaw = dx > 0.08 ? std::min(x, ref - x) + 0.09 : triOf(x);
    const double tri = bTri.process(triRaw);
    const double saw = bSaw.process(0.5 * x);
    out[Tri] = tri;
    out[Saw] = saw;
    out[Sine] = useSine ? sineGain * fastTanh((tri - 0.09 - 0.25 * ref + sineOff) * sineK * kVt / vt) + nzSine * ng.next() : 0.0;
    if (!useVar) { out[Var] = 0.0; return; }
    // ---- pulse: saw against the wave control, LM3900 limited by D2
    const double level = (Y - 1.7) / 0.268;
    const bool p1 = x < level;
    if (p1 != pulse)
    {
      const double d = dx > 1e-12 ? clampd(std::abs(x - level) / dx, 0.0, 0.999) : 0.0;
      bPulse.step(p1 ? 1.05 : -1.05, x < x0 ? clampd(x / std::max(dx, 1e-12), 0.0, 0.999) : d);
      pulse = p1;
    }
    const double shp = bShape.process(shapeOf(x));
    const double pls = pulseSlew.process(bPulse.process(pulse ? 1.15 : 0.1));
    const double mix = varHp.hp(shp / 680e3 + pls / 330e3) * 820e3;
    out[Var] = -varSlew.process(opClip(varLp.lp(mix)));
  }
};

// ================================================= 113 Wave Multipliers (VCM)
// CA3080 with a grounded-base PNP as control current source
struct OtaDrive
{
  double off = 0, en = 0;
  NoiseGen ng;
  void setup(double fs, Rng& r)
  {
    off = 1e-3 * clampd(r.gauss(), -2, 2) * 0.25;   // input offset left after the trimmer
    en = 12e-9 * std::sqrt(fs * 0.5);               // input noise density of the 3080
    ng.s = uint32_t(r.next());
  }
  double current(double vd, double iabc, double vt) { return iabc * fastTanh((vd + off + en * ng.next()) / (2.0 * vt)); }
};

struct VcmTop
{
  enum In { In_, Vc, kIn };
  enum Out { Out_, kOut };
  enum Knob { Gain, Mode, kKnob };
  OtaDrive ota;
  OnePole hp;
  AdaaTable lim;
  double v = 0, gC = 0, req = 0, iK = 0, gVc = 0, vt = kVt;
  bool hi = false, open = false;       // open: nothing in VC, the jack floats
  void setup(double fs, Rng& r)
  {
    ota.setup(fs, r);
    hp.set(0.0223, fs);                      // 220 nF / 101.5k
    const double Rf = 330e3 * r.tol(0.05), C = 47e-12;
    gC = 2.0 * C * fs;                       // implicit, as a conductance
    req = 1.0 / (1.0 / Rf + gC * 0.5);
    const double isA = 2.52e-9 * r.tol(0.3), isB = 2.52e-9 * r.tol(0.3), g = req;
    // HI: J(V) = V / Req + Id(.248 V through 2.48k). J is explicit in V: build it
    // on a fine grid, then invert
    std::vector<double> Jv(8001);
    double vd = -0.7;
    for (int i = 0; i <= 8000; ++i)
    {
      const double V = -14.0 + 28.0 * i / 8000.0;
      for (int n = 0; n < 60; ++n)
      {
        const double ep = std::exp(vd / (1.752 * kVt)), em = std::exp(-vd / (1.752 * kVt));
        const double fi = isA * (ep - 1) - isB * (em - 1) - (0.248 * V - vd) / 2481.0;
        const double dv = fi / ((isA * ep + isB * em) / (1.752 * kVt) + 1.0 / 2481.0);
        vd -= clampd(dv, -0.1, 0.1);
        if (std::abs(dv) < 1e-12) break;
      }
      Jv[size_t(i)] = V / g + (0.248 * V - vd) / 2481.0;
    }
    size_t at = 0;
    lim.build(-900e-6, 900e-6, 4097, [&](double J) {
      while (at + 2 < Jv.size() && Jv[at + 1] < J) ++at;
      const double f = clampd((J - Jv[at]) / (Jv[at + 1] - Jv[at]), 0.0, 1.0);
      return opClip(-14.0 + 28.0 * (double(at) + f) / 8000.0);
    });
  }
  void reset() { v = 0; }
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    hi = k[Mode] > 0.5;
    iK = k[Gain] * 1.2 / 330e3;
    gVc = hi ? 1.0 / 22e3 : 1.0 / 352e3;
    open = !(e.patched & (1u << Vc));
  }
  void step(const double* in, double* out)
  {
    const double vd = 0.01478 * hp.hp(in[In_]);
    const double ic = iK + (open ? 0.0 : gVc * in[Vc]);
    const double rEff = open ? 330e3 : (hi ? 20.6e3 : 170e3);      // 330k // 22k, 330k // 352k
    // 0.6 V of the PNP, with its exponential knee
    const double iabc = std::min(1.2e-3, softplus((ic * rEff - 0.6) / (2 * vt)) * 2 * vt / rEff);
    const double J = -ota.current(vd, iabc, vt) + 0.5 * gC * v;
    v = hi ? lim.eval(J) : opClip(J * req);
    out[Out_] = v;
  }
};

struct VcmMid
{
  enum In { In1, In2, Vc, kIn };
  enum Out { Out_, kOut };
  enum Knob { Fold, kKnob };
  OtaDrive ota;
  OnePole hp;
  AdaaTable fold;          // the six diode cells as one function (they have no memory)
  AdaaState ad;
  double v = 0, a = 0, Rf = 82e3, iK = 0, vt = kVt, sT = 1, nz = 0, x0 = 0, x1 = 0, x2 = 0, bPrev = 0, gV = 1.0 / 15e3;
  NoiseGen ng;
  // one cell: Vout = 2 Vx - Vin (12 Vx - Vin for the last), Vx = diode pair behind 33k
  static double cell(double vin, double rd, double is1, double is2, double gx, double gi)
  {
    const double nvt = 1.752 * kVt;
    double vx = clampd(vin, -0.6, 0.6);
    for (int n = 0; n < 60; ++n)
    {
      const double ep = std::exp(vx / nvt), em = std::exp(-vx / nvt);
      const double f = is1 * (ep - 1) - is2 * (em - 1) - (vin - vx) / rd;
      const double d = f / ((is1 * ep + is2 * em) / nvt + 1.0 / rd);
      vx -= clampd(d, -0.1, 0.1);
      if (std::abs(d) < 1e-13) break;
    }
    return opClip(gx * vx - gi * vin);
  }
  void setup(double fs, Rng& r)
  {
    ota.setup(fs, r);
    hp.set(0.0223, fs);
    Rf = 82e3 * r.tol(0.05);
    a = 1.0 / (1.0 + fs * Rf * 150e-12);       // 82k // 150 pF, implicit Euler
    double rd[6], i1[6], i2[6], gi[6];
    for (int c = 0; c < 6; ++c)
    {
      rd[c] = 33e3 * r.tol(0.05);
      i1[c] = 2.52e-9 * r.tol(0.3);
      i2[c] = 2.52e-9 * r.tol(0.3);
      gi[c] = r.tol(0.01);
    }
    fold.build(-11.5, 11.5, 8193, [&](double x) {
      for (int c = 0; c < 6; ++c) x = cell(x, rd[c], i1[c], i2[c], c == 5 ? 11.0 + gi[c] : 1.0 + gi[c], gi[c]);
      return x;
    });
    nz = 40e-9 * std::sqrt(fs * 0.5);          // six TL072 stages, 100k networks
    ng.s = uint32_t(r.next());
  }
  void reset() { v = 0; }
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    iK = k[Fold] * 1.2;
    gV = e.patched & (1u << Vc) ? 1.0 / 15e3 : 0.0;       // an empty jack floats
    sT = 1.0 - 0.0026 * (e.vt / kVt - 1.0) * 300.0;   // diode drop, -2 mV / K over 0.6 V
  }
  void step(const double* in, double* out)
  {
    const double vd = 0.01478 * (hp.hp(in[In1]) - in[In2]);
    // 47k from the knob and 15k from the jack into the emitter of the PNP
    const double g = 1.0 / 47e3 + gV, vth = (iK / 47e3 + in[Vc] * gV) / g;
    const double iabc = std::min(1.4e-3, 3.4e-6 + softplus((vth - 0.6) / (2 * vt)) * 2 * vt * g);
    v += a * (-ota.current(vd, iabc, vt) * Rf - v);
    v = opClip(v);
    // Local x2: cubic mid-point, exact average of the folder on each half, then
    // [1 2 1] / 4, which puts a double zero on the internal rate (the first
    // images to fold back). One sample of delay.
    const double x3 = v / sT, mid = 0.5625 * (x1 + x2) - 0.0625 * (x0 + x3);
    const double a1 = ad.process(fold, mid), b1 = ad.process(fold, x2);
    out[Out_] = sT * 0.25 * (bPrev + 2.0 * a1 + b1) + nz * ng.next();
    bPrev = b1;
    x0 = x1;
    x1 = x2;
    x2 = x3;
  }
};

// Bottom section: three current-mode full-wave rectifiers (LM3900), each with a
// sliding bias from a second Norton amplifier. VC removes the biases one after
// the other: even harmonics 2, then 4, then 8.
struct VcmBot
{
  enum In { In1, In2, Vc, kIn };
  enum Out { Out_, Sqr, kOut };
  enum Knob { Amount, kKnob };
  static constexpr double kVb = 0.55, kVm = 0.43, kG = 1.2e-6;    // 1M // 10M // 10M as a conductance
  AdaaTable tp, td;        // current of the + input / of the diode against the Thevenin voltage
  struct Stage
  {
    AdaaState ap, ad;
    Slew sl;
    double vcap = 0, vq = 0.0, vn = 0.5, thPrev = 0.5, K = 0.5, ipq = 1e-6, y = 1.0, rfb = 1e6, rvc = 220e3, rf = 2.2e6, aLp = 1.0, lp = 1.0;
  } s[3];
  OnePole hpOut, hpSq;
  Slew slSq;
  double h = 0, knobI = 0, vt = kVt, sq = 0, nz = 0, rNeg = 820e3;
  bool open = false;
  NoiseGen ng;
  void setup(double fs, Rng& r)
  {
    h = 1.0 / fs;
    const double Rt = 1.0 / kG;
    auto solve = [Rt](double x, double nvt, double is) {       // I Rt + nVt ln(1 + I / Is) = x
      if (x <= 0) return 0.0;
      double lo = 0, hi = x / Rt;
      for (int i = 0; i < 70; ++i)
      {
        const double m = 0.5 * (lo + hi);
        (m * Rt + nvt * std::log1p(m / is) > x ? hi : lo) = m;
      }
      return 0.5 * (lo + hi);
    };
    tp.build(-14, 14, 4097, [&](double x) { return solve(x, kVt, 2e-15); });
    td.build(-14, 14, 4097, [&](double x) { return solve(kVm - x, 1.752 * kVt, 2.52e-9); });
    const double rfb[3] = {1e6, 1.5e6, 2.2e6}, rvc[3] = {220e3, 330e3, 470e3};
    for (int i = 0; i < 3; ++i)
    {
      s[i].rfb = rfb[i] * r.tol(0.05);
      s[i].rvc = rvc[i] * r.tol(0.05);
      s[i].rf = 2.2e6 * r.tol(0.05);
      s[i].sl.set(0.5e6, 20e6, fs);
      const double tau = s[i].rf * (i == 0 ? 30e-12 : 2e-12);   // 30 pF on the first stage only
      s[i].aLp = 1.0 - std::exp(-h / tau);
    }
    hpOut.set(4.7, fs);
    hpOut.reset(3.2);           // powered for a long time: the 47 uF already holds the mean
    hpSq.set(0.0047, fs);       // 47 nF / 100k
    slSq.set(0.5e6, 20e6, fs);
    nz = 2.0e-7 * std::sqrt(fs * 0.5);   // 2.2M feedback resistor
    ng.s = uint32_t(r.next());
  }
  void reset() {}
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    open = !(e.patched & (1u << Vc));
    knobI = std::max(0.0, k[Amount] * 1.2 - kVb) / 220e3;
    for (auto& t : s) t.K = 1.0 / (1.0 + fastExp(-t.vq / vt));     // 1 uF: moves by less than 1 mV per control step
  }
  void step(const double* in, double* out)
  {
    const double vc = clampd(kVb + 150e3 * (knobI + (open ? 0.0 : std::max(-knobI, (in[Vc] - kVb) / 100e3))), 0.1, 11.0);
    double src = in[In1] + in[In2];
    for (int i = 0; i < 3; ++i)
    {
      auto& t = s[i];
      // bias amplifier: - input has rfb, the control and -12.5 V / 820k; + input the 1 uF node
      const double vb = clampd(kVb + t.rfb * (t.ipq + 12.55 / rNeg - std::max(0.0, vc - kVb) / t.rvc), 0.14, 11.0);
      // node between the two 10M: pulled up by the bias amplifier through a
      // diode, or floating half way between the two inputs when it blocks
      const double vx = std::max(vb - 0.45, t.vn - 0.5 * t.vq);
      const double ac = src - t.vcap;
      const double th = (ac * 1e-6 + (2.0 * vx + t.vq) * 1e-7) / kG;
      const double ip = t.ap.process(tp, th), id = t.ad.process(td, th);
      // the + current splits between the rectifier and the bias amplifier (1 uF)
      const double iN = ip * t.K, iQ = ip - iN;
      t.ipq = iQ;
      // node voltage for the two capacitors
      const double vn = 0.5 * (th + t.thPrev) - (ip - id) / kG;
      t.thPrev = th;
      t.vn = vn;
      t.vcap += (ac - vn) * h * (1e-6 / 47e-9);
      t.vq = clampd(t.vq + h * 1e6 * (iQ - (vx - vn + t.vq) * 1e-7), -0.2, 0.6);
      const double y = kVm + t.rf * (iN + id) + nz * ng.next();
      t.lp += t.aLp * (clampd(y, 0.1, 11.0) - t.lp);
      t.y = t.sl.process(t.lp);
      src = t.y;
    }
    out[Out_] = hpOut.hp(src);
    // second output: LM3900 without DC feedback, limited by the 4.3 V zener
    const double i = hpSq.hp(src) / 100e3;
    // the 30 pF integrates the input current until the zener conducts: 0.65 V
    // one way, 4.3 V the other
    sq = clampd(sq + h * i / 34e-12, -4.3, 0.65);
    out[Sqr] = slSq.process(kVb - sq);
  }
};

// ============================================================ gain cell (VCA)
// Log / antilog cell with complementary pairs (107A drawing; the 101, 112 and
// 214 boards use the same family). Matched, it is linear whatever the gain;
// what is left is the mismatch of the two halves and the class AB current.
struct GainCell
{
  double eps = 0, iq = 12e-6, off = 0;
  void setup(Rng& r)
  {
    eps = 0.012 * clampd(r.gauss(), -2, 2) * 0.6;      // gain difference of the two halves after trimming
    off = 8e-9 * clampd(r.gauss(), -2, 2);             // control feed-through current
  }
  // current in -> current out for a gain g
  double process(double i, double g) const { return g * (i + eps * 0.5 * (std::sqrt(i * i + iq * iq) - iq) + off); }
};

// ===================================================== 112 Variable Q VCF (VCFQ)
struct Vcfq
{
  enum In { In_, Agc, Trig, Oct, Vcf, Vcq, kIn };
  enum Out { Low, Band, High, Notch, kOut };
  enum Knob { Freq, Gain, VcfAmt, Q, Range, kKnob };
  static constexpr double kR = 47e3;
  GainCell cq, c1, c2;
  OnePole agcHp;
  NoiseGen ng;
  double h = 0, C1 = 220e-12, C2 = 220e-12, w1 = 0, w2 = 0, nz = 0, scale = 1, tune = 0, vt = kVt, aTrig = 0;
  double bp = 0, lp = 0, trigZ = 0, trigPrev = 0, kF = 0, kA = 0, kQ = 0, gIn = 0, excess = 0.0, qFloor = 0.0025;
  bool ping = false;
  void setup(double fs, Rng& r)
  {
    h = 1.0 / fs;
    cq.setup(r);
    c1.setup(r);
    c2.setup(r);
    C1 = r.tol(0.03);
    C2 = r.tol(0.03);
    scale = 1.0 + 0.004 * clampd(r.gauss(), -2, 2);    // SCALE trimmer
    tune = 0.02 * r.gauss();
    agcHp.set(0.0147, fs);          // 100 nF / 147k
    nz = 60e-9 * std::sqrt(fs * 0.5);
    ng.s = uint32_t(r.next());
    aTrig = std::exp(-h / 1.5e-4);  // 1 nF / 150k
  }
  void reset() { bp = lp = 0; ping = false; }
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    kF = (k[Freq] - 10.0) * 1.0;                    // 10 dial divisions = 10 octaves under 15.4 kHz
    kA = k[VcfAmt] * 2.1;
    kQ = k[Q] * 1.2;
    gIn = k[Gain] * 0.1;
    const double c = k[Range] > 0.5 ? 100.22e-9 : 220e-12;    // VCFX: 100 nF added
    w1 = 0.5 * h / (kR * c * C1);
    w2 = 0.5 * h / (kR * c * C2);
  }
  void step(const double* in, double* out)
  {
    // exponential laws of the cells; 1 V/oct goes through the SCALE network and
    // is not temperature compensated (kT/q drift, 3300 ppm/K)
    const double v = clampd((in[Oct] + kA * in[Vcf]) * scale + kF + tune, -18.0, 1.3) * (kVt / vt);
    const double gf = fastExp2(v);
    const double gq = std::min(1.3, fastExp(-0.02153 * (kQ + 2.13 * in[Vcq]) / vt));

    // ---- trigger latch: holds until the low-pass output has swung to -2.9 V,
    // so a ping has the same size at any frequency
    trigZ = aTrig * (trigZ + in[Trig] - trigPrev);
    trigPrev = in[Trig];
    if (trigZ > 1.2) ping = true;
    else if (ping && lp < -2.9) ping = false;
    const double tr = ping ? 4.5 : 0.0;

    // ---- state variable loop, trapezoidal, zero delay
    const double iA = agcHp.hp(in[Agc]);
    const double u = gIn * in[In_] - tr + nz * ng.next();
    double g1 = w1 * gf, g2 = w2 * gf;
    g1 *= 1.0 + g1 * g1 * (1.0 / 3.0);                       // tan() prewarp, enough up to fs / 8
    g2 *= 1.0 + g2 * g2 * (1.0 / 3.0);
    g1 = std::min(g1, 2.0);
    g2 = std::min(g2, 2.0);
    const double dmp = gq + qFloor + excess * gf;
    const double s1 = bp, s2 = lp;                           // integrator states
    // cell asymmetry evaluated on the previous drive (small correction)
    const double hp0 = (u - (dmp + g2) * s1 - gq * iA - s2) / (1.0 + g1 * (dmp + g2));
    double hp = opClip(hp0);
    const double hA = kR * c1.process(hp / kR, 1.0);
    double b = opClip(s1 + g1 * hA);
    const double bA = kR * c2.process(b / kR, 1.0);
    double l = opClip(s2 + g2 * bA);
    bp = clampd(2.0 * b - s1, -kRail, kRail);
    lp = clampd(2.0 * l - s2, -kRail, kRail);
    out[Low] = l;
    out[Band] = b;
    out[High] = hp;
    out[Notch] = opClip(gq * (b + iA) - gIn * in[In_]);
  }
};

// ================================================= 202 Resonant Equalizer
// Ten band-passes inside one feedback loop: each knob pans the band's input
// between the source and the (inverted) output sum. Linear network solved
// without delay; the source resistance of each 50k pot is part of its band.
struct ResEq
{
  enum In { In_, kIn };
  enum Out { Out_, Up, Down, kOut };
  enum Knob { B0, B1, B2, B3, B4, B5, B6, B7, B8, B9, Level, kKnob };
  struct Band { bool inic; double r1, r2, r3, c, rs; };
  static const Band& band(int i)
  {
    static const Band b[10] = {{false, 39e3, 91e3, 510e3, 47e-9, 47e3}, {false, 51e3, 30e3, 680e3, 22e-9, 47e3},
                               {false, 62e3, 36e3, 820e3, 10e-9, 47e3}, {false, 68e3, 43e3, 910e3, 4.7e-9, 47e3},
                               {false, 36e3, 22e3, 510e3, 4.7e-9, 47e3}, {false, 43e3, 24e3, 560e3, 2.2e-9, 47e3},
                               {false, 47e3, 27e3, 620e3, 1e-9, 47e3}, {true, 82e3, 16.5e3, 10e3, 680e-12, 33e3},
                               {true, 130e3, 16.5e3, 10e3, 220e-12, 33e3}, {true, 68e3, 15.4e3, 10e3, 220e-12, 22e3}};
    return b[i];
  }
  double fs = 48000, tolC[10], tolR[10], tolQ[10];
  // per band, transposed direct form II: y = b0 x + z1; x = a e + (1 - a) j
  alignas(16) double b0[10] = {}, a1[10] = {}, a2[10] = {}, z1[10] = {}, z2[10] = {}, pan[10] = {}, mixG[10] = {};
  double gJ = 0, knobPrev[10], level = 1;
  OnePole cUp, cDn;
  NoiseGen ng;
  double nz = 0;
  void setup(double fs_, Rng& r)
  {
    fs = fs_;
    for (int i = 0; i < 10; ++i)
    {
      tolC[i] = r.tol(0.05);
      tolR[i] = r.tol(0.02);
      tolQ[i] = r.tol(0.02);
      knobPrev[i] = -1;
    }
    cUp.set(4.7e-6 * 8.1e3, fs);      // 4.7 uF into the paralleled band resistors
    cDn.set(4.7e-6 * 8.9e3, fs);
    ng.s = uint32_t(r.next());
    nz = 90e-9 * std::sqrt(fs * 0.5);
  }
  void reset()
  {
    for (int i = 0; i < 10; ++i) z1[i] = z2[i] = 0;
    cUp.reset();
    cDn.reset();
  }
  void coef(int i, double a)
  {
    const Band& b = band(i);
    a = clampd(a, 1e-4, 1.0 - 1e-4);
    const double rp = 50e3 * a * (1.0 - a), C = b.c * tolC[i];
    // H(s) = -K s w0/Q / (s^2 + s w0/Q + w0^2), as the positive gain of the inverting comb stage
    double w0, invQ, gain;
    if (!b.inic)
    {
      const double r1 = (b.r1 + rp) * tolR[i], rq = r1 * b.r2 / (r1 + b.r2), r3 = b.r3 * tolQ[i];
      w0 = 1.0 / (C * std::sqrt(rq * r3));
      invQ = 2.0 * std::sqrt(rq / r3);
      gain = r3 / (2.0 * r1);
    }
    else
    {
      // series R1 + pot + C into the converter, R1 // C on the + input
      const double ra = (b.r1 + rp) * tolR[i], rb = b.r1, k = b.r2 / b.r3 * (1.0 + 0.15 * (tolQ[i] - 1.0));
      const double s1 = C * (ra + rb) - k * C * rb, s2 = C * C * ra * rb;
      w0 = 1.0 / std::sqrt(s2);
      invQ = s1 * w0;
      gain = k * C * rb / s1;
    }
    const double g = std::tan(std::min(1.5, 0.5 * w0 / fs)), n = 1.0 / (1.0 + g * invQ + g * g);
    b0[i] = gain * g * invQ * n;
    a1[i] = 2.0 * (g * g - 1.0) * n;
    a2[i] = (1.0 - g * invQ + g * g) * n;
    pan[i] = a;
    mixG[i] = 47e3 / b.rs;
  }
  void update(const double* k, const Env&)
  {
    bool ch = false;
    for (int i = 0; i < 10; ++i)
    {
      const double a = 0.5 + 0.05 * k[i];        // dial -10 .. +10
      if (std::abs(a - knobPrev[i]) > 1e-9) { coef(i, a); knobPrev[i] = a; ch = true; }
    }
    level = k[Level] * 0.1;
    if (ch)
    {
      gJ = 1.0;
      for (int i = 0; i < 10; ++i) gJ += mixG[i] * b0[i] * (1.0 - pan[i]);
    }
  }
  void step(const double* in, double* out)
  {
    const double e = level * in[In_] + nz * ng.next();
    // j = -sum(mix (b0 (a e + (1 - a) j) + z1)): one linear equation
    double su = 0, sd = 0;
    for (int i = 0; i < 10; i += 2)
    {
      sd += mixG[i] * (b0[i] * pan[i] * e + z1[i]);
      su += mixG[i + 1] * (b0[i + 1] * pan[i + 1] * e + z1[i + 1]);
    }
    const double j = opClip(-(su + sd) / gJ);
    double up = 0, dn = 0;
    for (int i = 0; i < 10; ++i)
    {
      const double x = pan[i] * e + (1.0 - pan[i]) * j;
      const double y = opClip(b0[i] * x + z1[i]);
      z1[i] = z2[i] - a1[i] * y;
      z2[i] = -b0[i] * x - a2[i] * y;
      (i & 1 ? up : dn) += mixG[i] * y;
    }
    out[Up] = opClip(cUp.hp(up));
    out[Down] = opClip(cDn.hp(dn));
    out[Out_] = -j;
  }
};

// =============================================== 92 Smooth & Stepped Generator
struct SsgCore
{
  // rate law: the LM3900 closes its loop on the junction of the 3080's bias
  // input through 82k, which makes the current exponential in the knob
  static double current(double knob, double vcOct) { const double i = 1e-3 * fastExp(-13.4 * (1.0 - knob) + vcOct); return i / (1.0 + i / 1.4e-3); }
};
struct Ssg
{
  enum In { SmIn, SmVc, Hold, StIn, StVc, Sample, kIn };
  enum Out { Smooth, SmCyc, Stepped, StCyc, Coupler, Hot, kOut };
  enum Knob { SmRate, SmAmt, StRate, StAmt, kKnob };
  double h = 0, cS = 100e-9, cT = 220e-9, oS = 0, oT = 0, leakS = 0, leakT = 0, pulseT = 1e-3, vt = kVt;
  double sm = 0, st = 0, sS = 0, sT = 0, gS = 0, gT = 0, pulse = 0, sampZ = 0, sampPrev = 0, aTrig = 0;
  bool cs = true, ct = true;
  Slew slC, slS, slT;
  NoiseGen ng;
  void setup(double fs, Rng& r)
  {
    h = 1.0 / fs;
    cS = 100e-9 * r.tol(0.1);
    cT = 220e-9 * r.tol(0.1);
    oS = 2e-3 * clampd(r.gauss(), -2, 2);
    oT = 2e-3 * clampd(r.gauss(), -2, 2);
    leakS = 1e-9 * r.gauss() / cS;       // gate and bias leakage: droop while holding
    leakT = 1e-9 * r.gauss() / cT;
    pulseT = 1e-3 * r.tol(0.15);
    aTrig = std::exp(-h / 1.0e-4);
    slC.set(0.5e6, 0.5e6, fs);
    slS.set(0.5e6, 20e6, fs);
    slT = slS;
    ng.s = uint32_t(r.next());
  }
  void reset() { sm = st = 0; pulse = 0; }
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    sS = 0.1 * k[SmRate];
    sT = 0.1 * k[StRate];
    gS = k[SmAmt] * 0.82 * kVt / vt * 1.43;     // 82k / 2.7M per volt over kT/q
    gT = k[StAmt] * 0.82 * kVt / vt * 1.43;
  }
  static bool schmitt(bool s, double v) { return s ? v < 4.32 : v < -0.43; }
  void step(const double* in, double* out)
  {
    const double a = 0.5 / vt, nz = 2e-5 * ng.next();
    if (in[Hold] > 1.9) sm += leakS * h;
    else sm = otaSlewStep(sm, in[SmIn] + oS + nz, a, SsgCore::current(sS, gS * in[SmVc]) / cS * h);
    sampZ = aTrig * (sampZ + in[Sample] - sampPrev);
    sampPrev = in[Sample];
    if (sampZ > 1.2 && pulse <= 0.0) pulse = pulseT;
    if (pulse > 0.0)
    {
      const double dt = std::min(pulse, h);
      pulse -= h;
      st = otaSlewStep(st, in[StIn] + oT + nz, a, SsgCore::current(sT, gT * in[StVc]) / cT * dt);
      if (pulse <= 0.0 && sampZ > 1.2) sampZ = 0.0;
    }
    else st += leakT * h;
    sm = clampd(sm, -10.8, kRail);
    st = clampd(st, -10.8, kRail);
    cs = schmitt(cs, sm);
    ct = schmitt(ct, st);
    out[Smooth] = sm;
    out[Stepped] = st;
    out[SmCyc] = slS.process(cs ? 10.3 : -11.0);
    out[StCyc] = slT.process(ct ? 10.3 : -11.0);
    const double hot = slC.process(st > sm ? kRail : -kRail);
    out[Hot] = hot;
    out[Coupler] = std::max(0.0, hot - 0.6) * 0.5;
  }
};

// ============================================== 97 Noise + Random Voltage Gen.
// Avalanche transistor, LM3900 amplifiers, noise-modulated ramp used as sample
// source, S&H; the RVG is a Smooth & Stepped circuit patched internally.
struct RandomSource
{
  enum In { Vc, Trig, kIn };
  enum Out { White, Pink, Src, Sh, RSmooth, RStepped, RPulse, kOut };
  enum Knob { Rate, VcAmt, kKnob };
  double h = 0, wG = 0, vt = kVt, sR = 0, gR = 0, cS = 100e-9, cT = 220e-9;
  OnePole wLp, pkHp, pkLp, nsHp;
  Slew slW, slP;
  NoiseGen ng;
  double src = 2.5, sh = 0, trigPrev = 0, trigZ = 0, aTrig = 0, acq = 0, sm = 0, st = 1, pulse = 0;
  bool up = true;
  void setup(double fs, Rng& r)
  {
    h = 1.0 / fs;
    ng.s = uint32_t(r.next());
    wG = 1.25 * std::sqrt(fs / 48000.0) * r.tol(0.2);     // 1.2 V rms in 20 kHz (H-NOI-1: level not on the drawing)
    wLp.set(1e-5, fs);                // 1M // 10 pF
    pkHp.set(0.015, fs);              // 1 uF / 15k
    pkLp.set(2.2e-3, fs);             // 1M // 2.2 nF: a single pole, the Serge "pink"
    nsHp.set(3.3e-4, fs);
    slW.set(0.5e6, 20e6, fs);
    cS = 100e-9 * r.tol(0.1);
    cT = 220e-9 * r.tol(0.1);
    aTrig = std::exp(-h / 1e-4);
  }
  void reset() {}
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    sR = 0.1 * k[Rate];
    gR = k[VcAmt] * 1.174 * kVt / vt;
  }
  void step(const double* in, double* out)
  {
    const double w = slW.process(clampd(wLp.lp(wG * ng.gauss()), -5.0, 5.0));
    const double p = clampd(pkLp.lp(pkHp.hp(w)) * 18.0, -5.5, 5.5);
    out[White] = w;
    out[Pink] = p;
    // ramp oscillator whose rate is the noise: equiprobable between 0 and 5 V
    const double rate = 9e3 * (1.0 + 0.45 * p) + 6e3 * nsHp.hp(w);
    src += h * (up ? 2.2e5 : -std::max(200.0, rate * 2.0));
    if (src > 5.0) { src = 5.0; up = false; }
    else if (src < 0.0) { src = 0.0; up = true; }
    out[Src] = src;
    // sample and hold: 8.2k into 100 nF (4007), 8 ms aperture limited by the one-shot
    trigZ = aTrig * (trigZ + in[Trig] - trigPrev);
    trigPrev = in[Trig];
    if (trigZ > 1.2 && acq <= 0.0) { acq = 1e-3; held = src; }
    if (acq > 0.0) { acq -= h; sh += (held - sh) * std::min(1.0, h / 2.0e-4); }
    out[Sh] = sh;
    // RVG: stepped samples the ramp each time the smooth output catches up with it
    const double s = SsgCore::current(0.25 + 0.6 * sR, gR * in[Vc]);
    sm = otaSlewStep(sm, st, 0.5 / vt, s / cS * h);
    if (pulse > 0.0) { pulse -= h; st = otaSlewStep(st, held2, 0.5 / vt, 1e-3 / cT * h); }
    else if (std::abs(sm - st) < 0.06) { pulse = 1.2e-3; held2 = src; }
    out[RSmooth] = sm;
    out[RStepped] = st;
    out[RPulse] = pulse > 0.0 ? 5.0 : 0.0;
  }
  double held = 0, held2 = 2.0;
};

// ============================================================ R6 Ring Modulator
struct Ring
{
  enum In { X, Y, VcX, VcY, kIn };
  enum Out { Out_, kOut };
  enum Knob { Bal, kKnob };
  OnePole xHp, yHp;
  OtaDrive ota;
  double i0 = 0, vt = kVt, b = 0, trimI = 1, trimV = 0, lp = 0, aLp = 1;
  Slew sl;
  void setup(double fs, Rng& r)
  {
    xHp.set(0.0321, fs);       // 470 nF / 68k
    yHp.set(0.022, fs);
    ota.setup(fs, r);
    trimI = 1.0 + 0.01 * clampd(r.gauss(), -2, 2);     // carrier null left after trimming: ~ -40 dB
    trimV = 0.4e-3 * clampd(r.gauss(), -2, 2);
    sl.set(0.5e6, 0.5e6, fs);                          // LM307
    aLp = 1.0 - std::exp(-1.0 / (fs * 68e3 * 47e-12));
  }
  void reset() {}
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    b = (10.0 - k[Bal]) * 0.012;
    // nulled by ear at about 1.5 V, where the pair already compresses by 0.5 %
    i0 = 2.01 * trimI * 2.0 * kVt / (0.00483 * 68e3);
  }
  void step(const double* in, double* out)
  {
    const double x = xHp.hp(in[X]), y = yHp.hp(in[Y]);
    const double vb = 0.0204 * (y - in[VcX]) + b + trimV;
    const double iabc = i0 / (1.0 + fastExp(vb / vt));
    const double i = ota.current(0.00483 * x - 0.0022 * in[VcY], iabc, vt);
    lp += aLp * (68e3 * i - lp);
    out[Out_] = sl.process(opClip(x - lp));
  }
};

// ================================================ 214 Dual VCA, 101 / 102 UAP
// control law of the catalogue: 12 dB per volt, closing fast under 0.5 V,
// at most a gain of two
inline double vcaGain(double v, double vt)
{
  const double q = v < 2.0 ? v - 6.0 * 0.12 * softplus((0.5 - v) / 0.12) : v;
  return std::min(2.0, fastExp((q - 5.0) * 1.3816 * kVt / vt));
}
struct Vca
{
  enum In { In_, Vc, kIn };
  enum Out { Out_, kOut };
  enum Knob { Gain, kKnob };
  GainCell c;
  OnePole hp;
  NoiseGen ng;
  double k0 = 0, vt = kVt, nz = 0;
  void setup(double fs, Rng& r)
  {
    c.setup(r);
    hp.set(0.022, fs);           // 220 nF / 100k
    nz = 45e-9 * std::sqrt(fs * 0.5);
    ng.s = uint32_t(r.next());
  }
  void reset() {}
  void update(const double* k, const Env& e) { vt = e.vt; k0 = 0.5 * k[Gain]; }
  void step(const double* in, double* out)
  {
    const double g = vcaGain(in[Vc] + k0, vt);
    out[Out_] = opClip(100e3 * c.process(hp.hp(in[In_]) * 1e-5, g) + nz * ng.next());
  }
};
// Universal Audio Processor: two VCAs whose control voltages also pass through
// the equal-power pair. In 2 is normalled to In 1 (panner); both outputs also
// meet on MIX (cross-fader).
struct Uap
{
  enum In { In1, In2, Vc1, Vc2, Pan, kIn };
  enum Out { Out1, Out2, Mix, kOut };
  enum Knob { Gain1, Gain2, PanK, kKnob };
  GainCell c1, c2;
  OnePole h1, h2;
  NoiseGen ng;
  double k1 = 0, k2 = 0, p0 = 0, vt = kVt, nz = 0;
  bool norm = true, normVc = true;
  void setup(double fs, Rng& r)
  {
    c1.setup(r);
    c2.setup(r);
    h1.set(0.022, fs);
    h2.set(0.022, fs);
    nz = 45e-9 * std::sqrt(fs * 0.5);
    ng.s = uint32_t(r.next());
  }
  void reset() {}
  void update(const double* k, const Env& e)
  {
    vt = e.vt;
    k1 = 0.5 * k[Gain1];
    k2 = 0.5 * k[Gain2];
    p0 = 0.5 + 0.05 * k[PanK];
    norm = !(e.patched & (1u << In2));
    normVc = !(e.patched & (1u << Vc2));
  }
  void step(const double* in, double* out)
  {
    // the 102 pair linearises the share of current, the square root comes from
    // halving the log voltage: constant power
    const double p = clampd(p0 + 0.1 * in[Pan], 0.0, 1.0);
    const double g1 = vcaGain(in[Vc1] + k1, vt) * std::sqrt(1.0 - p) * 1.41421356;
    const double g2 = vcaGain((normVc ? in[Vc1] : in[Vc2]) + k2, vt) * std::sqrt(p) * 1.41421356;
    const double a = opClip(100e3 * c1.process(h1.hp(in[In1]) * 1e-5, g1) + nz * ng.next());
    const double b = opClip(100e3 * c2.process(h2.hp(norm ? in[In1] : in[In2]) * 1e-5, g2) + nz * ng.next());
    out[Out1] = a;
    out[Out2] = b;
    out[Mix] = opClip(a + b);
  }
};

// ================================================ R11 Comparator, Schmitt trigger
struct Comp
{
  enum In { A, B, kIn };
  enum Out { Out_, kOut };
  enum Knob { Thresh, kKnob };
  BlepOut bl;
  OnePole spd;
  double off = 0, hys = 0.23, th = 0, up = 0, dPrev = -1, y = 0, yPrev = 0;
  bool s = false;
  void setup(double fs, Rng& r)
  {
    off = 0.03 * clampd(r.gauss(), -2, 2);     // trimmer
    hys = 0.23 * r.tol(0.1);                   // 22M from a 5 V swing against 1M
    up = 0.5e6 / fs;
    spd.set(220e-12 * 220e3, fs);
  }
  void reset() {}
  void update(const double* k, const Env&) { th = k[Thresh] * 0.732; }      // 0 .. 6 V through 820k
  void step(const double* in, double* out)
  {
    // the 220 pF / 220k path sharpens the decision on the - input
    const double b = in[B] + 4.5 * spd.hp(in[B]);
    const double d = in[A] - b - th + off + (s ? hys : 0.0);
    const bool n = d > 0.0;
    if (!n && s)
    {
      bl.step(-y, std::abs(dPrev - d) > 1e-12 ? clampd(-d / (dPrev - d), 0.0, 0.999) : 0.0);
      y = 0.0;
    }
    else if (n) y = std::min(5.0, y + up * (!s && d - dPrev > 1e-12 ? clampd(d / (d - dPrev), 0.0, 1.0) : 1.0));
    s = n;
    dPrev = d;
    out[Out_] = bl.process(y);
  }
};
struct Schmitt
{
  enum In { In_, kIn };
  enum Out { Out_, kOut };
  enum Knob { kKnob };
  BlepOut bl;
  double up = 0, y = 5, prev = 0;
  bool s = true;
  void setup(double fs, Rng&) { up = 0.5e6 / fs; }
  void reset() {}
  void update(const double*, const Env&) {}
  void step(const double* in, double* out)
  {
    const double v = in[In_];
    if (s && v > 4.3)
    {
      s = false;
      bl.step(-y, v - prev > 1e-12 ? clampd((v - 4.3) / (v - prev), 0.0, 0.999) : 0.0);
      y = 0.0;
    }
    else if (!s && v < 0.6) s = true;
    if (s) y = std::min(5.0, y + up);
    prev = v;
    out[Out_] = bl.process(y);
  }
};

// ======================================= R1 Processor, R3 Peak & Trough, mixers
struct Proc
{
  enum In { A, B, kIn };
  enum Out { Out_, kOut };
  enum Knob { GA, GB, Offset, kKnob };
  double ga = 0, gb = 0, o = 0, t1 = 1, t2 = 1;
  Slew sl;
  void setup(double fs, Rng& r)
  {
    t1 = r.tol(0.02);
    t2 = r.tol(0.02);
    sl.set(0.5e6, 0.5e6, fs);          // 741 class amplifier (H-PRC-1)
  }
  void reset() {}
  void update(const double* k, const Env&) { ga = k[GA] * t1; gb = k[GB] * t2; o = k[Offset]; }
  void step(const double* in, double* out) { out[Out_] = sl.process(opClip(ga * in[A] + gb * in[B] + o)); }
};
struct PeakTrough
{
  enum In { A, B, C, kIn };
  enum Out { Peak, Trough, kOut };
  enum Knob { kKnob };
  uint32_t p = 0;
  void setup(double, Rng&) {}
  void reset() {}
  void update(const double*, const Env& e) { p = e.patched; }
  // diode OR inside an op-amp loop: the junctions leave a knee of a few mV
  static double smax(double a, double b)
  {
    const double d = std::abs(a - b), m = std::max(a, b);
    return d > 0.04 ? m : m + (0.04 - d) * (0.04 - d) * 6.25;
  }
  void step(const double* in, double* out)
  {
    double hi = 0, lo = 0;
    bool any = false;
    for (int i = 0; i < 3; ++i)
      if (p & (1u << i))
      {
        hi = any ? smax(hi, in[i]) : in[i];
        lo = any ? -smax(-lo, -in[i]) : in[i];
        any = true;
      }
    out[Peak] = hi;
    out[Trough] = lo;
  }
};
struct Mixer
{
  enum In { A, B, C, D, kIn };
  enum Out { Out_, kOut };
  enum Knob { GA, GB, GC, GD, kKnob };
  double g[4] = {}, t[4] = {1, 1, 1, 1}, nz = 0;
  NoiseGen ng;
  void setup(double fs, Rng& r)
  {
    for (double& x : t) x = r.tol(0.05);
    nz = 60e-9 * std::sqrt(fs * 0.5);
    ng.s = uint32_t(r.next());
  }
  void reset() {}
  void update(const double* k, const Env&)
  {
    for (int i = 0; i < 4; ++i) { const double x = 0.1 * k[i]; g[i] = t[i] * x * (0.3 + 0.7 * x); }   // loaded linear pots
  }
  void step(const double* in, double* out) { out[Out_] = opClip(g[0] * in[A] + g[1] * in[B] + g[2] * in[C] + g[3] * in[D] + nz * ng.next()); }
};

} // namespace serge
