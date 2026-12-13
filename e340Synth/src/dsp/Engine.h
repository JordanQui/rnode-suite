// E340 engine: eight voices, the line amplifier they share, the back end of
// the suite (Evolver distortion, level), oversampling, keyboard (poly, mono,
// legato, MPE), live state for the editor.
// The clouds run in 32-bit float over 32-bit integer phases, the bus and the
// line amplifier in 64-bit float.
#pragma once

#include <array>
#include <atomic>

#include "Analog.h"
#include "Distortion.h"
#include "Params.h"
#include "Voice.h"

namespace e340
{

// Written by the audio thread, read by the editor
struct LiveState
{
  std::atomic<double> peak{0.}, pitchHz{0.};
  std::atomic<double> distIn{0.}, distGate{0.};
  std::atomic<int> note{-1}, voices{0}, count{8};
  std::array<std::atomic<float>, kNumSources> src{};
  std::array<std::atomic<float>, 8> phase{}, ratio{}; // of the voice played last: phases, frequencies relative to the pitch
  std::atomic<float> order{0.f}, envelope{0.f}, gate{0.f}, loop{0.f}, bias{0.f};
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<double>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

class Engine
{
public:
  static constexpr int kVoices = 8;
  Engine();

  void prepare(double sampleRate);
  void reset();

  void setParam(int id, double value)
  {
    if (p[size_t(id)] == value) return;
    p[size_t(id)] = value;
    if (id >= kMatrix) matrixDirty = true;
  }
  double getParam(int id) const { return p[size_t(id)]; }
  void loadDefaults();
  double latency() const { return latencySamples; } // host samples

  // MIDI, channel 0..15. In MPE mode channel 0 is the master channel (and a
  // plain keyboard), the others carry one note each with its own bend,
  // pressure, slide and wheel.
  void noteOn(int channel, int note, double velocity);
  void noteOff(int channel, int note);
  void allNotesOff();
  void pitchBend(int channel, double v);          // -1..1
  void controller(int channel, int cc, double v); // 0..1
  void channelPressure(int channel, double v);    // 0..1
  void polyPressure(int channel, int note, double v);

  void setTuningTable(const double* table) { std::copy(table, table + 128, tuningTable.begin()); }
  void setTransport(bool playing, double bpm, double ppq);

  void process(double* outL, double* outR, int n);
  void process(float* outL, float* outR, int n);

  const Voice& voice(int i) const { return voice_[size_t(i)]; } // tests
  LiveState live;

private:
  static constexpr int kBlock = 16; // control period, host samples
  static constexpr int kMaxOs = 4;

  struct HeldNote { int note = -1, channel = 0; float velocity = 0.f; };
  struct Channel16 { float bend = 0.f, pressure = 0.f, slide = 0.f, wheel = 0.f; };

  int pi(int id) const { return int(std::lround(p[size_t(id)])); }
  bool perNote(int channel) const { return channel != 0 && pi(playMode) == 1; }
  void applyOversampling(int index);
  void rebuildMatrix();
  void followModes();
  void fillContext(int n);
  Voice& pickVoice(int note, int channel);
  void startNote(Voice& v, int note, int channel, float velocity, bool restart);
  void releaseVoice(Voice& v);
  void pushHeld(int note, int channel, float velocity);
  void dropHeld(int note, int channel);

  std::array<double, kNumParams> p{};
  bool matrixDirty = true;
  std::array<BlockContext::Cell, kNumSources * kNumDests> cells{};
  int numCells = 0;

  double hostSr = 48000., latencySamples = 0.;
  int osIndex = -1, osFactor = 2;

  std::array<Voice, kVoices> voice_;
  uint32_t clock = 0;
  int lastVoice = 0;
  double lastPitch = 60.;
  std::array<HeldNote, 16> heldNotes{}; // mono: keys still down, the last one on top
  int numHeld = 0;
  std::array<double, 128> tuningTable{};

  std::array<Channel16, 16> chan{}; // member channels (MPE)
  float bend = 0.f, wheel = 0.f, pressure = 0.f, slide = 0.f, breath = -1.f, foot = -1.f; // -1 = never received
  float expression = 1.f, expNow = 1.f, sBreath = 0.f, sFoot = 0.f;
  double globalBend = 0.;
  bool pedal = false;
  int lastPlayMode = 1, lastKeyMode = 0;

  // movement
  std::array<double, 2> lfoPhase{};
  std::array<uint32_t, 2> lfoCount{};
  bool playing = false;
  double bpm = 120., ppq = 0.;

  BlockContext ctx;
  LineAmp amp;
  DistortionGate dist[2];
  Halfband dn1, dn2;
  d2 bus[kBlock * kMaxOs]{};
  d2 dcX{}, dcY{};
  double dcK = 0.999, outNow = 0., outPrev = 0.;
  bool smoothInit = false;
  double idle = 1e9;
  int scopeDecim = 0;
};

} // namespace e340
