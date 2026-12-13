// HihatSynth parameters. The hi-hat / cymbal engines of the MDM1 drum machine
// (studio, drums.scd) assigned to the keyboard. Groups:
//  - ENGINE: the engine dropdown and its 9 parameter slots (meaning set by the
//    selected engine, like the sliders of an MDM1 track), stored as fader
//    positions 0..1,
//  - FILTER: the shared hat filter of every MDM1 engine (~drumHatFilter),
//  - MOD: velocity and mod wheel depth of every slot (bipolar, the "vel" and
//    "mw" sliders of the MDM1), aftertouch VCA,
//  - PLAY: tuning, key tracking, spread, voice mode, analog tolerance,
//  - STEREO: the Haas of the MDM1 channel strip,
//  - the Evolver's distortion stage, the output, tuning tables, oversampling.
// JUCE-independent so the offline renderer can use it.
#pragma once

#include "Catalog.h"

#include <string>
#include <vector>

namespace hht
{

// X-macro: ID, display name, min, max, default, step, format
#define HHT_SLOT_PARAMS(X, P, N)                                             \
  X(P##1, N " 1", -1, 1, 0, 0, kDepth) X(P##2, N " 2", -1, 1, 0, 0, kDepth)  \
  X(P##3, N " 3", -1, 1, 0, 0, kDepth) X(P##4, N " 4", -1, 1, 0, 0, kDepth)  \
  X(P##5, N " 5", -1, 1, 0, 0, kDepth) X(P##6, N " 6", -1, 1, 0, 0, kDepth)  \
  X(P##7, N " 7", -1, 1, 0, 0, kDepth) X(P##8, N " 8", -1, 1, 0, 0, kDepth)  \
  X(P##9, N " 9", -1, 1, 0, 0, kDepth) X(P##Hpf, N " HPF", -1, 1, 0, 0, kDepth) \
  X(P##Res, N " Res", -1, 1, 0, 0, kDepth) X(P##Lpf, N " LPF", -1, 1, 0, 0, kDepth) \
  X(P##Fenv, N " FEnv", -1, 1, 0, 0, kDepth) X(P##Fdec, N " FDec", -1, 1, 0, 0, kDepth)

#define HHT_PARAMS(X)                                                        \
  /* --- engine and its slots (fader positions) ----------------------- */  \
  X(engine, "Engine", 0, kNumEngines - 1, 0, 1, kEngine)                                  \
  X(p1, "Param 1", 0, 1, 0.5f, 0, kSlot)                                     \
  X(p2, "Param 2", 0, 1, 0.5f, 0, kSlot)                                     \
  X(p3, "Param 3", 0, 1, 0.5f, 0, kSlot)                                     \
  X(p4, "Param 4", 0, 1, 0.5f, 0, kSlot)                                     \
  X(p5, "Param 5", 0, 1, 0.5f, 0, kSlot)                                     \
  X(p6, "Param 6", 0, 1, 0.5f, 0, kSlot)                                     \
  X(p7, "Param 7", 0, 1, 0.5f, 0, kSlot)                                     \
  X(p8, "Param 8", 0, 1, 0.5f, 0, kSlot)                                     \
  X(p9, "Param 9", 0, 1, 0.5f, 0, kSlot)                                     \
  /* --- the hat filter shared by every engine ------------------------ */  \
  X(hpf, "HPF", 20, 18000, 20, 0, kHz)                                       \
  X(res, "Resonance", 0, 1, 0, 0, kUnit)                                     \
  X(lpf, "LPF", 200, 20000, 20000, 0, kHz)                                   \
  X(fenv, "Filter Env", -1, 1, 0, 0, kBipolar)                               \
  X(fdec, "Filter Decay", 0.00001f, 2, 0.1f, 0, kTime)                       \
  /* --- velocity and mod wheel depth of every slot (MDM1 vel / mw) --- */  \
  HHT_SLOT_PARAMS(X, v, "Vel >")                                             \
  HHT_SLOT_PARAMS(X, w, "Wheel >")                                           \
  /* --- play ---------------------------------------------------------- */ \
  X(tune, "Tune", -48, 48, 0, 0.01f, kSemis)                                 \
  X(keyTrack, "Key Track", 0, 100, 100, 0.1f, kPercent)                      \
  X(velAmp, "Vel > Amp", 0, 100, 100, 0.1f, kPercent)                        \
  X(spread, "Spread", 0, 100, 0, 0.1f, kPercent)                             \
  X(atDepth, "AT Depth", -100, 100, 0, 0.1f, kPercentBi)                     \
  X(atTime, "AT Hit Time", 0.001f, 2, 0.25f, 0, kTime)                       \
  X(voiceMode, "Voice Mode", 0, 1, 0, 1, kVoiceMode)                         \
  X(analog, "Analog", 0, 100, 100, 0.1f, kPercent)                            \
  X(bendRange, "Bend Range", 0, 24, 2, 1, kSemisInt)                         \
  /* --- back end: the Evolver's distortion + noise gate, output -------- */ \
  X(distortion, "Distortion", 0, 99, 0, 1, kDist)                            \
  X(output, "Output", 0, 10, 7, 0.01f, kFader)                               \
  /* --- tuning / engine ------------------------------------------------ */ \
  X(tuning, "Tuning", 0, 17, 0, 1, kTuning)                                  \
  X(tuningRoot, "Tuning Root", 0, 11, 0, 1, kKey)                            \
  X(oversampling, "Oversampling", 0, 2, 2, 1, kOversampling)               \
  X(modelRate, "Model Rate", 0, 1, 0, 1, kModelRate)                        \
  /* --- the Haas of the MDM1 strip (appended: automation indices of the \
     older parameters do not move) ------------------------------------ */ \
  X(haasMix, "Haas", 0, 100, 0, 0.1f, kPercent)                              \
  X(haasDelay, "Haas Delay", 0.001f, 0.04f, 0.015f, 0, kTime)                \
  X(haasFreq, "Haas Freq", 80, 8000, 700, 0, kHz)

enum ParamId : int
{
#define HHT_ENUM(id, name, mn, mx, df, st, fmt) id,
  HHT_PARAMS(HHT_ENUM)
#undef HHT_ENUM
  kNumParams
};

enum Format
{
  kEngine, kSlot, kHz, kUnit, kBipolar, kTime, kDepth, kSemis, kSemisInt, kPercent, kPercentBi, kVoiceMode, kDist,
  kFader, kTuning, kKey, kOversampling, kModelRate
};

// MDM1: the engines run at 48 kHz like in the studio (SC filters as they
// sound there), then go up to the oversampled back end. HD: the engines run
// oversampled, their filters become the analog prototypes (brighter).
enum ModelRate { kRateMdm1 = 0, kRateHd = 1 };

enum VoiceMode { kVoiceChoke = 0, kVoicePoly = 1 };

// the 14 modulated controls of a hit: 9 engine slots + the 5 filter controls
constexpr int kNumEngineSlots = 9;
constexpr int kNumSlots = 14;
constexpr int kSlotHpf = 9, kSlotRes = 10, kSlotLpf = 11, kSlotFenv = 12, kSlotFdec = 13;
// parameter holding the value / velocity depth / wheel depth of slot s
inline int slotParam(int s) { return s < kNumEngineSlots ? p1 + s : hpf + (s - kNumEngineSlots); }
inline int velParam(int s) { return v1 + s; }
inline int wheelParam(int s) { return w1 + s; }

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def, step;
  Format format;
  bool isChoice() const;
  bool isExp() const { return format == kHz || format == kTime; } // exponential travel
};

const std::vector<ParamDef>& paramDefs();
std::vector<std::string> choiceLabels(const ParamDef& d); // for selectors
// engine: needed to display the slots (their meaning depends on the engine)
std::string valueToText(const ParamDef& d, float value, int engine = -1);
float textToValue(const ParamDef& d, const std::string& text, int engine = -1);

// fader position (0..1) of a value, and back, following the travel law
float toPos(const ParamDef& d, float value);
float fromPos(const ParamDef& d, float pos);

} // namespace hht
