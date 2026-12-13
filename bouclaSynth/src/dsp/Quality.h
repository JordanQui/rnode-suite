// Quality modes. Every difference is measured in docs/05-resultats-validation.md
// (tools/validate.cpp): accuracy against SPICE, aliasing, CPU.
#pragma once

namespace boucla
{

enum class Quality
{
  Studio = 0,   // real time, low CPU
  Ultra = 1,    // real time, high CPU
  Reference = 2, // offline rendering
  Eco = 3       // live polyphony: 2x, static cells + ADAA
};

struct QualitySpec
{
  int oversampling;   // factor over the host rate
  bool dynamicCells;  // 259 folder cells: CA3160 macromodel (GBW, slew, rails)
  bool adaa;          // antiderivative anti-aliasing of the static cells
  bool longDecimator; // last halfband stage: 95 taps (>120 dB) instead of 63
};

inline QualitySpec qualitySpec(Quality q)
{
  switch (q)
  {
  case Quality::Studio: return {4, false, true, false};
  case Quality::Ultra: return {8, false, true, true};
  case Quality::Reference: return {32, true, false, true};
  case Quality::Eco: return {2, false, true, false};
  }
  return {4, false, true, false};
}

inline const char* qualityName(Quality q)
{
  switch (q)
  {
  case Quality::Studio: return "Studio";
  case Quality::Ultra: return "Ultra";
  case Quality::Reference: return "Reference";
  case Quality::Eco: return "Eco";
  }
  return "?";
}

} // namespace boucla
