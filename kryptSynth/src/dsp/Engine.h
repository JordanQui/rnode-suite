// KryptSynth engine: 16 pads played by 16 MIDI notes, 32 voices (a pad is
// monophonic, a new hit chokes its previous one in 3 ms, like a Krypt
// channel), the two LFOs (locked to the song position), one reverb per pad,
// output stage.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "Analog.h"
#include "Effects.h"
#include "LineAmp.h"
#include "Params.h"
#include "SampleData.h"
#include "Voice.h"

namespace krypt
{

// Written by the audio thread, read by the editor.
struct LiveState
{
  static constexpr int kMaxShownGrains = 256;
  std::array<std::atomic<float>, kNumPads> padLevel{}, padPos{}, padVel{};
  std::array<std::atomic<int>, kNumPads> padHits{};
  std::array<std::atomic<float>, kNumPads * kNumDyn> padDyn{}; // modulated values of the playing voice (-1: idle)
  std::array<std::atomic<float>, kMaxShownGrains> grainPos{}, grainAmp{};
  std::array<std::atomic<int>, kMaxShownGrains> grainPad{};
  std::atomic<int> grainCount{0};
  std::array<std::atomic<float>, 2> lfo{};
  std::atomic<int> activeVoices{0};
  std::atomic<float> peak{0.f};
  std::array<std::atomic<unsigned long long>, kNumPads> padSeq{}; // sample played by every pad (load order)
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

class Engine
{
public:
  static constexpr int kMaxVoices = 32;

  Engine();
  void prepare(double sampleRate); // allocates
  void reset();

  void setParam(int id, float v) { p[size_t(id)] = v; }
  float getParam(int id) const { return p[size_t(id)]; }
  const float* params() const { return p.data(); }

  // audio thread. A sample stays valid until another one is set on its pad
  // (the voices of the pad stop at once when it changes).
  void setPadSample(int pad, const SampleData* s);
  const SampleData* padSample(int pad) const { return pads[size_t(pad)]; }

  // MIDI: the 16 notes from Base Note trigger the 16 pads
  void noteOn(int channel, int note, float velocity);
  void noteOff(int channel, int note);
  void allNotesOff();
  void controller(int channel, int cc, float v); // 0..1
  int padOfNote(int note) const;
  void trigger(int pad, float velocity, int note = -1);
  bool padAudible(int pad) const;

  // host transport, once per host block (before process)
  void setTransport(bool playing, double bpm, double ppq);
  double tempo() const { return bpm; }

  void process(float* outL, float* outR, int n);

  LiveState live;
  const Voice& voice(int i) const { return voices[size_t(i)]; }

private:
  void renderChunk(float* outL, float* outR, int n);
  void computeLfos();
  void publish(int n);
  VoiceCtx ctx(int n) const;
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }
  double beatNow() const { return hostPlaying ? hostBeat : freeBeat; }

  std::array<float, kNumParams> p{};
  std::array<const SampleData*, kNumPads> pads{};
  float hostSr = 48000.f;

  std::array<Voice, kMaxVoices> voices;
  uint64_t ageCounter = 0;
  std::array<PadReverb, kNumPads> reverbs;
  float revInL[kNumPads][kChunk]{}, revInR[kNumPads][kChunk]{};
  bool revHasIn[kNumPads]{};
  float padSizeNorm[kNumPads]{}; // reverb size of the last hit (velocity included)
  float lfoMod[kNumPads * kNumDyn]{};

  // clocks (LFOs, slice mode)
  bool hostPlaying = false;
  double bpm = 120.0;
  double hostBeat = 0.0; // song position (quarter notes)
  double freeBeat = 0.0; // free running clock (transport stopped)

  float mixL[kChunk]{}, mixR[kChunk]{};
  DcBlocker dcL, dcR;
  LineAmp lineAmp; // line output amplifier (always on)
  float volSm = 0.f;
  int scopeDecim = 0, publishCount = 0;
};

} // namespace krypt
