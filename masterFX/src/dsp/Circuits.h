// Component models of the MasterFX strip.
//
//   IN ─ NE5534 line receiver ─ HPF 18 dB/oct ─ EQ ─ class A transistor DRIVE ─┬─ dbx 202 VCA ─ 5532 line amp ─┐
//                                                                               │        ^ CV                    │
//                                                     SC HPF ─ SC VCA ─ rectifier ─ ratio network ─ D ─ R_att ─ timing RC
//   ┌───────────────────────────────────────────────────────────────────────────────────────────────────────────┘
//   └─ HARMONICS (8755): CURVE pre-emph ─ DRIVE ─ discrete amp ─ MAS 2/3 ─ SAT ─ HEX ─ de-emph ─ SAT/DRY feeds
//        ─ OUTPUT ─ push-pull output stage clipping at the CEILING ─ OUT
//
// Units: the analog part runs in volts. 0 dBFS (sine peak) = +20 dBu = 10.96 V
// peak, i.e. -18 dBFS = +2 dBu, the usual console alignment area. The
// nonlinear elements are solved from their device equations:
//  - BJTs: Ebers-Moll (Ic = Is exp(Vbe / VT)), thermal voltage 25.85 mV,
//    ohmic emitter resistance, saturation of the collector-emitter voltage;
//  - diodes: Shockley (I = Is (exp(V / n VT) - 1)), 1N4148 Is = 2.52 nA,
//    n = 1.84 (values used for the 82E26 detector analysis);
//  - op-amps: slew rate + soft rail clipping;
//  - implicit (backward Euler + Newton) integration of the RC networks and of
//    the diode clipper, explicit Wright omega solutions where the device
//    equation has a closed form (degenerated BJT, diode + series resistor).
//
// Bus compressor timing values come from the published schematic of the
// mixbus compressor (Gyraf clone of the SSL 82E26 / 82E27 cards): attack
// resistors 820R..270K, release 180K..1M2 across 470n, AUTO = (750K || 470n)
// in series with (91K || 6u8), CV buffer 3M3, CV filter 100R / 100n, meter
// 100 uA / dB through 4K7 (0.47 V per dB at the timing node).
//
// The Overstayer Modular Channel 8755 has no published schematic: the
// HARMONICS stage follows its manual (DRIVE, 5 = unity, CURVE pre/de-emphasis,
// MAS 2 / MAS 3, SAT, HEX in this order, from the highest headroom to the
// lowest, SAT / DRY feeds) with plausible discrete topologies for each
// stage (see HarmonicsStage).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "MLDSPFilters.h"
#include "MLDSPGens.h"

namespace mfx
{

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;
constexpr double kVT = 0.02585;            // kT/q at 300 K
constexpr float kNeperPerDb = 0.115129255f; // ln(10) / 20
constexpr float kDbPerNeper = 8.68588964f;
constexpr float kVoltsPerFs = 10.96f;       // 0 dBFS sine peak = +20 dBu

inline float clampf(float x, float a, float b) { return std::min(std::max(x, a), b); }
inline float dbToGain(float db) { return std::exp(db * kNeperPerDb); }
inline float gainToDb(float g) { return kDbPerNeper * std::log(std::max(g, 1e-12f)); }

// ---------------------------------------------------------------------------
// Wright omega function: the w solving w + ln(w) = x. Closed form solution of
// "exponential device + series resistor" equations (Lambert W in disguise).
inline double wrightOmegaFrom(double x, double w, int maxIt = 6)
{
  if (x < -30.0) return std::exp(x);
  for (int k = 0; k < maxIt; ++k)
  {
    const double r = w + std::log(w) - x;
    w -= r * w / (1.0 + w);
    if (w < 1e-300) w = 1e-300;
    if (std::abs(r) < 1e-6 * (1.0 + std::abs(x))) break; // quadratic: the step just taken leaves ~r^2
  }
  return w;
}
inline double wrightOmegaGuess(double x)
{
  if (x > 1.0) return x - std::log(x);
  const double e = std::exp(x);
  return e / (1.0 + e);
}
inline double wrightOmega(double x) { return wrightOmegaFrom(x, wrightOmegaGuess(x)); }

// Soft rail clipping of an output stage: linear up to knee * rail, then the
// output transistors saturate smoothly, never beyond the rail.
inline float railClip(float v, float rail, float knee = 0.88f)
{
  const float k = knee * rail;
  const float a = std::abs(v);
  if (a <= k) return v;
  const float r = rail - k;
  return std::copysign(k + r * std::tanh((a - k) / r), v);
}

// bounded tanh (Pade), as in madronalib / stmlib SoftLimit
inline float softSat(float x)
{
  x = clampf(x, -3.f, 3.f);
  const float x2 = x * x;
  return x * (27.f + x2) / (27.f + 9.f * x2);
}

// ---------------------------------------------------------------------------
// Topology preserving one-pole (bilinear, prewarped): coupling capacitors,
// shelving networks, bandwidth limits.
struct OnePole
{
  float g = 0.f, s = 0.f;
  void set(float hz, float sr)
  {
    const float wc = std::tan(kPi * clampf(hz, 0.01f, 0.49f * sr) / sr);
    g = wc / (1.f + wc);
  }
  void reset() { s = 0.f; }
  float lp(float x)
  {
    const float v = (x - s) * g;
    const float y = v + s;
    s = y + v;
    return y;
  }
  float hp(float x) { return x - lp(x); }
};

// ---------------------------------------------------------------------------
// Op-amp: slew rate limit + soft rails (NE5534 13 V/us, NE5532 9 V/us, TL07x
// 13 V/us). Rails: +-18 V supply on the audio cards -> ~16.5 V swing.
struct OpAmp
{
  float rail = 16.5f, slew = 13e6f, maxStep = 1e9f, y = 0.f;
  void prepare(float sr, float railV, float slewVPerS)
  {
    rail = railV;
    slew = slewVPerS;
    maxStep = slew / sr;
    y = 0.f;
  }
  float process(float v)
  {
    y += clampf(v - y, -maxStep, maxStep);
    y = railClip(y, rail);
    return y;
  }
};

// ---------------------------------------------------------------------------
// Line receiver (NE5534, 22K / 22K differential amp): input coupling 22u into
// 22K (0.33 Hz), op-amp slew and rails. (Its 33p RF filter sits at 219 kHz,
// above every rate the engine runs at: left out.)
struct LineReceiver
{
  OnePole coupling;
  OpAmp amp;
  void prepare(float sr)
  {
    coupling.set(1.f / (kTwoPi * 22e3f * 22e-6f), sr);
    amp.prepare(sr, 16.5f, 13e6f);
    coupling.reset();
  }
  float process(float v) { return amp.process(coupling.hp(v)); }
};

// ---------------------------------------------------------------------------
// Class A common emitter BJT stage with emitter degeneration (the "transistor
// drive"). Base driven through an attenuator `pad`; Ebers-Moll junction:
//      u + I0 Re = VT ln(Ic / I0) + Ic Re
// solved exactly with the Wright omega function. On one side the transistor
// goes towards cut-off (Ic -> 0, soft exponential tail), on the other it
// saturates (Vce -> Vce,sat, harder knee): asymmetric clipping, even
// harmonics, a DC shift removed by the output coupling capacitor.
// Output normalised to unity small signal gain (the stage gain Rc / (Re + re)
// is taken back by the following line amp).
struct ClassAStage
{
  double I0 = 1e-3, Re = 220.0, Rc = 4700.0, Vcc = 18.0, pad = 0.002;
  double zSat = 0.0, lnK = 0.0, gain0 = 1.0, norm = 1.0;
  double dHint = 0.0; // AC current / I0 of the previous sample (Newton start)
  OnePole coupling;

  void design(double i0, double re, double rc, double vcc, double padV)
  {
    I0 = i0;
    Re = re;
    Rc = rc;
    Vcc = vcc;
    pad = padV;
    zSat = (Vcc - 0.2) / (Rc + Re); // Vce,sat ~ 0.2 V
    lnK = std::log(I0 * Re / kVT);
    gain0 = Rc / (Re + kVT / I0);   // re = VT / I0
    norm = 1.0 / (gain0 * pad);
    dHint = 0.0;
  }
  void prepare(float sr)
  {
    coupling.set(2.f, sr); // 10u into 8k2
    coupling.reset();
  }
  // collector current deviation for a base voltage u. With d = i / I0:
  //      f(d) = VT ln(1 + d) + I0 Re d - u = 0    (same equation as above)
  // Newton from the previous sample, guarded against crossing cut-off (d > -1).
  double current(double u)
  {
    const double ire = I0 * Re;
    double d = dHint;
    for (int it = 0; it < 8; ++it)
    {
      const double f = kVT * std::log1p(d) + ire * d - u;
      const double fp = kVT / (1.0 + d) + ire;
      double nd = d - f / fp;
      if (nd <= -1.0) nd = 0.5 * (d - 1.0); // never at or beyond cut-off
      const double step = std::abs(nd - d);
      d = nd;
      if (step < 1e-7) break; // quadratic convergence: the error left is ~1e-14
    }
    dHint = d;
    double z = I0 * (1.0 + d);
    const double kz = 0.85 * zSat;
    if (z > kz) z = kz + (zSat - kz) * std::tanh((z - kz) / (zSat - kz));
    return z - I0;
  }
  float process(float v) { return coupling.hp(float(current(double(v) * pad) * Rc * norm)); }
  float processNoCoupling(float v) { return float(current(double(v) * pad) * Rc * norm); }
};

// ---------------------------------------------------------------------------
// dbx 202 / Blackmer VCA (THAT 2150 / 2181 core): log - antilog transistor
// quad, class AB. The input current splits between the NPN and PNP halves
// following the translinear law  iN * iP = Ib^2,  iN - iP = i. In each half
//      VT ln(o) + o rE = VT ln(i) + i rE - Vc
// -> o = g i exp(rE (i - o) / VT): exact unity at 0 dB, odd distortion that
// grows with level and with the gain change (gain reduction AND make-up),
// even distortion from the residual NPN / PNP symmetry error (the "THD
// trim"), which also lets a bit of control voltage through.
// Control law -20 dB/V (202X), here driven directly in dB.
struct BlackmerVca
{
  float rin = 27e3f; // input and I/V converter resistors (unity gain)
  float ib = 20e-6f; // class AB idle current of the core
  float rE = 0.8f;   // ohmic emitter resistance
  float symN = 0.f, symP = 0.f; // symmetry trim residuals (V at EC+/EC-)

  float half(float i, float g) const
  {
    const float k = rE / float(kVT);
    const float o0 = g * i;
    return o0 * std::exp(k * (i - o0)); // one fixed point step: error ~(k i)^2 g (1 - g), < -85 dB

  }
  float process(float v, float gainDb) const
  {
    const float i = v / rin;
    const float s = std::sqrt(i * i + 4.f * ib * ib);
    const float iN = 0.5f * (i + s), iP = iN - i;
    const float g = std::exp(gainDb * kNeperPerDb);
    const float gN = g * (1.f + symN / float(kVT)), gP = g * (1.f - symP / float(kVT)); // exp(x) ~ 1 + x, x < 2e-3
    return (half(iN, gN) - half(iP, gP)) * rin;
  }
};

// ---------------------------------------------------------------------------
// Bus compressor sidechain (82E26 detector + 82E27 timing / CV cards).
//
// Each channel: sidechain VCA (tracks the audio VCAs: the loop closes through
// it, a feed-back compressor built from the input signal) -> full wave
// precision rectifier (the two half waves differ by 2.8 %) -> ratio network
// -> 1N4148 -> attack resistor -> timing node. Left and right meet at the
// timing node through their diodes (diode OR). The timing capacitor is
// discharged by the release branch and by the 3M3 input resistor of the CV
// buffer; its voltage (0.47 V / dB) drives the sidechain VCA and, through the
// CV amplifier, the audio VCAs.
//
// Ratio network: diode / resistor break points between the rectifier and the
// timing diode give the rectifier a logarithmic slope (the clone notes that
// this switch also moves the threshold a little). Modelled by its transfer:
//      B = Gk * softplus_m( ln(r / r0) - a V )
// (a: sidechain VCA attenuation in nepers per volt of timing node). In the
// loop, the static ratio is 1 + Gk a; m sets the knee width (measured on the
// hardware: 3.9 dB at 2:1, about 0.7 dB at 4:1). LIMIT pushes the loop gain to
// 60 with a 1 dB knee (about 40:1 once in the knee's curvature): with the
// 0.1 ms attack the effective attack time
// is R_att C / (1 + loop gain), the feedback limiter grabs the peaks.
//
// The timing node is integrated implicitly: for both the single RC and the
// two capacitor AUTO network, V = Z (I_charge(V) - V / 3M3) + V_history,
// solved with Newton iterations (bracketed). The charge current through the
// diode and the attack resistor has the closed form
//      I + Is = (n VT / Ra) * omega( (dV + Is Ra) / n VT + ln(Is Ra / n VT) ).
class BusCompDetector
{
public:
  static constexpr double kCt = 470e-9;
  static constexpr double kAttackR[6] = {820.0, 2.7e3, 8.2e3, 27e3, 82e3, 270e3};
  static constexpr double kReleaseR[4] = {180e3, 270e3, 560e3, 1.2e6};
  static constexpr double kAutoR1 = 750e3, kAutoC1 = 470e-9, kAutoR2 = 91e3, kAutoC2 = 6.8e-6;
  static constexpr double kLeak = 3.3e6;
  static constexpr double kIs = 2.52e-9, kN = 1.84;
  static constexpr double kDbPerVolt = 1.0 / 0.47;
  static constexpr double kVmax = 10.5; // TL07x swing on +-12 V: ~22 dB of reduction max
  static constexpr double kRectImbalance = 0.014;
  static constexpr double kRatio[4] = {2.0, 4.0, 10.0, 60.0};
  static constexpr double kKneeDb[4] = {3.9, 0.7, 0.45, 1.0};
  // threshold 0 = knee at -15 dBFS peak (+5 dBu), the scale reads -20..+20
  static double refVolts() { return double(kVoltsPerFs) * std::pow(10.0, -15.0 / 20.0); }
  static double aNeperPerVolt() { return double(kNeperPerDb) * kDbPerVolt; }

  void prepare(double sr)
  {
    dt = 1.0 / sr;
    configure(attackIdx, releaseIdx, ratioIdx);
    reset();
  }
  void reset() { V = u1 = J = 0.0; }

  void configure(int attack, int release, int ratio)
  {
    attack = std::clamp(attack, 0, 5);
    release = std::clamp(release, 0, 4);
    ratio = std::clamp(ratio, 0, 3);
    if (release != releaseIdx)
    {
      // keep the timing voltage when switching between RC networks
      if (release == 4)
      {
        u1 = V;
        J = 0.0;
      }
    }
    attackIdx = attack;
    releaseIdx = release;
    ratioIdx = ratio;
    Ra = kAttackR[attack];
    Gk = (kRatio[ratio] - 1.0) / aNeperPerVolt();
    m = 4.0 * double(kDbPerNeper) / kKneeDb[ratio];
    if (release < 4)
    {
      const double a = kCt / dt + 1.0 / kReleaseR[release];
      Z = 1.0 / a;
      hist1 = (kCt / dt) / a;
    }
    else
    {
      a1 = kAutoC1 / dt + 1.0 / kAutoR1;
      a2 = kAutoC2 / dt + 1.0 / kAutoR2;
      Z = 1.0 / a1 + 1.0 / a2;
    }
  }

  // xl, xr: sidechain signals (V). thrDb: threshold control. Returns the
  // timing node voltage.
  double process(float xl, float xr, float thrDb)
  {
    const double r0 = refVolts();
    // far below the knee (softplus < 1e-6 of its slope): the diode cannot conduct
    const double rCut = r0 * std::exp(double(kNeperPerDb) * thrDb + aNeperPerVolt() * V - 14.0 / m);
    const double rl = rectify(xl), rr = rectify(xr);
    const double yl = rl > rCut ? std::log(rl / r0) - double(kNeperPerDb) * thrDb : -1e9;
    const double yr = rr > rCut ? std::log(rr / r0) - double(kNeperPerDb) * thrDb : -1e9;

    double vh;
    if (releaseIdx < 4) vh = hist1 * V;
    else vh = (kAutoC1 / dt) * u1 / a1 + (kAutoC2 / dt) * J / a2;
    // solution with both diodes off: the network just discharges
    const double zl = Z / kLeak;
    const double vLin = vh / (1.0 + zl);
    double v = vLin;
    // Below ~0.2 V across the diode its current (< 0.2 uA) moves the timing
    // node by less than 2 uV per sample: integrated explicitly. Beyond, the
    // implicit Newton solution.
    const double dl0 = yl > -1e8 ? drive(yl, vLin) - vLin : -1.0;
    const double dr0 = yr > -1e8 ? drive(yr, vLin) - vLin : -1.0;
    if (std::max(dl0, dr0) < 0.2)
    {
      if (std::max(dl0, dr0) > 0.0)
      {
        double d1, d2;
        const double i0 = (dl0 > 0.0 ? charge(dl0, d1) : 0.0) + (dr0 > 0.0 ? charge(dr0, d2) : 0.0);
        v = vLin + Z * i0 / (1.0 + zl);
      }
    }
    else
    {
      // bracket: g(vLin) <= 0, g(vLin + Z * I(vLin)) >= 0 (I decreases with V)
      double d1, d2;
      const double i0 = charge(drive(yl, vLin) - vLin, d1) + charge(drive(yr, vLin) - vLin, d2);
      double lo = vLin, hi = vLin + Z * std::max(i0, 0.0) + 1e-9;
      v = std::max(lo, std::min(V, hi));
      for (int it = 0; it < 12; ++it)
      {
        double dl, dr, sl, sr;
        const double bl = drive(yl, v, &sl), br = drive(yr, v, &sr);
        const double il = charge(bl - v, dl), ir = charge(br - v, dr);
        const double g = v - Z * (il + ir - v / kLeak) - vh;
        if (g > 0.0) hi = v;
        else lo = v;
        const double gp = 1.0 + Z * (dl * (1.0 + sl) + dr * (1.0 + sr) + 1.0 / kLeak);
        double nv = v - g / gp;
        if (!(nv > lo && nv < hi)) nv = 0.5 * (lo + hi);
        const bool done = std::abs(nv - v) < 1e-7;
        v = nv;
        if (done) break;
      }
    }
    double dl, dr;
    const double iTot = (yl > -1e8 ? charge(drive(yl, v) - v, dl) : 0.0) + (yr > -1e8 ? charge(drive(yr, v) - v, dr) : 0.0)
                        - v / kLeak;
    if (releaseIdx == 4)
    {
      u1 = (iTot + (kAutoC1 / dt) * u1) / a1;
      J = (iTot + (kAutoC2 / dt) * J) / a2;
      v = u1 + J;
    }
    V = std::max(v, 0.0);
    lastLevel = std::max(yl, yr) > -1e8 ? std::max(yl, yr) : -30.0;
    return V;
  }

  // steady state of the loop for a constant peak level (V peak at the
  // sidechain), used by the transfer display and the measurements
  static double staticVolts(double peakVolts, double thrDb, int ratio, int release, int attack)
  {
    ratio = std::clamp(ratio, 0, 3);
    const double gk = (kRatio[ratio] - 1.0) / aNeperPerVolt();
    const double mm = 4.0 * double(kDbPerNeper) / kKneeDb[ratio];
    const double rdc = release < 4 ? kReleaseR[std::clamp(release, 0, 3)] : kAutoR1 + kAutoR2;
    const double ra = kAttackR[std::clamp(attack, 0, 5)];
    const double y = std::log(std::max(peakVolts * (1.0 + kRectImbalance), 1e-9) / refVolts())
                     - double(kNeperPerDb) * thrDb;
    auto f = [&](double v) {
      const double b = gk * softplus(mm, y - aNeperPerVolt() * v);
      const double i = v / rdc + v / kLeak;
      return b - v - (i * ra + kN * kVT * std::log1p(i / kIs));
    };
    double lo = 0.0, hi = 40.0;
    for (int it = 0; it < 80; ++it)
    {
      const double mid = 0.5 * (lo + hi);
      if (f(mid) > 0.0) lo = mid;
      else hi = mid;
    }
    return 0.5 * (lo + hi);
  }
  static double grDb(double timingVolts) { return kDbPerVolt * double(railClip(float(timingVolts), float(kVmax), 0.9f)); }

  double timing() const { return V; }
  double level() const { return lastLevel; } // detector level over threshold (nepers)

private:
  static double softplus(double mm, double y)
  {
    const double t = mm * y;
    return (t > 0.0 ? t + std::log1p(std::exp(-t)) : std::log1p(std::exp(t))) / mm;
  }
  static double rectify(float x) { return x >= 0.f ? double(x) * (1.0 + kRectImbalance) : -double(x) * (1.0 - kRectImbalance); }

  // ratio network output for a level y (nepers re threshold) and timing V;
  // slope: -dB/dV
  double drive(double y, double v, double* slope = nullptr) const
  {
    const double t = m * (y - aNeperPerVolt() * v);
    if (slope)
    {
      const double sig = 1.0 / (1.0 + std::exp(-t));
      *slope = Gk * sig * aNeperPerVolt();
    }
    return Gk * (t > 0.0 ? t + std::log1p(std::exp(-t)) : std::log1p(std::exp(t))) / m;
  }
  // diode + attack resistor: current for a voltage dv, and dI/d(dv)
  double charge(double dv, double& deriv) const
  {
    const double nvt = kN * kVT;
    const double x = (dv + kIs * Ra) / nvt + std::log(kIs * Ra / nvt);
    const double jt = nvt / Ra * wrightOmega(x);
    deriv = 1.0 / (Ra + nvt / jt);
    return jt - kIs;
  }

  double dt = 1.0 / 96000.0;
  int attackIdx = 5, releaseIdx = 4, ratioIdx = 1;
  double Ra = 270e3, Gk = 1.0, m = 50.0;
  double Z = 1.0, hist1 = 1.0, a1 = 1.0, a2 = 1.0;
  double V = 0.0, u1 = 0.0, J = 0.0;
  double lastLevel = -20.0;
};

// ---------------------------------------------------------------------------
// Diode clipper (SAT stage of the 8755 model): series R into a node loaded by
// C and an asymmetric diode pair (one 1N4148 one way, two in series the other
// way: more headroom on one side -> even harmonics, "rich"). Implicit Euler +
// Newton on the node voltage:
//      C dv/dt = (vin - v) / R - Is (exp(v / nVT) - 1) + Is (exp(-v / 2nVT) - 1)
struct DiodeClipper
{
  double R = 1e3, C = 4.7e-9, Is = 2.52e-9, nvt = 1.75 * kVT;
  double v = 0.0, cdt = 0.0;
  void prepare(float sr)
  {
    cdt = C * double(sr);
    v = 0.0;
  }
  float process(float vin)
  {
    double x = v;
    for (int it = 0; it < 8; ++it)
    {
      const double ep = std::exp(std::min(x / nvt, 60.0));
      const double en = std::exp(std::min(-x / (2.0 * nvt), 60.0));
      const double id = Is * (ep - 1.0) - Is * (en - 1.0);
      const double gd = Is * ep / nvt + Is * en / (2.0 * nvt);
      const double h = (x - v) * cdt - (double(vin) - x) / R + id;
      const double hp = cdt + 1.0 / R + gd;
      double nx = x - h / hp;
      nx = std::clamp(nx, -4.0, 4.0);
      const bool done = std::abs(nx - x) < 1e-9;
      x = nx;
      if (done) break;
    }
    v = x;
    return float(v);
  }
};

// ---------------------------------------------------------------------------
// HARMONICS: model of the saturation block of the Overstayer Modular Channel
// 8755 (stages after its compressor). From the manual: DRIVE (5 = unity) sets
// the level into the harmonic amplifiers; MAS (2nd or 3rd harmonic, centred on
// the upper mids), SAT (rich saturation, clips sooner) and HEX (deep
// distortion) can be combined and are ordered from the highest headroom to
// the lowest; CURVE (on by default) is a pre/de-emphasis around the block
// that lets the low end saturate later; SAT FEED / DRY FEED mix the saturated
// path with the dry signal.
// Topologies (inferred, no schematic published):
//  - discrete drive amplifier: class A CE stage (always in the path);
//  - MAS 2: single ended class A stage (asymmetric -> 2nd harmonic),
//    MAS 3: long tailed BJT pair (Ic difference = It tanh(v / 2VT): odd,
//    3rd harmonic), both between an upper-mid pre-emphasis (+6 dB, 2.8 kHz)
//    and its exact inverse;
//  - SAT: asymmetric diode clipper (DiodeClipper);
//  - HEX: CD4069UB unbuffered CMOS inverter used as a linear amplifier (gain
//    21, 9 V supply, P/N mismatch -> asymmetric soft rails), bandwidth
//    ~12 kHz with its 470K feedback resistor;
//  - CURVE: RC shelving network, -10.5 dB below ~150 Hz before the block, the
//    inverse network after it.
struct HarmonicsStage
{
  ClassAStage driveAmp, mas2;
  DiodeClipper sat;
  OnePole curvePre, curveDe, hexBw, dc;
  ml::Bell<float> masPre, masDe;
  ml::Bell<float>::Coeffs masPreC{}, masDeC{};
  static constexpr float kCurveK = 0.3f, kCurveHz = 500.f;
  static constexpr float kMas3Pad = 0.0025f, kSatPad = 0.16f, kHexPad = 0.095f, kHexGain = 21.f;
  static constexpr float kHexRail = 4.5f, kHexBias = 0.12f;
  float heat = 0.f;

  void prepare(float sr, float tolerance)
  {
    driveAmp.design(2e-3 * (1.0 + 0.02 * tolerance), 330.0, 3300.0, 18.0, 0.0066);
    mas2.design(0.5e-3 * (1.0 - 0.03 * tolerance), 100.0, 10e3, 15.0, 0.002);
    driveAmp.prepare(sr);
    mas2.prepare(sr);
    sat.prepare(sr);
    curvePre.set(kCurveHz, sr);
    curveDe.set(kCurveHz * kCurveK, sr);
    hexBw.set(12000.f, sr);
    dc.set(5.f, sr);
    const float A = std::pow(10.f, 6.f / 40.f);
    masPreC = ml::Bell<float>::makeCoeffs({2800.f / sr, 1.f / 0.6f, A});
    masDeC = ml::Bell<float>::makeCoeffs({2800.f / sr, 1.f / 0.6f, 1.f / A});
    curvePre.reset();
    curveDe.reset();
    hexBw.reset();
    dc.reset();
    masPre.clear();
    masDe.clear();
    heat = 0.f;
  }

  static float hexStage(float v)
  {
    const float x = kHexGain * kHexPad * v / kHexRail;
    static const float slope0 = (softSat(kHexBias + 1e-3f) - softSat(kHexBias - 1e-3f)) / 2e-3f;
    return (softSat(x + kHexBias) - softSat(kHexBias)) * kHexRail / (kHexGain * kHexPad * slope0);
  }

  // v: stage input (V). driveG: DRIVE gain. mas: kMas2 / kMasOff / kMas3.
  float process(float v, float driveG, int mas, bool satOn, bool hexOn, bool curve, float satFeed, float dryFeed)
  {
    float x = curve ? v + (kCurveK - 1.f) * curvePre.lp(v) : v;
    x *= driveG;
    const float lin = x;
    x = driveAmp.processNoCoupling(x);
    if (mas != 1)
    {
      x = masPre.nextFrame(x, masPreC);
      if (mas == 0) x = mas2.processNoCoupling(x);
      else
      {
        const float k = kMas3Pad / (2.f * float(kVT));
        x = std::tanh(k * x) / k;
      }
      x = masDe.nextFrame(x, masDeC);
    }
    if (satOn) x = sat.process(x * kSatPad) / kSatPad;
    if (hexOn) x = hexBw.lp(hexStage(x));
    heat += 0.002f * (std::abs(x - lin) / (std::abs(lin) + 0.05f) - heat);
    x = dc.hp(x) / driveG;
    if (curve) x = x + (1.f / kCurveK - 1.f) * curveDe.lp(x);
    return satFeed * x + dryFeed * v;
  }
};

// ---------------------------------------------------------------------------
// Halfband FIR (Kaiser windowed sinc), linear phase, DC gain 1. 2M + 1 taps,
// M odd: every even offset from the centre is zero (from granuSynth).
inline std::vector<double> halfbandTaps(int M, double beta)
{
  const int N = 2 * M + 1;
  auto i0 = [](double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 40; ++k)
    {
      term *= (x / (2.0 * k)) * (x / (2.0 * k));
      sum += term;
    }
    return sum;
  };
  std::vector<double> h(size_t(N), 0.0);
  double side = 0.0;
  for (int j = 0; j < N; ++j)
  {
    const int k = j - M;
    if (k == 0 || (k % 2) == 0) continue;
    const double r = double(k) / double(M + 1);
    const double w = i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(beta);
    h[size_t(j)] = std::sin(3.14159265358979 * k / 2.0) / (3.14159265358979 * k) * w;
    side += h[size_t(j)];
  }
  for (auto& v : h) v *= 0.5 / side;
  h[size_t(M)] = 0.5;
  return h;
}

// x2 interpolator, polyphase. Group delay: M samples of the output rate.
class HalfbandUp
{
public:
  void design(int halfLen, double beta)
  {
    M = halfLen;
    const auto h = halfbandTaps(M, beta);
    taps.clear();
    for (int j = 0; j < 2 * M + 1; j += 2) taps.push_back(float(2.0 * h[size_t(j)]));
    L = int(taps.size());
    centre = (M - 1) / 2;
    hist.assign(size_t(2 * L), 0.f);
    pos = 0;
  }
  void reset()
  {
    std::fill(hist.begin(), hist.end(), 0.f);
    pos = 0;
  }
  void process(const float* in, float* out, int n)
  {
    for (int i = 0; i < n; ++i)
    {
      pos = pos + 1 >= L ? 0 : pos + 1;
      hist[size_t(pos)] = in[i];
      hist[size_t(pos + L)] = in[i];
      const float* newest = hist.data() + pos + L; // newest[-d] = x[n - d]
      float y0 = 0.f;
      for (int t = 0; t < L; ++t) y0 += taps[size_t(t)] * newest[-t];
      out[2 * i] = y0;
      out[2 * i + 1] = newest[-centre];
    }
  }

private:
  int M = 1, L = 1, centre = 0, pos = 0;
  std::vector<float> taps;
  std::vector<float> hist;
};

// /2 decimator aligned on the even input samples. Group delay: M input samples.
class HalfbandDown
{
public:
  void design(int halfLen, double beta)
  {
    M = halfLen;
    N = 2 * M + 1;
    const auto h = halfbandTaps(M, beta);
    taps.clear();
    offsets.clear();
    for (int j = 0; j < N; ++j)
      if (j != M && h[size_t(j)] != 0.0)
      {
        taps.push_back(float(h[size_t(j)]));
        offsets.push_back(j);
      }
    hist.assign(size_t(2 * N), 0.f);
    pos = 0;
  }
  void reset()
  {
    std::fill(hist.begin(), hist.end(), 0.f);
    pos = 0;
  }
  void process(const float* in, float* out, int n)
  {
    for (int i = 0; i < n; ++i)
    {
      push(in[2 * i]);
      const float* newest = hist.data() + pos + N;
      float y = 0.5f * newest[-M];
      for (size_t t = 0; t < taps.size(); ++t) y += taps[t] * newest[-offsets[t]];
      out[i] = y;
      push(in[2 * i + 1]);
    }
  }

private:
  void push(float x)
  {
    pos = pos + 1 >= N ? 0 : pos + 1;
    hist[size_t(pos)] = x;
    hist[size_t(pos + N)] = x;
  }
  int M = 1, N = 3, pos = 0;
  std::vector<float> taps;
  std::vector<int> offsets;
  std::vector<float> hist;
};

} // namespace mfx
