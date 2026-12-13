// Buchla 259a Programmable Complex Waveform Generator, assembled:
//   MO (modulation oscillator) -> FM index vactrol -> PO expo converter
//   PO triangle core -> JFET sine -> timbre gain + symmetry offset -> Timbre259
//   Order: crossfade sine (IC30) / folded (IC31) through vactrols E, F driven
//          by the Q12/Q13 differential pair (B2590-4A)
//   AM: MO amplitude-modulates the output; depth through a vactrol (B2590-4A)
//
// Exact circuit parts: triangle cores, Timbre259, order pair + vactrols.
// Behavioural parts (values not readable / not shown on the drawings, listed in
// docs/03): FM/AM index scaling, sine shaper, timbre gain law, symmetry scaling.
#pragma once

#include "Components.h"
#include "Osc259.h"
#include "Quality.h"
#include "Timbre259.h"
#include "Vactrol.h"

namespace boucla
{

// Q12/Q13 (2N3565) differential pair of the order section: emitters to -15 V
// through R260/R262 4.7k, joined by R261 220 ohm; Q13 base at ground.
struct OrderPair
{
  double Is = 7e-15, R260 = 4.7e3, R262 = 4.7e3, R261 = 220.0, Vee = -15.0;
  double ve1 = -0.65, ve2 = -0.65;
  // returns collector currents of Q12 (LED E) and Q13 (LED F) for base voltage vb
  void solve(double vb, double& i1, double& i2)
  {
    double x1 = ve1, x2 = ve2;
    for (int it = 0; it < 80; ++it)
    {
      const double a1 = (vb - x1) / kVt, a2 = (0.0 - x2) / kVt;
      const double c1 = Is * limexp(a1, 60.0), c2 = Is * limexp(a2, 60.0);
      const double g1 = Is * dlimexp(a1, 60.0) / kVt, g2 = Is * dlimexp(a2, 60.0) / kVt;
      // KCL at the emitters: current in from the transistor = to -15 + to the other emitter
      const double F1 = c1 - (x1 - Vee) / R260 - (x1 - x2) / R261;
      const double F2 = c2 - (x2 - Vee) / R262 - (x2 - x1) / R261;
      const double J11 = -g1 - 1.0 / R260 - 1.0 / R261, J12 = 1.0 / R261;
      const double J21 = 1.0 / R261, J22 = -g2 - 1.0 / R262 - 1.0 / R261;
      const double det = J11 * J22 - J12 * J21;
      double d1 = (F1 * J22 - J12 * F2) / det, d2 = (J11 * F2 - J21 * F1) / det;
      const double mx = std::max(std::abs(d1), std::abs(d2));
      const double s = mx > 0.1 ? 0.1 / mx : 1.0;
      x1 -= s * d1;
      x2 -= s * d2;
      if (s == 1.0 && mx < 1e-13) break;
    }
    ve1 = x1;
    ve2 = x2;
    i1 = Is * limexp((vb - x1) / kVt, 60.0);
    i2 = Is * limexp((0.0 - x2) / kVt, 60.0);
  }
};

struct Cwg259Params
{
  double poHz = 110.0;       // principal oscillator, from pitch CV
  double moHz = 220.0;       // modulation oscillator
  double fmIndex = 0.0;      // 0..1 (index CV / 10 V)
  bool fmLinear = false;     // linear FM (extension, see docs/03)
  double amIndex = 0.0;      // 0..1
  double timbre = 0.0;       // 0..1 (timbre CV / 10 V)
  double symmetry = 0.0;     // -1..1 (DC offset into the folder)
  double order = 1.0;        // 0 = sine/symmetry path, 1 = folded path
  double lock = 0.0;         // PO phase lock amount 0..1 (MO into comparator threshold)
  double linFm = 0.0;        // extra linear FM from the matrix: f *= 1 + linFm (audio rate)
};

class Cwg259
{
public:
  // sampleRate: the oversampled rate this model runs at
  void setup(double sampleRate, const QualitySpec& q, Rng* rng)
  {
    fs = sampleRate;
    dt = 1.0 / fs;
    timbre.dynamicCells = q.dynamicCells;
    timbre.setup(rng);
    timbre.adaa = q.adaa;
    PhotocellParams cell;
    fmVac.setup(cell, rng);
    amVac.setup(cell, rng);
    vacE.setup(cell, rng);
    vacF.setup(cell, rng);
    if (rng)
    {
      // residual trim errors after calibration (symmetry trimmed "equal slopes")
      po.P.mismatch = 0.004 * rng->gauss();
      mo.P.mismatch = 0.004 * rng->gauss();
      poExpo.scaleError = 0.002 * rng->gauss();
      moExpo.scaleError = 0.002 * rng->gauss();
    }
    mo.P.vth = 2.0; // MO output +-2 V (documented calibration, modularsynthesis.com)
    reset();
  }
  void reset()
  {
    po.reset(0.0);
    mo.reset(0.0);
    timbre.reset();
    fmVac.reset();
    amVac.reset();
    vacE.reset();
    vacF.reset();
  }
  void resetModulation()
  {
    fmVac.reset();
    amVac.reset();
  }
  void setSampleRate(double sampleRate)
  {
    fs = sampleRate;
    dt = 1.0 / fs;
  }

  // Control-rate update of the vactrol-driven parts (LED currents -> cells)
  void control(const Cwg259Params& p, double cdt)
  {
    // index CVs -> LED currents: 0..10 V -> 0..12 mA (V-I stage, behavioural)
    fmVac.step(12e-3 * std::clamp(p.fmIndex, 0.0, 1.0), cdt);
    amVac.step(12e-3 * std::clamp(p.amIndex, 0.0, 1.0), cdt);
    double iE, iF;
    order.solve(-1.2 + 2.4 * std::clamp(p.order, 0.0, 1.0), iE, iF);
    vacE.step(iE, cdt);
    vacF.step(iF, cdt);
  }

  // One audio sample (at the oversampled rate). Returns the final output (V).
  double step(const Cwg259Params& p)
  {
    // --- modulation oscillator
    double moTri, moSq;
    mo.step(moExpo.hz(0.0, p.moHz), dt, 0.0, moTri, moSq);
    const double mod = moTri; // +-2 V
    lastMoTri = moTri;
    lastMoSq = moSq;
    // --- FM: MO through the index LDR into the expo summing node (inverting
    //     stage, feedback 3.9k: gain 1.5 at 12 mA). Behavioural scaling.
    const double fmGain = 3.9e3 / fmVac.r1();
    double hz;
    if (!p.fmLinear)
      hz = poExpo.hz(fmGain * mod, p.poHz);
    else
      hz = p.poHz * (1.0 + 0.5 * fmGain * mod); // linear FM, may go through zero (clamped in the core)
    hz *= 1.0 + p.linFm; // through zero: the core runs at |f| (no phase reversal in the circuit)
    // --- principal oscillator
    double tri, sq;
    po.step(std::abs(hz), dt, 0.5 * std::clamp(p.lock, 0.0, 1.0) * moSq / 4.29, tri, sq);
    const double sine = 2.5 * jfetSine(tri, po.P.vth); // ~2.5 V peak (B2590-3A annotation)
    lastTri = tri;
    lastSq = sq;
    lastSine = sine;
    // --- timbre: gain into the folder (0..4: Vin up to +-10 V) + symmetry offset (+-4 V)
    const double vin = 4.0 * std::clamp(p.timbre, 0.0, 1.0) * sine + 4.0 * std::clamp(p.symmetry, -1.0, 1.0);
    const double folded = timbre.step(vin, sine, dt); // IC31 output (inverting summer)
    // --- order: LDR E carries IC31 (folded), LDR F carries IC30 (sine path)
    const double gE = 1.0 / vacE.r1(), gF = 1.0 / vacF.r1(), g0 = 1.0 / 6.8e3; // R276A
    const double mix = (folded * gE + sine * gF) / (gE + gF + g0);
    const double makeup = 2.9; // IC33 stage, so that a fully-on path is ~unity
    double y = makeup * mix;
    // --- AM: depth through its vactrol, modulator = MO
    const double amDepth = 2.6e3 / amVac.r1(); // ~1 at 12 mA
    y *= 1.0 + 0.5 * std::min(amDepth, 1.0) * mod;
    lastOut = y;
    return y;
  }

  double tri() const { return lastTri; }
  double square() const { return lastSq; }
  double sine() const { return lastSine; }
  double moTri() const { return lastMoTri; }
  double moSquare() const { return lastMoSq; }
  double out() const { return lastOut; }
  Timbre259 timbre;
  TriangleCore po, mo;

private:
  ExpoConverter poExpo, moExpo;
  Vactrol fmVac, amVac, vacE, vacF;
  OrderPair order;
  double fs = 96000.0, dt = 1.0 / 96000.0;
  double lastTri = 0.0, lastSq = 0.0, lastSine = 0.0, lastMoTri = 0.0, lastMoSq = 0.0, lastOut = 0.0;
};

} // namespace boucla
