// CloudFX parameters. The Mutable Instruments Clouds texture synthesizer
// (Emilie Gillet, eurorack/clouds, MIT) as an audio effect:
//  - MODE and QUALITY: the two buttons of the module (4 playback modes, 4
//    buffer qualities: 16 / 8 bit x stereo / mono),
//  - the five pots: POSITION, SIZE, PITCH, DENSITY, TEXTURE,
//  - the four parameters the BLEND pot cycles through on the module, here
//    each on its own dial: DRY/WET, SPREAD, FEEDBACK, REVERB,
//  - FREEZE (button / gate of the module), IN GAIN (the input attenuator of
//    the module), OUTPUT (not on the module).
// Pots and dials are stored 0..100 % (the module's 0..1 travel), PITCH in
// semitones (+-4 octaves: knob + V/OCT range of the module).
// JUCE-independent so the offline tools can use it.
#pragma once

#include <string>
#include <vector>

namespace cld
{

// X-macro: ID, display name, min, max, default, step, format, exponential
#define CLD_PARAMS(X)                                                                         \
  X(mode, "Mode", 0, 3, 0, 1, kMode, false)                                                    \
  X(quality, "Quality", 0, 3, 0, 1, kQuality, false)                                           \
  /* --- the five pots ---------------------------------------------------- */                \
  X(position, "Position", 0, 100, 30, 0.01f, kPercent, false)                                  \
  X(size, "Size", 0, 100, 50, 0.01f, kPercent, false)                                          \
  X(pitch, "Pitch", -48, 48, 0, 0.01f, kSemis, false)                                          \
  X(density, "Density", 0, 100, 70, 0.01f, kPercent, false)                                    \
  X(texture, "Texture", 0, 100, 50, 0.01f, kPercent, false)                                    \
  /* --- the BLEND parameters -------------------------------------------- */                 \
  X(dryWet, "Dry/Wet", 0, 100, 50, 0.01f, kPercent, false)                                     \
  X(spread, "Stereo Spread", 0, 100, 0, 0.01f, kPercent, false)                                \
  X(feedback, "Feedback", 0, 100, 0, 0.01f, kPercent, false)                                   \
  X(reverb, "Reverb", 0, 100, 0, 0.01f, kPercent, false)                                       \
  /* --- performance / levels ------------------------------------------- */                 \
  X(freeze, "Freeze", 0, 1, 0, 1, kToggle, false)                                              \
  X(inGain, "In Gain", -18, 18, 0, 0.01f, kDb, false)                                          \
  X(output, "Output", -24, 12, 0, 0.01f, kDb, false)

enum ParamId : int
{
#define CLD_ENUM(id, name, mn, mx, df, st, fmt, ex) id,
  CLD_PARAMS(CLD_ENUM)
#undef CLD_ENUM
  kNumParams
};

enum Format
{
  kMode, kQuality, kPercent, kSemis, kDb, kToggle
};

// playback modes, in the order of the module (clouds::PlaybackMode)
enum Mode
{
  kGranular = 0,
  kStretch = 1,  // pitch shifter / time stretcher (WSOLA)
  kLooping = 2,  // looping delay
  kSpectral = 3, // phase vocoder
  kNumModes
};

// buffer quality, in the order of the module: bit 0 = mono, bit 1 = 8 bit
// mu-law at 16 kHz (clouds::GranularProcessor::set_quality)
enum Quality
{
  k16Stereo = 0,
  k16Mono = 1,
  k8Stereo = 2,
  k8Mono = 3,
  kNumQualities
};

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def, step;
  Format format;
  bool expo;
  bool isChoice() const { return format == kMode || format == kQuality; }
};

const std::vector<ParamDef>& paramDefs();
std::vector<std::string> choiceLabels(const ParamDef& d); // for selectors
std::string valueToText(const ParamDef& d, float value);
float textToValue(const ParamDef& d, const std::string& text);

const char* modeName(int mode);       // "Granular"...
const char* modeShortName(int mode);  // "GRAIN"...
const char* qualityName(int quality); // "16 bit stereo"...
// what the five pots do in a mode (labels of the module's manual)
const char* potRole(int mode, int paramId);
const char* modeHint(int mode);

} // namespace cld
