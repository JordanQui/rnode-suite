#include "Params.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace d1k
{

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define D1K_DEF(id, name, mn, mx, df, st, fmt) d.push_back({#id, name, float(mn), float(mx), float(df), float(st), fmt});
    D1K_PARAMS(D1K_DEF)
#undef D1K_DEF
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
  if (s < 0.01f) return fmt("%.1f ms", double(s) * 1000.0);
  if (s < 1.f) return fmt("%.0f ms", double(s) * 1000.0);
  return fmt("%.2f s", double(s));
}

std::string noteName(int n)
{
  static const char* k[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  n = std::clamp(n, 0, 127);
  return std::string(k[n % 12]) + std::to_string(n / 12 - 2); // Ableton: 36 = C1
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
      const float hz = tuneHz(v);
      return hz < 100.f ? fmt("%.1f Hz", double(hz)) : fmt("%.0f Hz", double(hz));
    }
    case kDecay: return seconds(decayT60(v));
    case kSweep: return sweepOct(v) < 0.005f ? std::string("Off") : fmt("+%.2f oct", double(sweepOct(v)));
    case kSweepTime: return seconds(sweepTau(v));
    case kPunch: return fmt("%.2f ms", double(punchTau(v)) * 1000.0);
    case kNote: return noteName(i) + " (" + std::to_string(i) + ")";
    case kAttack: return seconds(cymAttack(v));
    case kCymDecay: return seconds(cymDecay(v));
    case kTone: return cymToneHz(v) < 1000.f ? fmt("%.0f Hz", double(cymToneHz(v))) : fmt("%.1f kHz", double(cymToneHz(v)) / 1000.0);
    case kDrive:
    {
      const float db = 20.f * std::log10(driveGain(v));
      return (db >= 0.f ? "+" : "") + fmt("%.1f dB", double(db));
    }
    case kDist: return i <= 0 ? "Off" : i == 1 ? "Gate" : fmt("%.0f", double(i));
    case kPercent: return fmt("%.0f%%", double(v));
    case kMains: return i ? "60 Hz" : "50 Hz";
    case kOversampling:
    {
      static const char* k[] = {"1x", "2x", "4x"};
      return k[std::clamp(i, 0, 2)];
    }
  }
  return fmt("%.2f", double(v));
}

float textToValue(const ParamDef& d, const std::string& text)
{
  std::string t;
  for (char c : text) t += char(std::tolower(static_cast<unsigned char>(c)));
  if (d.isChoice())
  {
    for (int v = int(d.min); v <= int(d.max); ++v)
    {
      std::string label;
      for (char c : valueToText(d, float(v))) label += char(std::tolower(static_cast<unsigned char>(c)));
      if (label == t) return float(v);
    }
  }
  const float x = float(std::atof(text.c_str()));
  switch (d.format)
  {
    case kTune: return std::clamp(hzToTune(x), d.min, d.max); // typed in Hz
    case kDist:
      if (t.rfind("off", 0) == 0) return 0.f;
      if (t.rfind("gate", 0) == 0) return 1.f;
      break;
    default: break;
  }
  return std::clamp(x, d.min, d.max);
}

} // namespace d1k
