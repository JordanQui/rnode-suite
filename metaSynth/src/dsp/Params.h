// MetaSynth parameters.
//
// Layout of the parameter array (floats, native units):
//   [0 .. kNumFaders)            faders: every one can follow a drawn curve
//   [kNumFaders .. kNumFixed)    settings (play mode, filter types, ...)
//   [kNumFixed .. kNumParams)    4 curve settings per fader: mode, trigger,
//                                rate, depth (see curveParam())
// JUCE independent so the offline renderer can use it.
#pragma once

#include <string>
#include <vector>

namespace meta
{

enum Fmt
{
  kPlain,    // integer value
  kPercent,  // 0..100
  kSemis,    // semitone offset, 1 decimal
  kPan,      // -50..50 -> L50 .. C .. R50
  kNote,     // MIDI note name
  kCutoff,   // 0..100 -> 20 Hz .. 20 kHz
  kAmpTime,  // 0..100 -> 1 ms .. 20 s
  kDlyTime,  // 0..100 -> 5 ms .. 2 s
  kDecay,    // 0..100 -> resonator / reverb time
  kChord,    // chord name
  kChoice,   // label from ParamDef::choices
  kRate,     // curve rate: free (Hz / period) or tempo sync
  kDepth     // -100..100 %
};

// One section (A or B): 3 sines (FM chain 3 -> 2 -> 1), triangle, bipolar
// pulse, noise, drive, analog filter, output.
// X(id, name, min, max, default, format, stepped)
#define META_SECTION_FADERS(X, P, L)                          \
  X(P##S1Pitch, L " Sine 1 Pitch", -48, 48, 0, kSemis, false) \
  X(P##S2Pitch, L " Sine 2 Pitch", -48, 48, 12, kSemis, false) \
  X(P##S3Pitch, L " Sine 3 Pitch", -48, 48, 19, kSemis, false) \
  X(P##S1Lvl, L " Sine 1 Level", 0, 100, 70, kPercent, false)  \
  X(P##S2Lvl, L " Sine 2 Level", 0, 100, 25, kPercent, false)  \
  X(P##S3Lvl, L " Sine 3 Level", 0, 100, 0, kPercent, false)   \
  X(P##Fm, L " FM", 0, 100, 0, kPercent, false)                \
  X(P##TriPitch, L " Tri Pitch", -48, 48, 0, kSemis, false)    \
  X(P##TriLvl, L " Tri Level", 0, 100, 0, kPercent, false)     \
  X(P##PlsPitch, L " Pulse Pitch", -48, 48, 0, kSemis, false)  \
  X(P##PlsWidth, L " Pulse Width", 0, 100, 50, kPercent, false) \
  X(P##PlsLvl, L " Pulse Level", 0, 100, 0, kPercent, false)   \
  X(P##Noise, L " Noise", 0, 100, 0, kPercent, false)          \
  X(P##Drive, L " Drive", 0, 100, 0, kPercent, false)          \
  X(P##Cutoff, L " Cutoff", 0, 100, 75, kCutoff, false)        \
  X(P##Res, L " Resonance", 0, 100, 15, kPercent, false)       \
  X(P##Level, L " Level", 0, 100, 80, kPercent, false)         \
  X(P##Pan, L " Pan", -50, 50, 0, kPan, false)

#define META_FADERS(X)                                           \
  META_SECTION_FADERS(X, a, "A")                                 \
  META_SECTION_FADERS(X, b, "B")                                 \
  X(abMix, "A/B Mix", 0, 100, 50, kPercent, false)               \
  X(ringMod, "Ring Mod", 0, 100, 0, kPercent, false)             \
  /* the Evolver's distortion + noise gate, per voice */         \
  X(distortion, "Distortion", 0, 100, 0, kPercent, false)        \
  X(resoChord, "Reso Chord", 0, 15, 3, kChord, true)             \
  X(resoPitch, "Reso Pitch", -24, 24, 0, kSemis, false)          \
  X(resoDecay, "Reso Decay", 0, 100, 55, kDecay, false)          \
  X(resoDamp, "Reso Damp", 0, 100, 35, kPercent, false)          \
  X(resoMix, "Reso Mix", 0, 100, 0, kPercent, false)             \
  X(dlyTime, "Delay Time", 0, 100, 62, kDlyTime, false)          \
  X(dlyFb, "Delay Feedback", 0, 100, 40, kPercent, false)        \
  X(dlyMix, "Delay Mix", 0, 100, 0, kPercent, false)             \
  X(revSize, "Reverb Size", 0, 100, 60, kDecay, false)           \
  X(revDamp, "Reverb Damp", 0, 100, 40, kPercent, false)         \
  X(revMix, "Reverb Mix", 0, 100, 25, kPercent, false)

// Section settings: filter type, filter key tracking, and the pitch matrix
// (each oscillator follows the keyboard or stays on the drone note).
#define META_SECTION_SETTINGS(X, P, L)                       \
  X(P##FltType, L " Filter Type", 0, 3, 0, kChoice, true)    \
  X(P##KeyTrack, L " Filter Key", 0, 1, 1, kChoice, true)    \
  X(P##S1Key, L " Sine 1 Key", 0, 1, 1, kChoice, true)       \
  X(P##S2Key, L " Sine 2 Key", 0, 1, 1, kChoice, true)       \
  X(P##S3Key, L " Sine 3 Key", 0, 1, 1, kChoice, true)       \
  X(P##TriKey, L " Tri Key", 0, 1, 1, kChoice, true)         \
  X(P##PlsKey, L " Pulse Key", 0, 1, 1, kChoice, true)

#define META_SETTINGS(X)                                         \
  META_SECTION_SETTINGS(X, a, "A")                               \
  META_SECTION_SETTINGS(X, b, "B")                               \
  X(playMode, "Play Mode", 0, 1, 0, kChoice, true)               \
  X(voices, "Voices", 1, 8, 6, kPlain, true)                     \
  X(droneNote, "Drone Note", 24, 84, 36, kNote, true)            \
  X(glide, "Glide", 0, 100, 20, kPercent, false)                 \
  X(ampAttack, "Attack", 0, 100, 35, kAmpTime, false)            \
  X(ampRelease, "Release", 0, 100, 60, kAmpTime, false)          \
  X(velSens, "Velocity", 0, 100, 30, kPercent, false)            \
  X(bendRange, "Bend Range", 0, 24, 2, kPlain, true)             \
  /* microtuning, as in evoPlugin (see Tuning.h) */              \
  X(tuning, "Tuning", 0, 17, 0, kChoice, true)                   \
  X(tuningRoot, "Tuning Root", 0, 11, 0, kChoice, true)          \
  X(drift, "Drift", 0, 100, 30, kPercent, false)                 \
  X(cvNoise, "CV Noise", 0, 100, 40, kPercent, false)            \
  X(oversampling, "Oversampling", 0, 3, 2, kChoice, true)        \
  X(volume, "Volume", 0, 100, 75, kPercent, false)               \
  /* analog character of evoPlugin (tolerances, jitter, asymmetric \
     mixer / VCA, output stage): 50 nominal, 0 = ideal circuit */ \
  X(analog, "Analog Character", 0, 100, 100, kPercent, false)

enum FaderId : int
{
#define META_ENUM(id, ...) id,
  META_FADERS(META_ENUM)
  kNumFaders
};

enum SettingId : int
{
  kBeforeSettings = kNumFaders - 1,
  META_SETTINGS(META_ENUM)
#undef META_ENUM
  kNumFixed
};

// curve settings of a fader
enum CurveField { kCurveMode, kCurveTrig, kCurveRate, kCurveDepth, kCurveFields };
enum CurveMode { kModeOff, kModeAbsolute, kModeRelative };
enum CurveTrig { kTrigFree, kTrigRetrig, kTrigOneShot };
constexpr int kNumParams = kNumFixed + kNumFaders * kCurveFields;
constexpr int curveParam(int fader, int field) { return kNumFixed + fader * kCurveFields + field; }

// sound only while a MIDI gate is on (no free-running drone)
enum PlayMode { kPlayMono, kPlayPoly };
enum FilterType { kLp24, kLp12, kBp, kHp };

// first fader of each section; a section fader = sectionBase + offset
constexpr int kSectionFaders = bS1Pitch - aS1Pitch;
constexpr int kSectionSettings = bFltType - aFltType;
inline bool isVoiceFader(int f) { return f < 2 * kSectionFaders; }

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
std::string shortName(int fader); // label printed above a fader

// value mappings shared by the engine and the UI
float cutoffHz(float v);
float ampSeconds(float v);
float delaySeconds(float v);
float decaySeconds(float v);
std::string noteName(int note);

// ---------------------------------------------------------------------------
// Curve rate: 0 .. 120 free (log, 10 min period .. 40 Hz), 120 .. 136 tempo
// divisions (bars / notes), like the LFO rates of evoPlugin.
constexpr float kRateFreeMax = 120.f;
constexpr int kNumSyncRates = 16;
constexpr float kRateMax = kRateFreeMax + float(kNumSyncRates) - 0.01f;
inline bool rateIsSync(float v) { return v >= kRateFreeMax; }
float rateHz(float v);         // free rates
float syncBeats(float v);      // quarter notes per cycle for sync rates
const char* syncName(float v);

// Chords of the Resochord (6 strings, semitones from the root)
constexpr int kNumChords = 16;
const char* chordName(int c);
const float* chordIntervals(int c);

} // namespace meta
