// One KryptSynth voice: plays the sample of a pad with that pad's settings.
//
//  region   START .. END of the sample (playRegion): the hit plays that part
//           only, an END inside the sample cuts with a 1.5 ms fade. REVERSE
//           plays it from END to START, a negative SPEED from its end.
//  source   GRAIN : granular player (Krypt). A playhead moves through the
//                   selection at SPEED; grains read it at PITCH. Hop = half a
//                   grain, raised cosine ramps (SMOOTH) whose overlaps sum to
//                   one: at speed 1 / pitch 0 the sample comes out unchanged,
//                   attack included (the first grain starts at full level).
//           SLICE : Krypt "Offset" mode. The sample is a loop stretched to the
//                   song tempo (LOOP LENGTH, auto = 85..170 BPM), cut into
//                   SLICES; START picks the slice. Granular, so pitch stays
//                   free.
//           TAPE  : classic sampler, speed and pitch together.
//  amp      instant attack (click-free ramp off the sample start), DECAY
//           (exponential, -60 dB at the time; HOLD = to the end), velocity
//  filter   12 dB low-pass, resonance, its own decay envelope (F.ENV / F.DEC)
//  out      pan, level, send to the pad reverb.
//
// The 8 dynamic parameters = pad value + velocity (RANGE / PHASE, drawn once at
// the trigger) + the LFOs (every block).
#pragma once

#include <array>
#include <cstdint>

#include "Analog.h"
#include "Params.h"
#include "SampleData.h"

namespace krypt
{

constexpr int kChunk = 32; // host samples per control block

struct VoiceCtx
{
  const float* p = nullptr;
  float hostSr = 48000.f;
  int n = kChunk;
  double bpm = 120.0;
  const float* lfoMod = nullptr; // [kNumPads * kNumDyn] normalised offsets
};

struct Grain
{
  double pos = 0.0;  // virtual frames of level 0 (mirrored when reversed)
  float rate = 1.f;  // frames per host sample
  float t = 0.f;     // host samples since the start of the grain
  float a = 1.f, h = 1.f, invA = 1.f; // ramp length, hop (flat part ends at h)
  int startAt = 0;
  bool active = false;
};

class Voice
{
public:
  static constexpr int kMaxGrains = 10;

  void prepare(float hostSr, uint32_t seed);
  void reset();

  void start(const VoiceCtx& c, int pad, int note, const SampleData* s, float velocity);
  void choke();   // retrigger / mute: 3 ms fade
  void release(); // gate off (Note Off = Gate)
  bool isFree() const { return stage == kIdle; }
  bool isReleasing() const { return stage == kRelease; }

  // adds the voice into dry (n samples) and into the pad's reverb send
  void render(const VoiceCtx& c, float* dryL, float* dryR, float* sendL, float* sendR, bool& sent);

  // state (engine / editor)
  int pad = -1, note = -1;
  bool gateHeld = false;
  uint64_t age = 0;
  const SampleData* sample = nullptr;
  float velocity = 0.8f;
  std::array<float, kNumDyn> velMod{}; // velocity part of the dynamic parameters (normalised)
  std::array<float, kNumDyn> dyn{};    // modulated dynamic values of the last block (normalised)
  std::array<Grain, kMaxGrains> grains{};
  double playhead = 0.0;               // virtual frames
  double loV = 0.0, hiV = 0.0;         // selection, virtual frames
  float env = 0.f;                     // amplitude envelope
  int mode = kModeGrain;
  bool reversed = false;
  int64_t spawned = 0;                 // grains started (tests)
  int64_t lifeSamples = 0;
  double shownPos() const;             // normalised, real orientation (-1 when no sample)
  double toReal(double virt) const { return reversed ? double(sample->length - 1) - virt : virt; }
  float grainLevel(const Grain& g) const { return window(g); }

private:
  enum Stage { kIdle, kPlay, kRelease };
  static float window(const Grain& g);
  void spawn(int at, double pos, float rate, float h, float a, bool flatStart);
  void renderGrains(int n, float* L, float* R);
  void readAt(int level, double virt, float& l, float& r) const;

  float hostSr = 48000.f;
  Rng rng;
  Stage stage = kIdle;
  bool sourceDone = false;
  bool firstGrain = true;
  bool taperLo = false, taperHi = false;
  double invFade = 1.0;
  double countdown = 0.0;   // host samples to the next grain
  float attackGain = 1.f, attackInc = 1.f;
  float relCoef = 0.99f;
  float fenvLevel = 1.f;
  SvfLowpass flt[2];
  float lastG = -1.f, lastK = 1.41f;
  float panSm = 0.f, gainSm = -1.f, sendSm = 0.f;
  float srcL[kChunk]{}, srcR[kChunk]{};
};

} // namespace krypt
