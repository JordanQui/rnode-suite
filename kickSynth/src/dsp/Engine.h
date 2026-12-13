// KickSynth engine: the kick track of the MDM1 played from the keyboard.
// Every key strikes a new hit and closes the gate of the previous one, which
// rings out with its release (main.scd: prev.set(\gate, 0)), so tails
// overlap like in the studio. Velocity / mod wheel / aftertouch as in the
// MDM1, pitch bend and microtuning added. Then the MDM1 channel strip, the
// level, the output coupling and amplifier; oversampled engine and
// decimation, live state for the editor. Computes in 64 bits (Real.h); the
// parameters and the live state for the editor stay in 32 bits.
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "Analog.h"
#include "LineAmp.h"
#include "Oversampling.h"
#include "Params.h"
#include "Strip.h"
#include "Voice.h"

namespace kck
{

// Written by the audio thread, read by the editor.
struct LiveState
{
  std::atomic<float> peak{0.f};
  std::atomic<float> distIn{0.f};   // peak into the distortion (last block)
  std::atomic<float> distGate{0.f}; // noise gate gain 0..1 (last hit)
  std::atomic<float> wheel{0.f}, touch{0.f}, env{0.f}, hz{0.f};
  std::atomic<int> triggers{0}; // incremented on every hit (trigger LED)
  std::atomic<int> note{-1};    // last key, -1 = none held
  std::atomic<int> voices{0};   // sounding hits
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
  // the last hit, one point every kHitStep seconds: output peak and the
  // instantaneous frequency of the engine (sweep)
  static constexpr int kHitSize = 600;
  static constexpr float kHitStep = 0.0025f; // 1.5 s
  std::array<std::atomic<float>, kHitSize> hitAmp{}, hitHz{};
  std::atomic<int> hitLen{0}, hitId{0};
};

class Engine
{
public:
  static constexpr int kVoices = 8;

  Engine();

  void prepare(double sampleRate);
  void reset();

  void setParam(int id, float value) { p[size_t(id)] = value; }
  float getParam(int id) const { return p[size_t(id)]; }
  void loadDefaults();

  void noteOn(int note, float velocity);
  void noteOff(int note);
  void allNotesOff();
  void pitchBend(float v);          // -1..1
  void controller(int cc, float v); // 0..1
  void channelPressure(float v);    // 0..1
  void polyPressure(int note, float v);
  void hit(float velocity); // TRIGGER button: strikes at the last key

  void setTuningTable(const real* table) { std::copy(table, table + 128, tuningTable.begin()); }

  // renders n samples (64-bit, see Real.h)
  void process(real* outL, real* outR, int n);

  LiveState live;

private:
  static constexpr int kHostChunk = 64;
  static constexpr int kMaxOversampling = 4;
  void applyOversampling(int index);
  void syncRate()
  {
    if (pi(oversampling) != osIndex) applyOversampling(pi(oversampling));
  }
  void strike(int note, float velocity);
  VoiceControl control();
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }

  std::array<float, kNumParams> p{};
  real hostSr = 48000, sr = 48000;
  int osFactor = 1, osIndex = -1;
  Ctx ctx;

  static constexpr int kPool = kVoices + 2; // + spares for the fades
  std::array<Voice, kPool> voices;
  int current = -1; // voice of the last hit
  uint64_t stamp = 0;
  Rng rng;
  std::vector<int> held; // keys down
  int lastNote = kRefNote;
  real bend = 0, wheel = 0, touch = 0;
  bool sustain = false;
  std::vector<int> sustained;
  std::array<real, 128> tuningTable{};
  float slotPos[kNumSlots]{}, velDepth[kNumSlots]{}, wheelDepth[kNumSlots]{};

  real bufL[kHostChunk * kMaxOversampling]{}, bufR[kHostChunk * kMaxOversampling]{};
  real tmp[kHostChunk * 2]{};
  HalfbandDecimator decLong[2], decShort[2];
  Strip strip;
  real level = 0, levelCoef = 1; // OUTPUT fader, RC smoothed
  bool levelInit = false;
  DcBlock dc[2];
  LineAmp lineAmp; // line output amplifier of the track (Analog Character)
  int scopeDecim = 0;
  // hit recorder
  int hitCount = 0, hitPos = 0, hitStepSamples = 120;
  real hitPeak = 0;
};

} // namespace kck
