// KryptSynth self test: pads and notes, START .. END selection, granular /
// slice / tape players, Krypt velocity ranges and LFOs, pad reverbs, sample
// loading on the pads, kits, DAW state, CPU.
//   krypt_test
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "PluginProcessor.h"
#include "dsp/Engine.h"
#include "dsp/Presets.h"

using namespace krypt;

static int failures = 0;
static void check(bool ok, const juce::String& what)
{
  std::printf("%-74s %s\n", what.toRawUTF8(), ok ? "ok" : "FAIL");
  failures += ok ? 0 : 1;
}

static std::unique_ptr<SampleData> tone(double hz, double sr, double secs, float amp = 0.5f, bool decay = false)
{
  const size_t n = size_t(sr * secs);
  std::vector<float> l(n);
  for (size_t i = 0; i < n; ++i)
  {
    const double env = decay ? std::exp(-3.0 * double(i) / double(n)) : 1.0;
    l[i] = amp * float(env * std::sin(6.283185307179586 * hz * double(i) / sr));
  }
  return SampleData::build(std::move(l), {}, 1, sr, "tone", "tone");
}

// four quarters at 300 / 600 / 900 / 1200 Hz (where a selection plays from)
static std::unique_ptr<SampleData> quarters(double sr, double secs)
{
  const size_t n = size_t(sr * secs);
  std::vector<float> l(n);
  double ph = 0.0;
  for (size_t i = 0; i < n; ++i)
  {
    const double hz = 300.0 * double(1 + (4 * i) / n);
    ph += 6.283185307179586 * hz / sr;
    l[i] = 0.5f * float(std::sin(ph));
  }
  return SampleData::build(std::move(l), {}, 1, sr, "quarters", "quarters");
}

// amplitude of one frequency (Goertzel)
static double amplitudeAt(const float* x, size_t n, double hz, double sr)
{
  const double w = 6.283185307179586 * hz / sr, c = 2.0 * std::cos(w);
  double s1 = 0.0, s2 = 0.0;
  for (size_t i = 0; i < n; ++i)
  {
    const double s0 = double(x[i]) + c * s1 - s2;
    s2 = s1;
    s1 = s0;
  }
  const double re = s1 - s2 * std::cos(w), im = s2 * std::sin(w);
  return 2.0 * std::sqrt(re * re + im * im) / double(n);
}

static double dominant(const float* x, size_t n, double sr, double lo = 80.0, double hi = 6000.0)
{
  double best = 0.0, bestHz = 0.0;
  for (double hz = lo; hz < hi; hz *= 1.002)
    if (const double a = amplitudeAt(x, n, hz, sr); a > best)
    {
      best = a;
      bestHz = hz;
    }
  return bestHz;
}

static double rmsOf(const float* x, size_t n)
{
  double s = 0.0;
  for (size_t i = 0; i < n; ++i) s += double(x[i]) * x[i];
  return std::sqrt(s / double(std::max<size_t>(1, n)));
}

// last sample above a level (end of the sound)
static size_t lastAbove(const std::vector<float>& x, float level)
{
  for (size_t i = x.size(); i-- > 0;)
    if (std::abs(x[i]) > level) return i;
  return 0;
}

struct Rig
{
  std::unique_ptr<Engine> eng = std::make_unique<Engine>();
  std::vector<std::unique_ptr<SampleData>> keep;
  float sr = 48000.f;
  bool finite = true;
  uint64_t seq = 0;
  Rig()
  {
    eng->prepare(sr);
    eng->setParam(revMix, 0.f);
    eng->setParam(velLevel, 0.f);
    eng->setParam(normalize, 0.f);
    eng->setParam(volume, 100.f); // unity gain
    for (int p = 0; p < kNumPads; ++p) pad(p, pf_level, 100.f);
    run(0.3f); // volume smoothing settled
  }
  void pad(int p, int field, float v) { eng->setParam(padParam(p, field), v); }
  void setSample(int p, std::unique_ptr<SampleData> s)
  {
    s->seq = ++seq;
    eng->setPadSample(p, s.get());
    keep.push_back(std::move(s));
  }
  std::vector<float> run(float seconds, std::vector<float>* right = nullptr, int block = 256)
  {
    const int n = int(seconds * sr);
    std::vector<float> L(static_cast<size_t>(n)), R(static_cast<size_t>(n));
    for (int pos = 0; pos < n; pos += block)
    {
      const int len = std::min(block, n - pos);
      eng->process(L.data() + pos, R.data() + pos, len);
    }
    for (size_t i = 0; i < L.size(); ++i) finite = finite && std::isfinite(L[i]) && std::isfinite(R[i]);
    if (right) *right = R;
    return L;
  }
};

static void writeWav(const juce::File& f, double hz, double secs, double sr = 44100.0)
{
  juce::WavAudioFormat wav;
  f.deleteFile();
  std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
  auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(sr).withNumChannels(1).withBitsPerSample(16));
  if (w == nullptr) return;
  juce::AudioBuffer<float> b(1, int(sr * secs));
  for (int i = 0; i < b.getNumSamples(); ++i)
    b.setSample(0, i, 0.4f * float(std::exp(-2.0 * i / b.getNumSamples()) * std::sin(6.283185307179586 * hz * i / sr)));
  w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
}

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  const double sr = 48000.0;

  // --------------------------------------------------------------------------
  std::printf("-- parameters\n");
  {
    const auto& d = paramDefs();
    check(int(d.size()) == kNumParams, "parameter count " + juce::String(int(d.size())));
    bool unique = true;
    for (size_t i = 0; i < d.size() && unique; ++i)
      for (size_t j = i + 1; j < d.size(); ++j)
        if (d[i].id == d[j].id)
        {
          unique = false;
          break;
        }
    check(unique, "parameter ids are unique");
    check(d[size_t(padParam(4, pf_pitch))].id == "p05_pitch" && d[size_t(padParam(15, pf_solo))].id == "p16_solo",
          "pad parameter ids (p05_pitch, p16_solo)");
    bool choices = true;
    for (const auto& p : d)
      if (p.fmt == kChoice && int(p.choices.size()) != int(p.max - p.min) + 1) choices = false;
    check(choices, "every choice parameter has one label per value");
    check(noteName(36) == "C1" && noteName(51) == "D#2", "note names: 36 = C1, 51 = D#2 (drum rack)");
    check(autoLoopBeats(7.3846) == 16.0 && autoLoopBeats(1.8461) == 4.0 && autoLoopBeats(3.0968) == 8.0,
          "auto loop length: 130 BPM loops of 1 / 4 bars, 155 BPM 2 bars");
  }

  // --------------------------------------------------------------------------
  std::printf("-- notes -> pads\n");
  {
    Rig r;
    for (int p = 0; p < kNumPads; ++p)
    {
      r.setSample(p, tone(200.0 + 50.0 * p, sr, 0.5));
      r.pad(p, pf_mode, float(kModeTape)); // exact pitch (grains move it by up to half their rate)
    }
    check(r.eng->padOfNote(36) == 0 && r.eng->padOfNote(51) == 15 && r.eng->padOfNote(35) < 0
              && r.eng->padOfNote(52) < 0,
          "notes 36..51 = pads 1..16, outside: nothing");
    r.eng->setParam(baseNote, 48.f);
    check(r.eng->padOfNote(48) == 0 && r.eng->padOfNote(36) < 0, "BASE NOTE moves the 16 notes");
    r.eng->setParam(baseNote, 36.f);
    // every note recalls its pad: sample + settings
    r.pad(3, pf_pitch, 7.f);
    r.eng->noteOn(0, 39, 1.f);
    auto x = r.run(0.3f);
    const double f3 = dominant(x.data() + 2400, 9600, sr);
    const double want3 = (200.0 + 150.0) * std::exp2(7.0 / 12.0);
    check(std::abs(f3 / want3 - 1.0) < 0.01, "note 39 plays pad 4 with its pitch +7: " + juce::String(f3, 1) + " Hz (want "
                                                  + juce::String(want3, 1) + ")");
    r.eng->allNotesOff();
    r.run(0.05f);
    r.eng->noteOn(0, 45, 1.f);
    x = r.run(0.3f);
    const double f9 = dominant(x.data() + 2400, 9600, sr);
    check(std::abs(f9 / 650.0 - 1.0) < 0.01, "note 45 plays pad 10: " + juce::String(f9, 1) + " Hz");
    r.eng->noteOn(0, 60, 1.f);
    x = r.run(0.6f);
    check(rmsOf(x.data() + 24000, 4800) < 1e-5, "a note outside the pads is silent");
    check(r.finite, "audio finite");
  }

  // --------------------------------------------------------------------------
  std::printf("-- granular player\n");
  {
    // Grain mode at speed 1 / pitch 0 == the sample (overlaps sum to one)
    auto play = [&](int mode, float smoothV, float grainV, std::vector<float>& out) {
      Rig r;
      r.setSample(0, tone(1000.0, sr, 0.5, 0.5f, true));
      r.pad(0, pf_mode, float(mode));
      r.pad(0, pf_grain, grainV);
      r.eng->setParam(smooth, smoothV);
      r.eng->trigger(0, 1.f);
      out = r.run(0.45f);
    };
    std::vector<float> tape, gr, gr2;
    play(kModeTape, 70.f, 55.f, tape);
    play(kModeGrain, 70.f, 55.f, gr);
    play(kModeGrain, 0.f, 20.f, gr2);
    double err = 0.0, err2 = 0.0, ref = 0.0;
    for (size_t i = 0; i < tape.size(); ++i)
    {
      err = std::max(err, double(std::abs(gr[i] - tape[i])));
      err2 = std::max(err2, double(std::abs(gr2[i] - tape[i])));
      ref = std::max(ref, double(std::abs(tape[i])));
    }
    check(ref > 0.3 && err < 1e-3 * ref, "GRAIN speed 1 pitch 0 = the sample (max err " + juce::String(20.0 * std::log10(err / ref + 1e-12), 1)
                                             + " dB)");
    check(err2 < 1e-3 * ref, "same with hard grains (SMOOTH 0, short grains): " + juce::String(20.0 * std::log10(err2 / ref + 1e-12), 1) + " dB");
    check(std::abs(gr[0]) > 0.0 || std::abs(gr[1]) > 0.0, "the attack starts on the first sample");

    // pitch +12: octave up, same length; speed 50 %: same pitch, twice as long
    // (grains without phase alignment move a tone by up to half the grain
    // rate, as on Krypt: long grains for the pitch measurements)
    Rig r;
    r.setSample(0, tone(440.0, sr, 0.5));
    r.pad(0, pf_grain, 85.f);
    r.pad(0, pf_pitch, 12.f);
    r.eng->trigger(0, 1.f);
    auto x = r.run(1.2f);
    const double fp = dominant(x.data() + 4800, 9600, sr);
    check(std::abs(fp / 880.0 - 1.0) < 0.01, "GRAIN pitch +12: " + juce::String(fp, 1) + " Hz");
    const double len1 = double(lastAbove(x, 0.01f)) / sr;
    // (the last grain reads twice as fast: the end comes up to half a hop early)
    check(std::abs(len1 - 0.5) < 0.12, "GRAIN pitch +12 keeps the length: " + juce::String(len1, 3) + " s");
    r.pad(0, pf_pitch, 0.f);
    r.pad(0, pf_speed, 50.f);
    r.eng->trigger(0, 1.f);
    x = r.run(1.4f);
    const double fs = dominant(x.data() + 4800, 9600, sr);
    const double len2 = double(lastAbove(x, 0.01f)) / sr;
    check(std::abs(fs / 440.0 - 1.0) < 0.01 && std::abs(len2 - 1.0) < 0.08,
          "GRAIN speed 50%: " + juce::String(fs, 1) + " Hz, " + juce::String(len2, 3) + " s");
    // tape: speed and pitch together
    r.pad(0, pf_speed, 100.f);
    r.pad(0, pf_pitch, 12.f);
    r.pad(0, pf_mode, float(kModeTape));
    r.eng->trigger(0, 1.f);
    x = r.run(1.f);
    const double ft = dominant(x.data() + 2400, 4800, sr);
    const double len3 = double(lastAbove(x, 0.01f)) / sr;
    check(std::abs(ft / 880.0 - 1.0) < 0.01 && std::abs(len3 - 0.25) < 0.02,
          "TAPE pitch +12: " + juce::String(ft, 1) + " Hz, " + juce::String(len3, 3) + " s");
    // reverse: the decaying tone played backwards grows
    r.pad(0, pf_mode, float(kModeGrain));
    r.pad(0, pf_pitch, 0.f);
    r.setSample(1, tone(500.0, sr, 0.5, 0.5f, true));
    r.pad(1, pf_reverse, 1.f);
    r.eng->trigger(1, 1.f);
    x = r.run(0.6f);
    check(rmsOf(x.data() + 19200, 2400) > 3.0 * rmsOf(x.data() + 1200, 2400), "REVERSE plays the sample backwards");
    // speed 0: freeze, the voice holds until its decay
    r.pad(2, pf_speed, 0.f);
    r.pad(2, pf_decay, 60.f); // -60 dB in 0.63 s
    r.setSample(2, tone(300.0, sr, 0.5));
    r.eng->trigger(2, 1.f);
    x = r.run(1.5f);
    check(rmsOf(x.data() + 2400, 2400) > 0.05 && rmsOf(x.data() + 60000, 4800) < 1e-4,
          "SPEED 0 freezes; DECAY ends the hit");
    check(r.finite, "audio finite");
  }

  // --------------------------------------------------------------------------
  std::printf("-- slice mode (Krypt Offset)\n");
  {
    Rig r;
    // a 2 s loop: auto = 4 beats (120 BPM). Song at 60 BPM: it lasts 4 s
    r.setSample(0, tone(330.0, sr, 2.0));
    r.pad(0, pf_mode, float(kModeSlice));
    r.eng->setTransport(false, 60.0, 0.0);
    r.eng->trigger(0, 1.f);
    auto x = r.run(5.f);
    const double len = double(lastAbove(x, 0.01f)) / sr;
    check(std::abs(len - 4.0) < 0.1, "a 120 BPM loop follows a 60 BPM song: " + juce::String(len, 2) + " s (want 4)");
    const double f = dominant(x.data() + 24000, 9600, sr);
    check(std::abs(f / 330.0 - 1.0) < 0.01, "stretched, not pitched: " + juce::String(f, 1) + " Hz");
    // START picks the slice: slice 12 of 16 -> the last quarter
    r.eng->setTransport(false, 120.0, 0.0);
    r.pad(0, pf_slices, 6.f); // 16
    r.pad(0, pf_start, 77.f);
    r.eng->trigger(0, 1.f);
    x = r.run(1.f);
    const double len2 = double(lastAbove(x, 0.01f)) / sr;
    check(std::abs(len2 - 0.5) < 0.05, "START 77% = slice 13/16: the hit plays the last 4 slices (" + juce::String(len2, 3)
                                            + " s)");
  }

  // --------------------------------------------------------------------------
  std::printf("-- pads: choke, mute, solo, velocity ranges, LFO\n");
  {
    Rig r;
    for (int p = 0; p < 4; ++p)
    {
      r.setSample(p, tone(400.0 + 100.0 * p, sr, 1.0));
      r.pad(p, pf_grain, 85.f);
    }
    r.eng->trigger(0, 1.f);
    r.run(0.05f);
    r.eng->trigger(0, 1.f);
    r.run(0.02f);
    check(r.eng->live.activeVoices.load() == 1, "a new hit chokes the previous one of its pad");
    r.eng->allNotesOff();
    r.run(0.05f);
    r.pad(1, pf_mute, 1.f);
    r.eng->trigger(1, 1.f);
    auto x = r.run(0.2f);
    // (what is left is the DC blocker discharging after the choke of pad 1, -110 dB)
    check(rmsOf(x.data(), x.size()) < 1e-4, "a muted pad is silent");
    r.pad(1, pf_mute, 0.f);
    r.pad(2, pf_solo, 1.f);
    r.eng->trigger(1, 1.f);
    r.eng->trigger(2, 1.f);
    x = r.run(0.3f);
    const double a5 = amplitudeAt(x.data() + 2400, 9600, 500.0, sr), a6 = amplitudeAt(x.data() + 2400, 9600, 600.0, sr);
    check(a6 > 0.1 && a5 < 1e-3, "solo: only the solo pad sounds");
    r.pad(2, pf_solo, 0.f);
    r.eng->allNotesOff();
    r.run(0.05f);

    // Krypt Rnge / Phs on pitch: range 100% = +-24 st around the pad value
    r.eng->setParam(modRange(kDynPitch), 50.f); // +-12 st
    r.eng->trigger(3, 1.f);
    x = r.run(0.3f);
    const double fHi = dominant(x.data() + 2400, 9600, sr);
    r.eng->trigger(3, 0.f + 1e-4f);
    x = r.run(0.3f);
    const double fLo = dominant(x.data() + 2400, 9600, sr);
    r.eng->setParam(modPhase(kDynPitch), 100.f);
    r.eng->trigger(3, 1.f);
    x = r.run(0.3f);
    const double fInv = dominant(x.data() + 2400, 9600, sr);
    check(std::abs(fHi / 1400.0 - 1.0) < 0.01 && std::abs(fLo / 350.0 - 1.0) < 0.01,
          "velocity range: hard hit +12 st (" + juce::String(fHi, 0) + "), soft -12 st (" + juce::String(fLo, 0) + ")");
    check(std::abs(fInv / 350.0 - 1.0) < 0.01, "PHASE 180 deg turns it round: hard hit -12 st (" + juce::String(fInv, 0) + ")");
    r.eng->setParam(modRange(kDynPitch), 0.f);
    r.eng->setParam(modPhase(kDynPitch), 0.f);

    // LFO 1 -> pitch, square, 1/4 at 120 BPM: alternates every 250 ms
    r.eng->setParam(lfo1Dest, float(1 + kDynPitch));
    r.eng->setParam(lfo1Len, 2.f); // 1/4
    r.eng->setParam(lfo1Shape, float(kLfoSquare));
    r.eng->setParam(lfo1Depth, 50.f); // +-12 st
    r.eng->setTransport(true, 120.0, 0.0);
    r.pad(3, pf_decay, 100.f);
    r.eng->trigger(3, 0.5f);
    x = r.run(0.5f);
    const double fA = dominant(x.data() + 1200, 9600, sr), fB = dominant(x.data() + 13200, 9600, sr);
    check(std::abs(fA / 1400.0 - 1.0) < 0.02 && std::abs(fB / 350.0 - 1.0) < 0.02,
          "LFO square on PITCH (song locked): " + juce::String(fA, 0) + " / " + juce::String(fB, 0) + " Hz");
    r.eng->setParam(lfo1Dest, 0.f);
    check(r.finite, "audio finite");
  }

  // --------------------------------------------------------------------------
  std::printf("-- START .. END\n");
  {
    const auto r1 = playRegion(0.f, 1.f, 0.3f, kModeGrain, 6, 0.01);
    const auto r2 = playRegion(0.1f, 0.3f, 0.5f, kModeGrain, 6, 0.01);
    const auto r3 = playRegion(0.1f, 0.3f, 0.95f, kModeGrain, 6, 0.01);
    const auto r4 = playRegion(0.f, 0.3f, 0.f, kModeSlice, 2, 0.01); // 4 slices
    const auto r5 = playRegion(0.5f, 0.2f, 0.5f, kModeGrain, 6, 0.01);
    check(std::abs(r1.lo - 0.3) < 1e-6 && r1.hi == 1.0, "END 100 %: to the end of the sample, whatever START does");
    check(std::abs(r2.lo - 0.5) < 1e-6 && std::abs(r2.hi - 0.7) < 1e-6 && r3.hi == 1.0,
          "a moved START drags the selection along (length kept, clipped at the end)");
    check(r4.lo == 0.0 && std::abs(r4.hi - 0.5) < 1e-9, "SLICE: END rounded up to a slice edge");
    check(r5.hi - r5.lo >= 0.01 - 1e-9, "END before START: the shortest selection, never nothing");

    auto play = [&](int mode, float st, float en, bool rev, float vel, std::vector<float>& out, float rangeStart = 0.f) {
      Rig r;
      r.setSample(0, quarters(sr, 1.0));
      r.pad(0, pf_mode, float(mode));
      r.pad(0, pf_grain, 85.f);
      r.pad(0, pf_start, st);
      r.pad(0, pf_end, en);
      r.pad(0, pf_reverse, rev ? 1.f : 0.f);
      r.eng->setParam(modRange(kDynStart), rangeStart);
      r.eng->trigger(0, vel);
      out = r.run(1.2f);
      return r.finite;
    };
    std::vector<float> x;
    for (int mode : {kModeTape, kModeGrain})
    {
      const juce::String m = mode == kModeTape ? "TAPE" : "GRAIN";
      play(mode, 25.f, 50.f, false, 1.f, x);
      const double len = double(lastAbove(x, 0.01f)) / sr;
      const double f = dominant(x.data() + 1200, 9600, sr);
      check(std::abs(len - 0.25) < 0.012 && std::abs(f / 600.0 - 1.0) < 0.01,
            m + " START 25 % END 50 %: the second quarter only (" + juce::String(f, 0) + " Hz, " + juce::String(len, 3) + " s)");
      // END cuts without a click: the last 5 ms move like the tone, no jump
      // (a hard cut of this 600 Hz tone jumps by up to 0.5; the tone itself moves by 0.04 per sample)
      const auto e = lastAbove(x, 0.01f);
      float jump = 0.f, tone = 0.f;
      for (size_t i = e - 480; i <= e + 240; ++i) jump = std::max(jump, std::abs(x[i] - x[i - 1]));
      for (size_t i = 4800; i < 5280; ++i) tone = std::max(tone, std::abs(x[i] - x[i - 1]));
      check(jump <= tone * 1.05f, m + " END inside the sample: no click (largest step " + juce::String(jump, 3)
                                       + ", the tone " + juce::String(tone, 3) + ")");
    }
    play(kModeGrain, 25.f, 75.f, true, 1.f, x);
    const double fa = dominant(x.data() + 1200, 9600, sr), fb = dominant(x.data() + 13200, 9600, sr);
    check(std::abs(fa / 900.0 - 1.0) < 0.01 && std::abs(fb / 600.0 - 1.0) < 0.01,
          "REVERSE plays the selection from END to START (" + juce::String(fa, 0) + " then " + juce::String(fb, 0) + " Hz)");
    play(kModeTape, 0.f, 25.f, false, 1.f, x, 50.f);
    const double fv = dominant(x.data() + 1200, 9600, sr);
    const double lv = double(lastAbove(x, 0.01f)) / sr;
    check(std::abs(fv / 600.0 - 1.0) < 0.01 && std::abs(lv - 0.25) < 0.012,
          "velocity on START slides the selection (" + juce::String(fv, 0) + " Hz, " + juce::String(lv, 3) + " s)");
    {
      Rig r;
      r.setSample(0, quarters(sr, 1.0)); // 1 s = 2 beats at 120 BPM
      r.pad(0, pf_mode, float(kModeSlice));
      r.pad(0, pf_slices, 2.f); // 4
      r.pad(0, pf_end, 30.f);
      r.eng->setTransport(false, 120.0, 0.0);
      r.eng->trigger(0, 1.f);
      x = r.run(1.2f);
      const double ls = double(lastAbove(x, 0.01f)) / sr;
      check(std::abs(ls - 0.5) < 0.03, "SLICE END 30 % with 4 slices: two slices played (" + juce::String(ls, 3) + " s)");
    }
  }

  // --------------------------------------------------------------------------
  std::printf("-- reverb per pad\n");
  {
    Rig r;
    r.eng->setParam(revMix, 100.f);
    r.setSample(0, tone(800.0, sr, 0.05));
    r.pad(0, pf_send, 100.f);
    r.pad(0, pf_size, 80.f);
    r.eng->trigger(0, 1.f);
    auto x = r.run(1.f);
    check(rmsOf(x.data() + 24000, 4800) > 1e-3, "SEND: the pad reverb rings after the hit");
    check(r.finite, "audio finite");
    Rig dry;
    dry.eng->setParam(revMix, 100.f);
    dry.setSample(1, tone(800.0, sr, 0.05));
    dry.eng->trigger(1, 1.f);
    x = dry.run(1.f);
    check(rmsOf(x.data() + 24000, 4800) < 1e-6, "no send: dry only");
  }

  // --------------------------------------------------------------------------
  std::printf("-- CPU\n");
  {
    Rig r;
    for (int p = 0; p < kNumPads; ++p)
    {
      r.setSample(p, tone(150.0 + 37.0 * p, sr, 3.0));
      r.pad(p, pf_send, 40.f);
      r.pad(p, pf_pitch, float((p % 5) - 2) * 3.f);
      r.pad(p, pf_grain, 30.f);
      r.pad(p, pf_cutoff, 70.f);
      r.pad(p, pf_reso, 30.f);
    }
    r.eng->setParam(revMix, 60.f);
    r.eng->setParam(timeJitter, 30.f);
    r.eng->setParam(pitchJitter, 20.f);
    // every pad hit again and again (1/32 notes at 120 BPM, a third of the pads each time)
    const auto t = std::chrono::steady_clock::now();
    std::vector<float> L(512), R(512);
    int step = 0;
    for (int pos = 0; pos < int(10.f * r.sr); pos += 512)
    {
      if (pos / 3000 != step)
      {
        step = pos / 3000;
        for (int l = 0; l < kNumPads; ++l)
          if ((step + l) % 3 == 0) r.eng->trigger(l, 0.8f);
      }
      r.eng->process(L.data(), R.data(), 512);
      for (int i = 0; i < 512; ++i) r.finite = r.finite && std::isfinite(L[size_t(i)]);
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
    std::printf("   16 pads busy, 16 reverbs, hits every 1/32: %.2f %% of one core\n", secs / 10.0 * 100.0);
    check(secs < 10.0 * 0.35, "CPU (worst case) under 35 % of one core");
    check(r.finite, "audio finite");
  }

  // --------------------------------------------------------------------------
  std::printf("-- processor: pad samples, kits, state\n");
  {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("krypt_test_samples");
    dir.deleteRecursively();
    dir.createDirectory();
    for (int i = 0; i < kNumPads + 2; ++i) writeWav(dir.getChildFile("s" + juce::String(i).paddedLeft('0', 2) + ".wav"), 200.0 + 40.0 * i, 0.4);
    const auto presetDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("krypt_test_presets");
    presetDir.deleteRecursively();
    setenv("KRYPTSYNTH_PRESET_DIR", presetDir.getFullPathName().toRawUTF8(), 1);
    setenv("KRYPTSYNTH_SAMPLE_DIR", dir.getFullPathName().toRawUTF8(), 1);

    auto proc = std::make_unique<KryptProcessor>();
    for (int i = 0; i < 200 && proc->library.isScanning(); ++i) juce::Thread::sleep(20);
    check(proc->library.size() == kNumPads + 2, "database: " + juce::String(proc->library.size()) + " files");
    check(proc->presets.size() == int(factoryKits().size()), "factory kits: " + juce::String(proc->presets.size()));
    proc->setPlayConfigDetails(0, 2, sr, 512);
    proc->prepareToPlay(sr, 512);
    // first start: a kit from the database
    for (int i = 0; i < 100; ++i)
    {
      juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
      if (!proc->anyLoading() && proc->padSample(15) != nullptr) break;
    }
    int loaded = 0;
    for (int p = 0; p < kNumPads; ++p) loaded += proc->padSample(p) != nullptr ? 1 : 0;
    check(loaded == kNumPads, "a new instance fills the 16 pads from the database (" + juce::String(loaded) + ")");

    juce::AudioBuffer<float> buf(2, 512);
    auto block = [&](juce::MidiBuffer midi) {
      buf.clear();
      proc->processBlock(buf, midi);
      double s = 0.0;
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i) s += double(buf.getSample(c, i)) * buf.getSample(c, i);
      return std::sqrt(s / 1024.0);
    };
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 40, 0.9f), 0);
    double e = block(m);
    for (int i = 0; i < 8; ++i) e += block({});
    check(e > 0.01, "MIDI note 40 plays pad 5 through the processor");

    // sample swaps while playing: old samples freed once the audio thread moved on
    for (int i = 0; i < 6; ++i)
    {
      proc->loadPadNow(4, dir.getChildFile("s1" + juce::String(i % 2) + ".wav"));
      juce::MidiBuffer m2;
      m2.addEvent(juce::MidiMessage::noteOn(1, 40, 0.9f), 0);
      block(m2);
    }
    proc->pumpLoader();
    block({});
    juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
    check(proc->retiredCount() == 0, "replaced samples are freed (" + juce::String(proc->retiredCount()) + " left)");

    // kit, state round trip
    proc->set(padParam(2, pf_pitch), 5.f);
    proc->set(padParam(7, pf_mode), float(kModeSlice));
    proc->set(padParam(9, pf_start), 12.5f);
    proc->set(padParam(9, pf_end), 40.f);
    proc->selectedPad = 6;
    juce::MemoryBlock state;
    proc->getStateInformation(state);
    auto other = std::make_unique<KryptProcessor>();
    other->setStateInformation(state.getData(), int(state.getSize()));
    bool same = true;
    for (int p = 0; p < kNumPads; ++p) same = same && other->padFile(p) == proc->padFile(p) && other->padSample(p) != nullptr;
    check(same, "state: the 16 pad samples come back");
    check(std::abs(other->get(padParam(2, pf_pitch)) - 5.f) < 1e-3f && juce::roundToInt(other->get(padParam(7, pf_mode))) == kModeSlice,
          "state: the settings of every pad come back");
    check(std::abs(other->get(padParam(9, pf_start)) - 12.5f) < 1e-3f && std::abs(other->get(padParam(9, pf_end)) - 40.f) < 1e-3f,
          "state: START / END of a pad come back");
    check(other->selectedPad.load() == 6, "state: the selected pad comes back");

    // user kit: save, modify, reload
    const int idx = proc->savePreset("Test Kit");
    check(idx == int(factoryKits().size()), "kit saved after the factory kits (" + juce::String(idx) + ")");
    check(!proc->isPresetModified(), "a saved kit is not modified");
    proc->set(padParam(0, pf_level), 10.f);
    proc->set(padParam(9, pf_end), 90.f);
    proc->loadPadNow(0, dir.getChildFile("s17.wav"));
    check(proc->isPresetModified(), "changes mark the kit modified");
    proc->loadProgram(idx);
    for (int i = 0; i < 100 && proc->anyLoading(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    proc->pumpLoader();
    check(std::abs(proc->get(padParam(0, pf_level)) - 80.f) < 1e-3f && std::abs(proc->get(padParam(9, pf_end)) - 40.f) < 1e-3f
              && proc->padFile(0).getFileName() == other->padFile(0).getFileName(),
          "loading the kit brings back the settings, START / END and samples");
    // factory kit: settings, the samples stay
    const auto keepFile = proc->padFile(0);
    proc->loadProgram(2); // Slice Mangler
    check(proc->padFile(0) == keepFile && juce::roundToInt(proc->get(padParam(3, pf_mode))) == kModeSlice,
          "factory kit: settings, the samples stay");
    proc->initSound();
    check(std::abs(proc->get(padParam(3, pf_end)) - 100.f) < 1e-3f && proc->padFile(0) == keepFile,
          "INIT resets the settings, keeps the samples");
    proc->randomValues(0);
    proc->randomMods(1);
    proc->deletePreset(idx);
    other.reset();
    proc.reset();
    dir.deleteRecursively();
    presetDir.deleteRecursively();
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL OK", failures, failures == 1 ? "" : "s");
  return failures;
}
