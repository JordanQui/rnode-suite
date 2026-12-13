#include "Params.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Tuning.h"

namespace mlt
{

const char* tapeName(int i)
{
  static const char* k[] = {"3 Violins", "String Section", "Cello", "Flute", "8 Voice Choir", "Brass", "French Horn",
                            "Tenor Sax", "Clarinet", "Oboe", "Church Organ", "Vibraphone", "User Folder"};
  return k[std::clamp(i, 0, kUserTape)];
}

bool ParamDef::isChoice() const
{
  switch (format)
  {
    case kTape: case kMotor: case kSpeed: case kTapeEnd: case kDirection: case kRewind: case kRange: case kDest: case kPlayMode:
    case kTuning: case kKey: case kOversampling: return true;
    default: return false;
  }
}

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define MLT_DEF(id, name, mn, mx, df, st, fmt) d.push_back({#id, name, float(mn), float(mx), float(df), float(st), fmt});
    MLT_PARAMS(MLT_DEF)
#undef MLT_DEF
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

template <size_t N>
static const char* pick(const char* const (&k)[N], int i) { return k[std::clamp(i, 0, int(N) - 1)]; }

static std::string valueToText(const ParamDef& d, float v, int i)
{
  switch (d.format)
  {
    case kTape: return tapeName(i);
    case kTrack:
    {
      if (v < 0.02f) return "A";
      if (v > 1.98f) return "C";
      if (std::abs(v - 1.f) < 0.02f) return "B";
      const bool low = v < 1.f;
      const int pct = int(std::lround((low ? v : v - 1.f) * 100.f));
      if (pct == 50) return low ? "A + B" : "B + C";
      return std::string(low ? "A>B " : "B>C ") + std::to_string(pct) + "%";
    }
    case kDial: return fmt("%.1f", double(v));
    case kSpeedPct:
    {
      if (std::abs(v) < 0.005f) return "0 %";
      return (v > 0.f ? "+" : "") + fmt("%.1f %%", double(v));
    }
    case kMotor: { static const char* const k[] = {"CMC-10", "SMS-2"}; return pick(k, i); }
    case kPercent: return fmt("%.0f%%", double(v));
    case kPercentBi: return std::abs(v) < 0.5f ? "0%" : (v > 0.f ? "+" : "") + fmt("%.0f%%", double(v));
    case kSpeed: { static const char* const k[] = {"Half", "7.5 ips", "Double"}; return pick(k, i); }
    case kSemis: return std::abs(v) < 0.005f ? "0 st" : (v > 0.f ? "+" : "") + fmt("%.2f st", double(v));
    case kSemisInt: return fmt("%.0f st", double(v));
    case kTapeEnd: { static const char* const k[] = {"8 s", "Loop"}; return pick(k, i); }
    case kDirection: { static const char* const k[] = {"Forward", "Reverse"}; return pick(k, i); }
    case kRewind: { static const char* const k[] = {"Instant", "Spring"}; return pick(k, i); }
    case kRange: { static const char* const k[] = {"35 Keys", "Full"}; return pick(k, i); }
    case kTime:
      if (v < 0.01f) return fmt("%.1f ms", double(v) * 1e3);
      return v < 1.f ? fmt("%.0f ms", double(v) * 1e3) : fmt("%.2f s", double(v));
    case kDb: return std::abs(v) < 0.05f ? "0 dB" : (v > 0.f ? "+" : "") + fmt("%.1f dB", double(v));
    case kDest:
    {
      static const char* const k[] = {"Off", "VCA", "Pad", "Pitch", "Head Pos", "Tone", "Wow", "Flutter", "Head Gain"};
      return pick(k, i);
    }
    case kPlayMode: { static const char* const k[] = {"Standard", "MPE"}; return pick(k, i); }
    case kDist: return i <= 0 ? "Off" : i == 1 ? "Gate" : fmt("%.0f", double(i));
    case kTuning: return tuningName(i);
    case kKey: { static const char* const k[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}; return pick(k, i); }
    case kOversampling: { static const char* const k[] = {"1x", "2x", "4x"}; return pick(k, i); }
  }
  return fmt("%.2f", double(v));
}

std::string valueToText(const ParamDef& d, float v) { return valueToText(d, v, int(std::lround(v))); }

float textToValue(const ParamDef& d, const std::string& text)
{
  std::string t;
  for (char c : text) t += char(std::tolower(static_cast<unsigned char>(c)));
  if (d.isChoice())
    for (int v = int(d.min); v <= int(d.max); ++v)
    {
      std::string label;
      for (char c : valueToText(d, float(v))) label += char(std::tolower(static_cast<unsigned char>(c)));
      if (label == t) return float(v);
    }
  if (d.format == kTrack)
  {
    if (t == "a") return 0.f;
    if (t == "b") return 1.f;
    if (t == "c") return 2.f;
    if (t.rfind("a + b", 0) == 0 || t == "a+b") return 0.5f;
    if (t.rfind("b + c", 0) == 0 || t == "b+c") return 1.5f;
    if (t.rfind("a>b", 0) == 0) return std::clamp(float(std::atof(t.c_str() + 3)) / 100.f, 0.f, 1.f);
    if (t.rfind("b>c", 0) == 0) return 1.f + std::clamp(float(std::atof(t.c_str() + 3)) / 100.f, 0.f, 1.f);
  }
  if (d.format == kDist)
  {
    if (t.rfind("off", 0) == 0) return 0.f;
    if (t.rfind("gate", 0) == 0) return 1.f;
  }
  double x = std::atof(t.c_str());
  if (d.format == kTime && t.find("ms") != std::string::npos) x /= 1000.0;
  return std::clamp(float(x), d.min, d.max);
}

} // namespace mlt
