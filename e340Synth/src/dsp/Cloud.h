// The Cloud Generator: eight numerically controlled oscillators, after the
// behavioural signal path described in docs/01-modele.md:
//
//   pitch > expo table --+--> NCO > saw > anti-alias --> sum > DAC > Bessel
//   spread > table ------+      \-> sine table -------> sum > DAC > Bessel
//   noise > LPF (BW) > x chaos table --+
//
//  - spread and chaos are added AFTER the exponential table: they move the
//    frequencies in Hz (chaos at full depth crosses zero: the NCOs turn back),
//  - one filtered noise per oscillator,
//  - phases are 32-bit accumulators; nothing drifts except what is asked to,
//  - density divides by the number of oscillators (2 is louder than 8),
//  - sync resets all the phases, "both outputs reset to -5 V": both waves
//    start at their lowest point.
//
// What is not original is marked [RNODE]: laws other than kLawE340, the ring
// as chaos source, Swarm, Lock, linear FM and phase modulation, panning.
//
// Anti-aliasing of the saw: 4-point polynomial BLEP from the phase alone (no
// branch, no table, works backwards and with phase modulation).
#pragma once

#include <algorithm>
#include <cmath>

#include "Chaos.h"
#include "Params.h"
#include "Simd.h"

namespace e340
{

// --- tables of the module (behavioural, H-SPR and H-CHS in docs/01) ---------
// "exponential: the detuning starts off very small (< 1 Hz) but rapidly increases"
inline double spreadTable(double x)
{
  x = std::clamp(x, 0., 1.);
  return std::expm1(6.9 * x) / std::expm1(6.9);
}
inline double chaosTable(double x) { return 1.25 * spreadTable(x); } // rms of df / f

// "from narrow to wide in 6 steps"
inline double chaosHz(double x, bool smooth)
{
  x = std::clamp(x, 0., 1.);
  if (!smooth) x = std::floor(std::min(x * 6., 5.)) / 5.;
  return 0.7 * std::pow(1000., x); // 0.7 2.8 11 44 176 700 Hz
}

// frequency of oscillator i relative to the panel pitch
// kLawE340: one oscillator stays, the others go up or down by different amounts, 0 .. 200 %
inline double spreadRatio(int law, int i, double knob01)
{
  static const double k340[8] = {0., 1., -0.93, 0.66, -0.71, 0.36, -0.42, 0.13};
  const double s = spreadTable(knob01);
  if (law == kLawE340) return 1. + s * k340[i];
  static const double semis[2][8] = {{-21, 21, -9, 9, -3, 3, -15, 15}, {-24, 24, -12, 12, -5, 7, -17, 19}};
  if (law == kLawFourths || law == kLawFifths)
  {
    const double c = knob01 * knob01 * knob01;
    return std::exp2(semis[law - kLawFourths][i] / 12. * c);
  }
  static const double ratio[5][8] = {
      {1, 2, 3, 4, 5, 6, 7, 8},                                              // harmonics
      {1, 3, 5, 7, 9, 11, 13, 15},                                           // odd harmonics
      {1, 1. / 2, 1. / 3, 1. / 4, 1. / 5, 1. / 6, 1. / 7, 1. / 8},           // undertones
      {1, 1.483, 1.932, 2.546, 2.630, 3.897, 0.7071, 5.196},                 // metal: the six squares of a cymbal and two more
      {1, 1.618034, 2.618034, 0.618034, 4.236068, 0.381966, 6.854102, 1.272} // golden
  };
  const double u = knob01 * knob01 * (1.6 - 0.6 * knob01);
  return std::pow(ratio[law - kLawHarmonic][i], u);
}

// ---------------------------------------------------------------------------
class Cloud
{
public:
  // targets of a control block
  struct Target
  {
    double inc = 0.01;          // panel frequency, cycles per sample
    double spread01 = 0., chaos01 = 0., bw01 = 0.;
    bool bwSmooth = false, splitOutputs = false;
    int law = 0, count = 8;
    bool ring = false;          // [RNODE] chaos from the ring instead of noise
    double force01 = 0.6, corr = 0., lock = 0.; // lock -1 .. 1
    double width = 0., saw = 1., sine = 0.;
  };

  void seed(uint32_t s)
  {
    n0.seed(s);
    n1.seed(s + 77u);
    nc.seed(s + 154u);
    ringSys.seed(s + 3u);
    Rng r;
    r.seed(s);
    for (int i = 0; i < 4; ++i) { ph[0][i] = uint32_t(r.uni() * 4294967000.f); ph[1][i] = uint32_t(r.uni() * 4294967000.f); }
    last[0] = ph[0];
    last[1] = ph[1];
    fresh = true;
  }

  // all the phases together (Align, like a sync) or evenly round the cycle (Fan)
  void setPhases(bool fan)
  {
    for (int i = 0; i < 8; ++i) ph[i >> 2][i & 3] = fan ? uint32_t(i) * 0x20000000u : 0u;
    last[0] = ph[0];
    last[1] = ph[1];
    prev = (f2)0.f;
    noBlep = 0;
  }
  void snap() { fresh = true; } // no ramp: the next block starts at its target

  void block(const Target& t, double sampleRate, int n)
  {
    const double inc = std::clamp(t.inc, 0., 0.45);
    const float k = 1.f / float(n);
    static const float pan[8] = {0.f, 1.f, -1.f, 0.55f, -0.75f, -0.35f, 0.8f, -0.25f};
    splitOutputs = t.splitOutputs;
    const int cnt = t.count;
    if (t.spread01 != lastSpread || t.law != lastLaw)
    {
      lastSpread = t.spread01;
      lastLaw = t.law;
      for (int i = 0; i < 8; ++i) ratio[i >> 2][i & 3] = float(spreadRatio(t.law, i, t.spread01));
    }
    for (int r = 0; r < 2; ++r)
    {
      f4 gl, gr, w;
      for (int i = 0; i < 4; ++i)
      {
        const int j = 4 * r + i;
        w[i] = j < cnt ? 1.f / float(cnt) : 0.f; // no clipping when all the oscillators align
        gl[i] = w[i] * (1.f - float(t.width) * pan[j]);
        gr[i] = w[i] * (1.f + float(t.width) * pan[j]);
      }
      weight[r] = w;
      const f4 ti = ratio[r] * float(inc);
      if (fresh) { inc4[r] = ti; gL[r] = gl; gR[r] = gr; }
      dInc[r] = (ti - inc4[r]) * k;
      dL[r] = (gl - gL[r]) * k;
      dR[r] = (gr - gR[r]) * k;
    }
    regs = cnt > 4 || gL[1].x != 0.f || gL[1].w != 0.f ? 2 : 1;

    auto ramp = [&](float& v, float& d, double target) {
      if (fresh) v = float(target);
      d = (float(target) - v) * k;
    };
    ramp(saw, dSaw, t.saw);
    ramp(sine, dSine, t.sine);
    const double c = chaosTable(t.chaos01);
    ramp(depth, dDepth, c * inc);
    chaosOn = c > 1e-7 || depth > 1e-9f;
    const double hz = chaosHz(t.bw01, t.bwSmooth);
    ringOn = t.ring;
    if (ringOn)
    {
      ringDt = float(2.5 * hz / sampleRate);
      force = float(Ring96::forceOf(t.force01));
    }
    else if (hz != lastHz || sampleRate != lastSr)
    {
      lastHz = hz;
      lastSr = sampleRate;
      nk = float(1. - std::exp(-6.283185307179586 * hz / sampleRate));
      // Remove the slow baseline of the low-passed noise. The manual describes
      // band-pass noise but gives no lower corner. One thirty-second of the
      // upper corner retains the slow motion while rejecting static offsets.
      highpassK = float(-std::expm1(-6.283185307179586 * hz / (32. * sampleRate)));
      nNorm = std::sqrt(3.f * (2.f - nk) / nk * (33.f / 32.f));
    }
    corr = float(t.corr);
    own = std::sqrt(std::max(0.f, 1.f - corr * corr));
    // Lock follows the spread table: Lock 40 % holds about Spread 4
    ramp(kLock, dLock, (t.lock < 0. ? -1.6 : 1.6) * spreadTable(std::abs(t.lock)) * inc);
    lockOn = std::abs(t.lock) > 0.003 || std::abs(kLock) > 1e-9f;
    fresh = false;
  }

  // One sample. mul: frequency factor (FM), add: pm: phase modulation in
  // cycles, syncAt >= 0: a sync edge happened syncAt samples ago (0 .. 1).
  // One sample late (the sync correction reaches back).
  E340_INLINE f2 tick(float mul, float pm, float syncAt)
  {
    f4 nA = (f4)0.f, nB = (f4)0.f;
    if (chaosOn) chaosTick(nA, nB);

    f4 iA = inc4[0] * mul, iB = inc4[1] * mul;
    if (chaosOn)
    {
      iA += nA * (depth * mul);
      iB += nB * (depth * mul);
      depth += dDepth;
    }
    if (lockOn) // [RNODE] mean-field (Kuramoto) coupling of the phases
    {
      const f4 qA = cycle(ph[0]), sA = sinCycle(qA), cA = cosCycle(qA);
      float zs = hsum(sA * weight[0]), zc = hsum(cA * weight[0]);
      if (regs == 2)
      {
        const f4 qB = cycle(ph[1]), sB = sinCycle(qB), cB = cosCycle(qB);
        zs += hsum(sB * weight[1]);
        zc += hsum(cB * weight[1]);
        iB += (zs * cB - zc * sB) * kLock;
      }
      iA += (zs * cA - zc * sA) * kLock;
      kLock += dLock;
    }
    const u4 pmI = (u4)(uint32_t(int64_t(pm * kTwo32)));
    const f4 lim = (f4)0.45f;
    const u4 dA = (u4)toInt(vclamp(iA, -lim, lim) * kTwo32);
    const u4 dB = (u4)toInt(vclamp(iB, -lim, lim) * kTwo32);
    ph[0] += dA;
    ph[1] += dB;
    inc4[0] += dInc[0];
    inc4[1] += dInc[1];

    f2 y, out;
    if (syncAt < 0.f)
    {
      y = render(pmI, noBlep > 0);
      if (noBlep > 0) --noBlep;
      out = prev;
    }
    else
    {
      // hard sync: the sample without the reset, then with it; the step
      // between them is smoothed over this sample and the one before
      const u4 la = last[0], lb = last[1];
      const f2 before = render(pmI, true);
      ph[0] = (u4)toInt(vclamp(iA, -lim, lim) * (syncAt * kTwo32));
      ph[1] = (u4)toInt(vclamp(iB, -lim, lim) * (syncAt * kTwo32));
      last[0] = la;
      last[1] = lb;
      const f2 after = render(pmI, true);
      const f2 step = after - before;
      out = prev + step * (0.5f * syncAt * syncAt);
      y = after - step * (0.5f * (1.f - syncAt) * (1.f - syncAt));
      noBlep = 2;
    }
    prev = y;
    gL[0] += dL[0]; gL[1] += dL[1];
    gR[0] += dR[0]; gR[1] += dR[1];
    saw += dSaw;
    sine += dSine;
    return out;
  }

  // display / tests
  double phase(int i) const { return double(ph[i >> 2][i & 3]) / 4294967296.; }
  double freq(int i) const { return double(inc4[i >> 2][i & 3]); } // cycles per sample, without chaos
  double instant(int i) const { return freq(i) + (chaosOn ? double(depth) * double(shown[i >> 2][i & 3]) : 0.); } // with it

private:
  E340_INLINE void chaosTick(f4& a, f4& b)
  {
    if (ringOn)
      ringSys.tick(ringDt, force, a, b);
    else
    {
      lpA += nk * (n0.tick() - lpA);
      baselineA += highpassK * (lpA - baselineA);
      a = (lpA - baselineA) * nNorm;
      if (regs == 2)
      {
        lpB += nk * (n1.tick() - lpB);
        baselineB += highpassK * (lpB - baselineB);
        b = (lpB - baselineB) * nNorm;
      }
    }
    if (corr > 0.001f) // [RNODE] part of the movement shared by the whole swarm
    {
      float c;
      if (ringOn) c = a.x;
      else
      {
        lpC += nk * (nc.bi() - lpC);
        baselineC += highpassK * (lpC - baselineC);
        c = (lpC - baselineC) * nNorm;
      }
      a = a * own + c * corr;
      b = b * own + c * corr;
    }
    shown[0] = a;
    shown[1] = b;
  }

  // waves of one register, anti-aliased
  E340_INLINE f4 waves(u4 total, u4& lastTotal, bool naive, bool sawOnly = false)
  {
    const f4 q = cycle(total);
    const f4 d = vabs(cycle(total - lastTotal));
    lastTotal = total;
    f4 y = (f4)0.f;
    if (!sawOnly && (sine != 0.f || dSine != 0.f)) y = -sine * cosCycle(q); // both waves start at their lowest point
    if (saw != 0.f || dSaw != 0.f)
    {
      const f4 sgn = __builtin_elementwise_copysign((f4)1.f, q);
      f4 s = 2.f * q - sgn;
      const f4 w = vclamp(d, (f4)1e-6f, (f4)0.25f);
      const f4 u = vabs(q) / w;
      f4 t2 = vmax(2.f - u, (f4)0.f), t1 = vmax(1.f - u, (f4)0.f);
      t2 *= t2;
      t1 *= t1;
      f4 r = t2 * t2 * (1.f / 12.f) - t1 * t1 * (1.f / 3.f); // 2 x the residual of a cubic B-spline step
      if (naive) r = select((i4)(q < 0.f), r, (f4)0.f);       // just reset: no jump behind
      y += saw * (s + sgn * r);
    }
    // nothing above the band: fades between 0.35 and 0.45 of the rate
    return y * vclamp((0.45f - d) * 10.f, (f4)0.f, (f4)1.f);
  }

  E340_INLINE f2 render(u4 pmI, bool naive)
  {
    if (splitOutputs)
    {
      // Both DAC channels read exactly the same accumulators, including on sync.
      f2 result{};
      for (int r = 0; r < regs; ++r)
      {
        const u4 total = ph[r] + pmI;
        const f4 q = cycle(total);
        const f4 d = vabs(cycle(total - last[r]));
        const f4 sineWave = -cosCycle(q) * vclamp((0.45f - d) * 10.f, (f4)0.f, (f4)1.f);
        result.x += hsum(waves(total, last[r], naive, true) * weight[r]);
        result.y += sine * hsum(sineWave * weight[r]);
      }
      return result;
    }
    const f4 a = waves(ph[0] + pmI, last[0], naive);
    float l = hsum(a * gL[0]), r = hsum(a * gR[0]);
    if (regs == 2)
    {
      const f4 b = waves(ph[1] + pmI, last[1], naive);
      l += hsum(b * gL[1]);
      r += hsum(b * gR[1]);
    }
    return (f2){l, r};
  }

  u4 ph[2]{}, last[2]{};
  f4 ratio[2]{}, weight[2]{};
  f4 inc4[2]{}, dInc[2]{}, gL[2]{}, dL[2]{}, gR[2]{}, dR[2]{};
  f4 lpA{}, lpB{}, baselineA{}, baselineB{}, shown[2]{};
  f2 prev{};
  float baselineC = 0.f, highpassK = 0.f, lpC = 0.f, saw = 1.f, dSaw = 0.f, sine = 0.f, dSine = 0.f, depth = 0.f, dDepth = 0.f, kLock = 0.f, dLock = 0.f;
  float nk = 0.01f, nNorm = 1.f, corr = 0.f, own = 1.f, ringDt = 0.f, force = 6.f;
  int regs = 2, noBlep = 0, lastLaw = -1;
  double lastSpread = -1., lastHz = -1., lastSr = 0.;
  bool splitOutputs = false, chaosOn = false, ringOn = false, lockOn = false, fresh = true;
  Noise4 n0, n1;
  Rng nc;
  Ring96 ringSys;
};

} // namespace e340
