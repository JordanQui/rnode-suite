// The two Mutable Instruments kicks of the MDM1 (MiPlaits engine 13, MiBraids
// model 34), from the eurorack sources (Emilie Gillet, MIT).
//
//  PlaitsBassDrum: plaits/dsp/drums/analog_bass_drum.h + the BassDrumEngine
//    mapping (harmonics -> attack FM / self FM / overdrive) and the voice
//    output stage (out gain 0.8, inverted, clipped). The original runs at
//    48 kHz with per-sample constants: here every time constant, pulse length
//    and one-pole coefficient is mapped to the engine rate (same poles in Hz),
//    and the resonator Q and the excitation scale are computed from the
//    frequency at 48 kHz, so the drum sounds the same at 1x, 2x or 4x. Its
//    stmlib SVF, soft clip and semitone table are rewritten in 64 bits.
//
//  BraidsKick: braids/digital_oscillator.cc RenderKick, in the original fixed
//    point, with the Braids Excitation and Svf (lookup tables of the module),
//    at the native 96 kHz of Braids. Then the output stage of the module:
//    sample rate decimation, bit reduction and the "signature" waveshaper.
//    A cubic resampler brings it to the engine rate. Braids works in 16-bit
//    integers: that is part of its sound and stays as is.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "braids/excitation.h"
#include "braids/signature_waveshaper.h"
#include "braids/svf.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/utils/dsp.h"

#include "Ugens.h"

namespace kck
{

// ===========================================================================
class PlaitsBassDrum
{
public:
  void init(real rate)
  {
    sr = rate;
    ratio = 48000 / rate;
    triggerPulse = std::max(1, int(real(1.0e-3) * rate));
    fmPulse = std::max(1, int(real(6.0e-3) * rate));
    pulseDecay = std::pow(1 - 1 / (real(0.2e-3) * 48000), ratio);
    pulseFilter = 1 - std::pow(1 - 1 / (real(0.1e-3) * 48000), ratio);
    retrigDecay = std::pow(1 - 1 / (real(0.05) * 48000), ratio);
    reset();
  }

  void reset()
  {
    pulseRemaining = fmRemaining = 0;
    pulse_ = pulseHeight = pulseLp = fmPulseLp = retrig = lpOut = toneLp = 0;
    svf1 = svf2 = 0;
  }

  void trigger(real accent)
  {
    pulseRemaining = triggerPulse;
    fmRemaining = fmPulse;
    pulseHeight = 3 + 7 * accent;
    lpOut = 0;
  }

  // hz: drum frequency, harmonics / tone (timbre) / decay (morph) 0..1.
  // Returns the engine output (BassDrumEngine "out" through the voice
  // output stage, as MiPlaits gives it).
  real next(real hz, real harmonics, real tone, real decay)
  {
    const real f48 = hz / 48000; // the 48 kHz frequency the module computes with
    const real f0 = hz / sr;
    const real attackFmAmount = std::min(harmonics * 4, real(1));
    const real selfFmAmount = clampr(harmonics * 4 - 1, 0, 1);
    const real drive = std::max(harmonics * 2 - 1, real(0)) * std::max(1 - 16 * f48, real(0));

    const real scale = real(0.001) / std::max(f48, real(1e-6));
    const real q = 1500 * semitones(decay * 80);
    const real tone48 = std::min(4 * f48 * semitones(tone * 108), real(1));
    const real toneF = 1 - std::pow(1 - tone48, ratio);
    const real exciterLeak = real(0.08) * (tone + real(0.25));

    // Q39 / Q40
    real pulse = 0;
    if (pulseRemaining)
    {
      --pulseRemaining;
      pulse = pulseRemaining ? pulseHeight : pulseHeight - 1;
      pulse_ = pulse;
    }
    else
    {
      pulse_ *= pulseDecay;
      pulse = pulse_;
    }
    // C40 / R163 / R162 / D83
    pulseLp += pulseFilter * (pulse - pulseLp);
    pulse = diode((pulse - pulseLp) + pulse * real(0.044));

    // Q41 / Q42
    real fmPulseV = 0;
    if (fmRemaining)
    {
      --fmRemaining;
      fmPulseV = 1;
      retrig = fmRemaining ? 0 : real(-0.8); // C39 / C52
    }
    else
      retrig *= retrigDecay; // C39 / R161
    fmPulseLp += pulseFilter * (fmPulseV - fmPulseLp);

    // Q43 and R170 leakage
    const real punch = real(0.7) + diode(10 * lpOut - 1);
    // Q43 / R165
    const real attackFm = fmPulseLp * real(1.7) * attackFmAmount;
    const real selfFm = punch * real(0.08) * selfFmAmount;
    real f = f0 * (1 + attackFm + selfFm);
    f = clampr(f, 0, std::min(real(0.4) * ratio, real(0.45)));
    liveHz = f * sr;

    // stmlib::Svf, set_f_q<FREQUENCY_DIRTY> + Process<BAND_PASS, LOW_PASS>
    const real g = f * (kPi + real(3.736e-01) * kPi * kPi * kPi * f * f);
    const real r = 1 / (1 + q * f * (sr / 48000));
    const real h = 1 / (1 + r * g + g * g);
    const real in = (pulse - retrig * real(0.2)) * scale;
    const real hp = (in - r * svf1 - g * svf1 - svf2) * h;
    const real bp = g * hp + svf1;
    svf1 = g * hp + bp;
    const real lp = g * bp + svf2;
    svf2 = g * bp + lp;
    lpOut = lp;
    toneLp += toneF * (pulse * exciterLeak + bp - toneLp);

    // overdrive (plaits/dsp/fx/overdrive.h), memoryless
    const real d = real(0.5) + real(0.5) * drive;
    const real d2 = d * d;
    const real preA = d * real(0.5), preB = d2 * d2 * d * 24;
    const real pre = preA + (preB - preA) * d2;
    const real squashed = d * (2 - d);
    const real post = 1 / softClip(real(0.33) + squashed * (pre - real(0.33)));
    const real out = softClip(pre * toneLp) * post;
    // voice output: gain 0.8, inverted, 16-bit clip
    return clampr(real(-0.8) * out, -1, 1);
  }

  real liveHz = 0;

private:
  static real diode(real x)
  {
    if (x >= 0) return x;
    x *= 2;
    return real(0.7) * x / (1 + std::abs(x));
  }
  // stmlib SemitonesToRatio (a table there, exact here) and SoftClip
  static real semitones(real s) { return std::exp2(s / 12); }
  static real softClip(real x)
  {
    if (x < -3) return -1;
    if (x > 3) return 1;
    return x * (27 + x * x) / (27 + 9 * x * x);
  }

  real sr = 48000, ratio = 1;
  int triggerPulse = 48, fmPulse = 288;
  real pulseDecay = 0, pulseFilter = 0, retrigDecay = 0;
  int pulseRemaining = 0, fmRemaining = 0;
  real pulse_ = 0, pulseHeight = 0, pulseLp = 0, fmPulseLp = 0, retrig = 0, lpOut = 0, toneLp = 0;
  real svf1 = 0, svf2 = 0;
};

// ===========================================================================
class BraidsKick
{
public:
  static constexpr double kNativeRate = 96000.0;
  static constexpr int kBlock = 24; // Braids block size (96 kHz samples)

  BraidsKick() { shaper.Init(0x5A3C96E1u); }

  void setRate(real rate) { step = kNativeRate / double(rate); }

  void reset()
  {
    initDone = false;
    strikePending = false;
    lpState = 0;
    held = 0;
    decimCount = 0;
    readPos = kBlock; // forces a render
    frac = 0.0;
    std::fill(std::begin(hist), std::end(hist), 0.f);
  }

  void strike() { strikePending = true; }

  // note: MIDI pitch (fractional), timbre = DECAY, color = TONE (0..1),
  // decim 1..32 (sample hold, counted at 48 kHz like the studio), bits
  // 0..6 (16, 12, 8, 5, 4, 3, 2 bits), ws 0..1 (signature waveshaper mix).
  real next(real note, real timbre, real color, int decim, int bits, real ws)
  {
    frac += step;
    while (frac >= 1.0)
    {
      frac -= 1.0;
      if (readPos >= kBlock) renderBlock(note, timbre, color, decim, bits, ws);
      hist[0] = hist[1];
      hist[1] = hist[2];
      hist[2] = hist[3];
      hist[3] = block[readPos++];
    }
    // 4-point Hermite between hist[1] and hist[2]
    const real t = real(frac);
    const real c0 = hist[1];
    const real c1 = real(0.5) * (hist[2] - hist[0]);
    const real c2 = hist[0] - real(2.5) * hist[1] + 2 * hist[2] - real(0.5) * hist[3];
    const real c3 = real(0.5) * (hist[3] - hist[0]) + real(1.5) * (hist[1] - hist[2]);
    return ((c3 * t + c2) * t + c1) * t + c0;
  }

  real liveHz = 0;

private:
  void renderBlock(real note, real timbre, real color, int decim, int bits, real ws)
  {
    int16_t buf[kBlock];
    const int32_t pitch = int32_t(clampr(note, 0, 127) * 128);
    renderKick(pitch, uint16_t(clampr(timbre, 0, 1) * 32767), uint16_t(clampr(color, 0, 1) * 32767), buf, kBlock);
    static const uint16_t masks[] = {0xffff, 0xfff0, 0xff00, 0xf800, 0xf000, 0xe000, 0xc000};
    const uint16_t mask = masks[std::clamp(bits, 0, 6)];
    const int hold = 2 * std::clamp(decim, 1, 32); // 96 kHz samples
    const uint16_t signature = uint16_t(clampr(ws, 0, 1) * 65535);
    for (int i = 0; i < kBlock; ++i)
    {
      if (decimCount == 0) held = int16_t(buf[i] & mask);
      if (++decimCount >= hold) decimCount = 0;
      const int16_t warped = int16_t(std::clamp(shaper.Transform(held), int32_t(-32768), int32_t(32767)));
      block[i] = real(stmlib::Mix(held, warped, signature)) / 32768;
    }
    readPos = 0;
    liveHz = 440 * std::exp2((note + (pulse[2].done() ? 0 : 17) - 69) / 12);
  }

  // braids/digital_oscillator.cc, DigitalOscillator::RenderKick
  void renderKick(int32_t pitch, uint16_t p0, uint16_t p1, int16_t* buffer, int size)
  {
    if (!initDone)
    {
      pulse[0].Init();
      pulse[0].set_delay(0);
      pulse[0].set_decay(3340);
      pulse[1].Init();
      pulse[1].set_delay(uint16_t(1.0e-3 * 48000));
      pulse[1].set_decay(3072);
      pulse[2].Init();
      pulse[2].set_delay(uint16_t(4.0e-3 * 48000));
      pulse[2].set_decay(4093);
      svf.Init();
      svf.set_punch(32768);
      svf.set_mode(braids::SVF_MODE_BP);
      initDone = true;
    }
    if (strikePending)
    {
      strikePending = false;
      pulse[0].Trigger(int32_t(12 * 32768 * 0.7));
      pulse[1].Trigger(int32_t(-19662 * 0.7));
      pulse[2].Trigger(18000);
      svf.set_punch(24000);
    }
    uint32_t decay = p0;
    uint32_t scaled = 65535 - (decay << 1);
    uint32_t squared = scaled * scaled >> 16;
    scaled = squared * scaled >> 18;
    svf.set_resonance(int16_t(32768 - 128 - scaled));

    uint32_t coefficient = p1;
    coefficient = coefficient * coefficient >> 15;
    coefficient = coefficient * coefficient >> 15;
    const int32_t lpCoefficient = 128 + (coefficient >> 1) * 3;

    while (size > 0)
    {
      int32_t excitation = 0;
      excitation += pulse[0].Process();
      excitation += !pulse[1].done() ? 16384 : 0;
      excitation += pulse[1].Process();
      pulse[2].Process();
      svf.set_frequency(int16_t(pitch + (pulse[2].done() ? 0 : 17 << 7)));
      for (int j = 0; j < 2; ++j)
      {
        int32_t resonatorOutput = (excitation >> 4) + svf.Process(excitation);
        lpState += (resonatorOutput - lpState) * lpCoefficient >> 15;
        CLIP(lpState);
        *buffer++ = int16_t(lpState);
      }
      size -= 2;
    }
  }

  braids::Excitation pulse[3];
  braids::Svf svf;
  braids::SignatureWaveshaper shaper;
  int32_t lpState = 0;
  bool initDone = false, strikePending = false;
  int16_t held = 0;
  int decimCount = 0;
  real block[kBlock]{};
  int readPos = kBlock;
  double step = 0.5, frac = 0.0;
  real hist[4]{};
};

} // namespace kck
