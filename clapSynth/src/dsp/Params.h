// ClapSynth parameters: one sound, the reference clap, and the few settings
// that make sense on it. Every default gives the reference back.
// JUCE-independent so the offline renderer can use it.
#pragma once

#include <string>
#include <vector>

namespace clp
{

// X-macro: ID, display name, min, max, default, step, format
#define CLP_PARAMS(X)                                        \
  X(tone, "Tone", -12, 12, 0, 0.01f, kSemis)                 \
  X(air, "Air", -18, 18, 0, 0.1f, kDb)                       \
  X(hands, "Hands", 1, 8, 4, 1, kCount)                      \
  X(spacing, "Spacing", 25, 400, 100, 0, kPercentExp)        \
  X(decay, "Decay", 25, 400, 100, 0, kPercentExp)            \
  X(variation, "Variation", 0, 100, 0, 0.1f, kPercent)       \
  X(level, "Level", -40, 6, 0, 0.1f, kDb)

enum ParamId : int
{
#define CLP_ENUM(id, name, mn, mx, df, st, fmt) id,
  CLP_PARAMS(CLP_ENUM)
#undef CLP_ENUM
  kNumParams
};

enum Format { kSemis, kDb, kCount, kPercentExp, kPercent };

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def, step;
  Format format;
  bool isExp() const { return format == kPercentExp; } // exponential travel
};

const std::vector<ParamDef>& paramDefs();
std::string valueToText(const ParamDef& d, float value);
float textToValue(const ParamDef& d, const std::string& text);

// fader position (0..1) of a value, and back, following the travel law
float toPos(const ParamDef& d, float value);
float fromPos(const ParamDef& d, float pos);

} // namespace clp
