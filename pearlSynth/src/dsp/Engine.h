// PearlSynth engine: the single SY-1 channel assigned to the keyboard (mono,
// last-note priority, every new key strikes the drum), glide, bend, tuning
// table, the back end (Evolver distortion + gate, level, output stage),
// oversampling and decimation, live state for the editor.
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "Distortion.h"
#include "MLDSPFilters.h"
#include "Oversampling.h"
#include "Params.h"
#include "Voice.h"

namespace prl
{

// Written by the audio thread, read by the editor.
struct LiveState
{
  std::atomic<float> eg1{0.f}, eg2{0.f}, lfo{0.f}, cut1{0.f}, cut2{0.f}, res{0.f}, pitchHz{kRefHz};
  std::atomic<float> peak{0.f};
  std::atomic<float> distIn{0.f};   // peak into the distortion (last block)
  std::atomic<float> distGate{0.f}; // noise gate gain 0..1
  std::atomic<int> triggers{0}; // incremented on every hit (trigger LED)
  std::atomic<int> note{-1};    // sounding key, -1 = none held
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

class Engine
{
public:
  Engine();

  void prepare(double sampleRate);
  void reset();

  void setParam(int id, float value) { p[size_t(id)] = value; }
  float getParam(int id) const { return p[size_t(id)]; }
  void loadDefaults();

  void noteOn(int note, float velocity);
  void noteOff(int note);
  void allNotesOff();
  void pitchBend(float v);           // -1..1
  void controller(int cc, float v);  // 0..1
  void hit(float velocity);          // TRIGGER button: strikes at the current pitch

  void setTuningTable(const float* table) { std::copy(table, table + 128, tuningTable.begin()); }

  void process(float* outL, float* outR, int n);

  LiveState live;

  double vcfIterations() const { return voice.vcfIterations(); } // tests

private:
  static constexpr int kHostChunk = 64;
  static constexpr int kMaxOversampling = 4;
  void applyOversampling(int index);
  // engine rate follows the Oversampling setting (before any key event, so a
  // note arriving in the same block is not lost by the reset)
  void syncRate()
  {
    if (pi(oversampling) != osIndex) applyOversampling(pi(oversampling));
  }
  void strike(float velocity);
  void updateKeyboardCv(int nEngine);
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }

  std::array<float, kNumParams> p{};
  float hostSr = 48000.f, sr = 48000.f;
  int osFactor = 1, osIndex = -1;

  Voice voice;
  std::vector<int> held; // key stack
  int note = 60;
  float bend = 0.f, wheel = 0.f;
  bool sustain = false;
  std::vector<int> sustained;
  float kbdCv = 0.f;    // glided keyboard CV, semitones from C4
  bool kbdInit = false;
  std::array<float, 128> tuningTable{};

  float buf[kHostChunk * kMaxOversampling]{};
  float tmp[kHostChunk * 2]{};
  HalfbandDecimator decLong, decShort;
  DistortionGate dist;
  float level = 0.f, levelCoef = 1.f; // OUTPUT fader, RC smoothed
  bool levelInit = false;
  ml::DCBlocker<float> dc;
  ml::DCBlocker<float>::Coeffs dcCoeffs{0.999f};
  int scopeDecim = 0;
};

} // namespace prl
