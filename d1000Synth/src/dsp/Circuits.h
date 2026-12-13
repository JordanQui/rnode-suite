// Component models of the D-1K: a circuit model of the Metasonix D-1000
// vacuum tube drum machine (2010).
//
// What is known of the hardware (Metasonix announcement, reviews): four
// voices, each built around a vacuum tube. Two tunable drums and a "harder"
// snare, each a tube RINGING BANDPASS FILTER tunable by CV from below 20 Hz to
// over 2 kHz, resonance set by internal trimmers; a cymbal made of WHITE NOISE
// GATED BY A PENTODE, attack from a click to a "whoosh" (knob + CV); one mix
// output through a SINGLE TUBE PREAMP that the mix levels overdrive; a 12-16
// VAC wall adapter (low plate voltages, starved tubes: Metasonix's sound).
// No schematic was ever published: the circuits below are a reconstruction of
// the classic way to build those functions with tubes (Wurlitzer Sideman era
// twin-T ringing oscillators, 6AS6-style suppressor-grid gates), solved at the
// component level.
//
//   TRIG ─ Rt ─┐            B+ (doubler, filtered per stage)
//              │             │ Rp
//              ├── grid ─[PENTODE]── plate ─ Cc ─┬─ R1 ─┬─ R2 ─┐
//              │      Rk‖Ck │                     │     C3      │
//              │            ⏚                     └─ C1 ─┬─ C2 ─┤
//              │                                         R3     │
//              └──────────────── twin-T output ─────────────────┘
//
//  Drum voice: an inverting pentode stage with a twin-T notch network in its
//  feedback loop. At the notch frequency the negative feedback vanishes: the
//  loop rings like a bandpass filter, Q ~ (gain + 1) / 4 with a balanced
//  network; the trimmer R3 unbalances the twin-T, the notch flips phase and
//  the loop runs up to the edge of oscillation (long decays). The three
//  resistors are light dependent resistors lit by the tune CV (the classic
//  way to make a tube filter voltage controlled): fast to go down, slow to
//  come back up (the pitch falls back slowly after a sweep), never quite
//  matched (Q moves along the range). The tube is starved (plate ~25 V): it
//  clips softly at the plate knee, hard at cutoff, the grid conducts on
//  positive swings and pumps the coupling capacitors (bias shift after a hard
//  hit), the cathode capacitor charges (the gain sags for a moment).
//
//  Everything is solved as a circuit simulator would: modified nodal analysis,
//  trapezoidal companion models of the capacitors, Newton-Raphson on the full
//  nonlinear network at every sample, in double precision.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace d1k
{

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float clampf(float x, float a, float b) { return std::min(std::max(x, a), b); }

// bounded tanh (Pade approximant)
inline float softSat(float x)
{
  x = clampf(x, -3.f, 3.f);
  const float x2 = x * x;
  return x * (27.f + x2) / (27.f + 9.f * x2);
}

// softplus and its derivative (logistic), overflow safe
inline double softplus(double x) { return x > 30.0 ? x : (x < -30.0 ? std::exp(x) : std::log1p(std::exp(x))); }
inline double logistic(double x) { return 1.0 / (1.0 + std::exp(-x)); }
// both at once (one exponential)
inline void softplus2(double x, double& sp, double& sg)
{
  if (x > 30.0)
  {
    sp = x;
    sg = 1.0;
    return;
  }
  const double e = std::exp(x);
  sp = x < -30.0 ? e : std::log1p(e);
  sg = e / (1.0 + e);
}

// ---------------------------------------------------------------------------
// Tube models (Norman Koren's equations, SPICE-proven, smooth: usable inside
// Newton iterations). Currents in amperes, voltages in volts.

struct TubeI
{
  double ip = 0, dIpDg = 0, dIpDp = 0; // plate current and partials (vgk, vpk)
  double ig = 0, dIgDg = 0;            // grid current
};

// Grid conduction: the grid behaves like a diode towards the cathode once it
// rises to about 0 V (nanoamps below -0.5 V). Smooth exponential corner then
// an ohmic slope (the space charge resistance, ~1.5 kOhm for small tubes).
inline void gridCurrent(double vgk, double gOn, double& ig, double& dig)
{
  constexpr double w = 0.05, v0 = 0.1;
  const double x = (vgk - v0) / w;
  if (x < -40.0)
  {
    ig = dig = 0.0; // far below the contact potential: nothing flows
    return;
  }
  double sp, sg;
  softplus2(x, sp, sg);
  ig = gOn * w * sp;
  dig = gOn * sg;
}

// Small sharp-cutoff pentode (6AK5 / EF95 class) run at low voltage. The
// screen sits at a fixed fraction of the stage supply. Parameters fitted for
// ~0.6 mA at -1 V grid, 40 V screen, gm ~ 1.3 mA/V, cutoff ~ -1.4 V, a plate
// knee around 8 V (it bottoms out softly when the plate swings low).
struct Pentode
{
  double mu = 28.0, kp = 55.0, ex = 1.35, kg1 = 1600.0, kvb = 7.0;
  double gridOn = 1.0 / 1500.0;
  double scale = 1.0; // emission (tube to tube spread, ageing)

  void eval(double vgk, double vpk, double vg2, TubeI& t) const
  {
    const double x = kp * (1.0 / mu + vgk / vg2);
    double sp, de1;
    softplus2(x, sp, de1);
    const double e1 = vg2 / kp * sp;
    const double vp = vpk > 0.0 ? vpk : 0.0;
    const double at = std::atan(vp / kvb);
    const double dat = vpk > 0.0 ? (1.0 / kvb) / (1.0 + (vp / kvb) * (vp / kvb)) : 0.0;
    const double k = 2.0 * scale / kg1;
    const double pw = e1 > 1e-12 ? std::exp(ex * std::log(e1)) : 0.0;
    const double dpw = e1 > 1e-12 ? ex * pw / e1 : 0.0;
    t.ip = k * pw * at;
    t.dIpDg = k * dpw * de1 * at;
    t.dIpDp = k * pw * dat;
    gridCurrent(vgk, gridOn, t.ig, t.dIgDg);
  }
};

// 12AX7-class triode (Koren's published 12AX7 fit), starved at ~45 V: the
// preamp of the mix output.
struct Triode
{
  double mu = 100.0, ex = 1.4, kg1 = 1060.0, kp = 600.0, kvb = 300.0;
  double gridOn = 1.0 / 2000.0;
  double scale = 1.0;

  void eval(double vgk, double vpk, TubeI& t) const
  {
    const double vp = std::max(vpk, 1e-3);
    const double r = std::sqrt(kvb + vp * vp);
    const double x = kp * (1.0 / mu + vgk / r);
    double sp, sg;
    softplus2(x, sp, sg);
    const double e1 = vp / kp * sp;
    // d e1 / d vg, d e1 / d vp
    const double de1g = vp / kp * sg * kp / r;
    const double de1p = sp / kp + vp / kp * sg * kp * (-vgk * vp / (r * r * r));
    const double k = 2.0 * scale / kg1;
    if (e1 <= 1e-12)
    {
      t.ip = t.dIpDg = t.dIpDp = 0.0;
    }
    else
    {
      const double pw = std::exp(ex * std::log(e1));
      const double dpw = ex * pw / e1;
      t.ip = k * pw;
      t.dIpDg = k * dpw * de1g;
      t.dIpDp = k * dpw * de1p;
    }
    gridCurrent(vgk, gridOn, t.ig, t.dIgDg);
  }
};

// ---------------------------------------------------------------------------
// Trigger transistor: NPN with an emitter resistor, base fed by the trigger
// pulse through a coupling capacitor (exponential decay). Its collector sinks
// current from the node it kicks (through a diode: no load when off).
// Ebers-Moll emitter junction with the emitter resistor: Ie = (Vb - Vbe) / Re,
// Vbe = n Vt ln(1 + Ie / Is), solved by Newton. Below ~0.5 V nothing flows
// (soft hits fade into the Vbe threshold), above it the current is linear.
// Saturation: the collector current collapses when Vce falls under ~0.2 V.
struct TriggerTransistor
{
  double re = 4.7e3, is = 1e-14, nvt = 0.0262, alpha = 0.995;

  // emitter current for a base voltage
  double emitter(double vb) const
  {
    if (vb < 0.3) return 0.0;
    double ie = std::max(1e-9, (vb - 0.65) / re);
    for (int i = 0; i < 30; ++i)
    {
      const double vbe = nvt * std::log1p(ie / is);
      const double f = ie * re + vbe - vb;
      const double d = re + nvt / (is + ie);
      const double nie = std::max(1e-15, ie - f / d);
      if (std::abs(nie - ie) < 1e-12) { ie = nie; break; }
      ie = nie;
    }
    return ie;
  }
  // collector current sunk from a node at vc (emitter at ve), and slope
  double collector(double ie, double vc, double& slope) const
  {
    const double ve = ie * re;
    const double vce = vc - ve;
    if (ie <= 0.0 || vce <= 0.0)
    {
      slope = 0.0;
      return 0.0;
    }
    constexpr double knee = 0.2;
    const double t = std::tanh(vce / knee);
    slope = alpha * ie * (1.0 - t * t) / knee;
    return alpha * ie * t;
  }
};

// ---------------------------------------------------------------------------
// Dense Newton / MNA helpers. N small (<= 8): plain Gaussian elimination with
// partial pivoting, in double.
template <int N>
inline bool solveLinear(double (&A)[N][N], double (&b)[N])
{
  for (int c = 0; c < N; ++c)
  {
    int piv = c;
    double best = std::abs(A[c][c]);
    for (int r = c + 1; r < N; ++r)
      if (std::abs(A[r][c]) > best)
      {
        best = std::abs(A[r][c]);
        piv = r;
      }
    if (best < 1e-30) return false;
    if (piv != c)
    {
      for (int k = 0; k < N; ++k) std::swap(A[c][k], A[piv][k]);
      std::swap(b[c], b[piv]);
    }
    const double inv = 1.0 / A[c][c];
    for (int r = c + 1; r < N; ++r)
    {
      const double f = A[r][c] * inv;
      if (f == 0.0) continue;
      for (int k = c + 1; k < N; ++k) A[r][k] -= f * A[c][k];
      b[r] -= f * b[c];
    }
  }
  for (int r = N - 1; r >= 0; --r)
  {
    double s = b[r];
    for (int k = r + 1; k < N; ++k) s -= A[r][k] * b[k];
    b[r] = s / A[r][r];
  }
  return true;
}

// Conductance stamp between nodes a and b (-1 = ground)
template <int N>
inline void stampG(double (&G)[N][N], int a, int b, double g)
{
  if (a >= 0) G[a][a] += g;
  if (b >= 0) G[b][b] += g;
  if (a >= 0 && b >= 0)
  {
    G[a][b] -= g;
    G[b][a] -= g;
  }
}

// Trapezoidal capacitor between a and b: conductance 2C/T in G, history
// current in the right hand side. s = 2C/T v + i (updated after each step).
struct TrapCap
{
  int a = -1, b = -1;
  double c = 0.0, g = 0.0, s = 0.0;
  void setRate(double fs) { g = 2.0 * c * fs; }
  template <int N> double v(const double (&x)[N]) const { return (a >= 0 ? x[a] : 0.0) - (b >= 0 ? x[b] : 0.0); }
  template <int N> void stamp(double (&G)[N][N]) const { stampG(G, a, b, g); }
  template <int N> void rhs(double (&I)[N]) const
  {
    if (a >= 0) I[a] += s;
    if (b >= 0) I[b] -= s;
  }
  template <int N> void update(const double (&x)[N]) { s = 2.0 * g * v(x) - s; }
  template <int N> void init(const double (&x)[N]) { s = g * v(x); } // DC: no current
};

// ---------------------------------------------------------------------------
// Light dependent resistor (CdS cell) lit by an LED driven from the tune CV.
// Conductance follows the light with the CdS memory: it rises in a few ms,
// falls back an order of magnitude slower (and slower in the dark). Each cell
// has its own sensitivity (unmatched).
struct Ldr
{
  double g = 1e-5;     // conductance (S)
  double sens = 1.0;   // cell to cell spread
  double attack = 0.0, release = 0.0;

  void setRate(double fs, double tAttack, double tRelease)
  {
    attack = 1.0 - std::exp(-1.0 / (tAttack * fs));
    release = 1.0 - std::exp(-1.0 / (tRelease * fs));
  }
  // target: conductance asked by the CV; runs once per sub-block of n samples
  void track(double target, int n)
  {
    target *= sens;
    const double lg = std::log(g), lt = std::log(target);
    double k = lt > lg ? attack : release;
    // the dark resistance recovers slower still at low light
    if (lt < lg) k *= 0.6 + 0.4 * std::min(1.0, target * 2e4);
    const double kk = 1.0 - std::pow(1.0 - k, double(n));
    g = std::exp(lg + kk * (lt - lg));
  }
  void jump(double target) { g = target * sens; }
};

// ---------------------------------------------------------------------------
// Plate supply. The 12-16 VAC adapter feeds a voltage doubler (~45 V on the
// reservoir capacitor, 100 / 120 Hz ripple) shared by every tube; each stage
// then has its own RC decoupling filter. Heavy hits draw current and pull the
// rail down (all the voices sag together), the ripple leaks through the
// decoupling filters as hum.
struct PlateSupply
{
  double v = 45.0;
  double fs = 48000.0, phase = 0.0, mainsHz = 50.0;
  double cRes = 470e-6, rSource = 22.0, vPeak = 46.5;

  void setRate(double rate) { fs = rate; }
  void reset() { v = vPeak - 1.0; }
  // load current (A) drawn during the last sample
  double step(double load)
  {
    phase += mainsHz / fs;
    if (phase >= 1.0) phase -= 1.0;
    const double src = vPeak * std::abs(std::sin(6.283185307179586 * phase)); // full wave doubler
    double i = -load;
    if (src > v) i += (src - v) / rSource; // diodes conducting
    v += i / (cRes * fs);
    return v;
  }
};

// ---------------------------------------------------------------------------
// Noise source: a reverse biased base-emitter junction in avalanche, amplified
// by a transistor stage. Mostly white, with the popcorn noise of the junction
// (random telegraph steps) and a 1/f slope, band limited by the amplifier.
struct AvalancheNoise
{
  uint32_t state = 0x1234567u;
  float popcorn = 0.f, popTarget = 0.f, pink = 0.f, lp = 0.f;
  float popRate = 0.0004f, lpCoef = 0.6f;

  void setRate(float fs)
  {
    popRate = 90.f / fs;                              // ~90 steps / s
    lpCoef = 1.f - std::exp(-kTwoPi * 18000.f / fs);  // amplifier bandwidth
  }
  float white()
  {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return float(int32_t(state)) * (1.f / 2147483648.f);
  }
  // roughly gaussian (sum of 3), unit-ish variance
  float gauss() { return (white() + white() + white()) * 1.f; }
  float next()
  {
    const float w = gauss();
    if ((white() * 0.5f + 0.5f) < popRate) popTarget = popTarget > 0.f ? -0.35f : 0.35f;
    popcorn += 0.2f * (popTarget - popcorn);
    pink = 0.995f * pink + 0.05f * w;
    const float x = w + 0.15f * popcorn + 0.25f * pink;
    lp += lpCoef * (x - lp);
    return lp;
  }
};

} // namespace d1k
