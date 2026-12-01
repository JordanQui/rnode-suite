// The 13 kick engines of the MDM1 drum machine (studio/modules/drums.scd,
// ~drumSynthOptions[0], the "Kick" track), in the same order as its menu:
// catalogue (labels, ranges, defaults, warps, pitch reference) and DSP.
//
// Each engine is the C++ port of its SynthDef. Shared parts of the MDM1:
//  - ~drumGateEnv: Env.asr gate envelope (attack 0, sustain 1, release =
//    the engine's decay / release) with the aftertouch VCA (see Voice),
//  - ~drumClickEnv: Env.perc(clkAtk, clkDec, 1, -4) of the clicks,
//  - Line.kr(0, 1, life + decay, doneAction: 2): hard end of a hit,
//  - the pitch played by the key: pitchRef at C1 (36), +12 = one octave,
//    in Hz (freq / tune) or in MIDI notes (MiPlaits / MiBraids pitch).
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "MiDrums.h"
#include "Ugens.h"

namespace kck
{

enum EngineId
{
  kMiKick, kMembrane, kFmKick, kPlaitsBd, k606Bd, k707Bd, k808Bd, k909Bd, kPhysBd, kSh4dBd, kMdEfmBd, kBraidsBd,
  kModoBd, kNumEngines
};

constexpr int kRefNote = 36; // C1 = pitchRef of every engine (~drumRefNote)

enum Unit { uSec, uHz, uMul, uAmt, uInt, uBits, uSemi, uOct };

struct KParam
{
  const char* key;   // SynthDef argument
  const char* label; // fader label
  float min, max, def;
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
  float pitchRef;    // pitch at C1
  float life;        // Line.kr duration = life + release
  float gateCurve;   // curve of the Env.asr release
  std::vector<KParam> params;
};

const std::vector<EngineSpec>& engineSpecs();
inline const EngineSpec& engineSpec(int e) { return engineSpecs()[size_t(std::clamp(e, 0, int(kNumEngines) - 1))]; }

// slider position 0..1 <-> value (\lin or \exp warp, like ~modApply)
float slotValue(const KParam& p, float position);
float slotPosition(const KParam& p, float value);
// the same in 64 bits, for the engine
inline real slotValueReal(const KParam& p, real pos)
{
  pos = clampr(pos, 0, 1);
  return p.expo ? real(p.min) * std::pow(real(p.max) / real(p.min), pos) : real(p.min) + pos * (real(p.max) - real(p.min));
}
// release time of the gate envelope of an engine from its values
real gateRelease(int engine, const real* v);

// ---------------------------------------------------------------------------
// The state of one hit: building blocks shared by the engines (only one
// engine plays in a hit), all reset when the hit starts.
struct Kit
{
  SinOsc osc[3];
  Perc env[5];
  Sos flt[4];
  Ringz rz[16];
  Brown brown;
  PlaitsBassDrum plaits;
  BraidsKick braids;
  bool impulse = true; // Impulse.ar(0) still to fire
  real liveHz = 0;     // instantaneous frequency (hit display)
};

struct HitInput
{
  const real* v;   // engine values (after velocity / wheel), native units
  real pitch;      // Hz or MIDI note (see EngineSpec::midiPitch)
  real amp;        // ~drumGains x velocity
  const real* env; // gate envelope (~drumGateEnv), per sample
};

void startKick(int engine, Kit& k, const Ctx& c, Rng& rng);
// renders n samples of a hit (mono, as the SynthDef before ~drumOut)
void renderKick(int engine, Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n);

} // namespace kck
