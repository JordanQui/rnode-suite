// GranuSynth engine: Poly / MPE / Mono voice handling (sound only under a MIDI
// gate), shared clocks (free LFOs, free scan), modulation matrix, grain
// window, per voice oversampled analog stage summed and decimated, then
// delay, reverb and the output stage.
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "Analog.h"
#include "Effects.h"
#include "Modulation.h"
#include "Params.h"
#include "SampleData.h"
#include "Spectral.h"
#include "Voice.h"

namespace granu
{

// Written by the audio thread, read by the editor.
struct LiveState
{
  static constexpr int kMaxVoices = 16;
  static constexpr int kMaxShownGrains = 768;
  // grains playing (read position, window level, display lane)
  std::array<std::atomic<double>, kMaxShownGrains> grainPos{}, grainAmp{}, grainLane{};
  std::atomic<int> grainCount{0};
  // per voice: centre of the spawn area / spectral block (-1: voice idle)
  std::array<std::atomic<double>, kMaxVoices> playhead{}, frame{}, voiceAmp{};
  std::atomic<int> displayVoice{0};
  std::atomic<double> sprayWidth{0.0};
  std::atomic<int> grainDiv{-1}; // display voice: tempo division played (-1: free rate)
  std::atomic<int> scanDiv{-1};  // display voice: scan division (-1: free speed)
  std::array<std::atomic<double>, kNumSources> src{};  // display voice
  std::array<std::atomic<double>, kNumDests> dst{};    // display voice, normalised
  std::array<std::atomic<double>, kSpecBands> spectrum{};
  std::atomic<int> activeVoices{0}, activeGrains{0};
  std::atomic<double> peak{0.0};
  std::atomic<unsigned long long> sampleSeq{0};
  // output oscilloscope (mono, every 2nd sample)
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<double>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

class Engine
{
public:
  static constexpr int kMaxVoices = 16;

  Engine();
  void prepare(double sampleRate); // allocates
  void reset();

  void setParam(int id, double v) { p[size_t(id)] = v; }
  double getParam(int id) const { return p[size_t(id)]; }
  const double* params() const { return p.data(); }

  // audio thread: the sample stays valid until another one is set
  void setSample(const SampleData* s);
  const SampleData* sample() const { return smp; }

  // MIDI, channel 0..15 (channel 0 = MPE master channel)
  void noteOn(int channel, int note, double velocity);
  void noteOff(int channel, int note);
  void allNotesOff();
  void pitchBend(int channel, double v); // -1..1
  void controller(int channel, int cc, double v); // 0..1
  void channelPressure(int channel, double v);
  void polyPressure(int channel, int note, double v);

  // host transport, once per host block (before process)
  void setTransport(bool playing, double bpm, double ppq);

  // microtuning: MIDI note -> fractional pitch (audio thread, no allocation)
  void setTuningTable(const double* table) { std::copy(table, table + 128, tuningTable.begin()); }

  void process(double* outL, double* outR, int n);

  LiveState live;
  const Voice& voice(int i) const { return voiceArr[size_t(i)]; }

private:
  void applyOversampling(int index);
  void renderChunk(double* outL, double* outR, int n);
  void postProcess(double* outL, double* outR, int n);
  void publish(int n);
  Voice* allocate(int channel, int note);
  bool anyKeyHeld() const;
  void noteOffInternal(int channel, int note);
  bool scanReset(bool firstNote) const;
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }
  int mode() const { return std::clamp(pi(playMode), 0, 2); }
  int voiceCount() const { return mode() == kPlayMono ? 1 : std::clamp(pi(voices), 1, kMaxVoices); }
  double notePitch(int note) const { return tuningTable[size_t(std::clamp(note, 0, 127))]; }

  std::array<double, kNumParams> p{};
  const SampleData* smp = nullptr;
  double hostSr = 48000.0;
  int osFactor = 1, osIndex = -1;
  int lastMode = -1;

  std::array<Voice, kMaxVoices> voiceArr;
  uint64_t ageCounter = 0;
  int displayVoice = 0;
  std::vector<int> held; // mono note stack
  std::vector<std::pair<int, int>> sustained;
  bool sustain = false;
  double lastPitch = 60.0;

  // controllers
  double modWheel = 0.0, bend = 0.0, pressure = 0.0, timbre = 0.0;
  double chBend[16]{}, chPressure[16]{}, chTimbre[16]{};

  // shared clocks / tables
  bool hostPlaying = false;
  double hostBpm = 120.0;
  double beatPos = 0.0; // song position (quarter notes), free running when stopped
  Lfo lfo[2];
  double freeScan = 0.0;
  std::array<double, kWinSize + 1> window{};
  double shownTilt = -9.0, shownCurve = -9.0;
  std::array<ModEntry, kNumSources * kNumDests> mods{};
  SpectralShared spectral;
  std::array<double, 128> tuningTable{};

  // mix at the engine rate, decimators
  double mixL[kChunk * kMaxOversampling]{}, mixR[kChunk * kMaxOversampling]{};
  HalfbandDecimator decLong[2], decShort[2];

  // back end (host rate)
  StereoDelay delay;
  FdnReverb reverb;
  DcBlocker dcL, dcR;
  ac::AnalogOutput analogOut; // analog character: output stage
  double volSm = 0.0;
  int scopeDecim = 0, publishCount = 0;
};

} // namespace granu
