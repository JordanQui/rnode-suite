// The 15 tom engines of the MDM1 drum machine (studio/modules/drums.scd,
// ~drumSynthOptions[5], the "Tom" track), in the order of its menu:
// catalogue (labels, ranges, defaults, warps, pitch reference) and DSP.
//
// Each engine is the C++ port of its SynthDef. Shared parts of the MDM1:
//  - ~drumGateEnv: Env.asr gate envelope (attack, sustain 1, release = the
//    engine's decay / release, curve) with the aftertouch VCA (see Voice),
//  - Line.kr(0, 1, life + decay, doneAction: 2): hard end of a hit,
//  - the pitch played by the key: pitchRef at the reference note (C1 = 36,
//    or pitchRefNote), +12 = one octave, in Hz or in MIDI notes (mi-UGens),
//  - ~drumOut: a mono hit through Pan2 x sqrt 2, a stereo one (MiElements,
//    MiRings) as a translated stereo field.
// Everything runs in 64-bit floating point at the oversampled engine rate,
// except the UGens with their own clock (MiToms.h), run at 48 kHz like in
// the studio.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "MiToms.h"
#include "Ugens.h"

namespace tom
{

enum EngineId
{
  kTomAnalog, k606Tom, k707Tom, k808Tom, k909Tom, kPhysTom, kSh4dTom, kMdEfmSd, kMembrTom, kBesselTom, kElemTom,
  kRingsTom, kPlaitsTom, kBraidsTom, kModoTom, kNumEngines
};

constexpr int kRefNote = 36; // C1 (~drumRefNote)

enum Unit { uSec, uHz, uMul, uAmt, uInt, uBits, uSemi, uOct, uRatio, uNote };

struct KParam
{
  const char* key;   // SynthDef argument
  const char* label; // fader label
  Real min, max, def;
  bool expo; // \exp warp of the MDM1 slider
  Unit unit;
  const char* tip;
};

struct EngineSpec
{
  const char* name;  // menu entry (MDM1 label)
  const char* group; // menu heading
  const char* hint;  // one line description
  bool midiPitch;    // pitch in MIDI notes (Mutable engines) instead of Hz
  Real pitchRef;     // pitch at the reference note
  int refNote;       // pitchRefNote (36 unless given)
  bool keyPitch;     // false: no pitchKey in the MDM1 (Membr Tom)
  bool stereo;       // MiElements / MiRings
  Real life;         // Line.kr duration = life + release
  Real gateAttack;   // attack of the Env.asr
  Real gateCurve;    // curve of the Env.asr
  std::vector<KParam> params;
};

const std::vector<EngineSpec>& engineSpecs();
inline const EngineSpec& engineSpec(int e) { return engineSpecs()[size_t(std::clamp(e, 0, int(kNumEngines) - 1))]; }

// slider position 0..1 <-> value (\lin or \exp warp, like ~modApply)
Real slotValue(const KParam& p, Real position);
Real slotPosition(const KParam& p, Real value);
// release time of the gate envelope of an engine from its values
Real gateRelease(int engine, const Real* v);

// ---------------------------------------------------------------------------
// The state of one hit: building blocks shared by the engines (only one
// engine plays in a hit), all reset when the hit starts.
struct Kit
{
  SinOsc osc[2];
  Perc env[4];
  KrPerc kr;
  Sos flt[4];
  RingzK rz[24];
  CombC comb;
  LeakDC leak;
  LFNoise2 lfn[12];
  Real rnd[12]{};
  KrClock clock;
  // 48 kHz island: Membrane, Mutable
  Island island;
  Membrane mesh;
  Sos meshHpf;
  Perc meshEnv;
  ElementsTom elements;
  RingsTom rings;
  PlaitsTom plaits;
  BraidsTom braids;
  bool impulse = true;       // Impulse.ar(0) still to fire (engine rate)
  bool islandImpulse = true; // the same at 48 kHz
  bool gate = true;          // gate of the hit (MiElements)
  Real liveHz = 0.;          // instantaneous frequency (hit display)
};

struct HitInput
{
  const Real* v;   // engine values (after velocity / wheel), native units
  Real pitch;      // Hz or MIDI note (see EngineSpec::midiPitch)
  Real semis;      // pitch offset from the reference note (Membr Tom)
  Real amp;        // ~drumGains x velocity
  const Real* env; // gate envelope (~drumGateEnv), per sample
  bool gate;       // gate of the hit (MiElements reads it)
};

void startTom(int engine, Kit& k, const Ctx& c, Rng& rng);
// renders n samples of a hit (L / R; the mono engines write the same signal
// on both, the Voice pans them)
void renderTom(int engine, Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* outL, Real* outR, int n);

} // namespace tom
