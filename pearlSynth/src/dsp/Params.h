// PearlSynth parameters: ONE channel of the Pearl Syncussion SY-1, played from
// the keyboard. Three groups:
//  - the front panel of an SY-1 channel (sliders 0..10, selectors),
//  - INSIDE: what is set by trimmers or by the classic mods of the hardware,
//  - KEYBOARD: what the keyboard assignment adds (tracking, glide, gate...).
// Plus one stage taken from the Evolver (evoPlugin): distortion + noise gate.
// JUCE-independent so the offline renderer can use it.
#pragma once

#include <string>
#include <vector>

namespace prl
{

// X-macro: ID, display name, min, max, default, step, format
#define PRL_PARAMS(X)                                                        \
  /* --- SY-1 channel front panel ------------------------------------ */  \
  X(mode, "Osc Mode", 0, 5, 1, 1, kMode)                                     \
  X(tune, "Tune", 0, 10, 5, 0.001f, kTune)                                   \
  X(decay, "Decay", 0, 10, 4.5f, 0.01f, kDecay)                              \
  X(width, "Width", 0, 10, 5, 0.01f, kFader)                                 \
  X(sweepSpeed, "Sweep Speed", 0, 10, 5.5f, 0.01f, kSweepSpeed)                   \
  X(sweepRange, "Sweep Range", 0, 10, 3, 0.01f, kFader)                      \
  X(sweepDir, "Sweep", 0, 2, 2, 1, kSweepDir)                                \
  X(lfoSpeed, "LFO Speed", 0, 10, 5, 0.01f, kLfoSpeed)                       \
  X(lfoDepth, "LFO Depth", 0, 10, 0, 0.01f, kFader)                          \
  X(lfoWave, "LFO Wave", 0, 2, 1, 1, kLfoWave)                               \
  X(sampleHold, "S&H", 0, 1, 0, 1, kOffOn)                                   \
  X(output, "Output", 0, 10, 7, 0.01f, kFader)                               \
  /* --- back end: the Evolver's distortion + noise gate ---------------- */  \
  X(distortion, "Distortion", 0, 99, 0, 1, kDist)                            \
  /* --- inside: trimmers and classic mods ---------------------------- */  \
  X(osc2Offset, "Osc2 Offset", -6, 6, 0, 0.01f, kSemis)                      \
  X(fmDepth, "FM Depth", 0, 100, 50, 0.1f, kPercent)                         \
  X(cmos, "CMOS Bias", 0, 100, 25, 0.1f, kPercent)                           \
  X(spread, "Pole Spread", 0, 100, 50, 0.1f, kSpread)                        \
  X(resonance, "Resonance", 0, 100, 0, 0.1f, kPercent)                       \
  X(drive, "VCF Drive", 0, 100, 50, 0.1f, kPercent)                          \
  X(drift, "Drift", 0, 100, 35, 0.1f, kPercent)                              \
  X(vintage, "Vintage Track", 0, 100, 30, 0.1f, kPercent)                    \
  X(noiseBlend, "Noise > VCA", 0, 100, 0, 0.1f, kPercent)                    \
  X(shLevel, "S&H Level", 0, 100, 50, 0.1f, kShLevel)                        \
  X(velSens, "Vel Sens", 0, 100, 70, 0.1f, kPercent)                         \
  X(oscReset, "Osc Reset", 0, 1, 0, 1, kOffOn)                               \
  /* --- keyboard assignment ------------------------------------------ */  \
  X(keyTrack, "Key Track", 0, 100, 100, 0.1f, kPercent)                      \
  X(glide, "Glide", 0, 100, 0, 0.1f, kGlide)                                 \
  X(envMode, "Env Mode", 0, 1, 0, 1, kEnvMode)                               \
  X(bendRange, "Bend Range", 0, 24, 2, 1, kSemisInt)                         \
  X(wheelLfo, "Wheel > LFO", 0, 100, 50, 0.1f, kPercent)                     \
  X(lfoRetrig, "LFO Retrig", 0, 1, 0, 1, kOffOn)                             \
  X(tuning, "Tuning", 0, 17, 0, 1, kTuning)                                  \
  X(tuningRoot, "Tuning Root", 0, 11, 0, 1, kKey)                            \
  X(oversampling, "Oversampling", 0, 2, 2, 1, kOversampling)

enum ParamId : int
{
#define PRL_ENUM(id, name, mn, mx, df, st, fmt) id,
  PRL_PARAMS(PRL_ENUM)
#undef PRL_ENUM
  kNumParams
};

enum Format
{
  kFader, kTune, kDecay, kSweepSpeed, kMode, kSweepDir, kLfoSpeed, kLfoWave, kOffOn, kSemis, kSemisInt, kPercent, kSpread,
  kShLevel, kGlide, kEnvMode, kTuning, kKey, kOversampling, kDist
};

enum SweepDir { kSweepUp = 0, kSweepOff = 1, kSweepDown = 2 };
enum LfoWave { kLfoSquare = 0, kLfoOff = 1, kLfoTri = 2 };
enum EnvMode { kEnvTrigger = 0, kEnvGate = 1 };

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def, step;
  Format format;
  bool isChoice() const;
};

const std::vector<ParamDef>& paramDefs();
std::vector<std::string> choiceLabels(const ParamDef& d); // for selectors
std::string valueToText(const ParamDef& d, float value);
float textToValue(const ParamDef& d, const std::string& text);

} // namespace prl
