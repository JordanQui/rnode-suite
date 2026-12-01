// PpgSynth engine: Poly / MPE / Mono voice handling (sound only under a MIDI
// gate), the arpeggiator of the Wave 2.2 (tempo synced), the LFO clock,
// modulation matrix, per voice engine-rate rendering summed and decimated,
// then chorus, delay, reverb and the output stage.
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "Analog.h"
#include "Effects.h"
#include "Modulation.h"
#include "Params.h"
#include "Voice.h"
#include "Wavetables.h"

namespace ppg
{

// Written by the audio thread, read by the editor.
struct LiveState
{
  std::array<std::atomic<double>, kNumSources> src{}; // display voice
  std::array<std::atomic<double>, kNumDests> dst{};   // display voice, normalised
  std::atomic<double> posA{-1.}, posB{-1.};         // display voice wave positions (-1: idle)
  std::atomic<double> env1{0.}, env2{0.}, env3{0.}, cutoffHz{0.};
  std::atomic<int> activeVoices{0}, displayVoice{0}, arpNote{-1};
  std::atomic<double> peak{0.};
  std::atomic<unsigned long long> bankSeq{0};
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

  // audio thread: the bank stays valid until another one is set
  void setWaveBank(const WaveBank* b);
  const WaveBank* waveBank() const { return bank; }

  // MIDI, channel 0..15 (channel 0 = MPE master channel)
  void noteOn(int channel, int note, double velocity);
  void noteOff(int channel, int note);
  void allNotesOff();
  void pitchBend(int channel, double v);          // -1..1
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
  int arpStepsPlayed() const { return arpCount; } // tests

private:
  struct ArpKey
  {
    int channel, note;
    double velocity;
  };

  void applyOversampling(int index);
  void renderChunk(double* outL, double* outR, int n);
  void runArp(double beatStart, double beatEnd);
  void arpRelease();
  void postProcess(double* outL, double* outR, int n);
  void publish(int n);
  Voice* allocate(int channel, int note);
  bool anyKeyHeld() const;
  void voiceOn(int channel, int note, double vel);
  void voiceOff(int channel, int note);
  void noteOffInternal(int channel, int note);
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }
  int mode() const { return std::clamp(pi(playMode), 0, 2); }
  bool arpOn() const { return pi(arpMode) != kArpOff && mode() != kPlayMpe; }
  int voiceCount() const { return mode() == kPlayMono ? 1 : std::clamp(pi(voices), 1, kMaxVoices); }
  double notePitch(int note) const { return tuningTable[size_t(std::clamp(note, 0, 127))]; }

  std::array<double, kNumParams> p{};
  const WaveBank* bank = nullptr;
  double hostSr = 48000.;
  int osFactor = 1, osIndex = -1;
  int lastMode = -1;
  bool lastArp = false;

  std::array<Voice, kMaxVoices> voiceArr;
  uint64_t ageCounter = 0;
  int displayVoice = 0;
  std::vector<int> held; // mono note stack
  std::vector<std::pair<int, int>> sustained;
  bool sustain = false;
  double lastPitch = 60.;

  // arpeggiator
  std::vector<ArpKey> arpKeys; // in the order they were pressed
  std::vector<ArpKey> arpSeq;  // scratch
  int arpPhysical = 0;         // keys really down
  int arpStep = 0, arpCount = 0;
  int64_t arpTick = 0;
  bool arpPrimed = false, arpSounding = false;
  int arpNoteNum = -1, arpChannel = 0;
  double arpOffBeat = 0.0;
  Rng arpRng;

  // controllers
  double modWheel = 0., bend = 0., pressure = 0., timbre = 0.;
  double chBend[16]{}, chPressure[16]{}, chTimbre[16]{};

  // clocks
  bool hostPlaying = false;
  double hostBpm = 120.0;
  double beatPos = 0.0; // song position (quarter notes), free running when stopped
  double lfoMasterPhase = 0.;
  std::array<ModEntry, kNumSources * kNumDests> mods{};
  std::array<double, 128> tuningTable{};

  // mix at the engine rate, decimators
  double mixL[kChunk * kMaxOversampling]{}, mixR[kChunk * kMaxOversampling]{};
  HalfbandDecimator decLong[2], decShort[2];

  // back end (host rate)
  JunoChorus chorus;
  StereoDelay delay;
  FdnReverb reverb;
  DcBlocker dcL, dcR;
  ac::AnalogOutput analogOut; // analog character: output stage
  double volSm = 0.;
  int scopeDecim = 0, publishCount = 0;
};

} // namespace ppg
