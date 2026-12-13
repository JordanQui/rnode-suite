// One PpgSynth voice, as on the PPG Wave 2.2 / 2.3: two wavetable
// oscillators (A, and B with its own wave, semitone and detune), three
// envelopes (ENV 1 -> VCF / waves, ENV 2 -> loudness, ENV 3 attack / decay ->
// pitch or waves), the LFO and its routings, the modulation matrix, then the
// analog part at the engine rate (host x 1/2/4): drive, SSM 2044 type 24 dB
// low pass on a noisy CV, VCA on a quantised / noisy CV, pan.
#pragma once

#include <array>
#include <cstdint>

#include "Analog.h"
#include "AnalogCharacter.h"
#include "Modulation.h"
#include "Params.h"
#include "Wavetables.h"

namespace ppg
{

constexpr int kChunk = 32; // host samples per control block
constexpr int kMaxOversampling = 4;

struct ModEntry
{
  int src, dst;
  double amount; // -1..1
};

// Everything a voice needs from the engine for one control block
struct VoiceCtx
{
  const double* p = nullptr;
  const WaveBank* bank = nullptr;
  double hostSr = 48000.;
  int os = 1;
  int n = kChunk;
  double dt = 0.;
  bool mpe = false;
  double modWheel = 0., bend = 0., pressure = 0., timbre = 0.; // global (master channel) controllers
  const double* chBend = nullptr; // per MIDI channel, raw -1..1 (MPE)
  const double* chPressure = nullptr;
  const double* chTimbre = nullptr;
  double lfoTempoPhase = 0.; // LFO phase from the song position (Tempo sync)
  const ModEntry* mods = nullptr;
  int numMods = 0;
  double analog = 0.; // analog character, 0 ideal .. 1 nominal .. 2
};

struct WaveOsc
{
  double phase = 0.0;
  int latched = 0;     // stepped scan: wave played until the end of the cycle
  double lastPos = 0.; // smooth scan: position at the end of the last block
};

class Voice
{
public:
  void prepare(double hostSr, int os, uint32_t seed, double panSlot);
  void setRate(double hostSr, int os);
  void reset();

  void noteOn(int channel, int note, double pitch, double vel, bool glideFrom, double fromPitch, double lfoPhase);
  void setPitch(double p) { targetPitch = p; }
  void gateOff();
  bool isFree() const { return !gate && env2.idle(); }

  // adds the voice into mixL / mixR (engine rate, c.n * c.os samples)
  void render(const VoiceCtx& c, double* mixL, double* mixR);

  // state (engine / editor)
  bool gate = false, keyHeld = false;
  int note = 60, channel = 0;
  uint64_t age = 0;
  double polyPressure = 0.;
  double targetPitch = 60.;
  std::array<double, kNumSources> src{};   // source values of the last block
  std::array<double, kNumDests> dstNorm{}; // modulated destinations (normalised)
  double posA = 0., posB = 0.;           // wave positions played (0..63)
  double pitchA = 60., pitchB = 60.;     // played pitches (tests)
  double cutoffShown = 1000.;
  double env1Level() const { return env1.out; }
  double env2Level() const { return env2.out; }
  double env3Level() const { return env3.out; }

private:
  double hostSr = 48000.;
  int os = 1;
  double panSlot = 0.;
  double velocity = 0.8, random = 0.;
  double pitch = 60.;
  double noteAge = 0.; // seconds since the note on (LFO delay)
  bool freshNote = false;
  double smWheel = 0., smBend = 0., smGlobalBend = 0., smPressure = 0., smTimbre = 0.;
  PpgEnvelope env1, env2, env3;
  Lfo lfo1, lfo2;
  Drift drift, driftF;
  Rng rng;
  WaveOsc oscA, oscB;

  // analog part
  AdaaClipper clip;
  Ssm2044 vcf;
  CvPath cvCut, cvLvl;
  double tolCut = 1., tolLvl = 1., tolPitch = 0.;
  ac::Tolerances acTol; // analog character of this voice card
  ac::AsymStage acMix, acVca;
  double mixCap = 0.; // charge of the coupling capacitor in front of the SSM 2044 (see render)
  double lastEnv = 0., lastRes = 0., lastDrive = 0., lastGA = 0., lastGB = 0.;
  double panL = 1., panR = 1.;
  bool started = false;

  double buf[kChunk * kMaxOversampling]{};
};

} // namespace ppg
