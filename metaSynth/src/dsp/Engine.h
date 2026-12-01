// MetaSynth engine: Mono / Poly voice handling (sound only under a MIDI gate), the curve clocks,
// oversampling, and the shared back end (Resochord, delay, reverb).
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "Analog.h"
#include "Curve.h"
#include "Effects.h"
#include "Params.h"
#include "Voice.h"

namespace meta
{

// Written by the audio thread, read by the editor.
struct LiveState
{
  std::array<std::atomic<float>, kNumFaders> norm{};  // effective fader positions (0..1)
  std::array<std::atomic<float>, kNumFaders> phase{}; // curve phases
  std::atomic<int> activeVoices{0};
  std::atomic<float> peak{0.f};
  // output oscilloscope (mono, every 2nd sample), ring buffer
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

class Engine
{
public:
  static constexpr int kMaxVoices = 8;

  Engine();
  void prepare(double sampleRate);
  void reset();

  void setParam(int id, float v) { p[size_t(id)] = v; }
  float getParam(int id) const { return p[size_t(id)]; }
  const float* params() const { return p.data(); }
  void setCurves(const CurveTables* t) { curves = t; }

  // MIDI (channel ignored, notes are global)
  void noteOn(int note, float velocity);
  void noteOff(int note);
  void allNotesOff();
  void pitchBend(float v); // -1..1
  void sustainPedal(bool down);
  void setTransport(bool playing, double bpm, double ppq);

  // microtuning: MIDI note -> fractional pitch (audio thread, no allocation)
  void setTuningTable(const float* table) { std::copy(table, table + 128, tuningTable.begin()); }

  void process(float* outL, float* outR, int n);

  LiveState live;

private:
  static constexpr int kHostChunk = 64;
  static constexpr int kMaxOsIndex = 4; // 1x..16x (16x: reference for the quality bench)
  static constexpr int kMaxOversampling = 1 << kMaxOsIndex;

  void applyOversampling(int index);
  void renderBlock(float* outL, float* outR, int n);
  void postProcess(float* outL, float* outR, int n);
  void updateCurveClocks(float dt);
  void retrigGlobalCurves();
  Voice* allocate(int note);
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }
  int mode() const { return std::clamp(pi(playMode), 0, 1); }
  bool curveOn(int fader) const { return pi(curveParam(fader, kCurveMode)) != kModeOff; }
  float notePitch(int note) const { return tuningTable[size_t(std::clamp(note, 0, 127))]; }

  std::array<float, kNumParams> p{};
  const CurveTables* curves = nullptr;
  float hostSr = 48000.f;
  float sr = 48000.f;
  int osFactor = 1, osIndex = -1;
  int block = 32;
  int lastMode = -1;

  std::array<Voice, kMaxVoices> voiceArr;
  uint64_t ageCounter = 0;
  int displayVoice = 0;
  std::vector<int> held; // held keys, in order
  std::vector<int> sustained;
  bool sustain = false;
  float lastPitch = 48.f, lastVelocity = 0.8f;
  float bend = 0.f;

  // curve clocks: free running phase of every curve, global fader values
  std::array<double, kNumFaders> freePhase{}; // double: a 10 min cycle keeps its exact speed
  std::array<double, kNumFaders> gPhase{};    // global faders (Retrig / One-shot)
  std::array<float, kNumFaders> gVal{}, gNorm{}, gShown{};
  std::array<Smooth2, kNumFaders> gSm{}; // de-click of the global curve values
  bool gSnap = true;
  bool hostPlaying = false;
  double hostBpm = 120.0, hostPpq = 0.0;

  // oversampling FIFO + decimators
  float fifoL[kMaxBlock + kHostChunk * kMaxOversampling]{}, fifoR[kMaxBlock + kHostChunk * kMaxOversampling]{};
  int fifoFill = 0;
  // halfband cascade: stage s takes the rate from 2^(s+1) to 2^s x host rate
  HalfbandDecimator dec[kMaxOsIndex][2];
  float decTmp[2][2][kHostChunk * kMaxOversampling / 2]{};
  float mixL[kMaxBlock]{}, mixR[kMaxBlock]{};

  // back end (host rate)
  Resochord reso;
  StereoDelay delay;
  FdnReverb reverb;
  DcBlocker dcL, dcR;
  ac::AnalogOutput analogOut; // analog character: output stage
  int resoKey = 48; // root key of the Resochord (last note)
  std::array<float, 128> tuningTable{};
  float volSm = 0.f;
  int scopeDecim = 0;
};

} // namespace meta
