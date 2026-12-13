// One GranuSynth voice: modulation sources + matrix, playhead (position,
// scan, spray), the granular cloud or the spectral engine at the host rate,
// then the analog stage oversampled per voice (ADAA drive, stereo OTA / SVF
// filter on a noisy CV, VCA on a quantised / noisy CV, drift), summed into
// the engine mix.
#pragma once

#include <array>
#include <cstdint>

#include "Analog.h"
#include "AnalogCharacter.h"
#include "Modulation.h"
#include "Params.h"
#include "SampleData.h"
#include "Spectral.h"

namespace granu
{

constexpr int kChunk = 32;          // host samples per control block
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
  const SampleData* sample = nullptr;
  const double* window = nullptr; // grain window table (kWinSize + 1)
  SpectralShared* spectral = nullptr;
  const double* tuning = nullptr; // MIDI note -> pitch
  double hostSr = 48000.0;
  int os = 1;
  int n = kChunk;
  double dt = 0.0;
  bool mpe = false;
  double modWheel = 0.0, bend = 0.0, pressure = 0.0, timbre = 0.0; // global (master channel) controllers
  const double* chBend = nullptr;     // per MIDI channel, raw -1..1 (MPE)
  const double* chPressure = nullptr;
  const double* chTimbre = nullptr;
  double lfo[2]{};                    // free running LFO values
  double beatStart = 0.0;            // song position at the first sample (quarter notes)
  double beatsPerSample = 0.0;       // host tempo
  double freeScan = 0.0;             // shared scan offset (Scan Key Sync = Free)
  const ModEntry* mods = nullptr;
  int numMods = 0;
  double analog = 0.0; // analog character, 0 ideal .. 1 nominal .. 2
};

struct Grain
{
  double pos = 0.0;   // level 0 source samples
  double dir = 1.0;    // +1 forward / -1 reverse
  double pitchMul = 1.0;
  double phase = 0.0, inc = 0.0; // window phase 0..1
  double gL = 0.0, gR = 0.0;
  double lane = 0.5;  // display height
  int startAt = 0;    // first sample in the current block
  bool active = false;
};

class Voice
{
public:
  static constexpr int kMaxGrains = 64;

  void prepare(double hostSr, int os, uint32_t seed); // allocates
  void setRate(double hostSr, int os);
  void reset();

  void noteOn(int channel, int note, double pitch, double vel, bool glideFrom, double fromPitch, bool resetScan);
  void setPitch(double p) { targetPitch = p; }
  void gateOff();
  bool isFree() const { return !gate && amp.idle(); }

  // adds the voice into mixL / mixR (engine rate, c.n * c.os samples)
  void render(const VoiceCtx& c, double* mixL, double* mixR);
  void dropSample(); // sample changed: grains and spectral blocks restart

  // state (engine / editor)
  bool gate = false, keyHeld = false;
  int note = 60, channel = 0;
  uint64_t age = 0;
  double polyPressure = 0.0;
  double targetPitch = 60.0;
  std::array<Grain, kMaxGrains> grains{};
  std::array<double, kNumSources> src{};    // source values of the last block
  std::array<double, kNumDests> dstNorm{};  // modulated destinations (normalised)
  double playhead = 0.0;                   // normalised centre of the grain spawn area
  uint64_t spawnCount = 0;                 // grains started (tests)
  int divUsed = -1;                        // tempo sync: division played (-1: free rate)
  int scanDivUsed = -1;                    // scan tempo sync: division (-1: free speed)
  double lastSpawnBeat = -1.0;             // song position of the last synced grain (tests)
  double sprayShown = 0.0;                  // normalised spray width
  int engineUsed = kEngineGranular;
  double ampLevel() const { return amp.v; }
  double auxLevel() const { return aux.v; }
  const SpectralVoice& spectralVoice() const { return spec; }

private:
  void spawn(const VoiceCtx& c, int at, double centreN, double sprayFrac, double sizeSec, double ratio, double norm);
  void renderGrains(const VoiceCtx& c, double ratio, double* L, double* R);

  double hostSr = 48000.0;
  int os = 1;
  double velocity = 0.8, random = 0.0;
  double pitch = 60.0;
  double smWheel = 0.0, smBend = 0.0, smGlobalBend = 0.0, smPressure = 0.0, smTimbre = 0.0;
  Adsr amp, aux;
  Lfo lfo[2];
  Drift drift;
  Rng rng;
  double scanOffset = 0.0; // normalised
  double scanAnchor = 0.0; // song position where the synced scan restarted
  bool scanAnchorPending = true;
  double countdown = 0.0;  // samples to the next grain (free rate)
  int64_t lastGrid = 0;    // grid line of the last grain (tempo sync)
  bool gridPrimed = false;
  SpectralVoice spec;
  int lastEngine = -1;

  // analog stage
  HalfbandInterpolator upLong[2], upShort[2];
  AdaaClipper clip[2];
  OtaLowpass ota[2];
  SvfFilter svf[2];
  CvPath cvCut, cvLvl;
  double tol[2]{1.0, 1.0};
  ac::Tolerances acTol;       // analog character of this voice
  ac::AsymStage acMix[2], acVca[2];
  double mixCap[2]{}; // charge of the coupling capacitors in front of the filters (see render)
  double lastRes = 0.0, lastDrive = 0.0, lastEnv = 0.0;
  bool started = false;

  double gL[kChunk]{}, gR[kChunk]{};
  double tL[kChunk * 2]{}, tR[kChunk * 2]{};
  double eL[kChunk * kMaxOversampling]{}, eR[kChunk * kMaxOversampling]{};
};

} // namespace granu
