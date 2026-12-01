// Component models of the DSI Evolver signal path.
//
//  analog : Osc1/Osc2 (Plaits VariableShapeOscillator, band-limited, hard sync)
//           lowpass   (OTA cascade 2/4 pole, tanh stages, zero delay feedback
//                      + Newton solver, 2x oversampled on top of the engine)
//           VCA       (instant, clicky attack as heard on the recordings)
//  digital: Osc3/Osc4 (Prophet-VS style 8-bit single cycles, no interpolation)
//           tuned feedback, highpass (madronalib SVFs), distortion + noise gate,
//           3-tap 16-bit delay, output hack.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "MLDSPFilters.h"
#include "MLDSPGens.h"
#include "plaits/dsp/oscillator/nes_triangle_oscillator.h"
#include "plaits/dsp/oscillator/variable_saw_oscillator.h"
#include "plaits/dsp/oscillator/variable_shape_oscillator.h"
#include "braids/resources.h"

namespace evo
{

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float midiToHz(float note) { return 8.1757989f * std::exp2(note / 12.f); }
inline float clampf(float x, float a, float b) { return std::min(std::max(x, a), b); }

// bounded tanh: madronalib's Pade approximant, clamped where it reaches 1
inline float fastTanh(float x)
{
  x = clampf(x, -3.f, 3.f);
  const float x2 = x * x;
  return x * (27.f + x2) / (27.f + 9.f * x2);
}

// Envelope/LFO/glide times of the Evolver, 0..110 -> ~0.5 ms .. ~25 s
inline float evoTime(float v) { return 0.0005f * std::exp(clampf(v, 0.f, 127.f) * 0.0985f); }

// ---------------------------------------------------------------------------
// Delay-ADSR, computed by the DSP at control rate like on the Evolver.
// Exp mode: an internal linear ramp shaped by a power law. Fitted on the kick
// recording (assets/kick.aif): the decay is NOT a pure exponential, the gain
// ratio per period drops from 0.92 to 0.73 and the curve reaches zero in a
// finite time -> (1 - t/T)^2.25. Attack is the mirror curve (fast start).
// Lin mode: straight segments. Times are full-scale times (rate based).
struct Envelope
{
  enum Stage { kIdle, kDelay, kAttack, kDecay, kSustain, kRelease };
  static constexpr float kExpPow = 2.25f;
  Stage stage = kIdle;
  float level = 0.f;
  float x = 0.f; // internal ramp for exp mode
  float delayLeft = 0.f;
  float sr = 48000.f;

  // retrigger starts from the current level (no reset to zero)
  void gateOn(float delaySeconds)
  {
    delayLeft = delaySeconds;
    stage = delaySeconds > 0.f ? kDelay : kAttack;
    x = 1.f - std::sqrt(clampf(1.f - level, 0.f, 1.f));
  }
  void gateOff()
  {
    if (stage == kIdle) return;
    stage = kRelease;
    x = std::pow(clampf(level, 0.f, 1.f), 1.f / kExpPow);
  }
  void reset() { stage = kIdle; level = 0.f; x = 0.f; }

  // a,d,r in Evolver units (0..110), s 0..1. Advances dt seconds.
  float process(float dt, float a, float d, float s, float r, bool linear)
  {
    switch (stage)
    {
      case kIdle: level = 0.f; break;
      case kDelay:
        delayLeft -= dt;
        if (delayLeft <= 0.f) { stage = kAttack; x = 1.f - std::sqrt(clampf(1.f - level, 0.f, 1.f)); }
        break;
      case kAttack:
      {
        const float t = evoTime(a);
        if (linear) level += dt / t;
        else
        {
          x += dt / t;
          const float u = clampf(1.f - x, 0.f, 1.f);
          level = 1.f - u * u;
        }
        if (level >= 1.f || x >= 1.f) { level = 1.f; x = 1.f; stage = kDecay; }
        break;
      }
      case kDecay:
      {
        const float t = evoTime(d);
        if (linear)
        {
          level -= dt / t;
          if (level <= s) { level = s; stage = kSustain; }
        }
        else
        {
          x -= dt / t;
          if (x <= 0.f) { x = 0.f; level = s; stage = kSustain; }
          else level = s + (1.f - s) * std::pow(x, kExpPow);
        }
        break;
      }
      case kSustain: level = s; break;
      case kRelease:
      {
        const float t = evoTime(r);
        if (linear) level -= dt / t;
        else
        {
          x -= dt / t;
          level = x > 0.f ? std::pow(x, kExpPow) : 0.f;
        }
        if (level <= 0.f) { level = 0.f; stage = kIdle; }
        break;
      }
    }
    return level;
  }
};

// ---------------------------------------------------------------------------
// Control voltage path DSP -> DAC -> analog. This is where the Evolver's
// "noisy" envelopes come from:
//  - values are produced at control rate and held (zero-order hold steps),
//    the manual says mod sources "are not filtered so stepping may occur";
//  - the DAC has a finite resolution (grainy tails on the VCA);
//  - DAC / multiplexer noise rides on the CV (amplitude & cutoff jitter);
//  - an RC smoothes the CV (~0.5 ms rise measured on the kick attacks);
//  - the VCA lets some of its control voltage through: fast envelope edges
//    give a "pop" (CV feedthrough), heard as the click on 0-attack notes.
struct CvPath
{
  float y = 0.f;
  float slow = 0.f;
  float noiseLp = 0.f;
  uint32_t seed = 0x3779B97Fu;

  float white()
  {
    seed = seed * 1664525u + 1013904223u;
    return float(int32_t(seed)) * 4.6566129e-10f;
  }

  // step: held control value. quant: DAC step size (0 = none).
  // noise: CV noise amplitude. lp: RC coefficient.
  float process(float step, float quant, float noise, float lp)
  {
    float q = quant > 0.f ? std::floor(step / quant + 0.5f) * quant : step;
    // DAC noise is not white once it reaches the CV: a bit of LF emphasis
    noiseLp += 0.15f * (white() - noiseLp);
    q += noise * (0.6f * noiseLp + 0.4f * white());
    y += lp * (q - y);
    return y;
  }

  // high-passed CV, for feedthrough
  float feedthrough(float slowCoef)
  {
    slow += slowCoef * (y - slow);
    return y - slow;
  }
};

// ---------------------------------------------------------------------------
struct Lfo
{
  float phase = 0.f;
  float held = 0.f;
  uint32_t seed = 0x1234567u;

  float rnd()
  {
    seed = seed * 1664525u + 1013904223u;
    return float(seed >> 8) * (2.f / 16777216.f) - 1.f;
  }
  void restart() { phase = 0.f; held = rnd(); }

  static constexpr int kMorphShape = 5;

  // Nozoid OCS-2 style morphing LFO. ph 0..1, morph 0..1 (0 sine, 0.5
  // triangle, 1 square), sym 0..1 = share of the cycle spent rising (0.5
  // symmetric; 0 falling saw, 1 rising saw on the triangle, pulse width on
  // the square, skewed sine).
  static float morphValue(float ph, float morph, float sym)
  {
    sym = clampf(sym, 0.0005f, 0.9995f);
    morph = clampf(morph, 0.f, 1.f);
    // skewed triangle (-1 at ph 0, +1 at ph = sym) and the warped phase
    const float tri = ph < sym ? 2.f * ph / sym - 1.f : 1.f - 2.f * (ph - sym) / (1.f - sym);
    if (morph <= 0.5f)
    {
      const float u = ph < sym ? 0.5f * ph / sym : 0.5f + 0.5f * (ph - sym) / (1.f - sym);
      const float sine = -std::cos(6.2831853f * u);
      const float k = morph * 2.f;
      return sine + k * (tri - sine);
    }
    // triangle -> trapezoid -> square: overdrive the triangle into a
    // comparator whose threshold sets the duty cycle (= sym)
    const float t = (morph - 0.5f) * 2.f;
    const float gain = 1.f / std::max(1.f - t, 0.001f);
    const float thr = (1.f - 2.f * sym) * t;
    return clampf(gain * (tri - thr), -1.f, 1.f);
  }

  // bipolar output for shape 0 tri,1 rev saw,2 saw,3 pulse,4 random,5 morph
  static float shapeValue(float ph, int shape, float held, float morph, float sym)
  {
    switch (shape)
    {
      case 0: return ph < 0.5f ? 4.f * ph - 1.f : 3.f - 4.f * ph;
      case 1: return 1.f - 2.f * ph;
      case 2: return 2.f * ph - 1.f;
      case 3: return ph < 0.5f ? 1.f : -1.f;
      case kMorphShape: return morphValue(ph, morph, sym);
      default: return held;
    }
  }

  float process(float hz, int shape, float dt, float morph = 0.f, float sym = 0.5f)
  {
    phase += hz * dt;
    if (phase >= 1.f)
    {
      phase -= std::floor(phase);
      held = rnd();
    }
    return shapeValue(phase, shape, held, morph, sym);
  }
};

// LFO frequency 0..150: 0 = 30 s period, 90 = 8.18 Hz then semitones up to
// 261 Hz at 150 (manual).
inline float lfoHz(float v)
{
  v = clampf(v, 0.f, 150.f);
  if (v >= 90.f) return midiToHz(v - 90.f);
  return 0.0333f * std::exp2(v * (std::log2(8.1758f / 0.0333f) / 90.f));
}

// ---------------------------------------------------------------------------
// Analog oscillator (Osc 1/2): simple waveforms, all band-limited.
//  wave 0 Evolver   : shape 0 saw, 1 tri, 2 saw/tri mix, 3..102 pulse 0..99
//                     (the pulse disappears at both extremes, like the hardware)
//  wave 1 MI Morph  : Plaits variable shape, shape = triangle > saw > square
//  wave 2 MI Slope  : Plaits variable slope triangle, shape = ramp > tri > saw
//  wave 3 MI VarSaw : Plaits variable saw (VA engine), shape = notch position
//  wave 4 MI Sine FB: sine with self feedback (sine > saw-like), DX style
//  wave 5 MI ChipTri: Plaits NES-style stepped triangle, shape = 5..2 bits
// Hard sync (osc 1 slaved to osc 2) on every wave except Var Saw / Chip Tri.
struct AnalogOsc
{
  enum Wave { kEvolver, kMorph, kSlope, kVarSaw, kSineFb, kChipTri, kNumWaves };
  plaits::VariableShapeOscillator osc;
  plaits::VariableSawOscillator vsaw;
  plaits::NESTriangleOscillator<5> nes5;
  plaits::NESTriangleOscillator<4> nes4;
  plaits::NESTriangleOscillator<3> nes3;
  plaits::NESTriangleOscillator<2> nes2;
  float buffer[1024]{};
  // sine (double: the feedback loop and the sync phase stay exact)
  double phase = 0.0, masterPhase = 0.0, y1 = 0.0, y2 = 0.0;
  int lastWave = -1;

  void init()
  {
    osc.Init();
    vsaw.Init();
    nes5.Init();
    nes4.Init();
    nes3.Init();
    nes2.Init();
    phase = masterPhase = y1 = y2 = 0.0;
  }

  static void shapeParams(float shape, float& waveshape, float& pw, float& gain)
  {
    gain = 1.f;
    pw = 0.5f;
    if (shape < 0.5f) waveshape = 0.5f;       // saw
    else if (shape < 1.5f) waveshape = 0.f;   // triangle
    else if (shape < 2.5f) waveshape = 0.25f; // 50 % saw + 50 % triangle
    else
    {
      waveshape = 1.f;
      const float w = clampf((shape - 3.f) / 99.f, 0.f, 1.f);
      pw = 0.5f + (w - 0.5f) * 0.98f;
      // the pulse vanishes at p0 and p99
      gain = clampf(std::min(w, 1.f - w) * 25.f, 0.f, 1.f);
    }
  }

  // freq normalised to sample rate. masterFreq > 0 enables hard sync.
  // pwMod: shape/PW modulation, full scale = 1.
  void render(int wave, float freq, float masterFreq, float shape, float pwMod, int n)
  {
    freq = clampf(freq, 1e-6f, 0.24f);
    masterFreq = masterFreq > 0.f ? clampf(masterFreq, 1e-6f, 0.24f) : 0.f;
    const float s = clampf(shape / 102.f + pwMod, 0.f, 1.f); // normalised shape of the MI waves
    if (wave != lastWave)
    {
      lastWave = wave;
      init();
    }
    switch (wave)
    {
      default:
      case kEvolver:
      {
        float waveshape, pw, gain;
        shapeParams(shape, waveshape, pw, gain);
        if (waveshape == 1.f) pw = clampf(pw + pwMod, 0.02f, 0.98f);
        vsRender(freq, masterFreq, pw, waveshape, n);
        if (gain != 1.f)
          for (int i = 0; i < n; ++i) buffer[i] *= gain;
        break;
      }
      case kMorph: vsRender(freq, masterFreq, 0.5f, s, n); break;
      case kSlope: vsRender(freq, masterFreq, 0.02f + 0.96f * s, 0.f, n); break;
      case kVarSaw: vsaw.Render(freq, 0.98f - 0.48f * s, 0.f, buffer, size_t(n)); break;
      case kSineFb: sineRender(freq, masterFreq, s * 1.6f, n); break;
      case kChipTri:
        if (s < 0.25f) nes5.Render(freq, buffer, size_t(n));
        else if (s < 0.5f) nes4.Render(freq, buffer, size_t(n));
        else if (s < 0.75f) nes3.Render(freq, buffer, size_t(n));
        else nes2.Render(freq, buffer, size_t(n));
        break;
    }
  }

private:
  void vsRender(float freq, float masterFreq, float pw, float waveshape, int n)
  {
    if (masterFreq > 0.f) osc.Render(masterFreq, freq, pw, waveshape, buffer, size_t(n));
    else osc.Render(freq, pw, waveshape, buffer, size_t(n));
  }

  void sineRender(float freq, float masterFreq, float fb, int n)
  {
    const double f = freq, mf = masterFreq, hfb = 0.5 * double(fb);
    constexpr double kTwoPiD = 6.283185307179586;
    for (int i = 0; i < n; ++i)
    {
      if (mf > 0.0)
      {
        masterPhase += mf;
        if (masterPhase >= 1.0)
        {
          masterPhase -= 1.0;
          phase = masterPhase / mf * f; // restart, sub-sample accurate
        }
      }
      phase += f;
      phase -= std::floor(phase);
      // DX7 style: feedback from the average of the last two outputs
      const double y = std::sin(kTwoPiD * phase + hfb * (y1 + y2));
      y2 = y1;
      y1 = y;
      buffer[i] = float(y);
    }
  }
};

// ---------------------------------------------------------------------------
// What separates a VCO cycle from a band-limited textbook one, applied on the
// rendered buffer of an analog oscillator:
//  - the ramp is the charge of a capacitor, slightly curved, and the core is
//    not symmetric: a small square term (even harmonics);
//  - the buffers / op-amps slew: a one-pole lowpass around 26 kHz rounds the
//    edges (no effect in the audio band at 44.1 kHz, the higher rates gain
//    the softer tops of a real VCO);
//  - AC coupling (the square term would otherwise put DC into the filter).
struct VcoCharacter
{
  float lp = 0.f, dcX = 0.f, dcY = 0.f;

  void reset() { lp = dcX = dcY = 0.f; }

  // curve: square-term amount (signed, per voice). slewCoef / dcCoef: one-pole
  // coefficients of the rate the oscillator runs at.
  void process(float* buf, int n, float curve, float slewCoef, float dcCoef)
  {
    for (int i = 0; i < n; ++i)
    {
      const float x = buf[i];
      const float c = x + curve * x * x;
      lp += slewCoef * (c - lp);
      // DC blocker: y = x - x1 + R y1
      dcY = lp - dcX + dcCoef * dcY;
      dcX = lp;
      buf[i] = dcY;
    }
  }
};

// Pitch jitter of a VCO: the core's noise moves the pitch continuously. A
// 1/f-like noise made of two lowpassed noises (~25 Hz and ~250 Hz), updated
// at control rate (Plaits interpolates the frequency inside the block).
// Output in semitones for amount 1.
struct VcoJitter
{
  float slow = 0.f, fast = 0.f;
  uint32_t seed = 0x6C8E9CF5u;

  float white()
  {
    seed = seed * 1664525u + 1013904223u;
    return float(int32_t(seed)) * 4.6566129e-10f;
  }
  // dt: control period in seconds
  float process(float dt)
  {
    const float aS = 1.f - std::exp(-kTwoPi * 25.f * dt);
    const float aF = 1.f - std::exp(-kTwoPi * 250.f * dt);
    // the gains keep each band at a unit-ish rms whatever the control rate
    slow += aS * (white() * 1.7f / std::sqrt(aS) - slow);
    fast += aF * (white() * 1.7f / std::sqrt(aF) - fast);
    // each band has an rms of ~0.7: ~0.4 cent slow + ~0.2 cent fast
    return 0.006f * slow + 0.003f * fast;
  }
};

// Saturation with a small offset: tanh(x + b) - tanh(b), scaled to a
// headroom h (linear for |x| << h). Float, cheap (Pade tanh).
inline float asymSat(float x, float h, float b, float tb)
{
  return h * (fastTanh(x / h + b) - tb);
}

// Mixer in front of the filters: the oscillators add up in an op-amp stage
// that saturates softly when pushed (Drive), slightly asymmetric.
struct MixerStage
{
  float gain = 1.f, h = 3.f, b = 0.f, tb = 0.f, makeup = 1.f;

  // drive 0..1 (0..+18 dB into the stage), analog 0..2, bias = per voice
  void set(float drive, float analog, float bias)
  {
    gain = std::pow(10.f, drive * 18.f / 20.f);
    makeup = 1.f / std::sqrt(gain);           // half of the gain is given back
    h = 3.f;
    // common part: the stage leans the same way as the filter's stages
    b = analog * (0.08f + 0.04f * bias);
    tb = fastTanh(b);
  }
  float process(float x) const { return asymSat(x * gain, h, b, tb) * makeup; }
};

// OTA VCA (CA3080 / SSM-like): the audio input is a differential pair, a
// tanh with an offset; the current (CV) scales it. Linear at small levels,
// compresses the peaks of loud filter outputs, adds a little 2nd harmonic.
struct VcaOta
{
  float h = 1.f, b = 0.f, tb = 0.f, norm = 1.f;
  bool on = false;

  void set(float analog, float bias)
  {
    on = analog > 0.f;
    if (!on) return;
    // headroom: from very large (linear) to ~1.6 at analog 1, ~1.1 at 2
    h = 1.f + 0.6f / std::max(analog, 1e-3f);
    h = std::min(h, 50.f);
    b = 0.08f * std::min(analog, 2.f) * bias;
    tb = fastTanh(b);
    norm = 1.f / (1.f - tb * tb); // unit small-signal gain
  }
  float process(float y, float cv) const { return on ? asymSat(y, h, b, tb) * norm * cv : y * cv; }
};

// Analog stage in front of the A/D converter: op-amp soft clipping before
// the converter's hard limit (analog > 0), instead of only the hard clamp.
inline float adcFront(float x, float analog)
{
  if (analog <= 0.f) return clampf(x, -1.f, 1.f);
  const float a = std::abs(x);
  constexpr float knee = 0.7f;
  if (a <= knee) return x;
  const float y = knee + (1.f - knee) * fastTanh((a - knee) / (1.f - knee));
  return x < 0.f ? -y : y;
}

// ---------------------------------------------------------------------------
// Digital oscillator: 128-sample, 8-bit single-cycle waves read without
// interpolation (Prophet-VS style aliasing, "quite trashy at higher
// frequencies"). Wave tables come from Mutable Instruments Braids.
// Wave 1 is a pure sine, 2..95 map onto the Braids table, 96 is noise,
// 97..128 = 1..32.
struct DigitalOsc
{
  float phase = 0.f;
  float last = 0.f;
  uint32_t seed = 0xBEEF;

  static const uint8_t* wave(int w)
  {
    w = std::clamp(w, 1, 128);
    if (w > 96) w -= 96;
    const int index = std::clamp((w - 1) * 255 / 94, 0, 255);
    return braids::wt_waves + index * 129;
  }

  // phaseMod in cycles
  float tick(float freq, int waveNum, float phaseMod)
  {
    phase += freq;
    phase -= std::floor(phase);
    if (waveNum == 96)
    {
      // noise wave, resampled at the oscillator rate
      const float p = phase;
      if (p < freq) { seed = seed * 1664525u + 1013904223u; last = float(int32_t(seed)) * 4.6566e-10f; }
      return last;
    }
    float p = phase + phaseMod;
    p -= std::floor(p);
    if (waveNum == 1 || waveNum == 97)
    {
      // wave 1 (and its copy 97): a pure sine, computed, not read from an
      // 8-bit table, so FM between osc 3 and 4 is classic sine FM
      last = std::sin(kTwoPi * p);
      return last;
    }
    const uint8_t* table = wave(waveNum);
    const int idx = int(p * 128.f) & 127;
    last = (float(table[idx]) - 128.f) * (1.f / 128.f);
    return last;
  }
};

// ---------------------------------------------------------------------------
// DAC of the Evolver's DSP. The digital oscillators (and their FM / ring
// modulation) run at the DSP rate of the hardware, 48 kHz, so they alias
// like the real ones (high FM indexes turn into noise). This converts that
// 48 kHz stream to the oversampled engine rate like a DAC + reconstruction
// filter: windowed-sinc interpolation, flat to ~20 kHz, images removed, so the
// analog filters downstream see what they see on the hardware. C channels.
template <int C>
struct DacUpsampler
{
  static constexpr int K = 6, kTaps = 2 * K, kPhases = 256;
  float x[C][kTaps]{};
  float t = 0.f;

  static const float* table()
  {
    static const std::vector<float> tab = [] {
      std::vector<float> a(size_t((kPhases + 1) * kTaps));
      auto i0 = [](double v) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 30; ++k)
        {
          term *= (v / (2.0 * k)) * (v / (2.0 * k));
          sum += term;
        }
        return sum;
      };
      const double fc = 0.45, beta = 6.0; // cutoff 0.45 x 48 kHz = 21.6 kHz
      for (int ph = 0; ph <= kPhases; ++ph)
      {
        const double t = double(ph) / kPhases;
        double sum = 0.0;
        double h[kTaps];
        for (int m = 0; m < kTaps; ++m)
        {
          const double u = t + (K - 1) - m;
          const double sx = 2.0 * fc * u;
          const double sinc = std::abs(sx) < 1e-9 ? 1.0 : std::sin(3.14159265358979 * sx) / (3.14159265358979 * sx);
          const double r = u / K;
          const double w = std::abs(r) < 1.0 ? i0(beta * std::sqrt(1.0 - r * r)) / i0(beta) : 0.0;
          h[m] = 2.0 * fc * sinc * w;
          sum += h[m];
        }
        for (int m = 0; m < kTaps; ++m) a[size_t(ph * kTaps + m)] = float(h[m] / sum);
      }
      return a;
    }();
    return tab.data();
  }

  void reset()
  {
    for (auto& c : x)
      for (auto& v : c) v = 0.f;
    t = 0.f;
  }

  // step = 48 kHz / engine rate (< 1). gen(v) produces the next 48 kHz
  // sample of the C channels. out[c][i]: engine rate.
  template <class Gen>
  void process(float step, float* const* out, int n, Gen&& gen)
  {
    const float* tab = table();
    for (int i = 0; i < n; ++i)
    {
      t += step;
      while (t >= 1.f)
      {
        t -= 1.f;
        float v[C];
        gen(v);
        for (int c = 0; c < C; ++c)
        {
          for (int m = 0; m < kTaps - 1; ++m) x[c][m] = x[c][m + 1];
          x[c][kTaps - 1] = v[c];
        }
      }
      // a real DAC has no timing grid: the kernel is interpolated between
      // the two nearest phases (rounding to 1/256 sample left spurs at
      // ~-46 dB for 20 kHz content)
      const float pos = t * float(kPhases);
      const int ph = std::min(int(pos), kPhases - 1);
      const float fr = pos - float(ph);
      const float* h0 = tab + ph * kTaps;
      const float* h1 = h0 + kTaps;
      float h[kTaps];
      for (int m = 0; m < kTaps; ++m) h[m] = h0[m] + fr * (h1[m] - h0[m]);
      for (int c = 0; c < C; ++c)
      {
        float y = 0.f;
        for (int m = 0; m < kTaps; ++m) y += h[m] * x[c][m];
        out[c][i] = y;
      }
    }
  }
};

// ---------------------------------------------------------------------------
// Analog lowpass: four OTA integrators with tanh non-linearities
// (Huovilainen model), global resonance loop taken from stage 4 (4-pole) or
// stage 2 (2-pole). Only the 4-pole mode self-oscillates, as on the Evolver.
//
//   z      = 1.2 (x (1 + k) - k y_last)    input stage + resonance loop
//   dy0/dt = wc (tanh z      - tanh y0)
//   dyi/dt = wc (tanh y(i-1) - tanh yi)
//   out    = y_last / 1.2
//
// Analog character (setCharacter, off by default): each stage's tanh gets
// a small offset, tanh(v + b) - tanh(b), like mismatched transistor pairs
// (asymmetric curve -> even harmonics, no DC at rest), each integrator its
// own cutoff tolerance, and thermal noise is injected at every stage input
// (the resonance and the self-oscillation never ring perfectly clean).
//
// Solved like a circuit simulator, with no unit delay anywhere in the loop
// ("zero delay feedback"): trapezoidal integration with the bilinear cutoff
// prewarped, and the implicit non-linear equations of the whole loop solved
// by Newton iterations at every sample, in double precision, with an
// accurate tanh. Cutoff, resonance and self-oscillation pitch are those of
// the continuous circuit at any sample rate, up to the top of the range.

// tanh, rational approximation (13/6), |error| < 3e-7, smooth and monotone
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

// tan(w) for 0 <= w <= 0.45 pi (bilinear prewarping), Pade (7/6),
// relative error < 4e-9
inline double prewarpTan(double w)
{
  const double w2 = w * w;
  return w * (135135.0 - w2 * (17325.0 - w2 * (378.0 - w2))) / (135135.0 - w2 * (62370.0 - w2 * (3150.0 - 28.0 * w2)));
}

// The solver, for L filters at once (L = 2: the left and right filters of a
// voice are solved together, the CPU computes both channels in parallel).
template <int L>
struct LadderZdf
{
  static constexpr int kMaxIterations = 8;
  // Newton converges quadratically: stopping once a correction is below
  // 1e-4 leaves the output within float precision of the exact solution
  // (measured: < -138 dB from a 1e-12 solve, driven and self-oscillating)
  static constexpr double kTolerance = 1e-4;

  double s[4][L]{};     // trapezoidal integrator states
  double y[4][L]{};     // stage outputs of the last sample
  double yPrev[4][L]{}; // ... and of the sample before (Newton predictor)
  double z[L]{}, zPrev[L]{}, lastX[L]{};
  int lastStages = 4;
  long long iterationCount = 0, sampleCount = 0; // statistics (tests)

  // analog character (see above). bias/tb: stage offsets and tanh(offset),
  // index 0 = input stage, 1..4 = the four integrators.
  double bias[5][L]{}, tb[5][L]{};
  double gScale[4][L] = {};
  double noiseAmp = 0.0;
  uint32_t nseed = 0x2545F491u;
  bool gScaled = false;

  LadderZdf()
  {
    for (auto& r : gScale)
      for (auto& v : r) v = 1.0;
  }

  // b: offsets (5 per lane), gs: integrator cutoff factors (4 per lane),
  // noise: rms of the thermal noise at each stage input at a 96 kHz rate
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
    z[c] = zPrev[c] = lastX[c] = 0.0;
    // the real filter never starts from perfect silence: a small charge lets
    // a self-oscillating patch ring right away
    s[3][c] = y[3][c] = yPrev[3][c] = charge;
  }
  void reset(double charge = 0.3)
  {
    for (int c = 0; c < L; ++c) resetLane(c, charge);
  }

  // x, cutoffHz, k (loop gain): L values each -> out: L values.
  // ovs = internal oversampling on top of the engine rate sr.
  void process(const float* x, const float* cutoffHz, const float* k, bool fourPole, float sr, int ovs, float* out)
  {
    const int n = fourPole ? 4 : 2;
    if (n != lastStages)
    {
      // the stages that join the loop start from where they are
      lastStages = n;
      for (int i = 0; i < 4; ++i)
        for (int c = 0; c < L; ++c) yPrev[i][c] = y[i][c];
      for (int c = 0; c < L; ++c) zPrev[c] = z[c];
    }
    double g[L], kk[L], k1[L], acc[L];
    const double wScale = 3.14159265358979323846 / (double(sr) * double(ovs));
    for (int c = 0; c < L; ++c)
    {
      // limit relative to the rate the filter runs at (sr x ovs)
      const double fc = double(clampf(cutoffHz[c], 5.f, 0.45f * sr * float(ovs)));
      g[c] = prewarpTan(fc * wScale);
      kk[c] = 1.2 * double(k[c]);
      k1[c] = 1.2 * (1.0 + double(k[c]));
      acc[c] = 0.0;
    }
    // white noise of constant density whatever the rate the filter runs at
    const double nAmp = noiseAmp * std::sqrt(double(sr) * double(ovs) / 96000.0) * 1.7320508;
    for (int os = 0; os < ovs; ++os)
    {
      double xin[L], zz[L], yy[4][L], nz[4][L];
      const double frac = double(os + 1) / double(ovs);
      for (int i = 0; i < n; ++i)
        for (int c = 0; c < L; ++c) nz[i][c] = nAmp != 0.0 ? nAmp * white() : 0.0;
      for (int c = 0; c < L; ++c)
      {
        xin[c] = k1[c] * (lastX[c] + (double(x[c]) - lastX[c]) * frac);
        // Newton starting point: linear prediction from the last two samples
        zz[c] = 2.0 * z[c] - zPrev[c];
        for (int i = 0; i < n; ++i) yy[i][c] = 2.0 * y[i][c] - yPrev[i][c];
      }
      for (int it = 0; it < kMaxIterations; ++it)
      {
        // tangent of every non-linearity at the current estimate,
        // tanh(v) ~ cv + dv v: the loop becomes linear, solved exactly.
        // Each stage output is y_i = P_i + Q_i z (y_-1 = z).
        double P[4][L], Q[4][L], cPrev[L], dPrev[L], pPrev[L], qPrev[L];
        for (int c = 0; c < L; ++c)
        {
          const double t = accurateTanh(zz[c] + bias[0][c]);
          dPrev[c] = 1.0 - t * t;
          cPrev[c] = t - tb[0][c] - dPrev[c] * zz[c];
          pPrev[c] = 0.0;
          qPrev[c] = 1.0;
        }
        for (int i = 0; i < n; ++i)
          for (int c = 0; c < L; ++c)
          {
            const double t = accurateTanh(yy[i][c] + bias[i + 1][c]);
            const double d = 1.0 - t * t, cv = t - tb[i + 1][c] - d * yy[i][c];
            const double gi = gScaled ? g[c] * gScale[i][c] : g[c];
            const double den = 1.0 / (1.0 + gi * d);
            P[i][c] = (s[i][c] + gi * (cPrev[c] + nz[i][c] + dPrev[c] * pPrev[c] - cv)) * den;
            Q[i][c] = gi * dPrev[c] * qPrev[c] * den;
            pPrev[c] = P[i][c];
            qPrev[c] = Q[i][c];
            cPrev[c] = cv;
            dPrev[c] = d;
          }
        double err = 0.0;
        for (int c = 0; c < L; ++c)
        {
          const double zNew = (xin[c] - kk[c] * P[n - 1][c]) / (1.0 + kk[c] * Q[n - 1][c]);
          double e = std::abs(zNew - zz[c]);
          zz[c] = zNew;
          for (int i = 0; i < n; ++i)
          {
            const double v = P[i][c] + Q[i][c] * zNew;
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
        if (!std::isfinite(zz[c])) // never expected: that filter restarts from rest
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
        zPrev[c] = z[c];
        z[c] = zz[c];
        acc[c] += yy[n - 1][c];
      }
      ++sampleCount;
    }
    for (int c = 0; c < L; ++c)
    {
      lastX[c] = double(x[c]);
      out[c] = float(acc[c] / (double(ovs) * 1.2));
    }
  }
};

// One filter (tests, measurements)
struct EvoLowpass
{
  LadderZdf<1> f;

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

// ---------------------------------------------------------------------------
// Tuned feedback: a delay line tuned in semitones (C0..C4) feeding the
// filter output back into the filter input. Without Grunge the loop
// saturates softly; with Grunge it wraps around like fixed-point overflow,
// which only happens at high feedback levels.
struct TunedFeedback
{
  std::vector<float> buf;
  int w = 0;
  float sr = 48000.f;

  // allocation for the highest rate, then setRate() never allocates
  void allocate(float maxRate) { buf.assign(size_t(maxRate * 0.1f) + 4, 0.f); }
  void setRate(float sampleRate)
  {
    sr = sampleRate;
    std::fill(buf.begin(), buf.end(), 0.f);
    w = 0;
  }
  void prepare(float sampleRate)
  {
    allocate(sampleRate);
    setRate(sampleRate);
  }
  void write(float x)
  {
    buf[size_t(w)] = x;
    if (++w >= int(buf.size())) w = 0;
  }
  float read(float hz) const
  {
    const float d = clampf(sr / std::max(hz, 1.f), 1.f, float(buf.size() - 2));
    float rp = float(w) - d;
    while (rp < 0.f) rp += float(buf.size());
    const int i0 = int(rp);
    const int i1 = (i0 + 1) % int(buf.size());
    const float f = rp - float(i0);
    return buf[size_t(i0)] + f * (buf[size_t(i1)] - buf[size_t(i0)]);
  }
  static float shape(float x, bool grunge)
  {
    if (!grunge) return fastTanh(x);
    // two's complement wrap in [-1, 1)
    x = x + 1.f;
    x -= 2.f * std::floor(x * 0.5f);
    return x - 1.f;
  }
};

// ---------------------------------------------------------------------------
// 4-pole Butterworth highpass from two madronalib SVF sections.
// Runs in double: at low cutoffs and high engine rates the SVF coefficients
// get very small and float state loses precision.
struct Highpass4
{
  using Svf = ml::Hipass<double>;
  Svf a, b;
  void reset() { a.clear(); b.clear(); }
  float process(float x, const Svf::Coeffs& ca, const Svf::Coeffs& cb)
  {
    return float(b.nextFrame(a.nextFrame(double(x), ca), cb));
  }
  static void coeffs(float omega, Svf::Coeffs& ca, Svf::Coeffs& cb)
  {
    ca = Svf::makeCoeffs({double(omega), 1.8478});
    cb = Svf::makeCoeffs({double(omega), 0.7654});
  }
};

// ---------------------------------------------------------------------------
// Digital distortion with the built-in noise gate. The gate detector is very
// fast and keyed by the left channel: on the recordings it chops the tails
// into crackles and closes abruptly.
struct DistortionGate
{
  // gate
  float peak = 0.f;
  float holdLeft = 0.f;
  bool open = false;
  float gateGain = 0.f;
  // drive
  float lastAmount = -1.f, drive = 1.f;
  double x1[2]{}, f1[2]{};

  // log(cosh(x)), the antiderivative of tanh, overflow-safe
  static double logCosh(double x)
  {
    const double ax = std::abs(x);
    return ax + std::log1p(std::exp(-2.0 * ax)) - 0.6931471805599453;
  }

  // tanh clipper with first-order antiderivative anti-aliasing (ADAA): the
  // drive goes up to +40 dB, a plain waveshaper would alias badly.
  float clip(float in, int ch)
  {
    const double x = double(in);
    const double f = logCosh(x);
    const double dx = x - x1[ch];
    const double y = std::abs(dx) > 1e-6 ? (f - f1[ch]) / dx : std::tanh(0.5 * (x + x1[ch]));
    x1[ch] = x;
    f1[ch] = f;
    return float(y);
  }

  void process(float& l, float& r, float amount, float sr)
  {
    if (amount <= 0.f)
    {
      gateGain = 0.f;
      open = false;
      return;
    }
    // Noise gate keyed by the left channel. A peak detector with a hold longer
    // than half a period of 20 Hz, hysteresis and a short fade: it no longer
    // chatters on the zero crossings of low notes (kick tails clicked).
    const float a = std::abs(l);
    if (a >= peak)
    {
      peak = a;
      holdLeft = 0.025f;
    }
    else if (holdLeft > 0.f)
      holdLeft -= 1.f / sr;
    else
      peak *= std::exp(-1.f / (0.03f * sr));
    if (!open && peak > 0.004f) open = true;
    else if (open && peak < 0.002f) open = false;
    const float t = open ? 0.0005f : 0.010f; // 0.5 ms open, 10 ms close
    gateGain += (1.f - std::exp(-1.f / (t * sr))) * ((open ? 1.f : 0.f) - gateGain);

    if (amount >= 1.5f)
    {
      if (amount != lastAmount)
      {
        lastAmount = amount;
        drive = std::pow(10.f, amount / 50.f); // up to +40 dB
      }
      const float makeup = 0.8f;
      l = clip(l * drive, 0) * makeup;
      r = clip(r * drive, 1) * makeup;
    }
    l *= gateGain;
    r *= gateGain;
  }
};

// ---------------------------------------------------------------------------
// Output hack 0..14: drops bits with two's complement truncation (rounding
// towards -inf, hence the asymmetry and crackle) and, above 7, holds samples.
struct Hack
{
  float held[2]{};
  int counter = 0;

  void process(float& l, float& r, int amount)
  {
    if (amount <= 0) return;
    const int bits = 16 - amount;
    const float q = float(1 << (bits - 1));
    l = std::floor(l * q) / q;
    r = std::floor(r * q) / q;
    const int hold = amount > 7 ? amount - 6 : 1;
    if (++counter >= hold)
    {
      counter = 0;
      held[0] = l;
      held[1] = r;
    }
    l = held[0];
    r = held[1];
  }
};

// ---------------------------------------------------------------------------
// Delay: mono in, three taps, 16-bit memory, up to 1 s.
struct Delay3
{
  std::vector<int16_t> buf;
  int w = 0;
  float sr = 48000.f;
  float smoothed[3]{0.1f, 0.1f, 0.1f};

  void allocate(float maxRate) { buf.assign(size_t(maxRate * 1.05f) + 4, 0); }
  void setRate(float sampleRate)
  {
    sr = sampleRate;
    std::fill(buf.begin(), buf.end(), int16_t(0));
    w = 0;
  }
  void prepare(float sampleRate)
  {
    allocate(sampleRate);
    setRate(sampleRate);
  }
  void write(float x)
  {
    buf[size_t(w)] = int16_t(clampf(x, -1.f, 1.f) * 32767.f);
    if (++w >= int(buf.size())) w = 0;
  }
  // read relative to the write position at block start + i, never closer
  // than minDelay samples (lets the taps be computed before the voices run)
  float readRel(int i, float seconds, float minDelay) const
  {
    // read position in double: the buffer holds up to ~420k samples, where a
    // float only resolves 1/32 of a sample (interpolation jitter on the taps)
    const double size = double(buf.size());
    const double d = std::clamp(double(seconds) * double(sr), double(minDelay), size - 2.0);
    double rp = double(w + i) - d;
    while (rp < 0.0) rp += size;
    while (rp >= size) rp -= size;
    const int i0 = int(rp);
    const int i1 = (i0 + 1) % int(buf.size());
    const float f = float(rp - double(i0));
    return (float(buf[size_t(i0)]) + f * float(buf[size_t(i1)] - buf[size_t(i0)])) * (1.f / 32768.f);
  }
  float read(float seconds) const
  {
    const double size = double(buf.size());
    const double d = std::clamp(double(seconds) * double(sr), 1.0, size - 2.0);
    double rp = double(w) - d;
    if (rp < 0.0) rp += size;
    const int i0 = int(rp);
    const int i1 = (i0 + 1) % int(buf.size());
    const float f = float(rp - double(i0));
    return (float(buf[size_t(i0)]) + f * float(buf[size_t(i1)] - buf[size_t(i0)])) * (1.f / 32768.f);
  }
};

// Delay time 0..150: semitone tuned (22 = C7, 94 = C1), up to 1 s.
inline float delaySeconds(float v)
{
  v = clampf(v, 0.f, 150.f);
  if (v < 0.5f) return 0.f;
  return std::min(std::exp2((v - 22.f) / 12.f) / 2093.f, 1.f);
}

// steps per cycle for sync values (LFO: 151..160, delay: 151..166)
inline float syncSteps(int index)
{
  static const float t[] = {32, 16, 8, 4, 2, 1, 0.5f, 0.25f, 0.125f, 0.0625f,
                            6, 3, 1.5f, 0.5f, 1.f / 3.f, 1.f / 6.f};
  return t[std::clamp(index, 0, 15)];
}

} // namespace evo
