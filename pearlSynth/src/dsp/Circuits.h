// Component models of one Pearl Syncussion SY-1 channel (1979).
//
// Signal path of a channel (reverse engineering by Aly James, Behringer clone
// documentation, schematics):
//
//   TUNE ─┬─ anti-log amp ─ VCO 1 (CMOS 4069 triangle core) ─┐
//         │                   │ FM (modes B, E)               │
//         ├─ anti-log amp ─ VCO 2 (same, offset by a trimmer)─┼─ mode ─ VCF ─ VCA ─ OUT
//         │                                        NOISE ─────┘  logic   │     │
//   EG1 SWEEP (trigger independent) ─ pitch + filter                     │     │
//   LFO (square / tri) + S&H ─ pitch + filter                            │     │
//   TRIG ─ EG2 (dynamic: level = hit strength, decay only) ─ WIDTH ──────┘─────┘
//
//  VCO   : current-switched integrator + Schmitt comparator built with 4069
//          inverters. The bias is not ideal: the two halves of the triangle
//          differ (rise/fall time, curvature), the 4069 buffer rounds the
//          peaks asymmetrically (transistor level model of the CD4069UB).
//          The expo converters are not compensated: imperfect V/oct, bulk
//          emitter resistance and comparator delay flattening the top, Vt
//          following the temperature (the octave itself drifts).
//  VCF   : two cascaded one-pole OTA lowpass stages (transistor pairs + 4069),
//          integrator caps 2n2 / 1n and CV resistors 100k / 47k: the second
//          pole sits ~4x higher and moves 2.13x faster -> the poles spread
//          apart when the envelope opens the filter ("pole spreading", vowel
//          like). No resonance on the original. Solved like a circuit
//          simulator (trapezoidal, Newton on the whole loop, double).
//  EG2   : capacitor charged by the trigger one-shot (fast, clicky attack,
//          level = trigger strength) then discharged: exponential decay,
//          shorter when TUNE is higher. Drives the VCA (through a transistor
//          current source: soft threshold, the tail is cut, soft hits decay
//          sooner), the VCF (WIDTH) and, in mode D, the pitch. Its charging
//          current pulls the supply rail down for a few ms.
//  EG1   : the sweep, an RC discharge triggered by the one-shot, whatever the
//          hit strength, pushing the pitch up (DOWN sweep) or down (UP).
//
// Everything runs per sample at the oversampled engine rate.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "MLDSPFilters.h"
#include "MLDSPGens.h"
#include "plaits/dsp/noise/smooth_random_generator.h"
#include "stmlib/dsp/filter.h"
#include "stmlib/dsp/polyblep.h"

namespace prl
{

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;
constexpr float kRefHz = 261.625565f; // C4: TUNE at 5, keyboard C4

inline float clampf(float x, float a, float b) { return std::min(std::max(x, a), b); }

// bounded tanh (Pade approximant, as in madronalib / stmlib SoftLimit)
inline float softSat(float x)
{
  x = clampf(x, -3.f, 3.f);
  const float x2 = x * x;
  return x * (27.f + x2) / (27.f + 9.f * x2);
}

// tanh, rational approximation (13/6), |error| < 3e-7, smooth and monotone
// (evoPlugin, used inside the Newton solvers)
inline double accurateTanh(double x)
{
  const double c = 7.90531110763549805;
  x = x > c ? c : (x < -c ? -c : x);
  const double x2 = x * x;
  double p = -2.76076847742355e-16;
  p = p * x2 + 2.00018790482477e-13;
  p = p * x2 - 8.60467152213735e-11;
  p = p * x2 + 5.12229709037114e-08;
  p = p * x2 + 1.48572235717979e-05;
  p = p * x2 + 6.37261928875436e-04;
  p = p * x2 + 4.89352455891786e-03;
  double q = 1.19825839466702e-06;
  q = q * x2 + 1.18534705686654e-04;
  q = q * x2 + 2.26843463243900e-03;
  q = q * x2 + 4.89352518554385e-03;
  return x * p / q;
}

// ---------------------------------------------------------------------------
// VCA tail current. EG2 drives the current-source transistor through a
// resistor: almost nothing flows below one Vbe, then the current is linear in
// the envelope voltage. The junction law merged with the emitter resistor is
// a softplus. Consequences heard on the hardware: the end of every decay is
// cut short (the VCA closes before the envelope reaches zero), soft hits (a
// lower EG2 peak) are both quieter and shorter.
namespace vca
{
constexpr float kThreshold = 0.06f; // Vbe / EG2 voltage of a full hit
constexpr float kKnee = 0.012f;     // n Vt / EG2 voltage of a full hit
inline float raw(float e)
{
  const float z = (e - kThreshold) * (1.f / kKnee);
  return z > 16.f ? e - kThreshold : kKnee * std::log1p(std::exp(z));
}
struct Consts
{
  float zero, norm, decayLog;
  Consts()
  {
    zero = raw(0.f);
    norm = 1.f / (raw(1.f) - zero);
    // EG2 voltage where a full hit reaches -40 dB: the discharge time
    // constant is calibrated on it, so DECAY still reads the audible time
    const double target = double(zero) + 0.01 / double(norm);
    const double e40 = double(kThreshold) + double(kKnee) * std::log(std::expm1(target / double(kKnee)));
    decayLog = float(-std::log(e40));
  }
};
inline const Consts& consts()
{
  static const Consts c;
  return c;
}
// VCA gain (0..1 for a full hit) from the EG2 voltage
inline float gain(float e)
{
  const auto& c = consts();
  return std::max(0.f, (raw(e) - c.zero) * c.norm);
}
} // namespace vca

// ---------------------------------------------------------------------------
// Panel scales: hardware slider (0..10) -> physical quantity

// TUNE covers 8 octaves (+-48 semitones around C4)
inline float tuneSemis(float t) { return (t - 5.f) * 9.6f; }
// LFO 0.4 Hz .. 50 Hz
inline float lfoHz(float s) { return 0.4f * std::exp2(clampf(s, 0.f, 10.f) * 0.69658f); }
inline float lfoOctaves(float d) { const float x = clampf(d, 0.f, 10.f) / 10.f; return 2.f * x * x; }
// EG1 sweep: time constant 2.2 s (speed 0) .. 4.3 ms (speed 10)
inline float sweepTau(float s) { return 2.2f * std::exp2(-clampf(s, 0.f, 10.f) * 0.9f); }
inline float sweepOctaves(float r) { return 4.5f * std::pow(clampf(r, 0.f, 10.f) / 10.f, 1.6f); }
// EG2 discharge at C4: 6 ms .. 2.6 s to -40 dB at the output (audio taper
// pot, full hit, through the VCA threshold), as a time constant
inline float decayTime40(float d) { const float x = clampf(d, 0.f, 10.f) / 10.f; return 0.006f + 2.6f * std::pow(x, 2.4f); }
inline float decayTau(float d) { return decayTime40(d) / vca::consts().decayLog; }
// higher TUNE (or key) = shorter decay: the tune CV also feeds the discharge
constexpr float kDecayPerOctave = -0.35f; // log2 of the time per octave of tune
inline float decayTauAt(float d, float pitchOct) { return decayTau(d) * std::exp2(kDecayPerOctave * pitchOct); }
// WIDTH: EG2 -> VCF, in octaves of the first pole
inline float widthOctaves(float w) { return 5.f * std::pow(clampf(w, 0.f, 10.f) / 10.f, 1.3f); }
// S&H: random pitch range (+-), 0..2 octaves
inline float shOctaves(float pct) { return 2.f * clampf(pct, 0.f, 100.f) / 100.f; }
inline float glideSeconds(float g) { return g <= 0.05f ? 0.f : 0.003f * std::exp2(clampf(g, 0.f, 100.f) * 0.094f); }

// ---------------------------------------------------------------------------
// CD4069UB inverter used as an amplifier (VCO output buffers, VCF stage
// buffers), at transistor level: one N and one P MOSFET (square law with a
// smooth weak / strong inversion and triode / saturation transition, EKV
// style, channel length modulation), feedback resistor Rf, input resistor
// Rin, load RL, self biased at its switching point V_M (AC coupled input).
// The N and P devices are not matched (thresholds, transconductance) like in
// the real chip: V_M sits below mid supply, the open loop gain is only ~18
// and the two rails are approached with different curvatures -> asymmetric
// knee, even harmonics, a closed loop gain that sags with the level.
// Solved once (bisection on the output node, double), tabulated (value and
// slope, cubic Hermite: C1 smooth, usable inside Newton iterations).
// Normalised: non inverting, unit small-signal gain, the nearer rail at 1.
class Cmos4069
{
public:
  static const Cmos4069& get()
  {
    static const Cmos4069 t;
    return t;
  }

  // transfer and its slope; flat (rails) outside +-kRange
  double eval(double u, double* slope = nullptr) const
  {
    if (u <= -kRange || u >= kRange)
    {
      if (slope) *slope = 0.0;
      return u <= -kRange ? y[0] : y[kN];
    }
    const double p = (u + kRange) * kInvStep;
    int i = int(p);
    if (i >= kN) i = kN - 1;
    const double t = p - double(i), t2 = t * t, t3 = t2 * t;
    const double y0 = y[i], y1 = y[i + 1], m0 = d[i] * kStep, m1 = d[i + 1] * kStep;
    if (slope)
      *slope = ((6.0 * t2 - 6.0 * t) * y0 + (3.0 * t2 - 4.0 * t + 1.0) * m0 + (6.0 * t - 6.0 * t2) * y1 +
                (3.0 * t2 - 2.0 * t) * m1) * kInvStep;
    return (2.0 * t3 - 3.0 * t2 + 1.0) * y0 + (t3 - 2.0 * t2 + t) * m0 + (3.0 * t2 - 2.0 * t3) * y1 + (t3 - t2) * m1;
  }
  float value(float u) const { return float(eval(double(u))); }

  // stage biased by an offset: zero output for zero input
  float stage(float x, float bias) const { return float(eval(double(x + bias)) - eval(double(bias))); }

private:
  static constexpr int kN = 1024;
  static constexpr double kRange = 4.0, kStep = 2.0 * kRange / kN, kInvStep = 1.0 / kStep;
  double y[kN + 1]{}, d[kN + 1]{};

  struct Mos
  {
    double k, vt, lambda; // mA/V^2, V, 1/V
    static double sp(double v)
    {
      constexpr double phi = 0.07; // 2 n Ut: width of the weak inversion corner
      return v > 30.0 * phi ? v : phi * std::log1p(std::exp(v / phi));
    }
    // drain current (mA): forward minus reverse inversion charge
    double id(double vgs, double vds) const
    {
      const double f = sp(vgs - vt), r = sp(vgs - vt - vds);
      return 0.5 * k * (f * f - r * r) * (1.0 + lambda * vds);
    }
  };

  template <class F> static double bisect(F f, double lo, double hi)
  {
    for (int i = 0; i < 56; ++i)
    {
      const double m = 0.5 * (lo + hi);
      (f(m) > 0.0 ? lo : hi) = m;
    }
    return 0.5 * (lo + hi);
  }

  Cmos4069()
  {
    constexpr double vdd = 9.0;
    const Mos n{1.0, 1.6, 0.04}, p{0.75, 1.9, 0.06};
    constexpr double rf = 330.0, rin = 150.0, rl = 47.0; // kOhm
    auto in = [&](double vi, double vo) { return n.id(vi, vo); };
    auto ip = [&](double vi, double vo) { return p.id(vdd - vi, vdd - vo); };
    // switching point: input tied to output through Rf, no DC load
    const double vm = bisect([&](double v) { return ip(v, v) - in(v, v); }, 0.0, vdd);
    // output for an input swing x around V_M (KCL at the output node, the
    // input node is the Rin / Rf divider: CMOS gates draw no current)
    auto vout = [&](double x) {
      const double vs = vm + x;
      return bisect(
        [&](double vo) {
          const double vi = (vs * rf + vo * rin) / (rf + rin);
          return ip(vi, vo) - in(vi, vo) - (vo - vi) / rf - (vo - vm) / rl;
        },
        0.0, vdd);
    };
    const double h = 1e-4;
    const double g0 = (vout(h) - vout(-h)) / (2.0 * h); // < 0: inverting
    const double xk = std::min(vm, vdd - vm) / std::abs(g0);
    for (int i = 0; i <= kN; ++i)
      y[i] = (vout((-kRange + double(i) * kStep) * xk) - vm) / (g0 * xk);
    for (int i = 0; i <= kN; ++i)
    {
      const int a = std::max(i - 1, 0), b = std::min(i + 1, kN);
      d[i] = (y[b] - y[a]) / (double(b - a) * kStep);
    }
  }
};

// ---------------------------------------------------------------------------
// Anti-log amplifier + comparator delay of one VCO.
//  - scale error: the expo pair is not trimmed, the octave is not exactly an
//    octave (the two VCOs differ, the FM ratio moves with the pitch),
//  - temperature: the scale is Vt = kT/q, the octave widens / narrows as the
//    junction warms up (no tempco resistor): drift grows away from C4,
//  - bulk emitter resistance: Ic re eats into Vbe, the current (pitch) is
//    compressed at the top: Ic = Is exp((Vin - Ic re) / Vt), solved exactly
//    (Lambert W). Also squashes the upward swings of the exponential FM,
//  - comparator / CMOS switching delay: adds a constant time to each half
//    period, the top of the range goes flat,
//  - offset drift: added by the voice.
struct ExpoConverter
{
  float scaleErr = 0.f;    // fraction of an octave per octave
  float tempScale = 1.f;   // T0 / T
  float rho = 0.f;         // Ic re / Vt per Hz of output
  float switchDelay = 0.f; // seconds per half period

  // cv in octaves from C4 -> Hz
  float hz(float cvOct) const
  {
    float f = kRefHz * std::exp2(cvOct * (1.f + scaleErr) * tempScale);
    if (rho > 0.f)
    {
      // f = f0 exp(-rho f)  <=>  w exp(w) = rho f0, w = rho f
      const float x = std::min(rho * f, 4.f);
      float w = x / (1.f + x);
      const float ew = std::exp(w);
      w -= (w * ew - x) / (ew * (1.f + w));
      f = w / rho;
    }
    return f / (1.f + 2.f * switchDelay * f);
  }
};

// ---------------------------------------------------------------------------
// VCO core: a capacitor charged / discharged by a switched current, the
// comparator flips the current at +-1. Integrated exactly (exponential
// segments for the CMOS curvature), corners band-limited with polyBLAMP
// (stmlib). Output is one sample late, like the Plaits oscillators.
//
// riseFrac : fraction of the period spent rising (0.5 = symmetric)
// curvUp/Dn: curvature of the halves (current falling as the cap charges)
// riseMul  : the rising half runs riseMul times faster (mode E pseudo saw)
struct TriCore
{
  float v = 0.f;
  int dir = 1;
  float nextOut = 0.f;

  void reset(float level = 0.f)
  {
    v = level;
    dir = 1;
  }

  // traversal-time compensation of a curved half: rising from -1 to 1 with
  // dv/dt = A (1 - C v) takes ln((1+C)/(1-C)) / (A C) instead of 2 / A
  static float curveComp(float c) { return c < 1e-4f ? 1.f : std::log((1.f + c) / (1.f - c)) / (2.f * c); }

  // u = dir * v rises from -1 to +1 with du/dt = A (1 - C u)
  static float advance(float u, float A, float C, float t)
  {
    if (C < 1e-4f) return u + A * t;
    const float k = 1.f / C;
    return k - (k - u) * std::exp(-A * C * t);
  }
  static float timeToTop(float u, float A, float C)
  {
    if (C < 1e-4f) return (1.f - u) / A;
    const float k = 1.f / C;
    return std::log((k - u) / (k - 1.f)) / (A * C);
  }

  // fn: frequency / sample rate
  float process(float fn, float riseFrac, float curvUp, float curvDn, float riseMul)
  {
    fn = clampf(fn, 1e-7f, 0.23f);
    const float aUp = 2.f * fn / riseFrac * curveComp(curvUp) * riseMul;
    const float aDn = 2.f * fn / (1.f - riseFrac) * curveComp(curvDn);
    float corrThis = 0.f, corrNext = 0.f;
    float rem = 1.f;
    for (int guard = 0; guard < 24; ++guard)
    {
      const float A = dir > 0 ? aUp : aDn;
      const float C = dir > 0 ? curvUp : curvDn;
      const float u = float(dir) * v;
      const float uEnd = advance(u, A, C, rem);
      if (uEnd < 1.f)
      {
        v = float(dir) * uEnd;
        break;
      }
      // corner inside this sample: the slope jumps, add the polyBLAMP residual
      const float tHit = std::min(timeToTop(u, A, C), rem);
      rem -= tHit;
      const int nd = -dir;
      const float A2 = nd > 0 ? aUp : aDn;
      const float C2 = nd > 0 ? curvUp : curvDn;
      const float before = float(dir) * A * (1.f - C);
      const float after = float(nd) * A2 * (1.f + C2);
      const float delta = after - before;
      corrThis += delta * stmlib::ThisIntegratedBlepSample(rem);
      corrNext += delta * stmlib::NextIntegratedBlepSample(rem);
      v = float(dir);
      dir = nd;
    }
    const float out = nextOut + corrThis;
    nextOut = v + corrNext;
    return out;
  }
};

// ---------------------------------------------------------------------------
// The pole-spreading VCF: two cascaded OTA one-pole lowpass stages.
//  stage i: C dS/dt = gm Vs tanh((in - S) / Vs)   (transistor pair)
//  then a 4069 inverter buffers the cap voltage (Cmos4069, asymmetric).
// Optional global feedback (the "resonance" mod, absent on the original).
//
// Solved like a circuit simulator, as the evoPlugin filters: trapezoidal
// integration with the cutoffs prewarped, and the implicit non-linear
// equations of the whole loop (both stages, both buffers, the feedback)
// solved by Newton iterations at every sample, in double, with no unit delay
// anywhere. The poles stay where the circuit puts them up to the top of the
// range, at any engine rate.
struct PoleSpreadVcf
{
  // the 4069 buffers clip around 2x the nominal signal level
  static constexpr double kBufHeadroom = 2.2;
  static constexpr int kMaxIterations = 8;
  static constexpr double kTolerance = 1e-8;
  double s1 = 0.0, s2 = 0.0;          // trapezoidal integrator states
  double c1 = 0.0, c2 = 0.0, u = 0.0; // last solution: cap voltages, loop input
  double c1p = 0.0, c2p = 0.0, up = 0.0;
  long long iterations = 0, samples = 0; // statistics (tests)

  void reset() { s1 = s2 = c1 = c2 = u = c1p = c2p = up = 0.0; }

  // f1, f2 in Hz, k feedback, vs OTA linear range, bias 4069 asymmetry
  float process(float x, float f1, float f2, float k, float vs, float bias, float sr)
  {
    const Cmos4069& inv = Cmos4069::get();
    const double fs = double(sr), top = 0.45 * fs;
    const double g1 = std::tan(3.14159265358979323846 * std::min(double(f1), top) / fs);
    const double g2 = std::tan(3.14159265358979323846 * std::min(double(f2), top) / fs);
    const double V = double(vs), iV = 1.0 / V, H = kBufHeadroom, iH = 1.0 / H, b = double(bias);
    const double bz = inv.eval(b);
    auto buffer = [&](double v, double& slope) { return H * (inv.eval(v * iH + b, &slope) - bz); };
    const double kk = double(k), xx = double(x);

    // Newton starting point: linear prediction from the last two samples
    double e1 = 2.0 * c1 - c1p, e2 = 2.0 * c2 - c2p, eu = kk > 0.0 ? 2.0 * u - up : xx;
    for (int it = 0; it < kMaxIterations; ++it)
    {
      // every non-linearity replaced by its tangent at the estimate, the
      // loop is then linear in the input u and solved exactly
      const double z1 = eu - e1, t1 = accurateTanh(z1 * iV), d1 = 1.0 - t1 * t1, k1 = V * t1 - d1 * z1;
      const double den1 = 1.0 / (1.0 + g1 * d1);
      const double P1 = (s1 + g1 * k1) * den1, Q1 = g1 * d1 * den1; // C1 = P1 + Q1 u
      double db1;
      const double b1 = buffer(e1, db1);
      const double Pw = b1 - db1 * e1 + db1 * P1, Qw = db1 * Q1; // buffer 1 output
      const double z2 = b1 - e2, t2 = accurateTanh(z2 * iV), d2 = 1.0 - t2 * t2, k2 = V * t2 - d2 * z2;
      const double den2 = 1.0 / (1.0 + g2 * d2);
      const double P2 = (s2 + g2 * (k2 + d2 * Pw)) * den2, Q2 = g2 * d2 * Qw * den2; // C2 = P2 + Q2 u
      double nu = xx;
      if (kk > 0.0)
      {
        double db2;
        const double b2 = buffer(e2, db2);
        const double Po = b2 - db2 * e2 + db2 * P2, Qo = db2 * Q2;
        const double tf = accurateTanh(b2), df = 1.0 - tf * tf, kf = tf - df * b2;
        nu = (xx - kk * (kf + df * Po)) / (1.0 + kk * df * Qo);
      }
      const double n1 = P1 + Q1 * nu, n2 = P2 + Q2 * nu;
      const double err = std::abs(nu - eu) + std::abs(n1 - e1) + std::abs(n2 - e2);
      eu = nu;
      e1 = n1;
      e2 = n2;
      ++iterations;
      if (err < kTolerance) break;
    }
    if (!std::isfinite(e2) || !std::isfinite(e1)) // never expected: start again from rest
    {
      reset();
      return 0.f;
    }
    s1 = 2.0 * e1 - s1;
    s2 = 2.0 * e2 - s2;
    c1p = c1;
    c1 = e1;
    c2p = c2;
    c2 = e2;
    up = u;
    u = eu;
    ++samples;
    double slope;
    return float(buffer(e2, slope));
  }

  // magnitude response for the editor (linear model)
  static float magnitude(float hz, float f1, float f2, float k)
  {
    // H = 1 / ((1 + j w/w1)(1 + j w/w2) + k)
    const float a = hz / f1, b = hz / f2;
    const float re = 1.f - a * b + k, im = a + b;
    return 1.f / std::sqrt(re * re + im * im);
  }
};

// ---------------------------------------------------------------------------
// EG2, the dynamic envelope. The trigger one-shot charges the capacitor
// toward the hit level through a small resistor (fast, clicky attack), then
// the cap discharges through the DECAY pot. Gate mode (keyboard): the charge
// lasts as long as the key is held.
struct DynamicEnvelope
{
  static constexpr float kPulse = 0.0015f;  // one-shot length, s
  static constexpr float kAttackTau = 0.00025f;
  float level = 0.f, peak = 1.f, pulseLeft = 0.f;
  bool gate = false;

  void trigger(float hitLevel)
  {
    peak = hitLevel;
    pulseLeft = kPulse;
  }
  void reset() { level = pulseLeft = 0.f; gate = false; }
  bool charging() const { return pulseLeft > 0.f || gate; }

  // aCoef / dCoef: per-sample exp(-dt / tau)
  float process(float dt, float aCoef, float dCoef)
  {
    if (charging())
    {
      level = peak + (level - peak) * aCoef;
      pulseLeft -= dt;
    }
    else
      level *= dCoef;
    if (level < 1e-7f) level = 0.f;
    return level;
  }
};

// EG1, the sweep: same one-shot, full level whatever the hit strength.
struct SweepEnvelope
{
  static constexpr float kAttackTau = 0.0002f;
  float level = 0.f, pulseLeft = 0.f;

  void trigger() { pulseLeft = DynamicEnvelope::kPulse; }
  void reset() { level = pulseLeft = 0.f; }
  float process(float dt, float aCoef, float dCoef)
  {
    if (pulseLeft > 0.f)
    {
      level = 1.f + (level - 1.f) * aCoef;
      pulseLeft -= dt;
    }
    else
      level *= dCoef;
    if (level < 1e-7f) level = 0.f;
    return level;
  }
};

// ---------------------------------------------------------------------------
// LFO: CMOS integrator + Schmitt trigger again (triangle slightly lopsided),
// square from the comparator. The S&H is clocked by it (still running when
// the LFO wave is switched off) and samples the noise generator.
struct Lfo
{
  float phase = 0.f;
  float held = 0.f;
  bool wrapped = false;

  void restart() { phase = 0.f; }
  float process(float hz, float dt, int wave)
  {
    phase += hz * dt;
    wrapped = phase >= 1.f;
    if (wrapped) phase -= std::floor(phase);
    if (wave == 0) return phase < 0.5f ? 1.f : -1.f; // square
    if (wave == 2)
    {
      constexpr float kRise = 0.47f; // lopsided CMOS triangle
      return phase < kRise ? -1.f + 2.f * phase / kRise : 1.f - 2.f * (phase - kRise) / (1.f - kRise);
    }
    return 0.f;
  }
};

// ---------------------------------------------------------------------------
// Noise generator: transistor junction noise, AC coupled and band limited.
// "Soft": a lot of the low end is filtered out (madronalib noise + SVFs).
struct NoiseSource
{
  ml::NoiseGen<float> gen;
  ml::Hipass<float> hp;
  ml::Lopass<float> lp;
  ml::Hipass<float>::Coeffs hpc{};
  ml::Lopass<float>::Coeffs lpc{};
  float last = 0.f;

  void prepare(float sr, uint32_t seed)
  {
    gen.setSeed(seed);
    hpc = ml::Hipass<float>::makeCoeffs({380.f / sr, 1.1f});
    lpc = ml::Lopass<float>::makeCoeffs({std::min(11000.f, 0.45f * sr) / sr, 1.2f});
    hp.clear();
    lp.clear();
  }
  float process()
  {
    last = gen.nextFrame();
    return lp.nextFrame(hp.nextFrame(last, hpc), lpc);
  }
};

// ---------------------------------------------------------------------------
// Thermal drift of the uncompensated expo converters: Plaits smooth random
// generators. One shared room temperature (moves the scale of both VCOs and
// the reference), the junction temperature of each expo pair, the offset
// drift of each pair, the filter; plus a small random offset on every hit
// (the hardware never plays the same twice).
struct Drift
{
  plaits::SmoothRandomGenerator room, junction[2], osc[2], filt;
  float hit[2]{};

  void init()
  {
    room.Init();
    filt.Init();
    for (auto& o : osc) o.Init();
    for (auto& j : junction) j.Init();
  }
};

// ---------------------------------------------------------------------------
// Supply sag: the EG2 one-shot charges its capacitor with a current spike
// drawn from the 9 V rail, the rail dips for a couple of ms. The CMOS Schmitt
// thresholds follow the rail while the expo current does not: the VCOs run a
// few cents sharp during the attack (a tiny chirp in every hit).
struct SupplySag
{
  float level = 0.f;
  void reset() { level = 0.f; }
  // charge: EG2 charging current, 1 = full hit from rest. coef: rail RC
  float process(float charge, float coef)
  {
    level += coef * (charge - level);
    return level;
  }
};

// ---------------------------------------------------------------------------
// One-pole RC on a control voltage (stmlib).
struct CvLag
{
  stmlib::OnePole f;
  void init(float hz, float sr)
  {
    f.Init();
    f.set_f<stmlib::FREQUENCY_ACCURATE>(clampf(hz / sr, 1e-6f, 0.45f));
  }
  void set(float hz, float sr) { f.set_f<stmlib::FREQUENCY_ACCURATE>(clampf(hz / sr, 1e-6f, 0.45f)); }
  float process(float x) { return f.Process<stmlib::FILTER_MODE_LOW_PASS>(x); }
};

} // namespace prl
