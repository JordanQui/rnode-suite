// Line output amplifier of KryptSynth: the warming circuit of a sampler
// engine that models no circuit of its own. In a hardware instrument the
// summed pads would leave the board through a discrete line amplifier before
// the volume control and the output jack; this is that stage, modelled as a
// circuit, not as an effect (same circuit as kickSynth's LineAmp.h). Always
// on (the suite has no "ideal" mode), at the drive of Analog Character 100 of
// the other instruments.
//
//      Rs        Cin           Rc
//  in -/\/\--+--||--+ base    +-- Vcc (12 V)
//   (source)        |         |
//                   Rb      collector -> out (polarity restored downstream)
//                 (bias)      |
//                   |       emitter
//                  Vbias      Re
//                             |
//                            gnd
//
// Component values are a modelling hypothesis (no schematic exists for a
// SynthDef), chosen as a typical small-signal BJT gain stage: Iq = 1 mA,
// Re = 1 k, Rc = 4.3 k, Vcc = 12 V, Vce(sat) = 0.2 V, beta = 200,
// Cin = 1 uF, Rb = 47 k (Thevenin of the bias divider), Rs = 1 k.
//
// Units: voltages in Vr = Iq Re (1 V), currents in Iq. With degeneration the
// emitter current i follows vb = (i - 1) + r ln i (r = VT / Vr): linear in the
// middle, with the transistor's own curvature (re = VT / Ie, the source of the
// low-level 2nd harmonic), an exponential cut-off when i -> 0 and collector
// saturation when Vce -> Vce(sat), i.e. i -> isat = (Vcc - Vce(sat)) / (Rc/Re + 1).
// Those two limits are not symmetric (2.23 Iq above, 1 Iq below): the stage
// clips softly on one side, with a knee of VT, and harder on the other side.
//
// Memory (the input coupling capacitor, one state q, in Vr):
//   C dq/dt = vb / Rb                  linear coupling (3.4 Hz high-pass)
//           + (Ib - Ib,rest)           signal base current (beta): the
//                                      asymmetric conduction rectifies, the
//                                      operating point slides with the energy
//           + (excess drive) / Rs      base-collector junction forward biased
//                                      in saturation: Cin charges in ~1 ms
//                                      (blocking), then recovers through Rb
// so a loud hit moves the bias, compresses the next cycles and lets go with
// the 47 ms of Rb Cin: recovery after saturation, attack-dependent dynamics,
// and, because the stage carries the SUM of the hits (one circuit per side),
// intermodulation and memory from one hit to the next.
//
// Deliberately not modelled (orders of magnitude, see README): self-heating
// (class A dissipates ~6.6 mW, LESS with signal: -2.7 mW at full swing, i.e.
// -0.5 K, -0.1 % of Iq: < 0.02 dB), supply sag (class A draws a near-constant
// current: < 0.05 % of the headroom), Miller / output pole (> 300 kHz).
//
// Cost: two square roots and ~25 flops per sample and side at the engine
// rate, the capacitor integrated per block (multirate, see run()); when L and
// R carry the same signal (Spread 0, centred) the stage is computed once.
#pragma once

#include <algorithm>
#include <cmath>


namespace krypt
{

using real = float;

class LineAmp
{
public:
  // the circuit (see above)
  static constexpr real kVcc = 12, kVceSat = real(0.2), kG = real(4.3); // Rc / Re
  static constexpr real kVT = real(0.025852);                          // kT/q at 27 C, in Vr (1 V)
  static constexpr real kWRb = real(1.0 / (47e3 * 1e-6));               // 1 / (Rb Cin)
  static constexpr real kWBeta = real(1e-3 / (200.0 * 1e-6 * 1.0));     // Iq / (beta Cin Vr)
  static constexpr real kWSat = real(1.0 / (1e3 * 1e-6));               // 1 / (Rs Cin)
  // level of the track at the stage input for Analog Character 1 (nominal),
  // in Vr per unit of the engine signal
  static constexpr real kDrive = real(0.42);

  LineAmp() { design(); }

  void reset()
  {
    ch[0] = ch[1] = Side{};
  }

  void setRate(real sr) { dt = 1 / sr; }

  // amount = analog character 0..2 (0 = bypass, identical to the sample).
  // Stereo: one circuit per side.
  void process(real* l, real* r, int n, real amount)
  {
    if (!enable(amount)) return;
    for (int k = 0; k < n; k += kBlock)
    {
      const int m = std::min(kBlock, n - k);
      // when both sides carry the same signal and sit in the same state, the
      // right one is the left one (Pan2 at the centre leaves the sides one
      // ulp apart: cos vs sin of pi/4)
      bool same = std::abs(ch[0].ql - ch[1].ql) <= real(1e-9) && std::abs(ch[0].qn - ch[1].qn) <= real(1e-9)
                  && std::abs(ch[0].dqn - ch[1].dqn) <= real(1e-12);
      for (int i = 0; same && i < m; ++i) same = std::abs(l[k + i] - r[k + i]) <= real(1e-9);
      run(ch[0], l + k, m);
      if (same)
      {
        std::copy(l + k, l + k + m, r + k);
        ch[1] = ch[0];
      }
      else
        run(ch[1], r + k, m);
    }
  }
  // Mono: one circuit.
  void process(real* x, int n, real amount)
  {
    if (!enable(amount)) return;
    for (int k = 0; k < n; k += kBlock) run(ch[0], x + k, std::min(kBlock, n - k));
  }

  // static transfer of the transistor: emitter current for a base drive vb
  // (Vr), and the drive the saturated junction refuses (excess, Vr)
  real current(real vb, real& excess) const
  {
    vb = std::min(std::max(vb, real(-4)), real(4));
    // degenerated emitter current with the re curvature (series of
    // (i - 1) + r ln i = vb to the 2nd order), then the exponential cut-off
    const real z = 1 + vb * a1 + c2 * vb * vb;
    const real ic = real(0.5) * (z + std::sqrt(z * z + kc2));
    // collector saturation (knee of the Vce(sat) region)
    const real d = isat - ic;
    const real is = isat - real(0.5) * (d + std::sqrt(d * d + ks2));
    // forward current of the base-collector junction: none at rest (the
    // smooth knee leaves a residue there, which is not a junction current)
    excess = std::max(ic - is - excessRest, real(0));
    return is;
  }

  real restCurrent() const { return irest; }
  real smallSignalSlope() const { return slope; }
  real bias(int c) const { return ch[c].ql + ch[c].qn; }

private:
  struct Side
  {
    real ql = 0, qn = 0; // charge of Cin (Vr): linear and non-linear parts
    real dqn = 0;        // slope of qn per sample over the last block
  };

  void design()
  {
    const real r = kVT; // Vr = 1 V
    a1 = 1 / (1 + r);
    c2 = r / (2 * (1 + r) * (1 + r) * (1 + r));
    // cut-off: at the drive where the linear model reaches i = 0, the
    // exponential law still conducts i0 with i0 + r ln i0 = 0
    real i0 = real(0.07);
    for (int k = 0; k < 40; ++k) i0 -= (i0 + r * std::log(i0)) / (1 + r / i0);
    kc2 = 4 * i0 * i0; // the hyperbola passes through i0 at z = 0
    isat = (kVcc - kVceSat) / (kG + 1);
    const real ksat = real(0.1) / (kG + 1); // ~0.1 V of Vce(sat) knee
    ks2 = ksat * ksat;
    real e;
    excessRest = 0;
    current(0, e);
    excessRest = e;
    irest = current(0, e);
    const real h = real(1e-4);
    slope = (current(h, e) - current(-h, e)) / (2 * h);
  }

  // Multirate. The charge of Cin is split in two exact parts, with
  // wL = wRb + wBeta s (s = small-signal slope of the stage: the linear part
  // of the base current is a conductance too):
  //   ql' = wL (gin x - ql)                 linear: a one-pole of the input,
  //                                         per sample (one multiply-add)
  //   qn' = -wL qn + wBeta (is - irest - s vb) + wSat excess
  //                                         the non-linear charge, integrated
  //                                         once per block (<= 16 samples)
  // (ql + qn obeys the equation above). qn moves with time constants of 1 ms
  // and more and follows, inside a block, the slope of the previous block.
  // The samples of a block then no longer wait on each other through the
  // square roots, which is most of the cost.
  static constexpr int kBlock = 16; // integration block of the non-linear charge

  bool enable(real amount)
  {
    if (amount <= 0)
    {
      if (active) reset();
      active = false;
      return false;
    }
    active = true;
    gin = kDrive * amount;
    gout = 1 / (slope * gin);
    return true;
  }

  void run(Side& s, real* x, int n) const
  {
    const real wL = kWRb + kWBeta * slope, cL = dt * wL;
    const real qn0 = s.qn, dqn = s.dqn;
    real ql = s.ql, accNl = 0, sumQn = 0;
    for (int i = 0; i < n; ++i)
    {
      const real u = gin * x[i];
      const real qn = qn0 + dqn * real(i);
      const real vb = u - ql - qn;
      ql += cL * (u - ql);
      real excess;
      const real is = current(vb, excess);
      accNl += kWBeta * (is - irest - slope * vb) + kWSat * excess;
      sumQn += qn;
      x[i] = (is - irest) * gout;
    }
    const real qn1 = qn0 + dt * (accNl - wL * sumQn);
    s.dqn = (qn1 - qn0) / real(n);
    s.qn = qn1;
    s.ql = ql;
  }

  real a1 = 1, c2 = 0, kc2 = 0, isat = 2, ks2 = 0, excessRest = 0, irest = 1, slope = 1;
  real dt = real(1.0 / 192000.0), gin = 1, gout = 1;
  Side ch[2];
  bool active = false;
};

} // namespace krypt
