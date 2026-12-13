// Building blocks of the snare voice.
//
// A snare drum, and the drum machine circuits that imitate one:
//
//   STICK ──┬── batter head (HEAD model) ───────────┬── body ──┐
//   (contact│      │ air coupling                    │          │
//    pulse) │      v                                 │          ├─ drive ─ VCA ─ DIST ─ level ─ pan
//           ├── resonant head ── wires rattle ───────┼─ snares ─┤   (MDM1 aftertouch
//           ├── shell, hoop (RIM)                    │          │    gate, choke)
//           └── contact click (SNAP) ────────────────┴──────────┘
//
// HEAD models (the six snares engines of the MDM1, studio/modules/drums.scd):
//   808   two bridged-T resonators (transistor stage: the pitch rises with
//         the swing, the "pew" of the 808 snare)          drum808Snare
//   909   two triangle VCOs, rounded by a shaper, pitch envelope
//                                                         drum909Snare
//   MI    five modal resonators at the ratios of the Plaits analog snare
//                                                         drumSnare / MiPlaits
//   MODAL a membrane: the six first Bessel modes, each one split in two by
//         the coupling with the resonant head, struck at a radius (the mode
//         weights are the Bessel functions there), stiffness  drumModoSnare
//   FM    two-operator FM with a decaying index (MachineDrum EFM SD)
//                                                         drumMdEfmSd
//   RING  two resonators, one ring modulating the other (SH-4d snare)
//                                                         drumSh4dSnare
// SNARES models:
//   NOISE  white noise, band-pass, its own envelope (the TR snares)
//   WIRES  the resonant head (3 modes) is driven by the stick through the air
//          column and by the batter head; the wires only rattle while its
//          displacement exceeds a threshold set by their tension, so soft hits
//          barely buzz and the buzz is chopped at the head frequency
//                                                         drumModoSnare
//   SPRING noise through six short delay lines modulated by noise
//                                                         drumSnareDelay
//
// Everything runs per sample at the oversampled engine rate, in 64-bit
// floating point (snr::real, Real.h).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Real.h"

namespace snr
{

constexpr real kPi = 3.14159265358979;
constexpr real kTwoPi = 6.28318530717959;
constexpr int kRefNote = 60; // the voice sounds at TUNE on this key (MDM1: snares on C3 = 60)

inline real clip(real x, real a, real b) { return std::min(std::max(x, a), b); }

// bounded tanh (Pade approximant, as in madronalib / stmlib SoftLimit)
inline real softSat(real x)
{
  x = clip(x, -3.0, 3.0);
  const real x2 = x * x;
  return x * (27.0 + x2) / (27.0 + 9.0 * x2);
}

// ---------------------------------------------------------------------------
// Panel scales: slider (0..10) or percent -> physical quantity

// TUNE: body fundamental at the reference key, 80 .. 640 Hz (3 octaves)
inline real tuneHz(real t) { return 80.0 * std::exp2(0.3 * clip(t, 0.0, 10.0)); }
// DECAY: body, time to -40 dB at full hit, 25 ms .. 2 s
inline real decayTime40(real d) { const real x = clip(d, 0.0, 10.0) / 10.0; return 0.025 + 1.975 * std::pow(x, 2.2); }
// WIRE DECAY: snares, time to -40 dB, 20 ms .. 1.2 s
inline real wireTime40(real d) { const real x = clip(d, 0.0, 10.0) / 10.0; return 0.02 + 1.18 * x * x; }
constexpr real kLn100 = 4.60517; // -40 dB in time constants
// BEND: the head is stretched by the hit and relaxes: semitones at the hit
inline real bendSemis(real b) { const real x = clip(b, 0.0, 10.0) / 10.0; return 24.0 * x * x; }
// BEND TIME: time constant of the relaxation, 1.5 ms .. 270 ms
inline real bendTau(real t) { return 0.0015 * std::exp2(0.75 * clip(t, 0.0, 10.0)); }
// STICK: contact time, 6 ms (brush / soft mallet) .. 0.21 ms (wood tip)
inline real stickWidth(real s) { return 0.006 * std::pow(0.035, clip(s, 0.0, 10.0) / 10.0); }
// resonant head tuning, ratio to the batter head fundamental
inline real resoRatio(real pct) { return 1.0 + 0.7 * clip(pct, 0.0, 100.0) / 100.0; }
// aftertouch: duration of the hit before the pressure takes over, 1 ms .. 2 s
inline real touchSeconds(real x) { return 0.001 * std::pow(2000.0, clip(x, 0.0, 100.0) / 100.0); }
// gate mode release, 5 ms .. 1 s
inline real releaseSeconds(real x) { return 0.005 * std::pow(200.0, clip(x, 0.0, 100.0) / 100.0); }
// flam: grace note ahead of the hit, off / 4 .. 60 ms
inline real flamSeconds(real x) { return x < 0.5 ? 0.0 : 0.004 + 0.056 * clip(x, 0.0, 100.0) / 100.0; }
// Haas of the MDM1 strip: delay of the right side 1 .. 40 ms, crossover
// 80 Hz .. 8 kHz (the kickSynth ranges, exponential travel)
inline real haasSeconds(real x) { return 0.001 * std::pow(40.0, clip(x, 0.0, 100.0) / 100.0); }
inline real haasHz(real x) { return 80.0 * std::pow(100.0, clip(x, 0.0, 100.0) / 100.0); }
// faders that set a level: 0..10 -> 0..2 (squared, like the Pearl output)
inline real faderGain(real f) { const real x = clip(f, 0.0, 10.0) / 10.0; return 2.0 * x * x; }

// ---------------------------------------------------------------------------
// The head and snares models, for the editor and the docs
struct HeadSpec
{
  const char* name;
  const char* hint;   // what it is
  const char* color;  // what COLOR does
  const char* tension;// what TENSION does
};
inline const HeadSpec& headSpec(int m)
{
  static const HeadSpec k[6] = {
    {"808", "two bridged-T resonators, the pitch rises with the swing", "low / high resonator", "interval"},
    {"909", "two triangle VCOs, rounded by a shaper", "VCO 2 level, shaper", "VCO 2 interval"},
    {"MI", "five modal resonators, Plaits analog snare ratios", "high modes", "stretch"},
    {"MODAL", "membrane: Bessel modes split by the resonant head", "strike position", "stiffness"},
    {"FM", "two-operator FM, decaying index (EFM SD)", "FM index", "ratio"},
    {"RING", "two resonators ring modulated (SH-4d)", "ring amount", "ring interval"},
  };
  return k[std::clamp(m, 0, 5)];
}
inline const HeadSpec& wireSpec(int m)
{
  static const HeadSpec k[3] = {
    {"NOISE", "white noise, band pass, own envelope (TR)", "centre", "bandwidth"},
    {"WIRES", "steel wires rattling on the resonant head", "brightness", "tension, threshold"},
    {"SPRING", "noise through modulated short delays", "high pass", "modulation rate"},
  };
  return k[std::clamp(m, 0, 2)];
}

// ---------------------------------------------------------------------------
// Random numbers: LCG, uniform -1..1 (white noise, per-hit spread)
struct Rng
{
  uint32_t s = 0x12345u;
  real next()
  {
    s = s * 1664525u + 1013904223u;
    return real(int32_t(s)) * real(1.0 / 2147483648.0);
  }
  real unit() { return 0.5 + 0.5 * next(); } // 0..1
};

// Slow random wander, cosine interpolated between random targets (thermal
// drift of the analog circuits)
struct SmoothRandom
{
  real phase = 1.0, from = 0.0, to = 0.0;
  real render(real rate, Rng& rng)
  {
    phase += rate;
    if (phase >= 1.0)
    {
      phase -= std::floor(phase);
      from = to;
      to = rng.next();
    }
    return from + (to - from) * (0.5 - 0.5 * std::cos(kPi * phase));
  }
};

// ---------------------------------------------------------------------------
// Modal resonator, complex one-pole ("phasor") form:
//   z[n] = r e^{jw} z[n-1] + x[n],  output Im z
// An input of area 1 rings as a decaying sine of amplitude 1 whatever the
// frequency (the stick spectrum alone decides how much each mode gets).
// Changing w rotates the state without touching its magnitude: pitch bends
// are glitch free. |z| is the amplitude of the mode (used by the editor, the
// 808 non-linearity, the wires threshold, the ring modulator).
struct Mode
{
  real re = 0.0, im = 0.0;
  real cr = 1.0, ci = 0.0;

  void set(real hz, real tau, real sr)
  {
    const real w = kTwoPi * clip(hz, 1.0, 0.45 * sr) / sr;
    const real r = std::exp(-1.0 / (std::max(tau, real(1e-4)) * sr));
    cr = r * std::cos(w);
    ci = r * std::sin(w);
  }
  real process(real x)
  {
    const real nr = cr * re - ci * im + x;
    im = ci * re + cr * im;
    re = nr;
    return im;
  }
  real mag2() const { return re * re + im * im; }
  void reset() { re = im = 0.0; }
};

// ---------------------------------------------------------------------------
// State variable filter (Simper / Zavalishin TPT), noise colouring
struct Svf
{
  real ic1 = 0.0, ic2 = 0.0;
  real a1 = 1.0, a2 = 0.0, a3 = 0.0, k = 1.0;
  real lp = 0.0, bp = 0.0, hp = 0.0;

  void set(real hz, real q, real sr)
  {
    const real g = std::tan(kPi * clip(hz, 5.0, 0.45 * sr) / sr);
    k = 1.0 / std::max(q, real(0.05));
    a1 = 1.0 / (1.0 + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
  }
  void process(real v0)
  {
    const real v3 = v0 - ic2;
    const real v1 = a1 * ic1 + a2 * v3;
    const real v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0 * v1 - ic1;
    ic2 = 2.0 * v2 - ic2;
    lp = v2;
    bp = v1;
    hp = v0 - k * v1 - v2;
  }
  void reset() { ic1 = ic2 = lp = bp = hp = 0.0; }
};

// one-pole lowpass / DC blocker
struct OnePole
{
  real y = 0.0, a = 1.0;
  void set(real hz, real sr) { a = 1.0 - std::exp(-kTwoPi * hz / sr); }
  real process(real x) { return y += a * (x - y); }
  void reset() { y = 0.0; }
};
struct DcBlocker
{
  real x1 = 0.0, y1 = 0.0, r = 0.999;
  void set(real hz, real sr) { r = 1.0 - kTwoPi * hz / sr; }
  real process(real x)
  {
    const real y = x - x1 + r * y1;
    x1 = x;
    y1 = y;
    return y;
  }
  void reset() { x1 = y1 = 0.0; }
};

// ---------------------------------------------------------------------------
// Integrated BLEP (polyBLAMP) residuals of a slope change at fractional time
// t inside the sample, for this sample and the next one (the polynomials of
// stmlib/dsp/polyblep.h, in the engine's precision)
inline real nextIntegratedBlep(real t)
{
  const real t1 = real(0.5) * t;
  const real t2 = t1 * t1;
  const real t4 = t2 * t2;
  return real(0.1875) - t1 + real(1.5) * t2 - t4;
}
inline real thisIntegratedBlep(real t) { return nextIntegratedBlep(real(1) - t); }

// Band-limited triangle core of the 909 VCOs (from pearlSynth: integrator +
// comparator, corners band-limited with polyBLAMP). Output is one sample
// late, like the Plaits oscillators.
struct TriCore
{
  real v = 0.0;
  int dir = 1;
  real nextOut = 0.0;

  void reset(real level = 0.0)
  {
    v = level;
    dir = 1;
    nextOut = level;
  }

  // fn: frequency / sample rate
  real process(real fn)
  {
    fn = clip(fn, 1e-7, 0.23);
    const real A = 4.0 * fn; // slope, both halves
    real corrThis = 0.0, corrNext = 0.0;
    real rem = 1.0;
    for (int guard = 0; guard < 8; ++guard)
    {
      const real u = real(dir) * v;
      const real uEnd = u + A * rem;
      if (uEnd < 1.0)
      {
        v = real(dir) * uEnd;
        break;
      }
      const real tHit = std::min(real((1.0 - u) / A), rem);
      rem -= tHit;
      const real delta = -2.0 * real(dir) * A; // slope jump at the corner
      corrThis += delta * thisIntegratedBlep(rem);
      corrNext += delta * nextIntegratedBlep(rem);
      v = real(dir);
      dir = -dir;
    }
    const real out = nextOut + corrThis;
    nextOut = v + corrNext;
    return out;
  }
};

// ---------------------------------------------------------------------------
// Bessel functions of the first kind J0..J5 (power series, x < 10): the shape
// of the membrane modes, to weight them by the strike radius.
inline double besselJ(int m, double x)
{
  double term = 1.0;
  for (int i = 1; i <= m; ++i) term *= (x * 0.5) / double(i);
  double sum = term;
  const double q = -(x * 0.5) * (x * 0.5);
  for (int k = 1; k < 30; ++k)
  {
    term *= q / (double(k) * double(k + m));
    sum += term;
    if (std::abs(term) < 1e-12) break;
  }
  return sum;
}

// The ten first modes of an ideal membrane: (m, n), zero j_mn of J_m.
// Above them the head modes are too dense to tell apart: the "crack" band.
struct MembraneMode
{
  int m;
  double zero;
};
constexpr int kMembraneModes = 10;
constexpr MembraneMode kMembrane[kMembraneModes] = {{0, 2.404826}, {1, 3.831706}, {2, 5.135622}, {0, 5.520078},
                                                    {3, 6.380162}, {1, 7.015587}, {4, 7.588342}, {2, 8.417244},
                                                    {0, 8.653728}, {5, 8.771484}};

// ---------------------------------------------------------------------------
// Short delay line with linear interpolation (SPRING snares)
template <int N>
struct DelayLine
{
  real buf[N]{};
  int w = 0;
  void reset()
  {
    std::fill(buf, buf + N, 0.0);
    w = 0;
  }
  void push(real x)
  {
    buf[w] = x;
    w = (w + 1) & (N - 1);
  }
  // d: delay in samples (>= 1)
  real read(real d) const
  {
    d = clip(d, 1.0, real(N - 2));
    const int i = int(d);
    const real f = d - real(i);
    const real a = buf[(w - 1 - i) & (N - 1)], b = buf[(w - 2 - i) & (N - 1)];
    return a + f * (b - a);
  }
};

} // namespace snr
