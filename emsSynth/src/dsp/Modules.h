// Real-time models of the noise generator, ring modulator, input amplifiers and
// output channels (docs/03). Component networks where the circuit is linear
// and passive (LinNet), tables / fitted static laws from ngspice elsewhere.
#pragma once

#include "Common.h"
#include "LinNet.h"
#include "tables/MiscTables.h"
#include "tables/OutTables.h"

namespace ems
{

// 5k log level pot law (H-POT1): fraction of the track at the wiper
inline double logPot(double dial) { return (std::pow(81.0, clampd(dial, 0.0, 10.0) / 10.0) - 1.0) / 80.0; }

// ------------------------------------------------------------------ noise
// Junction noise (H-NZ2: 28 uV/sqrt(Hz), white, Gaussian; the Vintage
// microplasma component is a profile option) -> amplifier gain G behind Rs
// (fitted on noise.cir) -> colour network (components) -> C75 -> VR26 (5k).
class Noise
{
public:
  // colour network parts (noise.cir; the profiles draw them, Profile.h)
  struct Parts { double R285 = 2.7e3, R286 = 2.7e3, R287 = 2.7e3, C73 = 47e-9, C74 = 47e-9, C75 = 100e-6, VR27 = 10e3, VR26 = 5e3; } part;
  void prepare(double sampleRate)
  {
    fs = sampleRate;
    net.clear();
    net.setNodes(5);   // 0 nc, 1 lp, 2 hp, 3 nt, 4 out (top of VR26)
    net.addR(LinNet<>::SRC, 0, tables::kNzRs);
    net.addR(0, 1, part.R285);
    net.addC(1, LinNet<>::GND, part.C73);
    net.addR(0, 2, part.R286);
    net.addR(1, 3, part.R287);
    net.addC(2, 3, part.C74);
    eHp = net.addR(2, LinNet<>::GND, 5e3); // VR27, wiper at 0 V: hp side
    eLp = net.addR(1, LinNet<>::GND, 5e3); //                     lp side
    net.addC(3, 4, part.C75);
    net.addR(4, LinNet<>::GND, part.VR26);
    net.prepare(fs);
    sigma = tables::kNzDensity * std::sqrt(0.5 * fs) * tables::kNzGain;
  }
  void seed(uint64_t s) { rng.seed(s); }
  double process(double colour)
  {
    const double pc = clampd(colour / 10.0, 0.0, 1.0);
    net.setR(eHp, part.VR27 * pc + 1.0);
    net.setR(eLp, part.VR27 * (1.0 - pc) + 1.0);
    net.process(sigma * rng.gauss());
    return net.node(4);
  }

private:
  LinNet<> net;
  int eHp = 0, eLp = 0;
  double fs = 48000.0, sigma = 0.0;
  Rng rng;
};

// ---------------------------------------------------------- ring modulator
// out = K f(A) g(B) + carrier leaks, f / g generalised soft limits (quad in its
// tanh regime through R108, degenerated lower pair up to its tail current),
// fitted on ringmod.cir sidebands (0.05 dB rms). Inputs through C42 / C44,
// output through C45 into VR6.
class RingMod
{
public:
  void prepare(double fs)
  {
    hpA.set(2.5e-6 * (6.8e3 + 500.0), fs);
    hpB.set(2.5e-6 * (6.8e3 + 2.7e3), fs);
    hpOut.set(16e-6 * (5e3 + 220.0), fs);
    hpA.reset(); hpB.reset(); hpOut.reset();
  }
  double process(double a, double b)
  {
    const double x = hpA.process(a), y = hpB.process(b);
    const double f = x / std::pow(1.0 + std::pow(std::abs(x / tables::kRmVA), tables::kRmPA), 1.0 / tables::kRmPA);
    const double g = y / std::pow(1.0 + std::pow(std::abs(y / tables::kRmVB), tables::kRmPB), 1.0 / tables::kRmPB);
    return hpOut.process(tables::kRmK * f * g + leakA * x + leakB * y);
  }
  double leakA = tables::kRmLeakA, leakB = tables::kRmLeakB;

private:
  OnePoleHP hpA, hpB, hpOut;
};

// -------------------------------------------------------- input amplifier
// inamp.cir: inverting, gain -2.08 (high-level input), offset -66 mV, rails of
// the discrete op-amp; DC coupled to VR25.
struct InputAmp
{
  static double process(double v)
  {
    const double y = -2.08 * v - 0.066;
    return clampd(y, -8.3, 10.8);
  }
};

// ---------------------------------------------------------- output amplifier
// Q14 (JFET used as a resistance), C19, Q15 and the 741 of outamp.cir: the
// circuit itself, reduced to its two states.
//   - the emitter of Q15 follows Kp / 6. Its current is fixed by R47 as long as
//     the 741 is in its range, so whatever leaves the emitter through C19 and Q14
//     comes back through R48 100k: out = e15 + R48 (I0 - iC19);
//   - once the output hits a rail the loop is open. The emitter of Q15 only
//     conducts one way: C19 is charged by the overload, and the collector node P2
//     (C20 1n, discharged by R47) runs away towards -9 V. After a loud hit the
//     output stays at the top rail until both are back: 10 to 25 ms of silence,
//     then the sound returns. That is the "blocking" of the real amplifier, and
//     the asymmetry is where its even harmonics come from.
// The only nonlinear solve is one unknown (e15), during the overload only.
class OutputAmp
{
public:
  static constexpr double kR48 = 100e3, kR42 = 470e3, kR47 = 150e3, kC20 = 1.01e-9;
  static constexpr double kBeta = 1.304e-3, kLambda = 2.25e-3;      // 2N5163 card
  static constexpr double kVt = 0.025865, kIe0 = 6.02e-5;           // Q15 standing current
  static constexpr double kRb = 2.5e3;                              // R45 // R46
  static constexpr double kVe0 = 0.6426;                            // e15 at rest (ngspice .op)
  // Kp on the gate of Q14, through R39 220k, Q13 and the divider of PR4: halves
  // the drain voltage seen by the channel and so linearises it
  static constexpr double kGate = 0.0716;
  double C19 = 16e-6;

  void prepare(double sampleRate)
  {
    dt = 1.0 / sampleRate;
    reset();
  }
  void reset()
  {
    vC = -kVe0;
    ve = kVe0;
    p2 = out = 0.0;
    state = 0;
  }
  // gain of the stage at 1 kHz (table) -> conductance of the channel of Q14
  void setGain(double g1k)
  {
    const double g = std::max((6.0 * (g1k + kR48 * (5.0 / 6.0) / kR42) - 1.0) / kR48, 0.0);
    const double r = 1.0 / std::max(g, 1e-9), xc = 1.0 / (2.0 * 3.14159265358979 * 1000.0 * C19);
    const double z = r > 2.0 * xc ? std::sqrt(r * r - xc * xc) : r;
    vov0 = 1.0 / (2.0 * kBeta * z);
  }

  // kp: the tone network output. Returns out - rest.
  double process(double kp)
  {
    // slew rate of the 741, 0.5 V/us: what rounds the corners of the overload
    const double step = 0.5e6 * dt;
    out += clampd(target(kp) - out, -step, step);
    return out;
  }

private:
  // where the loop wants the output
  double target(double kp)
  {
    const double vov = vov0 + kGate * kp, vb = kp * (1.0 / 6.0);
    const double rest = tables::kOutDc, I0R = rest - kVe0;
    double g;
    auto current = [&](double e) { // C19, towards the emitter
      const double n19 = e + vC;
      return (kp - n19) * (1.0 / kR42) - channel(n19, vov, g);
    };
    if (state == 0)
    {
      ve = vb + kVe0;
      const double i = current(ve), want = ve + I0R - kR48 * i;
      if (want <= tables::kOutClipHi && want >= tables::kOutClipLo)
      {
        vC += dt * i / C19;
        return want - rest;
      }
      state = want > rest ? 1 : -1;
      p2 = 0.0;
    }
    // rail: out is fixed, the emitter finds its own voltage
    const double lim = state > 0 ? tables::kOutClipHi : tables::kOutClipLo;
    // Unknown: u, the junction voltage of Q15 in thermal voltages from rest. At the
    // bottom rail the transistor saturates: what its collector does not take
    // (R47) leaves by the base, through R45 // R46. The function is increasing
    // and the start is above the root: Newton comes down from there. The step
    // back up is bounded (the channel of Q14 is slightly concave).
    const double e0 = vb + kVe0, icSat = 9.6 / kR47, rb = state < 0 ? kRb : 0.0;
    const double j0 = current(e0) + (lim - e0) * (1.0 / kR48);
    double u = j0 > kIe0 ? std::log(j0 * (1.0 / kIe0)) : 0.0, i = 0.0, ie = 0.0;
    for (int k = 0; k < 20; ++k)
    {
      ie = kIe0 * std::exp(u);
      const double over = ie > icSat ? rb : 0.0;
      ve = e0 + kVt * u + over * (ie - icSat);
      i = current(ve);
      const double f = ie - i - (lim - ve) * (1.0 / kR48);
      const double df = ie + (1.0 / kR42 + g + 1.0 / kR48) * (kVt + over * ie);
      const double d = std::max(f / df, -0.5);
      u -= d;
      if (std::abs(d) < 1e-4) break;
    }
    vC += dt * i / C19;
    const double was = p2;
    p2 = (p2 + dt / kC20 * (ie - 9.0 / kR47)) / (1.0 + dt / (kC20 * kR47));
    p2 = std::min(p2, ve - 0.06); // Q15 saturates
    if ((state > 0) ? p2 < 0.0 : p2 > 0.0) return lim - rest;
    // the 741 is back in its range, part of the way through this sample
    const double t = std::abs(was) / std::max(std::abs(was - p2), 1e-12);
    state = 0;
    p2 = 0.0;
    ve = vb + kVe0;
    const double want = clampd(ve + I0R - kR48 * current(ve), tables::kOutClipLo, tables::kOutClipHi);
    return lim + (1.0 - std::min(t, 1.0)) * (want - lim) - rest;
  }

  // drain current of Q14 (source at 0 V, either polarity) and its conductance
  static double channel(double vds, double vov, double& g)
  {
    if (vds >= 0.0)
    {
      if (vov <= 0.0) { g = 0.0; return 0.0; }
      const double l = kBeta * (1.0 + kLambda * vds);
      if (vds < vov) { g = 2.0 * l * (vov - vds); return l * vds * (2.0 * vov - vds); }
      g = kBeta * kLambda * vov * vov;
      return l * vov * vov;
    }
    const double vd = vov - vds; // drain and source swap
    if (vd <= 0.0) { g = 0.0; return 0.0; }
    if (vov > 0.0) { g = 2.0 * kBeta * vd; return kBeta * vds * (2.0 * vov - vds); }
    g = 2.0 * kBeta * vd;
    return -kBeta * vd * vd;
  }

  double dt = 1.0 / 96000.0, vC = -kVe0, ve = kVe0, p2 = 0.0, vov0 = 0.0, out = 0.0;
  int state = 0; // 0 linear, +1 / -1 at the top / bottom rail
};

// ---------------------------------------------------------- output channel
// Column A (C) -> Q12 follower -> tone network (components, load at Kp fitted)
// -> VCA (gain table against Level and column O, outamp.cir) -> amplifier
// (OutputAmp: rest 6.67 V, rails measured) -> row 1 (2) through
// C107 1 uF / R309 18k (speaker switched out) and the signal outputs through
// C22 and the pan network (solved with both channels by the engine).
class OutputChannel
{
public:
  // tone network and coupling parts (outamp.cir; the profiles draw them, Profile.h)
  struct Parts { double C16 = 16e-6, R36 = 2.7e3, R37 = 2.7e3, R38 = 2.7e3, C17 = 47e-9, C18 = 47e-9,
                 VR29 = 10e3, C107 = 1e-6, R309 = 18e3, C22 = 100e-6; } part;
  void prepare(double sampleRate)
  {
    fs = sampleRate;
    net.clear();
    net.setNodes(4);   // 0 m, 1 lo, 2 hi, 3 kp
    net.addC(LinNet<>::SRC, 0, part.C16);   // source: Q12 emitter
    net.addR(0, 1, part.R37);
    net.addR(0, 2, part.R36);
    net.addC(1, LinNet<>::GND, part.C18);
    net.addR(1, 3, part.R38);
    net.addC(2, 3, part.C17);
    eHi = net.addR(2, LinNet<>::GND, 5e3);   // VR29 high side
    eLo = net.addR(1, LinNet<>::GND, 5e3);   // VR29 low side
    net.addR(3, LinNet<>::GND, tables::kOutKpLoad);
    net.prepare(fs);
    hpRow.set(part.C107 * (part.R309 + 13e3), fs);
    hpJ.set(part.C22 * 1.5e3, fs);
    hpRow.reset(); hpJ.reset();
    amp.prepare(fs);
    w33 = -1.0;
    lastFilter = lastLevel = -1.0;
    lastW33 = -1.0; lastColO = -1e9;
  }

  // colIn: column A voltage; level / filter dials; colO: column O voltage.
  // Returns the AC output (out - rest); rowSrc: row 1 Thevenin source (R 18k);
  // jSrc: the drive of the pan network (after C22).
  double process(double colIn, double level, double filter, double colO, double& rowSrc, double& jSrc)
  {
    if (!sameValue(filter, lastFilter))
    {
      lastFilter = filter;
      const double pf = clampd(filter / 10.0, 0.0, 1.0);
      net.setR(eHi, part.VR29 * pf + 1.0);
      net.setR(eLo, part.VR29 * (1.0 - pf) + 1.0);
    }
    net.process(tables::kOutFollower * colIn);
    const double kp = net.node(3);
    // Level: C103 10 uF on the wiper (Thevenin of VR33 // R303 56k)
    if (!sameValue(level, lastLevel))
    {
      lastLevel = level;
      const double a = logPot(level);
      target = 12.0 * a;
      const double rth = 1.0 / (1.0 / (5e3 * a * (1.0 - a) + 1.0) + 1.0 / 56e3);
      kLevel = 1.0 - std::exp(-1.0 / (fs * std::max(10e-6 * rth, 1e-6)));
      if (w33 < 0.0) w33 = target;
    }
    w33 += kLevel * (target - w33);
    // the VCA lookup is redone only when its inputs move (column O is mostly
    // static; the Level smoothing settles to within 1e-7)
    if (std::abs(w33 - lastW33) > 1e-7 || std::abs(colO - lastColO) > 1e-7)
    {
      lastW33 = w33; lastColO = colO;
      const double lvEq = std::log1p(80.0 * w33 / 12.0) * (10.0 / std::log(81.0));
      amp.setGain(vca(lvEq, colO));
    }
    const double y = amp.process(kp);
    rowSrc = hpRow.process(y);
    jSrc = hpJ.process(y);
    return y;
  }

  static double vca(double lv, double vo)
  {
    const double xl = clampd(lv * 2.0, 0.0, tables::kOutNL - 1.0001);
    const int i = int(xl);
    const double fi = xl - i;
    int j = 0;
    while (j < tables::kOutNV - 2 && vo > tables::kOutVo[j + 1]) ++j;
    const double fj = clampd((vo - tables::kOutVo[j]) / (tables::kOutVo[j + 1] - tables::kOutVo[j]), 0.0, 1.0);
    // interpolate in dB (the law is near-exponential)
    auto L = [](double v) { return std::log(std::max(v, 1e-9)); };
    const double a00 = L(tables::kOutVca[i][j]), a01 = L(tables::kOutVca[i][j + 1]);
    const double a10 = L(tables::kOutVca[i + 1][j]), a11 = L(tables::kOutVca[i + 1][j + 1]);
    return std::exp((1 - fi) * ((1 - fj) * a00 + fj * a01) + fi * ((1 - fj) * a10 + fj * a11));
  }

private:
  LinNet<> net;
  int eHi = 0, eLo = 0;
  double fs = 48000.0, w33 = -1.0;
  double lastFilter = -1.0, lastLevel = -1.0, target = 0.0, kLevel = 0.0;
  double lastW33 = -1.0, lastColO = -1e9;
  OutputAmp amp;
  OnePoleHP hpRow, hpJ;
};

// Pan network of the two channels (board A): pp -> R43 / R44 1k -> pr / pl,
// VR32 1k lin wiper at 0 V, pr -> R52 (R53 from channel 2) -> J8 right,
// pl -> R54 (R55) -> J7 left; J loaded by 10k (line input, H-OUT3).
// Coefficients: J = c[ch] * pp[ch], recomputed when a pan dial moves.
struct PanNetwork
{
  double r[2] = {0, 0}, l[2] = {0, 0};
  double last[2] = {-1, -1};
  void update(double pan1, double pan2)
  {
    if (sameValue(pan1, last[0]) && sameValue(pan2, last[1])) return;
    last[0] = pan1; last[1] = pan2;
    const double p[2] = {clampd(pan1 / 10.0, 0, 1), clampd(pan2 / 10.0, 0, 1)};
    for (int side = 0; side < 2; ++side)
    {
      // nodes: n0 = channel 1 pan node, n1 = channel 2 pan node, n2 = J
      for (int src = 0; src < 2; ++src)
      {
        double A[3][3] = {}, b[3] = {};
        for (int ch = 0; ch < 2; ++ch)
        {
          const double rp = side == 0 ? 1e3 * p[ch] + 0.5 : 1e3 * (1.0 - p[ch]) + 0.5;  // pot half to 0 V
          A[ch][ch] += 1.0 / 1e3 + 1.0 / rp + 1.0 / 1e3;
          A[ch][2] -= 1.0 / 1e3;
          A[2][ch] -= 1.0 / 1e3;
          A[2][2] += 1.0 / 1e3;
          if (ch == src) b[ch] += 1.0 / 1e3;     // pp through R43 / R44
        }
        A[2][2] += 1.0 / 10e3;
        solveDense(A, b);
        (side == 0 ? r : l)[src] = b[2];
      }
    }
  }
};

} // namespace ems
