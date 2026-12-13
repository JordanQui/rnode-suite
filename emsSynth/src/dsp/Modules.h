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

// ---------------------------------------------------------- output channel
// Column A (C) -> Q12 follower -> tone network (components, load at Kp fitted)
// -> VCA (gain table against Level and column O, outamp.cir) -> amplifier
// (rest 6.67 V, clip limits measured, H-RT2: knee shape) -> row 1 (2) through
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
      gVca = vca(lvEq, colO);
    }
    const double x = gVca * kp;
    // amplifier limits around the rest point (knee: H-RT2)
    const double top = tables::kOutClipHi - tables::kOutDc, bot = tables::kOutDc - tables::kOutClipLo;
    const double H = x >= 0.0 ? top : bot;
    const double q = (x / H) * (x / H);
    const double y = x / std::sqrt(std::sqrt(1.0 + q * q));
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
  double lastW33 = -1.0, lastColO = -1e9, gVca = 0.0;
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
