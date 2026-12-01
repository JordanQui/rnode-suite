// KryptSynth parameters (JUCE independent, shared by the engine, the UI and
// the console tools).
//
// Krypt (Reaktor Electronic Instruments 2) is a granular sampler: every voice
// has its own sample and its own values of 8 "dynamic" parameters (sample,
// pitch, speed, grain, pan, cutoff, reverb size, reverb level) that velocity
// and two LFOs modulate. Here the voices become 16 PADS mapped on 16 MIDI
// notes: a note recalls the sample of its pad, the part of it selected
// (START .. END) and every setting of that pad.
//
// Layout of the parameter array (floats, native units):
//   [0 .. kNumGlobal)                 global parameters (KRYPT_GLOBALS)
//   [kModBase .. kModBase + 16)       modulation RANGE (8) then PHASE (8) of
//                                     the dynamic parameters (Krypt Rnge / Phs)
//   [kPadBase .. kNumParams)          16 pads x KRYPT_PAD_PARAMS
#pragma once

#include <string>
#include <vector>

namespace krypt
{

constexpr int kNumPads = 16;

enum Fmt
{
  kPlain,     // integer value
  kPercent,   // 0..100
  kBipolar,   // -100..100, signed
  kSemis,     // semitones
  kStart,     // position in the sample, %
  kSpeed,     // playback speed, -200..200 % -> x
  kGrain,     // grain size 4 ms .. 1 s
  kPan,       // L / C / R
  kCutoff,    // 0..100 -> 20 Hz .. 20 kHz
  kRevSize,   // 0..100 -> reverb decay
  kDecay,     // 0..100 -> 10 ms .. 10 s, 100 = HOLD
  kFDecay,    // 0..100 -> 5 ms .. 5 s
  kFEnv,      // -100..100 -> +-6 octaves
  kPJitter,   // 0..100 -> +- semitones
  kTJitter,   // 0..100 -> ms
  kRange,     // modulation range %
  kPhase,     // velocity phase, 0..180 degrees
  kLfoPhase,  // 0..360 degrees
  kChoice,    // label from ParamDef::choices
  kNote       // MIDI note name
};

// X(id, name, min, max, default, format, stepped)
#define KRYPT_GLOBALS(X)                                                    \
  /* MIDI */                                                                \
  X(baseNote, "Base Note", 0, 112, 36, kNote, true)                         \
  X(noteMode, "Note Off", 0, 1, 0, kChoice, true)                            \
  /* sampler, global (Krypt static parameters) */                          \
  X(tune, "Tune", -24, 24, 0, kSemis, false)                                \
  X(pitchJitter, "Pitch Jitter", 0, 100, 0, kPJitter, false)                \
  X(timeJitter, "Time Jitter", 0, 100, 0, kTJitter, false)                  \
  X(smooth, "Smooth", 0, 100, 70, kPercent, false)                          \
  X(velLevel, "Velocity Level", 0, 100, 50, kPercent, false)                \
  X(normalize, "Normalize", 0, 1, 1, kChoice, true)                         \
  X(revMix, "Reverb Mix", 0, 100, 60, kPercent, false)                      \
  X(revDamp, "Reverb Damp", 0, 100, 45, kPercent, false)                    \
  X(volume, "Volume", 0, 100, 75, kPercent, false)                          \
  /* LFOs (Krypt: Dest, Len in bars, Phs) */                                \
  X(lfo1Dest, "LFO 1 Dest", 0, 8, 0, kChoice, true)                         \
  X(lfo1Len, "LFO 1 Length", 0, 8, 4, kChoice, true)                        \
  X(lfo1Shape, "LFO 1 Shape", 0, 5, 0, kChoice, true)                       \
  X(lfo1Phase, "LFO 1 Phase", 0, 100, 0, kLfoPhase, false)                  \
  X(lfo1Depth, "LFO 1 Depth", -100, 100, 50, kBipolar, false)               \
  X(lfo1Spread, "LFO 1 Spread", 0, 100, 0, kPercent, false)                 \
  X(lfo2Dest, "LFO 2 Dest", 0, 8, 0, kChoice, true)                         \
  X(lfo2Len, "LFO 2 Length", 0, 8, 6, kChoice, true)                        \
  X(lfo2Shape, "LFO 2 Shape", 0, 5, 5, kChoice, true)                       \
  X(lfo2Phase, "LFO 2 Phase", 0, 100, 0, kLfoPhase, false)                  \
  X(lfo2Depth, "LFO 2 Depth", -100, 100, 50, kBipolar, false)               \
  X(lfo2Spread, "LFO 2 Spread", 0, 100, 0, kPercent, false)

// per pad. The first 8 are the dynamic parameters (DynParam order).
#define KRYPT_PAD_PARAMS(X)                                       \
  X(start, "Start", 0, 100, 0, kStart, false)                     \
  X(pitch, "Pitch", -24, 24, 0, kSemis, false)                    \
  X(speed, "Speed", -200, 200, 100, kSpeed, false)                \
  X(grain, "Grain", 0, 100, 55, kGrain, false)                    \
  X(pan, "Pan", -100, 100, 0, kPan, false)                        \
  X(cutoff, "Cutoff", 0, 100, 100, kCutoff, false)                \
  X(size, "Reverb Size", 0, 100, 40, kRevSize, false)             \
  X(send, "Reverb Send", 0, 100, 0, kPercent, false)              \
  X(end, "End", 0, 100, 100, kStart, false)                       \
  X(mode, "Mode", 0, 2, 0, kChoice, true)                         \
  X(slices, "Slices", 0, 10, 6, kChoice, true)                    \
  X(bars, "Loop Length", 0, 7, 0, kChoice, true)                  \
  X(reverse, "Reverse", 0, 1, 0, kChoice, true)                   \
  X(level, "Level", 0, 100, 80, kPercent, false)                  \
  X(decay, "Decay", 0, 100, 100, kDecay, false)                   \
  X(reso, "Resonance", 0, 100, 0, kPercent, false)                \
  X(fenv, "Filter Env", -100, 100, 0, kFEnv, false)               \
  X(fdecay, "Filter Decay", 0, 100, 40, kFDecay, false)           \
  X(mute, "Mute", 0, 1, 0, kChoice, true)                         \
  X(solo, "Solo", 0, 1, 0, kChoice, true)

enum GlobalId : int
{
#define KRYPT_ENUM(id, ...) id,
  KRYPT_GLOBALS(KRYPT_ENUM)
#undef KRYPT_ENUM
  kNumGlobal
};

enum PadField : int
{
#define KRYPT_ENUM(id, ...) pf_##id,
  KRYPT_PAD_PARAMS(KRYPT_ENUM)
#undef KRYPT_ENUM
  kNumPadFields
};

// the 8 Krypt dynamic parameters: per pad, modulated by velocity and LFOs
enum DynParam
{
  kDynStart, kDynPitch, kDynSpeed, kDynGrain, kDynPan, kDynCutoff, kDynSize, kDynSend, kNumDyn
};
static_assert(int(pf_start) == int(kDynStart) && int(pf_pitch) == int(kDynPitch) && int(pf_speed) == int(kDynSpeed)
                  && int(pf_grain) == int(kDynGrain) && int(pf_pan) == int(kDynPan)
                  && int(pf_cutoff) == int(kDynCutoff) && int(pf_size) == int(kDynSize)
                  && int(pf_send) == int(kDynSend),
              "the dynamic parameters are the first pad fields");

enum PlayMode { kModeGrain, kModeSlice, kModeTape };
enum NoteOffMode { kOneShot, kGate };
enum LfoShape { kLfoSine, kLfoTri, kLfoSaw, kLfoSquare, kLfoSH, kLfoSmooth, kNumLfoShapes };
enum LfoField { kLfDest, kLfLen, kLfShape, kLfPhase, kLfDepth, kLfSpread };
static_assert(lfo1Len == lfo1Dest + kLfLen && lfo1Shape == lfo1Dest + kLfShape && lfo1Phase == lfo1Dest + kLfPhase
                  && lfo1Depth == lfo1Dest + kLfDepth && lfo1Spread == lfo1Dest + kLfSpread
                  && lfo2Dest == lfo1Dest + 6 && lfo2Spread == lfo2Dest + kLfSpread,
              "LFO parameters must keep the LfoField order");

constexpr int kModBase = kNumGlobal;
constexpr int kPadBase = kModBase + 2 * kNumDyn;
constexpr int kNumParams = kPadBase + kNumPads * kNumPadFields;
constexpr int modRange(int d) { return kModBase + d; }
constexpr int modPhase(int d) { return kModBase + kNumDyn + d; }
constexpr int padParam(int pad, int field) { return kPadBase + pad * kNumPadFields + field; }
constexpr bool isPadParam(int id) { return id >= kPadBase && id < kNumParams; }
constexpr int padOf(int id) { return (id - kPadBase) / kNumPadFields; }
constexpr int fieldOf(int id) { return (id - kPadBase) % kNumPadFields; }

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def;
  Fmt fmt;
  bool stepped;
  std::vector<std::string> choices;
};

const std::vector<ParamDef>& paramDefs();
std::string valueToText(int paramId, float value);
inline float normOf(int id, float v)
{
  const auto& d = paramDefs()[size_t(id)];
  return (v - d.min) / (d.max - d.min);
}
inline float nativeOf(int id, float n)
{
  const auto& d = paramDefs()[size_t(id)];
  return d.min + n * (d.max - d.min);
}

const char* dynName(int d);   // "Start"
const char* dynShort(int d);  // "START"

// value mappings shared by the engine and the UI
float grainSeconds(float v);    // 4 ms .. 1 s
float cutoffHz(float v);        // 20 Hz .. 20 kHz
float decaySeconds(float v);    // 10 ms .. 10 s (v >= 99.5: hold)
bool decayHold(float v);
float fdecaySeconds(float v);   // 5 ms .. 5 s
float fenvOctaves(float v);     // +- 6 octaves
float revSizeSeconds(float v);  // 0.2 .. 12 s
float pitchJitterSemis(float v);
float timeJitterSeconds(float v);
int sliceCount(int index);      // 2 .. 64
double loopBeatsOf(int index);  // 0 = auto
double lfoLenBeats(int index);  // 1/16 .. 16 bars
// auto loop length (Krypt Offset mode): the power of two number of beats that
// gives the sample a tempo of 85..170 BPM
double autoLoopBeats(double seconds);

// The part of a pad's sample a hit plays, 0..1 in the real orientation (REVERSE
// plays it from hi down to lo). START .. END; when velocity / an LFO move START
// (startN) the selection keeps its length, END at 100 % = to the end of the
// sample. SLICE: START picks a slice, END is rounded up to a slice edge.
// minLen: shortest region (normalised).
struct Region
{
  double lo = 0.0, hi = 1.0;
};
Region playRegion(float startBase, float endBase, float startN, int mode, int slicesIndex, double minLen);
std::string noteName(int note);

} // namespace krypt
