#include "Params.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Toms.h"
#include "Tuning.h"

namespace tom
{

bool ParamDef::isChoice() const
{
  return format == kEngine || format == kEnvMode || format == kTuning || format == kKey || format == kOversampling;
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
#define TOM_DEF(id, name, mn, mx, df, st, fmt, ex) \
  d.push_back({#id, name, Real(mn), Real(mx), Real(df), Real(st), fmt, ex});
    TOM_PARAMS(TOM_DEF)
#undef TOM_DEF
    // the slots start on the faders of the first engine (Tom)
    const auto& e0 = engineSpec(0);
    for (int k = 0; k < kNumSlots; ++k)
      d[size_t(slotParam(k))].def = k < int(e0.params.size()) ? slotPosition(e0.params[size_t(k)], e0.params[size_t(k)].def)
                                                               : 0.5;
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
    case kEngine: return engineSpec(i).name;
    case kSlot: return fmt("%.1f%%", double(v) * 100.0);
    case kDepth:
    case kTouch:
    {
      if (std::abs(v) < 0.0005) return "0";
      return (v > 0. ? "+" : "") + fmt("%.0f%%", double(v) * 100.0);
    }
    case kSemis:
      if (std::abs(v) < 0.005) return "0.00 st";
      return (v > 0. ? "+" : "") + fmt("%.2f st", double(v));
    case kSemisInt: return fmt("%.0f st", double(v));
    case kPercent: return fmt("%.0f%%", double(v));
    case kEnvMode: return i ? "One Shot" : "Gate";
    case kSeconds: return seconds(v);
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
    case kOversampling:
    {
      static const char* k[] = {"1x", "2x", "4x"};
      return k[std::clamp(i, 0, 2)];
    }
  }
  return fmt("%.2f", double(v));
}

static std::string unitText(const KParam& p, Real v)
{
  switch (p.unit)
  {
    case uSec: return seconds(v);
    case uHz: return hertz(v);
    case uMul: return fmt("x%.2f", double(v));
    case uAmt: return p.max <= 1.5 ? fmt("%.0f%%", double(v) * 100.0) : fmt("%.2f", double(v));
    case uInt: return fmt("%.0f", double(std::round(v)));
    case uBits:
    {
      static const char* k[] = {"16 bit", "12 bit", "8 bit", "5 bit", "4 bit", "3 bit", "2 bit"};
      return k[std::clamp(int(std::lround(v)), 0, 6)];
    }
    case uSemi: return fmt("+%.1f st", double(v));
    case uOct: return fmt("+%.1f oct", double(std::log2(1. + v)));
  }
  return fmt("%.2f", double(v));
}

std::string slotText(int engine, int slot, Real position)
{
  const auto& spec = engineSpec(engine);
  if (slot < 0 || slot >= int(spec.params.size())) return "-";
  const auto& p = spec.params[size_t(slot)];
  return unitText(p, slotValue(p, position));
}

Real slotTextToPosition(int engine, int slot, const std::string& text)
{
  const auto& spec = engineSpec(engine);
  if (slot < 0 || slot >= int(spec.params.size())) return 0.;
  const auto& p = spec.params[size_t(slot)];
  std::string t;
  for (char c : text)
    if (!std::isspace(static_cast<unsigned char>(c))) t += char(std::tolower(static_cast<unsigned char>(c)));
  double x = std::atof(t.c_str() + (t.rfind('x', 0) == 0 || t.rfind('+', 0) == 0 ? 1 : 0));
  if (p.unit == uSec)
  {
    if (t.find("us") != std::string::npos) x *= 1.0e-6;
    else if (t.find("ms") != std::string::npos) x *= 1.0e-3;
  }
  else if (p.unit == uHz && t.find("k") != std::string::npos)
    x *= 1000.0;
  else if (p.unit == uAmt && p.max <= 1.5)
    x /= 100.0;
  else if (p.unit == uOct)
    x = std::exp2(x) - 1.0;
  return slotPosition(p, Real(x));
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
  if (d.format == kSlot || d.format == kDepth || d.format == kTouch) x /= 100.0;
  if (d.format == kSeconds && t.find("ms") != std::string::npos) x /= 1000.0;
  if (d.format == kHz && t.find("k") != std::string::npos) x *= 1000.0;
  return clampf(Real(x), d.min, d.max);
}

} // namespace tom
