#include "Params.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Catalog.h"
#include "Tuning.h"

namespace clp
{

bool ParamDef::isChoice() const
{
  return format == kEngine || format == kVoiceMode || format == kTuning || format == kKey || format == kOversampling
         || format == kModelRate;
}

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define CLP_DEF(id, name, mn, mx, df, st, fmt) d.push_back({#id, name, float(mn), float(mx), float(df), float(st), fmt});
    CLP_PARAMS(CLP_DEF)
#undef CLP_DEF
    // the slot defaults are those of the default engine (the MDM1 first one)
    const int e = int(d[engine].def);
    for (int s = 0; s < kNumSlots; ++s)
      if (const auto* spec = slotSpec(e, s))
        d[size_t(slotParam(s))].def = float(spec->pos(spec->def));
    return d;
  }();
  return defs;
}

static std::string fmt(const char* f, double v)
{
  char b[40];
  std::snprintf(b, sizeof(b), f, v);
  return b;
}

float toPos(const ParamDef& d, float v)
{
  if (d.max <= d.min) return 0.f;
  if (d.isExp()) return std::clamp(std::log(std::max(v, d.min) / d.min) / std::log(d.max / d.min), 0.f, 1.f);
  return std::clamp((v - d.min) / (d.max - d.min), 0.f, 1.f);
}

float fromPos(const ParamDef& d, float p)
{
  p = std::clamp(p, 0.f, 1.f);
  if (d.isExp()) return d.min * std::pow(d.max / d.min, p);
  return d.min + p * (d.max - d.min);
}

std::vector<std::string> choiceLabels(const ParamDef& d)
{
  std::vector<std::string> out;
  for (int v = int(d.min); v <= int(d.max); ++v) out.push_back(valueToText(d, float(v)));
  return out;
}

static int slotOf(const ParamDef& d)
{
  const auto& defs = paramDefs();
  for (int s = 0; s < kNumSlots; ++s)
    if (&defs[size_t(slotParam(s))] == &d) return s;
  return -1;
}

std::string valueToText(const ParamDef& d, float v, int engineIndex)
{
  const int i = int(std::lround(v));
  switch (d.format)
  {
    case kEngine: return engineSpec(i).name;
    case kSlot:
    {
      const int s = slotOf(d);
      if (engineIndex < 0) return fmt("%.0f%%", double(v) * 100.0);
      const auto* spec = slotSpec(engineIndex, s);
      return spec ? spec->text(spec->value(v)) : std::string("-");
    }
    case kHz: return hzText(v);
    case kTime: return timeText(v);
    case kDb: return std::abs(v) < 0.05f ? "0 dB" : v <= -59.95f ? "-60 dB" : (v > 0.f ? "+" : "") + fmt("%.1f dB", double(v));
    case kQ: return fmt("%.2f", double(v));
    case kPan: return std::abs(v) < 0.5f ? std::string("C") : (v < 0.f ? "L " : "R ") + fmt("%.0f", double(std::abs(v)));
    case kDepth: return std::abs(v) < 0.005f ? "0" : (v > 0.f ? "+" : "") + fmt("%.0f%%", double(v) * 100.0);
    case kSemis: return std::abs(v) < 0.005f ? "0 st" : (v > 0.f ? "+" : "") + fmt("%.2f st", double(v));
    case kSemisInt: return fmt("%.0f st", double(v));
    case kPercent: return fmt("%.0f%%", double(v));
    case kPercentBi: return std::abs(v) < 0.5f ? "0%" : (v > 0.f ? "+" : "") + fmt("%.0f%%", double(v));
    case kVoiceMode: return i ? "Poly" : "Choke";
    case kDist: return i <= 0 ? "Off" : i == 1 ? "Gate" : fmt("%.0f", double(i));
    case kFader: return fmt("%.1f", double(v));
    case kTuning: return tuningName(i);
    case kKey:
    {
      static const char* k[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
      return k[std::clamp(i, 0, 11)];
    }
    case kOversampling:
    {
      static const char* k[] = {"1x", "2x", "4x"};
      return k[std::clamp(i, 0, 2)];
    }
    case kModelRate: return i ? "HD" : "MDM1 48k";
    case kHarm: return fmt("H%.0f", double(i));
    case kClimb: return i == 0 ? "0" : fmt("%+.0f", double(i));
  }
  return fmt("%.2f", double(v));
}

float textToValue(const ParamDef& d, const std::string& text, int engineIndex)
{
  std::string t;
  for (char c : text) t += char(std::tolower(c));
  if (d.isChoice())
  {
    for (int v = int(d.min); v <= int(d.max); ++v)
    {
      std::string label;
      for (char c : valueToText(d, float(v))) label += char(std::tolower(c));
      if (label == t) return float(v);
    }
  }
  if (d.format == kDist)
  {
    if (t.rfind("off", 0) == 0) return 0.f;
    if (t.rfind("gate", 0) == 0) return 1.f;
  }
  if (d.format == kHarm && t.rfind("h", 0) == 0) t.erase(0, 1);
  double x = std::atof(t.c_str());
  const bool kilo = t.find('k') != std::string::npos;
  const bool milli = t.find("ms") != std::string::npos;
  if (d.format == kSlot)
  {
    const auto* spec = engineIndex >= 0 ? slotSpec(engineIndex, slotOf(d)) : nullptr;
    if (spec == nullptr) return std::clamp(float(x) / 100.f, 0.f, 1.f);
    if (spec->unit == uTime && milli) x /= 1000.0;
    if (spec->unit == uHz && kilo) x *= 1000.0;
    if (spec->unit == uPct) x /= 100.0;
    return float(spec->pos(x));
  }
  if (d.format == kHz && kilo) x *= 1000.0;
  if (d.format == kTime && milli) x /= 1000.0;
  if (d.format == kPan && t.rfind("l", 0) == 0) x = -std::atof(t.c_str() + 1);
  if (d.format == kPan && t.rfind("r", 0) == 0) x = std::atof(t.c_str() + 1);
  if (d.format == kDepth) x /= 100.0;
  return std::clamp(float(x), d.min, d.max);
}

} // namespace clp
