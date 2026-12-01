#include "Params.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Synths.h"
#include "Ugens.h"
#include "Tuning.h"

namespace evry
{

bool ParamDef::isChoice() const
{
  return format == kSynth || format == kKeyMode || format == kTuning || format == kKey;
}

Real ParamDef::toNorm(Real v) const
{
  v = clampf(v, min, max);
  if (expo) return std::log(v / min) / std::log(max / min);
  return (v - min) / (max - min);
}

Real ParamDef::fromNorm(Real n) const
{
  n = clampf(n, 0., 1.);
  if (expo) return min * std::pow(max / min, n);
  return min + n * (max - min);
}

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define EVRY_DEF(id, name, mn, mx, df, st, fmt, ex) \
  d.push_back({#id, name, Real(mn), Real(mx), Real(df), Real(st), fmt, ex});
    EVRY_PARAMS(EVRY_DEF)
#undef EVRY_DEF
    return d;
  }();
  return defs;
}

static std::string fmt(const char* f, double v)
{
  char b[48];
  std::snprintf(b, sizeof(b), f, v);
  return b;
}

static std::string seconds(Real s)
{
  if (s < 0.001) return fmt("%.0f us", double(s) * 1.0e6);
  if (s < 0.01) return fmt("%.1f ms", double(s) * 1000.0);
  if (s < 1.) return fmt("%.0f ms", double(s) * 1000.0);
  return fmt("%.2f s", double(s));
}

static std::string hertz(Real hz)
{
  if (hz >= 1000.) return fmt("%.2f kHz", double(hz) / 1000.0);
  return fmt("%.0f Hz", double(hz));
}

std::vector<std::string> choiceLabels(const ParamDef& d)
{
  std::vector<std::string> out;
  for (int v = int(d.min); v <= int(d.max); ++v) out.push_back(valueToText(d, Real(v)));
  return out;
}

std::string valueToText(const ParamDef& d, Real v)
{
  const int i = int(std::lround(v));
  switch (d.format)
  {
    case kFader: return fmt("%.1f", double(v));
    case kSynth: return synthSpec(i).name;
    case kUnit: return fmt("%.0f%%", double(v) * 100.0);
    case kMul: return fmt("x%.2f", double(v));
    case kKeyMode: return i == kKeyAuto ? "Auto" : i == kKeyMpe ? "MPE" : "Standard";
    case kSemis:
      if (std::abs(v) < 0.005) return "0.00 st";
      return (v > 0. ? "+" : "") + fmt("%.2f st", double(v));
    case kSemisInt: return fmt("%.0f st", double(v));
    case kPercent: return fmt("%.0f%%", double(v));
    case kCurve:
      if (std::abs(v) < 0.0005) return "Linear";
      return (v > 0. ? "+" : "") + fmt("%.0f%%", double(v) * 100.0);
    case kInt: return fmt("%.0f", double(v));
    case kPan:
    {
      if (std::abs(v) < 0.5) return "C";
      return (v < 0. ? "L" : "R") + fmt("%.0f", double(std::abs(v)));
    }
    case kMs: return fmt("%.1f ms", double(v));
    case kHz: return hertz(v);
    case kDb: return (v > 0. ? "+" : "") + fmt("%.1f dB", double(v));
    case kQ: return fmt("%.2f", double(v));
    case kDist: return i <= 0 ? "Off" : i == 1 ? "Gate" : fmt("%.0f", double(i));
    case kAnalog: return v <= 0. ? "Ideal" : fmt("%.0f", double(v));
    case kTuning: return tuningName(i);
    case kKey:
    {
      static const char* k[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
      return k[std::clamp(i, 0, 11)];
    }
  }
  return fmt("%.2f", double(v));
}

Real textToValue(const ParamDef& d, const std::string& text)
{
  if (d.isChoice())
  {
    for (int v = int(d.min); v <= int(d.max); ++v)
    {
      const auto label = valueToText(d, Real(v));
      if (label.size() == text.size()
          && std::equal(label.begin(), label.end(), text.begin(),
                        [](char a, char b) { return std::tolower(a) == std::tolower(b); }))
        return Real(v);
    }
  }
  std::string t;
  for (char c : text) t += char(std::tolower(static_cast<unsigned char>(c)));
  if (d.format == kDist)
  {
    if (t.rfind("off", 0) == 0) return 0.;
    if (t.rfind("gate", 0) == 0) return 1.;
  }
  if (d.format == kPan)
  {
    if (t.rfind("c", 0) == 0) return 0.;
    if (t.rfind("l", 0) == 0) return clampf(-Real(std::atof(t.c_str() + 1)), d.min, d.max);
    if (t.rfind("r", 0) == 0) return clampf(Real(std::atof(t.c_str() + 1)), d.min, d.max);
  }
  double x = std::atof(t.c_str());
  if (d.format == kUnit || d.format == kCurve) x /= 100.0;
  if (d.format == kHz && t.find("k") != std::string::npos) x *= 1000.0;
  return clampf(Real(x), d.min, d.max);
}

} // namespace evry
