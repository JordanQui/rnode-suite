// Buchla 259a oscillator cores (drawings B2590-1A "Modulation Oscillator" and
// B2590-2A "Principle Oscillator", rev 11/78).
//
// Topology (both oscillators): an exponential converter (matched pair AD811,
// Q81 tempco resistor) produces a current I; a switched pair (2N3565 Q7/Q8)
// steers it either straight into the integrator or through the AD821 current
// mirror, so the integrator capacitor (C20 4700 pF polycarbonate in the PO)
// ramps at +I/C or -I'/C; an LM311 comparator (IC22) flips the steering when
// the ramp reaches its threshold. Triangle = integrator output, square =
// comparator output, sine = triangle through a JFET shaper (Q9 2N4339).
//
// Modelled here, per sample, exactly in continuous time:
//   - piecewise-linear ramps between events, event times solved analytically,
//   - comparator propagation delay (LM311: 200 ns typ.): the ramp overshoots the
//     threshold, the period grows by 4*td -> frequency compression at the top,
//   - up/down slope mismatch (current mirror, trimmed by R135 "symmetry"),
//   - phase-lock input: injected into the comparator threshold (see docs/03),
//   - band-limiting: polyBLAMP on triangle corners, polyBLEP on square edges,
//     placed at the exact fractional event time (one sample of latency).
// Behavioural (no reliable schematic values, see docs/03): triangle peak
// (2.5 V), square level (+-4.29 V marked on B2590-2A), the JFET sine shaper
// curve, the MO sawtooth.
#pragma once

#include "Components.h"

namespace boucla
{

// two-point polynomial residuals, d = fraction of the sample *after* the event
// (Esqueda et al. DAFx-17 table 2 / Valimaki polyBLEP)
struct PolyBL
{
  // step of height 1 at time t0 inside (n-1, n]; d = (n - t0)/T in [0,1)
  static void blep(double d, double& before, double& after)
  {
    // residual of the band-limited step minus the naive step
    before = d * d / 2.0;                 // applied to sample n-1 (naive: old level)
    after = -(1.0 - d) * (1.0 - d) / 2.0; // applied to sample n (naive: new level)
  }
  // ramp of unit slope (per sample) starting at t0; d as above
  static void blamp(double d, double& before, double& after)
  {
    const double e = 1.0 - d;
    before = d * d * d / 6.0; // integral of the polyBLEP residual
    after = e * e * e / 6.0;
  }
};

struct TriangleCoreParams
{
  double vth = 2.5;        // comparator threshold = triangle peak at low frequency
  double td = 200e-9;      // LM311 response time (datasheet, 5 mV overdrive)
  double mismatch = 0.0;   // down slope = up slope * (1 + mismatch)
  double square = 4.29;    // square level (V)
};

class TriangleCore
{
public:
  TriangleCoreParams P;

  void reset(double phase01 = 0.0)
  {
    const double ph = std::clamp(phase01, 0.0, 0.999999);
    if (ph < 0.5)
    {
      v = -P.vth + 4.0 * P.vth * ph;
      dir = 1;
    }
    else
    {
      v = P.vth - 4.0 * P.vth * (ph - 0.5);
      dir = -1;
    }
    pending = -1.0;
    prevTri = v;
    prevSq = dir > 0 ? P.square : -P.square;
    cyc = 0;
  }

  // Advance one sample. f: the frequency the expo current asks for (the core
  // would run exactly at f with td = 0). lock: voltage injected into the
  // comparator threshold (phase lock). Outputs the band-limited triangle and
  // square of the previous sample (one sample of latency).
  void step(double f, double dt, double lock, double& outTri, double& outSq)
  {
    f = std::max(f, 1e-3);
    const double sUp = 4.0 * P.vth * f; // V/s
    const double sDn = sUp * (1.0 + P.mismatch);
    double corrTri = 0.0, corrSq = 0.0; // corrections for the current sample
    double t = 0.0;
    int guard = 0;
    while (t < dt && guard++ < 64)
    {
      const double s = dir > 0 ? sUp : sDn;
      const double rem = dt - t;
      if (pending < 0.0)
      {
        const double th = dir > 0 ? (P.vth + lock) : (-P.vth + lock);
        const double dist = dir > 0 ? th - v : v - th;
        if (dist <= 0.0)
        {
          pending = P.td;
          continue;
        }
        const double tc = dist / s;
        if (tc >= rem)
        {
          v += dir * s * rem;
          t = dt;
          break;
        }
        v += dir * s * tc; // comparator input crosses the threshold
        t += tc;
        pending = P.td;
        continue;
      }
      if (pending >= rem)
      {
        v += dir * s * rem;
        pending -= rem;
        t = dt;
        break;
      }
      // steering switches inside this sample
      v += dir * s * pending;
      t += pending;
      pending = -1.0;
      const double sNew = dir > 0 ? sDn : sUp;
      const double d = (dt - t) / dt; // distance of the current sample after the event
      double b0, b1;
      PolyBL::blamp(d, b0, b1);
      const double dslope = -dir * (s + sNew) * dt; // V per sample
      prevTri += dslope * b0;
      corrTri += dslope * b1;
      const double h = (dir > 0 ? -2.0 : 2.0) * P.square;
      PolyBL::blep(d, b0, b1);
      prevSq += h * b0;
      corrSq += h * b1;
      dir = -dir;
      if (dir > 0) ++cyc;
    }
    outTri = prevTri;
    outSq = prevSq;
    prevTri = v + corrTri;
    prevSq = (dir > 0 ? P.square : -P.square) + corrSq;
  }

  int direction() const { return dir; }
  double value() const { return v; }
  long cycles() const { return cyc; }

private:
  double v = 0.0;
  int dir = 1;
  double pending = -1.0;
  double prevTri = 0.0, prevSq = 0.0;
  long cyc = 0;
};

// Exponential converter of the 259: 1.2 V/octave (R5A/R109A 82k, documented
// calibration), tempco-compensated. `offsetHz`: frequency at 0 V.
struct ExpoConverter
{
  double voltsPerOct = 1.2;
  double scaleError = 0.0; // relative V/oct error left after calibration
  double hz(double cvVolts, double baseHz) const
  {
    return baseHz * std::exp2(cvVolts / (voltsPerOct * (1.0 + scaleError)));
  }
};

// JFET triangle-to-sine shaper (behavioural): odd soft saturation calibrated
// so a full-scale triangle gives a sine-like shape; the real circuit (Q9
// 2N4339 "selected", R146-R151, IC20B) could not be fully read on the scan.
inline double jfetSine(double tri, double vth)
{
  const double k = 1.55;
  const double x = tri / vth;
  return std::tanh(k * x) / std::tanh(k);
}

} // namespace boucla
