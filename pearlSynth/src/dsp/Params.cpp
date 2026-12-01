#include "Params.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstdlib>

#include "Circuits.h"
#include "Tuning.h"

namespace prl
{

bool ParamDef::isChoice() const
{
  return format == kMode || format == kSweepDir || format == kLfoWave || format == kOffOn || format == kEnvMode
         || format == kTuning || format == kKey || format == kOversampling;
}

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define PRL_DEF(id, name, mn, mx, df, st, fmt) d.push_back({#id, name, float(mn), float(mx), float(df), float(st), fmt});
    PRL_PARAMS(PRL_DEF)
#undef PRL_DEF
    return d;
  }();
  return defs;
}

static std::string fmt(const char* f, double v)
{
  char b[32];
  std::snprintf(b, sizeof(b), f, v);
  return b;
}

static std::string seconds(float s)
{
  if (s <= 0.f) return "Off";
  if (s < 1.f) return fmt("%.0f ms", double(s) * 1000.0);
  return fmt("%.2f s", double(s));
}

std::vector<std::string> choiceLabels(const ParamDef& d)
{
  std::vector<std::string> out;
  for (int v = int(d.min); v <= int(d.max); ++v) out.push_back(valueToText(d, float(v)));
  return out;
}

std::string valueToText(const ParamDef& d, float v)
{
  const int i = int(std::lround(v));
  switch (d.format)
  {
    case kFader: return fmt("%.1f", double(v));
    case kTune:
    {
      const float s = tuneSemis(v);
      return (s >= 0.f ? "+" : "") + fmt("%.1f st", double(s));
    }
    case kDecay: return seconds(decayTime40(v)); // to -40 dB, at C4
    case kSweepSpeed: return seconds(sweepTau(v) * 2.3f); // pitch sweep: 90 % done
    case kMode:
    {
      static const char* k[] = {"A", "B", "C", "D", "E", "F"};
      return k[std::clamp(i, 0, 5)];
    }
    case kSweepDir:
    {
      static const char* k[] = {"Up", "Off", "Down"};
      return k[std::clamp(i, 0, 2)];
    }
    case kLfoWave:
    {
      static const char* k[] = {"Square", "Off", "Triangle"};
      return k[std::clamp(i, 0, 2)];
    }
    case kLfoSpeed:
    {
      const float hz = lfoHz(v);
      return hz < 10.f ? fmt("%.2f Hz", double(hz)) : fmt("%.1f Hz", double(hz));
    }
    case kOffOn: return i ? "On" : "Off";
    case kSemis: return (v >= 0.f ? "+" : "") + fmt("%.2f st", double(v));
    case kSemisInt: return fmt("%.0f st", double(v));
    case kPercent: return fmt("%.0f%%", double(v));
    case kSpread:
    {
      const float s = v / 100.f;
      return fmt("%.1f:1", double(std::exp2(4.f * s)));
    }
    case kShLevel: return fmt("+-%.2f oct", double(shOctaves(v)));
    case kGlide: return seconds(glideSeconds(v));
    case kEnvMode: return i ? "Gate" : "Trigger";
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
    case kDist: return i <= 0 ? "Off" : i == 1 ? "Gate" : fmt("%.0f", double(i));
  }
  return fmt("%.2f", double(v));
}

float textToValue(const ParamDef& d, const std::string& text)
{
  if (d.isChoice())
  {
    for (int v = int(d.min); v <= int(d.max); ++v)
    {
      const auto label = valueToText(d, float(v));
      if (label.size() == text.size()
          && std::equal(label.begin(), label.end(), text.begin(),
                        [](char a, char b) { return std::tolower(a) == std::tolower(b); }))
        return float(v);
    }
  }
  if (d.format == kDist)
  {
    std::string t;
    for (char c : text) t += char(std::tolower(c));
    if (t.rfind("off", 0) == 0) return 0.f;
    if (t.rfind("gate", 0) == 0) return 1.f;
  }
  if (d.format == kTune)
  {
    // typed in semitones
    const float semis = float(std::atof(text.c_str()));
    return clampf(5.f + semis / 9.6f, d.min, d.max);
  }
  return clampf(float(std::atof(text.c_str())), d.min, d.max);
}

} // namespace prl
