// TomSynth parameters. The tom track of the MDM1 drum machine (studio,
// drums.scd) as a plug-in:
//  - ENGINE: one of the 15 tom engines of the MDM1, selected in a dropdown,
//  - 10 engine slots: the faders of the selected engine (their meaning, range
//    and default come from the engine, see Toms.h), stored as the fader
//    POSITION 0..1, exactly like the MDM1 sliders,
//  - per slot, the two bipolar depths of the MDM1: velocity and mod wheel
//    (+-1 = one full travel of the fader up / down),
//  - aftertouch > VCA (depth + hit time), the strip of the MDM1 mixer
//    channel (spread, pan, Haas, 4-band EQ),
//  - the back end of our synths: the Evolver distortion + gate, level,
//    microtuning, oversampling.
// JUCE-independent so the offline renderer can use it.
#pragma once

#include "Real.h"

#include <string>
#include <vector>

namespace tom
{

constexpr int kNumSlots = 10;

// X-macro: ID, display name, min, max, default, step, format, exponential
#define TOM_SLOT_PARAMS(X)                                                                    \
  X(p1, "Param 1", 0, 1, 0.5, 0.0001, kSlot, false)                                          \
  X(p2, "Param 2", 0, 1, 0.5, 0.0001, kSlot, false)                                          \
  X(p3, "Param 3", 0, 1, 0.5, 0.0001, kSlot, false)                                          \
  X(p4, "Param 4", 0, 1, 0.5, 0.0001, kSlot, false)                                          \
  X(p5, "Param 5", 0, 1, 0.5, 0.0001, kSlot, false)                                          \
  X(p6, "Param 6", 0, 1, 0.5, 0.0001, kSlot, false)                                          \
  X(p7, "Param 7", 0, 1, 0.5, 0.0001, kSlot, false)                                          \
  X(p8, "Param 8", 0, 1, 0.5, 0.0001, kSlot, false)                                          \
  X(p9, "Param 9", 0, 1, 0.5, 0.0001, kSlot, false)                                          \
  X(p10, "Param 10", 0, 1, 0.5, 0.0001, kSlot, false)                                        \
  X(v1, "Vel > Param 1", -1, 1, 0, 0.001, kDepth, false)                                      \
  X(v2, "Vel > Param 2", -1, 1, 0, 0.001, kDepth, false)                                      \
  X(v3, "Vel > Param 3", -1, 1, 0, 0.001, kDepth, false)                                      \
  X(v4, "Vel > Param 4", -1, 1, 0, 0.001, kDepth, false)                                      \
  X(v5, "Vel > Param 5", -1, 1, 0, 0.001, kDepth, false)                                      \
  X(v6, "Vel > Param 6", -1, 1, 0, 0.001, kDepth, false)                                      \
  X(v7, "Vel > Param 7", -1, 1, 0, 0.001, kDepth, false)                                      \
  X(v8, "Vel > Param 8", -1, 1, 0, 0.001, kDepth, false)                                      \
  X(v9, "Vel > Param 9", -1, 1, 0, 0.001, kDepth, false)                                      \
  X(v10, "Vel > Param 10", -1, 1, 0, 0.001, kDepth, false)                                    \
  X(w1, "Wheel > Param 1", -1, 1, 0, 0.001, kDepth, false)                                    \
  X(w2, "Wheel > Param 2", -1, 1, 0, 0.001, kDepth, false)                                    \
  X(w3, "Wheel > Param 3", -1, 1, 0, 0.001, kDepth, false)                                    \
  X(w4, "Wheel > Param 4", -1, 1, 0, 0.001, kDepth, false)                                    \
  X(w5, "Wheel > Param 5", -1, 1, 0, 0.001, kDepth, false)                                    \
  X(w6, "Wheel > Param 6", -1, 1, 0, 0.001, kDepth, false)                                    \
  X(w7, "Wheel > Param 7", -1, 1, 0, 0.001, kDepth, false)                                    \
  X(w8, "Wheel > Param 8", -1, 1, 0, 0.001, kDepth, false)                                    \
  X(w9, "Wheel > Param 9", -1, 1, 0, 0.001, kDepth, false)                                    \
  X(w10, "Wheel > Param 10", -1, 1, 0, 0.001, kDepth, false)

#define TOM_PARAMS(X)                                                                         \
  X(engine, "Engine", 0, 12, 0, 1, kEngine, false)                                             \
  TOM_SLOT_PARAMS(X)                                                                          \
  /* --- playing: pitch from the keys, velocity, aftertouch -------------- */                \
  X(tune, "Tune", -24, 24, 0, 0.01, kSemis, false)                                            \
  X(keyTrack, "Key Track", 0, 100, 100, 0.1, kPercent, false)                                 \
  X(bendRange, "Bend Range", 0, 24, 2, 1, kSemisInt, false)                                    \
  X(envMode, "Note Off", 0, 1, 0, 1, kEnvMode, false)                                          \
  X(velAmp, "Vel > Amp", 0, 100, 100, 0.1, kPercent, false)                                   \
  X(touchDepth, "AT > VCA", -1, 1, 0, 0.001, kTouch, false)                                   \
  X(touchTime, "AT Hit", 0.001, 2, 0.25, 0.0001, kSeconds, true)                            \
  /* --- the MDM1 mixer channel strip ------------------------------------ */                \
  X(spread, "Spread", 0, 100, 0, 0.1, kPercent, false)                                        \
  X(pan, "Pan", -100, 100, 0, 0.1, kPan, false)                                               \
  X(haasMix, "Haas", 0, 100, 0, 0.1, kPercent, false)                                         \
  X(haasDelay, "Haas Delay", 1, 40, 15, 0.01, kMs, true)                                      \
  X(haasFreq, "Haas Freq", 80, 8000, 700, 1, kHz, true)                                        \
  X(lowFreq, "Low Freq", 40, 250, 120, 0.1, kHz, true)                                        \
  X(lowGain, "Low Gain", -60, 20, 0, 0.1, kDb, false)                                         \
  X(lowQ, "Low Q", 0.2, 5, 1, 0.001, kQ, true)                                               \
  X(mid1Freq, "Mid 1 Freq", 250, 1200, 500, 0.1, kHz, true)                                   \
  X(mid1Gain, "Mid 1 Gain", -60, 20, 0, 0.1, kDb, false)                                      \
  X(mid1Q, "Mid 1 Q", 0.2, 10, 1, 0.001, kQ, true)                                           \
  X(mid2Freq, "Mid 2 Freq", 1200, 5000, 2000, 1, kHz, true)                                    \
  X(mid2Gain, "Mid 2 Gain", -60, 20, 0, 0.1, kDb, false)                                      \
  X(mid2Q, "Mid 2 Q", 0.2, 10, 1, 0.001, kQ, true)                                           \
  X(highFreq, "High Freq", 5000, 16000, 8000, 1, kHz, true)                                    \
  X(highGain, "High Gain", -60, 20, 0, 0.1, kDb, false)                                       \
  X(highQ, "High Q", 0.2, 5, 1, 0.001, kQ, true)                                             \
  /* --- back end: the Evolver's distortion + noise gate, level ---------- */                \
  X(distortion, "Distortion", 0, 99, 0, 1, kDist, false)                                       \
  X(output, "Output", 0, 10, 6.5, 0.01, kFader, false)                                       \
  /* --- tuning / engine -------------------------------------------------- */                \
  X(tuning, "Tuning", 0, 17, 0, 1, kTuning, false)                                             \
  X(tuningRoot, "Tuning Root", 0, 11, 0, 1, kKey, false)                                       \
  X(oversampling, "Oversampling", 0, 2, 2, 1, kOversampling, false)                           \
  /* --- not MDM1: the analog character of evoPlugin (component tolerances, \
     VCO jitter, OTA VCA, A/D front end, output stage). Always 100 in \
     the plug-in, not a host parameter (0 = ideal, for measurements) */                 \
  X(analog, "Analog Character", 0, 100, 100, 0.1f, kAnalog, false)

enum ParamId : int
{
#define TOM_ENUM(id, name, mn, mx, df, st, fmt, ex) id,
  TOM_PARAMS(TOM_ENUM)
#undef TOM_ENUM
  kNumParams
};

inline int slotParam(int k) { return p1 + k; }
inline int velParam(int k) { return v1 + k; }
inline int wheelParam(int k) { return w1 + k; }
inline bool isSlot(int id) { return id >= p1 && id <= p10; }

enum Format
{
  kFader, kEngine, kSlot, kDepth, kSemis, kSemisInt, kPercent, kEnvMode, kTouch, kSeconds, kPan, kMs, kHz, kDb, kQ,
  kDist, kTuning, kKey, kOversampling, kAnalog
};

enum EnvMode { kEnvGate = 0, kEnvOneShot = 1 };

struct ParamDef
{
  std::string id;
  std::string name;
  Real min, max, def, step;
  Format format;
  bool expo; // exponential travel (times, frequencies, Q)
  bool isChoice() const;
  // fader position 0..1 <-> value
  Real toNorm(Real v) const;
  Real fromNorm(Real n) const;
};

const std::vector<ParamDef>& paramDefs();
std::vector<std::string> choiceLabels(const ParamDef& d); // for selectors
std::string valueToText(const ParamDef& d, Real value);
Real textToValue(const ParamDef& d, const std::string& text);

// slot text with its engine context (the plain valueToText only knows the
// position)
std::string slotText(int engine, int slot, Real position);
// value typed in the units of the engine parameter -> slot position
Real slotTextToPosition(int engine, int slot, const std::string& text);

} // namespace tom
