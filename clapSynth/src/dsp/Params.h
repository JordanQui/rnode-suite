// ClapSynth parameters. The engines of the MDM1 Clap track (studio, drums.scd)
// assigned to the keyboard. Groups:
//  - ENGINE: the engine dropdown and its 10 parameter slots (meaning set by the
//    selected engine, like the sliders of an MDM1 track), stored as fader
//    positions 0..1,
//  - MOD: velocity and mod wheel depth of every slot (bipolar, the "vel" and
//    "mw" sliders of the MDM1), aftertouch VCA,
//  - PLAY: tuning, key tracking, voice mode,
//  - BODY: the two sines struck by every hand of a clap (Body.h),
//  - STRIP: the MDM1 channel strip (spread, 4-band EQ, Haas, pan),
//  - the Evolver's distortion stage, the output, tuning tables, oversampling.
// No "Analog" parameter: the analog character (component tolerances, OTA VCA,
// line amplifier) is always on, at the suite's 100.
// JUCE-independent so the offline renderer can use it.
#pragma once

#include <string>
#include <vector>

namespace clp
{

// X-macro: ID, display name, min, max, default, step, format
#define CLP_SLOT_PARAMS(X, P, N, MN, DF, F)                                   \
  X(P##1, N " 1", MN, 1, DF, 0, F) X(P##2, N " 2", MN, 1, DF, 0, F)           \
  X(P##3, N " 3", MN, 1, DF, 0, F) X(P##4, N " 4", MN, 1, DF, 0, F)           \
  X(P##5, N " 5", MN, 1, DF, 0, F) X(P##6, N " 6", MN, 1, DF, 0, F)           \
  X(P##7, N " 7", MN, 1, DF, 0, F) X(P##8, N " 8", MN, 1, DF, 0, F)           \
  X(P##9, N " 9", MN, 1, DF, 0, F) X(P##10, N " 10", MN, 1, DF, 0, F)

#define CLP_PARAMS(X)                                                        \
  /* --- engine and its slots (fader positions) ----------------------- */  \
  X(engine, "Engine", 0, 13, 0, 1, kEngine)                                  \
  CLP_SLOT_PARAMS(X, p, "Param", 0, 0.5f, kSlot)                             \
  /* --- velocity and mod wheel depth of every slot (MDM1 vel / mw) --- */  \
  CLP_SLOT_PARAMS(X, v, "Vel >", -1, 0, kDepth)                              \
  CLP_SLOT_PARAMS(X, w, "Wheel >", -1, 0, kDepth)                            \
  /* --- play ---------------------------------------------------------- */ \
  X(tune, "Tune", -48, 48, 0, 0.01f, kSemis)                                 \
  X(keyTrack, "Key Track", 0, 100, 100, 0.1f, kPercent)                      \
  X(velAmp, "Vel > Amp", 0, 100, 100, 0.1f, kPercent)                        \
  X(bendRange, "Bend Range", 0, 24, 2, 1, kSemisInt)                         \
  X(voiceMode, "Voice Mode", 0, 1, 0, 1, kVoiceMode)                         \
  X(atDepth, "AT Depth", -100, 100, 0, 0.1f, kPercentBi)                     \
  X(atTime, "AT Hit Time", 0.001f, 2, 0.25f, 0, kTime)                       \
  /* --- the MDM1 channel strip ----------------------------------------- */ \
  X(spread, "Spread", 0, 100, 0, 0.1f, kPercent)                             \
  X(pan, "Pan", -100, 100, 0, 0.1f, kPan)                                    \
  X(haasMix, "Haas", 0, 100, 0, 0.1f, kPercent)                              \
  X(haasDelay, "Haas Delay", 0.001f, 0.04f, 0.015f, 0, kTime)                \
  X(haasFreq, "Haas Freq", 80, 8000, 700, 0, kHz)                            \
  X(lowFreq, "Low Freq", 40, 250, 120, 0, kHz)                               \
  X(lowGain, "Low Gain", -60, 20, 0, 0.1f, kDb)                              \
  X(lowQ, "Low Q", 0.2f, 5, 1, 0, kQ)                                        \
  X(mid1Freq, "Mid 1 Freq", 250, 1200, 500, 0, kHz)                          \
  X(mid1Gain, "Mid 1 Gain", -60, 20, 0, 0.1f, kDb)                           \
  X(mid1Q, "Mid 1 Q", 0.2f, 10, 1, 0, kQ)                                    \
  X(mid2Freq, "Mid 2 Freq", 1200, 5000, 2000, 0, kHz)                        \
  X(mid2Gain, "Mid 2 Gain", -60, 20, 0, 0.1f, kDb)                           \
  X(mid2Q, "Mid 2 Q", 0.2f, 10, 1, 0, kQ)                                    \
  X(highFreq, "High Freq", 5000, 16000, 8000, 0, kHz)                        \
  X(highGain, "High Gain", -60, 20, 0, 0.1f, kDb)                            \
  X(highQ, "High Q", 0.2f, 5, 1, 0, kQ)                                      \
  /* --- back end: the Evolver's distortion + noise gate, output -------- */ \
  X(distortion, "Distortion", 0, 99, 0, 1, kDist)                            \
  X(output, "Output", 0, 10, 6.5f, 0.01f, kFader)                            \
  /* --- tuning / engine ------------------------------------------------ */ \
  X(tuning, "Tuning", 0, 17, 0, 1, kTuning)                                  \
  X(tuningRoot, "Tuning Root", 0, 11, 0, 1, kKey)                            \
  X(oversampling, "Oversampling", 0, 2, 2, 1, kOversampling)                 \
  X(modelRate, "Model Rate", 0, 1, 0, 1, kModelRate)                         \
  /* --- body: two sines in every hand of the claps (not in the MDM1) ---- */ \
  X(bodyPitch, "Body Pitch", 40, 4000, 330, 0, kHz)                          \
  X(bodyHarm1, "Sine 1 Harmonic", 1, 16, 1, 1, kHarm)                        \
  X(bodyLevel1, "Sine 1 Level", 0, 100, 45, 0.1f, kPercent)                  \
  X(bodyHarm2, "Sine 2 Harmonic", 1, 16, 3, 1, kHarm)                        \
  X(bodyLevel2, "Sine 2 Level", 0, 100, 30, 0.1f, kPercent)                  \
  X(bodyLength, "Body Length", 0.001f, 0.06f, 0.012f, 0, kTime)              \
  X(bodyBend, "Body Bend", -100, 100, 20, 0.1f, kPercentBi)                  \
  X(bodyClimb, "Body Climb", -4, 4, 0, 1, kClimb)                            \
  X(bodyFm, "Body FM", 0, 100, 0, 0.1f, kPercent)

enum ParamId : int
{
#define CLP_ENUM(id, name, mn, mx, df, st, fmt) id,
  CLP_PARAMS(CLP_ENUM)
#undef CLP_ENUM
  kNumParams
};

enum Format
{
  kEngine, kSlot, kHz, kTime, kDb, kQ, kPan, kDepth, kSemis, kSemisInt, kPercent, kPercentBi, kVoiceMode, kDist,
  kFader, kTuning, kKey, kOversampling, kModelRate, kHarm, kClimb
};

// MDM1: the engines run at 48 kHz like in the studio, then go up to the
// oversampled back end. HD: the engines run oversampled (their tanh, combs and
// chaos no longer alias).
enum ModelRate { kRateMdm1 = 0, kRateHd = 1 };

enum VoiceMode { kVoiceChoke = 0, kVoicePoly = 1 };

// the modulated controls of a hit: the 10 engine slots
constexpr int kNumSlots = 10;
// parameter holding the value / velocity depth / wheel depth of slot s
inline int slotParam(int s) { return p1 + s; }
// the 4 bands of the EQ
inline int eqFreqParam(int b) { return lowFreq + 3 * b; }
inline int eqGainParam(int b) { return lowGain + 3 * b; }
inline int eqQParam(int b) { return lowQ + 3 * b; }
inline int velParam(int s) { return v1 + s; }
inline int wheelParam(int s) { return w1 + s; }

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def, step;
  Format format;
  bool isChoice() const;
  bool isExp() const { return format == kHz || format == kTime || format == kQ; } // exponential travel
};

const std::vector<ParamDef>& paramDefs();
std::vector<std::string> choiceLabels(const ParamDef& d); // for selectors
// engine: needed to display the slots (their meaning depends on the engine)
std::string valueToText(const ParamDef& d, float value, int engine = -1);
float textToValue(const ParamDef& d, const std::string& text, int engine = -1);

// fader position (0..1) of a value, and back, following the travel law
float toPos(const ParamDef& d, float value);
float fromPos(const ParamDef& d, float pos);

} // namespace clp
