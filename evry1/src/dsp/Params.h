// EVRY-1 parameters: the MPE synth pool of the studio (mpe_synths.scd) as one
// plug-in. Groups:
//  - SYNTH: the synth of the catalogue, its two fixed settings (ctrl1 /
//    ctrl2 of the SynthDefs, default = the SynthDef's), the release (rls of
//    the SynthDef, scaled);
//  - PLAY: Auto / MPE / standard keyboard, bend ranges, spread (random position of
//    each note, ~mpeNotePanSpread), pressure / slide curves, velocity as the
//    starting pressure, voices, tune;
//  - the mpeStrip of the studio: 4-band EQ, chorus, Haas, pan;
//  - the back end of our synths: Evolver distortion + gate, analog
//    character, output level, microtuning.
// JUCE-independent so the offline renderer can use it.
#pragma once

#include "Real.h"

#include <string>
#include <vector>

namespace evry
{

// X-macro: ID, display name, min, max, default, step, format, exponential
#define EVRY_PARAMS(X)                                                                        \
  X(synth, "Synth", 0, 130, 0, 1, kSynth, false)                                                \
  X(ctrl1, "Ctrl 1", 0, 1, 0.5, 0.001, kUnit, false)                                           \
  X(ctrl2, "Ctrl 2", 0, 1, 0.5, 0.001, kUnit, false)                                           \
  X(release, "Release", 0.25, 4, 1, 0.001, kMul, true)                                         \
  /* --- playing ---------------------------------------------------------- */                \
  X(keyMode, "Keyboard", 0, 2, 0, 1, kKeyMode, false)                                          \
  X(mpeBendRange, "MPE Bend", 1, 96, 48, 1, kSemisInt, false)                                  \
  X(bendRange, "Bend Range", 0, 24, 2, 1, kSemisInt, false)                                    \
  X(spread, "Spread", 0, 100, 50, 0.1, kPercent, false)                                        \
  X(pressCurve, "Pressure Curve", -1, 1, 0, 0.001, kCurve, false)                              \
  X(slideCurve, "Slide Curve", -1, 1, 0, 0.001, kCurve, false)                                 \
  X(velPress, "Vel > Pressure", 0, 100, 100, 0.1, kPercent, false)                             \
  X(voices, "Voices", 1, 16, 16, 1, kInt, false)                                               \
  X(tune, "Tune", -24, 24, 0, 0.01, kSemis, false)                                             \
  /* --- the mpeStrip of the studio --------------------------------------- */                \
  X(lowFreq, "Low Freq", 40, 250, 120, 0.1, kHz, true)                                         \
  X(lowGain, "Low Gain", -24, 18, 0, 0.1, kDb, false)                                          \
  X(lowQ, "Low Q", 0.2, 5, 1, 0.001, kQ, true)                                                 \
  X(mid1Freq, "Mid 1 Freq", 250, 1200, 500, 0.1, kHz, true)                                    \
  X(mid1Gain, "Mid 1 Gain", -24, 18, 0, 0.1, kDb, false)                                       \
  X(mid1Q, "Mid 1 Q", 0.2, 10, 1, 0.001, kQ, true)                                             \
  X(mid2Freq, "Mid 2 Freq", 1200, 5000, 2000, 1, kHz, true)                                    \
  X(mid2Gain, "Mid 2 Gain", -24, 18, 0, 0.1, kDb, false)                                       \
  X(mid2Q, "Mid 2 Q", 0.2, 10, 1, 0.001, kQ, true)                                             \
  X(highFreq, "High Freq", 5000, 16000, 8000, 1, kHz, true)                                    \
  X(highGain, "High Gain", -24, 18, 0, 0.1, kDb, false)                                        \
  X(highQ, "High Q", 0.2, 5, 1, 0.001, kQ, true)                                               \
  X(chorusMix, "Chorus", 0, 100, 0, 0.1, kPercent, false)                                      \
  X(chorusDepth, "Chorus Depth", 0, 100, 1, 0.1, kPercent, false)                              \
  X(chorusFb, "Chorus Fdbk", 0, 120, 20, 0.1, kPercent, false)                                 \
  X(haasMix, "Haas", 0, 100, 0, 0.1, kPercent, false)                                          \
  X(haasDelay, "Haas Delay", 1, 30, 15, 0.01, kMs, true)                                       \
  X(haasFreq, "Haas Freq", 200, 4000, 700, 1, kHz, true)                                       \
  X(pan, "Pan", -100, 100, 0, 0.1, kPan, false)                                                \
  /* --- back end ---------------------------------------------------------- */               \
  X(distortion, "Distortion", 0, 99, 0, 1, kDist, false)                                       \
  X(analog, "Analog Character", 0, 100, 100, 0.1, kAnalog, false)                              \
  X(output, "Output", 0, 10, 6.5, 0.01, kFader, false)                                         \
  X(tuning, "Tuning", 0, 17, 0, 1, kTuning, false)                                             \
  X(tuningRoot, "Tuning Root", 0, 11, 0, 1, kKey, false)

enum ParamId : int
{
#define EVRY_ENUM(id, name, mn, mx, df, st, fmt, ex) id,
  EVRY_PARAMS(EVRY_ENUM)
#undef EVRY_ENUM
  kNumParams
};

enum Format
{
  kFader, kSynth, kUnit, kMul, kKeyMode, kSemis, kSemisInt, kPercent, kCurve, kInt, kPan, kMs, kHz, kDb, kDist,
  kAnalog, kTuning, kKey, kQ
};

// Auto: channel 1 = a standard keyboard (polyphonic, Live without MPE mode
// sends everything there), channels 2..16 = MPE note channels. MPE: as the
// studio, every channel one note. Standard: every channel polyphonic.
enum KeyMode { kKeyAuto = 0, kKeyMpe = 1, kKeyStandard = 2 };

struct ParamDef
{
  std::string id;
  std::string name;
  Real min, max, def, step;
  Format format;
  bool expo; // exponential travel (times, frequencies)
  bool isChoice() const;
  // fader position 0..1 <-> value
  Real toNorm(Real v) const;
  Real fromNorm(Real n) const;
};

const std::vector<ParamDef>& paramDefs();
std::vector<std::string> choiceLabels(const ParamDef& d); // for selectors
std::string valueToText(const ParamDef& d, Real value);
Real textToValue(const ParamDef& d, const std::string& text);

} // namespace evry
