// Component-level model of the Evolver's analog voice: one Curtis CEM3397 per
// channel (left: osc 1, right: osc 2), built from the public CEM3397 / AS3397
// datasheet (ALFA RPAR, 2023 v.4) and the CEM3394 application notes of the same
// Curtis family. Nothing here is taken from Sequential's service documents.
//
//  waveform converter (Cem3397Converter)
//    The "analog oscillators" of the Evolver are not VCOs: the DSP's timers
//    clock the chip, and each clock edge discharges a timing capacitor that a
//    voltage-to-current converter charges back up. The pitch is crystal exact;
//    what is analog is the shape:
//      - the ramp's peak Vp = Vwf / (Rt Ct f): the DSP must write a waveshape
//        CV proportional to the frequency, so the V/I converter's input offset
//        (a few mV against a CV of tens of mV at the bottom of a range) and the
//        residual calibration error change each note's shape a little, and
//        differently on every voice. The CV sits on a multiplexed hold
//        capacitor and carries a little noise, so low notes breathe;
//      - a three-segment shaper folds the ramp: rising up to 5/24 Vcc, falling
//        to 5/12 Vcc, flat beyond. A peak at 5/24 Vcc gives a sawtooth, at
//        5/12 Vcc a triangle, in between a sawed-off triangle (the Evolver's
//        saw/tri mix), above it a bottom-clipped triangle;
//      - the pulse comes from a comparator against the PW CV: duty = Vpw / Vp,
//        so the pulse shares the shape error, and 0 % / 100 % are silent;
//      - the discharge transistor holds the capacitor at 0 V for a moment
//        (dead time): a short flat step on every cycle, more audible high up;
//      - a hard-synced converter is simply discharged early: the ramp stops
//        before reaching its peak (the synced timbre of a DCO chip);
//      - a differential-pair level stage (the balance VCA) and the internal
//        bandwidth round the peaks, AC coupling into the filter.
//    All discontinuities (steps and corners) are placed at their exact
//    sub-sample position and band-limited (polyBLEP / polyBLAMP).
//
//  four-pole low-pass (CurtisVcf)
//    Curtis' OTA cascade: each pole is a transconductor whose differential
//    input sees (input - its own output), driving a capacitor:
//        dy1/dt = wc T(u  - y1)      u = x + k R(x - y4)
//        dyi/dt = wc T(y(i-1) - yi)
//    so it saturates on the difference: edges and resonant peaks slew and
//    round off while the passband stays clean (unlike a transistor ladder,
//    which compresses absolute levels). The fourth stage runs with a
//    degenerated (wide range) transconductor and output gain. The resonance
//    VCA amplifies the difference between input and output, u = x + k R(x - y):
//    linear, that is (1 + k) x - k y, the input gain rising with the
//    resonance ("constant output vs resonance"); in the passband x - y is
//    small, so loud signals pass at the same level, while the resonant peak
//    and the self-oscillation saturate the VCA, which sets their level.
//    The filter's audio FM is linear (the modulation VCA scales the cutoff
//    current: from ~0 up to twice the cutoff).
//    Solved like a circuit simulator: trapezoidal integration, prewarped
//    cutoff, every non-linearity of the loop solved together by Newton
//    iterations at each sample (zero delay feedback), double precision.
#pragma once

#include "Modules.h"
#include "stmlib/dsp/polyblep.h"

namespace evo
{

// ---------------------------------------------------------------------------
struct Cem3397Converter
{
  float buffer[1024]{};

  // per-voice component tolerances, -1..1 (scaled by the analog amount)
  float tolOffset = 0.f; // V/I converter input offset
  float tolGain = 0.f;   // residual Rt / Ct / conversion error after calibration
  float tolCmp = 0.f;    // pulse width comparator offset
  float tolLevel = 0.f;  // level stage (differential pair) offset
  uint32_t seed = 0x2F6B1D3Bu;

  void reset()
  {
    phase = mphase = 0.0;
    next = lp = dcX = dcY = 0.f;
    holdNoise = 0.0;
  }

  // freq / masterFreq: normalised to the rate sr (masterFreq > 0 = hard sync
  // on the master's clock). shape: Evolver wave value (0 saw, 1 tri, 2 saw/tri,
  // 3..102 pulse 0..99). pwMod: PW modulation, full scale 1. an: analog amount
  // (0 = ideal circuit, 1 = nominal tolerances).
  void render(float freq, float masterFreq, float shape, float pwMod, float sr, float an, int n)
  {
    const double f = std::clamp(double(freq), 1e-7, 0.45);
    const double mf = masterFreq > 0.f ? std::clamp(double(masterFreq), 1e-7, 0.45) : 0.0;
    const double hz = f * double(sr);
    const double A = double(std::max(an, 0.f));

    // --- what the DSP writes -------------------------------------------------
    // a = Vp / (5/24 Vcc): 1 sawtooth, 2 triangle, 1.5 sawed-off triangle
    double aNom = 2.0;
    pulse = false;
    double duty = 0.0;
    if (shape < 0.5f) aNom = 1.0;
    else if (shape < 1.5f) aNom = 2.0;
    else if (shape < 2.5f) aNom = 1.5;
    else
    {
      pulse = true;
      duty = std::clamp(double(shape - 3.f) / 99.0, 0.0, 1.0);
      if (pwMod != 0.f) duty = std::clamp(duty + double(pwMod), 0.02, 0.98);
    }

    // --- the circuit -----------------------------------------------------------
    // Waveshape CV, as in the datasheet's application: two Rt ranges switched
    // at 512 Hz, a sawtooth at the bottom of a range needs 39 mV.
    const double fLo = hz < 512.0 ? 16.0 : 512.0;
    const double vwf = std::max(0.039 * aNom * hz / fLo, 0.002);
    // CV noise on the hold capacitor: a slow random walk, ~0.1 mV
    holdNoise += 0.05 * (white() * 1.7e-4 - holdNoise);
    const double offset = A * (0.002 * double(tolOffset) + holdNoise); // volts
    const double eps = A * 0.01 * double(tolGain) + offset / vwf;
    a = std::max(aNom * (1.0 + eps), 0.25);
    pd = std::min(A * kDeadTime * hz, 0.25);
    // the DSP sets Vpw as a fraction of the nominal peak; comparator offset
    // (12 mV max against 5/24 Vcc = 2.5 V)
    vpw = pulse ? duty * aNom + A * 0.0048 * double(tolCmp) : 0.0;

    buildEvents();

    // level stage + bandwidth + AC coupling
    const float h = A > 0.0 ? std::min(3.f / float(A), 50.f) : 0.f;
    const float b = 0.05f * float(std::min(A, 2.0)) * tolLevel;
    const float tb = fastTanh(b);
    const float norm = 1.f / (1.f - tb * tb);
    const float slew = 1.f - std::exp(-kTwoPi * std::min(26000.f, 0.45f * sr) / sr);
    const float dcR = std::exp(-kTwoPi * 8.f / sr);

    for (int i = 0; i < n; ++i)
    {
      thisS = next;
      next = 0.f;
      fNow = f;
      bool synced = false;
      if (mf > 0.0)
      {
        mphase += mf;
        if (mphase >= 1.0)
        {
          mphase -= 1.0;
          const double tm = std::min(mphase / mf, 1.0); // samples since the master's edge
          advance(f * (1.0 - tm), tm);
          discharge(phase, tm);
          phase = 0.0;
          advance(f * tm, 0.0);
          synced = true;
        }
      }
      if (!synced) advance(f, 0.0);
      next += naive(phase);

      float y = thisS;
      if (h > 0.f) y = h * (fastTanh(y / h + b) - tb) * norm;
      if (A > 0.0) lp += slew * (y - lp);
      else lp = y;
      dcY = lp - dcX + dcR * dcY;
      dcX = lp;
      buffer[i] = dcY;
    }
  }

private:
  static constexpr double kDeadTime = 1.5e-6; // discharge pulse, seconds

  double phase = 0.0, mphase = 0.0;
  float next = 0.f, thisS = 0.f;
  float lp = 0.f, dcX = 0.f, dcY = 0.f;
  double holdNoise = 0.0;
  double fNow = 0.0;

  // block shape
  bool pulse = false;
  double a = 2.0, pd = 0.0, vpw = 0.0;
  double ev[3]{}, evStep[3]{}, evSlope[3]{};
  int nEv = 0;

  double white()
  {
    seed = seed * 1664525u + 1013904223u;
    return double(int32_t(seed)) * 4.656612873077393e-10;
  }

  // ramp voltage in units of 5/24 Vcc
  double ramp(double p) const { return p > pd ? a * (p - pd) : 0.0; }

  // output -1..1 at phase p (left limit at the corners)
  float naive(double p) const
  {
    const double v = ramp(p);
    if (pulse) return v < vpw ? 1.f : -1.f;
    const double s = v < 1.0 ? v : (v < 2.0 ? 2.0 - v : 0.0);
    return float(2.0 * s - 1.0);
  }

  // d(output)/d(phase) just before p
  double slope(double p) const
  {
    if (pulse || p <= pd) return 0.0;
    const double v = ramp(p);
    return v <= 1.0 ? 2.0 * a : (v <= 2.0 ? -2.0 * a : 0.0);
  }

  void buildEvents()
  {
    nEv = 0;
    auto add = [&](double e, double step, double dslope) {
      if (e > 0.0 && e < 1.0)
      {
        ev[nEv] = e;
        evStep[nEv] = step;
        evSlope[nEv] = dslope;
        ++nEv;
      }
    };
    if (pulse)
    {
      if (vpw > 0.0) add(pd + vpw / a, -2.0, 0.0);
      return;
    }
    if (pd > 0.0) add(pd, 0.0, 2.0 * a); // the ramp starts
    add(pd + 1.0 / a, 0.0, -4.0 * a);     // shaper peak
    add(pd + 2.0 / a, 0.0, 2.0 * a);      // shaper floor (clipped triangle)
  }

  // band-limited correction for an event t samples before the end of the
  // sample: a step (output units) and a slope change (output units per phase)
  void apply(double step, double dslope, double t)
  {
    const float tf = float(std::clamp(t, 0.0, 1.0));
    if (step != 0.0)
    {
      thisS += float(step) * stmlib::ThisBlepSample(tf);
      next += float(step) * stmlib::NextBlepSample(tf);
    }
    if (dslope != 0.0)
    {
      const float ds = float(dslope * fNow);
      thisS += ds * stmlib::ThisIntegratedBlepSample(tf);
      next += ds * stmlib::NextIntegratedBlepSample(tf);
    }
  }

  // the clock discharges the capacitor at phase pc
  void discharge(double pc, double t)
  {
    const double out0 = pulse ? (vpw > 0.0 ? 1.0 : -1.0) : -1.0;
    const double slope0 = (pulse || pd > 0.0) ? 0.0 : 2.0 * a;
    apply(out0 - double(naive(pc)), slope0 - slope(pc), t);
  }

  // advance the phase by dp; the segment ends tEnd samples before the end of
  // the current sample
  void advance(double dp, double tEnd)
  {
    double p0 = phase, p1 = phase + dp;
    const double invF = 1.0 / fNow;
    for (;;)
    {
      const double segEnd = std::min(p1, 1.0);
      for (int k = 0; k < nEv; ++k)
        if (ev[k] > p0 && ev[k] <= segEnd) apply(evStep[k], evSlope[k], (p1 - ev[k]) * invF + tEnd);
      if (p1 < 1.0) break;
      discharge(1.0, (p1 - 1.0) * invF + tEnd); // the DSP timer's own clock edge
      p1 -= 1.0;
      p0 = 0.0;
    }
    phase = p1;
  }
};

// ---------------------------------------------------------------------------
// The filter, for L channels at once (L = 2: the left and right chips of a
// voice are solved together). Same interface as the former ladder solver.
template <int L>
struct CurtisVcf
{
  static constexpr int kMaxIterations = 8;
  static constexpr double kTolerance = 1e-4;
  // signal scale at the transconductor inputs (1 = tanh's knee)
  static constexpr double kIn = 1.0;
  // Resonance VCA headroom: it saturates before the poles do, so the
  // self-oscillation stays nearly sinusoidal and close to the cutoff
  // (0.89 fc at full resonance), its level ~0.4 of a full-scale input.
  static constexpr double kResHead = 0.35;
  // fourth stage: degenerated, wide-range transconductor
  static constexpr double kStage4 = 2.5;
  // loop gain per unit of k: self-oscillation starts at resonance ~82 (4-pole)
  static constexpr double kLoop = 1.2;

  double s[4][L]{};
  double y[4][L]{};
  double yPrev[4][L]{};
  double u[L]{}, uPrev[L]{}, lastX[L]{};
  int lastStages = 4;
  long long iterationCount = 0, sampleCount = 0;

  // analog character: bias[0] = resonance VCA offset, bias[1..4] = stage
  // offsets (mismatched pairs), gScale = per-integrator cutoff tolerance
  double bias[5][L]{}, tb[5][L]{};
  double gScale[4][L] = {};
  double noiseAmp = 0.0;
  uint32_t nseed = 0x2545F491u;
  bool gScaled = false;

  CurtisVcf()
  {
    for (auto& r : gScale)
      for (auto& v : r) v = 1.0;
  }

  void setCharacter(const double (&b)[5][L], const double (&gs)[4][L], double noise)
  {
    gScaled = false;
    for (int i = 0; i < 5; ++i)
      for (int c = 0; c < L; ++c)
      {
        bias[i][c] = b[i][c];
        tb[i][c] = accurateTanh(b[i][c]);
      }
    for (int i = 0; i < 4; ++i)
      for (int c = 0; c < L; ++c)
      {
        gScale[i][c] = gs[i][c];
        gScaled = gScaled || gs[i][c] != 1.0;
      }
    noiseAmp = noise;
  }

  double white()
  {
    nseed = nseed * 1664525u + 1013904223u;
    return double(int32_t(nseed)) * 4.656612873077393e-10;
  }

  void resetLane(int c, double charge)
  {
    for (int i = 0; i < 4; ++i) s[i][c] = y[i][c] = yPrev[i][c] = 0.0;
    u[c] = uPrev[c] = lastX[c] = 0.0;
    // never perfectly at rest: a self-oscillating patch rings right away
    s[3][c] = y[3][c] = yPrev[3][c] = charge;
  }
  void reset(double charge = 0.3)
  {
    for (int c = 0; c < L; ++c) resetLane(c, charge);
  }

  // x, cutoffHz, k (loop gain): L values each -> out. fourPole: resonance and
  // output from stage 4, else from stage 2 (the 2-pole mode does not
  // self-oscillate). ovs: internal oversampling on top of the rate sr.
  void process(const float* x, const float* cutoffHz, const float* k, bool fourPole, float sr, int ovs, float* out)
  {
    const int n = fourPole ? 4 : 2;
    if (n != lastStages)
    {
      lastStages = n;
      for (int i = 0; i < 4; ++i)
        for (int c = 0; c < L; ++c) yPrev[i][c] = y[i][c];
      for (int c = 0; c < L; ++c) uPrev[c] = u[c];
    }
    double g[L], kk[L], gin[L], acc[L];
    const double wScale = 3.14159265358979323846 / (double(sr) * double(ovs));
    for (int c = 0; c < L; ++c)
    {
      const double fc = double(clampf(cutoffHz[c], 5.f, 0.45f * sr * float(ovs)));
      g[c] = prewarpTan(fc * wScale);
      kk[c] = kLoop * double(k[c]);
      gin[c] = kIn;
      acc[c] = 0.0;
    }
    const double nAmp = noiseAmp * std::sqrt(double(sr) * double(ovs) / 96000.0) * 1.7320508;
    for (int os = 0; os < ovs; ++os)
    {
      double xin[L], uu[L], yy[4][L], nz[4][L];
      const double frac = double(os + 1) / double(ovs);
      for (int i = 0; i < n; ++i)
        for (int c = 0; c < L; ++c) nz[i][c] = nAmp != 0.0 ? nAmp * white() : 0.0;
      for (int c = 0; c < L; ++c)
      {
        xin[c] = gin[c] * (lastX[c] + (double(x[c]) - lastX[c]) * frac);
        uu[c] = 2.0 * u[c] - uPrev[c];
        for (int i = 0; i < n; ++i) yy[i][c] = 2.0 * y[i][c] - yPrev[i][c];
      }
      for (int it = 0; it < kMaxIterations; ++it)
      {
        // Each transconductor T(e) is replaced by its tangent at the current
        // estimate, T ~ cv + d e; every stage output becomes y_i = P_i + Q_i u
        // and the loop closes on u exactly.
        double P[4][L], Q[4][L];
        for (int c = 0; c < L; ++c)
        {
          double pIn = 0.0, qIn = 1.0, inEst = uu[c];
          for (int i = 0; i < n; ++i)
          {
            const double e = inEst - yy[i][c];
            double t, d, cv;
            if (i == 3)
            {
              const double th = accurateTanh(e / kStage4 + bias[4][c]);
              t = kStage4 * (th - tb[4][c]);
              d = 1.0 - th * th;
            }
            else
            {
              const double th = accurateTanh(e + bias[i + 1][c]);
              t = th - tb[i + 1][c];
              d = 1.0 - th * th;
            }
            cv = t - d * e + nz[i][c];
            const double G = gScaled ? g[c] * gScale[i][c] : g[c];
            const double den = 1.0 / (1.0 + G * d);
            P[i][c] = (s[i][c] + G * (cv + d * pIn)) * den;
            Q[i][c] = G * d * qIn * den;
            pIn = P[i][c];
            qIn = Q[i][c];
            inEst = yy[i][c];
          }
        }
        double err = 0.0;
        for (int c = 0; c < L; ++c)
        {
          // resonance VCA on (input - output), tangent at the current
          // estimate: u = x + k R(x - y)
          const double v = xin[c] - yy[n - 1][c];
          const double th = accurateTanh(v / kResHead + bias[0][c]);
          const double rd = 1.0 - th * th;
          const double rc = kResHead * (th - tb[0][c]) - rd * v;
          const double uNew = (xin[c] + kk[c] * (rc + rd * (xin[c] - P[n - 1][c]))) / (1.0 + kk[c] * rd * Q[n - 1][c]);
          double e = std::abs(uNew - uu[c]);
          uu[c] = uNew;
          for (int i = 0; i < n; ++i)
          {
            const double v = P[i][c] + Q[i][c] * uNew;
            e += std::abs(v - yy[i][c]);
            yy[i][c] = v;
          }
          err = std::max(err, e);
        }
        ++iterationCount;
        if (err < kTolerance) break;
      }
      for (int c = 0; c < L; ++c)
      {
        if (!std::isfinite(uu[c]))
        {
          resetLane(c, 0.0);
          continue;
        }
        for (int i = 0; i < n; ++i)
        {
          s[i][c] = 2.0 * yy[i][c] - s[i][c];
          yPrev[i][c] = y[i][c];
          y[i][c] = yy[i][c];
        }
        uPrev[c] = u[c];
        u[c] = uu[c];
        acc[c] += yy[n - 1][c];
      }
      ++sampleCount;
    }
    for (int c = 0; c < L; ++c)
    {
      lastX[c] = double(x[c]);
      out[c] = float(acc[c] / (double(ovs) * kIn));
    }
  }
};

// One filter (tests, measurements)
struct EvoLowpass
{
  CurtisVcf<1> f;

  void reset(double charge = 0.3) { f.reset(charge); }

  // resonance 0..1 -> loop gain (only the 4-pole mode self-oscillates)
  static float loopGain(float res, bool fourPole) { return fourPole ? 4.25f * std::pow(res, 1.2f) : 1.75f * res; }

  float process(float x, float cutoffHz, float res, bool fourPole, float sr)
  {
    return processK(x, cutoffHz, loopGain(res, fourPole), fourPole, sr, 1);
  }
  float processK(float x, float cutoffHz, float k, bool fourPole, float sr, int ovs)
  {
    float out;
    f.process(&x, &cutoffHz, &k, fourPole, sr, ovs, &out);
    return out;
  }
};

} // namespace evo
