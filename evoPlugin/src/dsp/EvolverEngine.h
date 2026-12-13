// Evolver engine: voice allocation (Mono / Poly / MPE), sequencer, shared
// delay + output hack, and the live state the UI displays.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <vector>

#include "Effects.h"
#include "Modules.h"
#include "Params.h"
#include "Voice.h"

namespace evo
{

enum VoiceMode { kModeMono = 0, kModePoly = 1, kModeMpe = 2 };

// Written by the audio thread, read by the editor.
struct LiveState
{
  std::array<std::atomic<float>, kNumDests> mod{};   // modulation offsets of the last played voice
  std::array<std::atomic<float>, 4> lfo{};
  std::array<std::atomic<float>, 3> env{};
  std::array<std::atomic<int>, 4> seqStep{};
  std::atomic<int> activeVoices{0};
  std::atomic<float> peak{0.f};
  // output oscilloscope (mono, every 2nd sample), ring buffer
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

class EvolverEngine
{
public:
  static constexpr int kMaxVoices = 16;

  EvolverEngine();

  void prepare(double sampleRate);
  void reset();

  void setParam(int id, float value) { p[size_t(id)] = value; }
  float getParam(int id) const { return p[size_t(id)]; }
  void loadDefaults();

  // MIDI (channel 0..15)
  void noteOn(int channel, int note, float velocity);
  void noteOff(int channel, int note);
  void allNotesOff();
  void pitchBend(int channel, float v);           // -1..1
  void controller(int channel, int cc, float v);  // 0..1
  void channelPressure(int channel, float v);
  void polyPressure(int channel, int note, float v);

  void setTransport(bool playing, double bpmHost, double ppq);

  // microtuning: MIDI note -> fractional pitch (audio thread, no allocation)
  void setTuningTable(const float* table) { std::copy(table, table + 128, tuningTable.begin()); }

  void process(float* outL, float* outR, int n);

  LiveState live;

private:
  static constexpr int kMaxBlock = 512;    // control block at the engine rate
  static constexpr int kHostChunk = 64;    // host samples per decimation pass
  static constexpr int kMaxOversampling = 8;
  // the factor is lowered at high host rates: the engine never runs above
  // this (8x at 44.1/48k, 4x at 88.2/96k, 2x at 176.4/192k)
  static constexpr float kMaxEngineRate = 400000.f;
  static constexpr float kOutGainMono = 1.4f;
  static constexpr float kOutGainPoly = 0.7f;

  void applyOversampling(int index);
  int factorFor(int index) const;
  void renderBlock(float* outL, float* outR, int n);
  void postProcess(float* outL, float* outR, int n);
  void advanceSequencer(int n);
  void seqStepTrigger();
  void seqStepRelease();
  void fillContext(int n);
  int seqLength(int s) const;
  float stepSeconds() const;
  int pi(int id) const { return int(p[size_t(id)] + (p[size_t(id)] >= 0 ? 0.5f : -0.5f)); }
  int mode() const { return std::clamp(pi(voiceMode), 0, 2); }
  int voiceCount() const { return mode() == kModeMono ? 1 : std::clamp(pi(voices), 1, kMaxVoices); }
  bool midiGates() const { const int t = pi(trigMode); return t == 0 || t == 2 || t == 3; }
  bool glideAllowed(bool legato) const { const int g = pi(glideMode); return !(g == 2 || g == 3) || legato; }
  void noteOffInternal(int channel, int note);
  Voice* allocate(int channel, int note);
  bool anyKeyHeld() const;

  std::array<float, kNumParams> p{};
  float hostSr = 48000.f;
  float sr = 48000.f; // engine rate = hostSr * osFactor
  int osFactor = 1, osIndex = -1;
  int block = 32; // ~1.5 kHz control rate, like the Evolver DSP
  int lastMode = -1;

  // voices
  std::array<Voice, kMaxVoices> voiceArr;
  uint64_t ageCounter = 0;
  int displayVoice = 0;
  GlobalCtx ctx;

  // mono note stack
  std::vector<int> heldNotes;
  // MPE mono (MPE mode, 1 voice): held (channel, note), so that releasing the
  // sounding note goes back to a held one WITH its own channel's expression
  std::vector<std::pair<int, int>> heldMpe;
  std::pair<int, int> selectHeldMpe() const;
  bool mpeMono() const { return mode() == kModeMpe && voiceCount() == 1; }
  int lastNote = 60;
  float lastVelocity = 0.8f;

  // controllers
  float bend = 0.f, modWheel = 0.f, breath = 0.f, foot = 0.f, expression = 1.f, pressure = 0.f, timbre = 0.f;
  float chBendSemis[16]{}, chPressure[16]{}, chTimbre[16]{}, chModWheel[16]{};
  bool sustain = false;
  std::vector<std::pair<int, int>> sustained; // (channel, note)

  // transport / sequencer
  bool hostPlaying = false;
  double hostBpm = 120.0, hostPpq = 0.0;
  double stepPhase = 0.0;
  long long lastHostStep = -1;
  int seqIndex[4]{0, 0, 0, 0};
  float seqValue[4]{0, 0, 0, 0};
  float seqGateLeft = 0.f;
  bool seqGateOn = false;
  bool seqRunning = false;
  float clockMul = 1.f;
  float lfoRef[4]{};

  std::array<float, 128> tuningTable{};

  // shared back end
  Delay3 delay;
  float delayTimes[3]{0.1f, 0.2f, 0.3f};
  float delayBase[3]{0.1f, 0.2f, 0.3f}, delayMod[3]{1.f, 1.f, 1.f};
  // delay time glide (depitch when the time is changed)
  static constexpr float kDelayGlideTime = 0.2f; // s, exponential approach
  static constexpr float kDelayMaxSlew = 0.6f;   // s of delay per s: pitch x0.4 .. x1.6 at most
  float taps[kMaxBlock]{};
  float mixL[kMaxBlock]{}, mixR[kMaxBlock]{};
  Hack hack;
  ml::DCBlocker<double> dcL, dcR; // pole near 1: double keeps the DC removal exact

  // oversampling: engine output FIFO (whole control blocks) and decimators
  float fifoL[kMaxBlock + kHostChunk * kMaxOversampling]{}, fifoR[kMaxBlock + kHostChunk * kMaxOversampling]{};
  int fifoFill = 0;
  // halfband stages: [0] 2x -> 1x, [1] 4x -> 2x, [2] 8x -> 4x
  HalfbandDecimator dec[3][2];

  // effects (host rate)
  JunoChorus chorus;
  HaasDelay haas;
  int scopeDecim = 0;
};

} // namespace evo
