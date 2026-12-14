#include "Params.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace clp
{

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = {
#define CLP_DEF(id, name, mn, mx, df, st, fmt) {#id, name, float(mn), float(mx), float(df), float(st), fmt},
      CLP_PARAMS(CLP_DEF)
#undef CLP_DEF
  };
  return defs;
}

float toPos(const ParamDef& d, float v)
{
  if (d.isExp()) return std::clamp(std::log(std::max(v, d.min) / d.min) / std::log(d.max / d.min), 0.f, 1.f);
  return std::clamp((v - d.min) / (d.max - d.min), 0.f, 1.f);
}

float fromPos(const ParamDef& d, float p)
{
  p = std::clamp(p, 0.f, 1.f);
  if (d.isExp()) return d.min * std::pow(d.max / d.min, p);
  return d.min + p * (d.max - d.min);
}

std::string valueToText(const ParamDef& d, float value)
{
  char b[40];
  const double v = double(value);
  switch (d.format)
  {
    case kSemis:
      if (std::abs(v) < 0.005) return "0 st";
      std::snprintf(b, sizeof(b), "%+.1f st", v);
      break;
    case kDb:
      if (std::abs(v) < 0.05) return "0 dB";
      std::snprintf(b, sizeof(b), "%+.1f dB", v);
      break;
    case kCount: std::snprintf(b, sizeof(b), "%d", int(std::lround(v))); break;
    default: std::snprintf(b, sizeof(b), "%.0f%%", v); break;
  }
  return b;
}

float textToValue(const ParamDef& d, const std::string& text)
{
  return std::clamp(float(std::atof(text.c_str())), d.min, d.max);
}

} // namespace clp
