#include "Params.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Tuning.h"

namespace e340
{

template <size_t N>
static const char* pick(const char* const (&k)[N], int i) { return k[std::clamp(i, 0, int(N) - 1)]; }

const char* sourceName(int s)
{
  static const char* const k[] = {"LFO 1", "LFO 2", "Envelope 2", "Orbit X", "Orbit Z", "Velocity", "Key", "Random",
                                  "Aftertouch", "Slide CC74", "Mod Wheel", "Breath CC2", "Foot CC4"};
  return pick(k, s);
}
const char* sourceShort(int s)
{
  static const char* const k[] = {"LFO 1", "LFO 2", "ENV 2", "ORBIT X", "ORBIT Z", "VELOCITY", "KEY", "RANDOM",
                                  "TOUCH", "SLIDE", "WHEEL", "BREATH", "FOOT"};
  return pick(k, s);
}
bool sourceIsBipolar(int s) { return s == kSrcLfo1 || s == kSrcLfo2 || s == kSrcOrbitX || s == kSrcOrbitZ || s == kSrcKey || s == kSrcRandom; }
const char* destName(int d)
{
  static const char* const k[] = {"Pitch", "Spread", "Chaos", "Chaos BW", "Lock", "Phase Mod", "Linear FM", "Mod Pitch", "Feedback",
                                  "Ring", "Fold", "Freq Shift", "Gate", "VCA", "Hold", "Body"};
  return pick(k, d);
}
const char* destShort(int d)
{
  static const char* const k[] = {"PITCH", "SPREAD", "CHAOS", "BW", "LOCK", "PM", "FM", "MOD", "FDBK",
                                  "RING", "FOLD", "SHIFT", "GATE", "VCA", "HOLD", "BODY"};
  return pick(k, d);
}

double shiftHz(double v)
{
  const double a = std::abs(v) / 100.;
  return (v < 0. ? -2500. : 2500.) * a * a * a;
}
double glideSeconds(double v) { return 4. * (v / 100.) * (v / 100.) * (v / 100.); }
double lfoBeats(int i)
{
  static const double k[] = {0., 32., 16., 8., 4., 2., 1., 0.5, 0.25, 1. / 3.};
  return k[std::clamp(i, 0, 9)];
}

bool ParamDef::isChoice() const
{
  switch (format)
  {
    case kDensity: case kSync: case kLaw: case kChaosSrc: case kBwLaw: case kPhase: case kModKey: case kModWave: case kStrike:
    case kGateMode: case kLoop: case kBody: case kLfoShape: case kLfoSync: case kKeyMode: case kPlayMode: case kTuning: case kKey:
    case kOversampling: case kOutputRoute: return true;
    default: return false;
  }
}

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define E340_DEF(id, name, mn, mx, df, st, fmt) d.push_back({#id, name, float(mn), float(mx), float(df), float(st), fmt});
    E340_PARAMS(E340_DEF)
#undef E340_DEF
    // the touch opens the sound by default when it is sent to a destination by
    // the presets; an empty matrix does nothing
    for (int s = 0; s < kNumSources; ++s)
      for (int t = 0; t < kNumDests; ++t)
        d.push_back({"m_" + std::to_string(s) + "_" + std::to_string(t), std::string(sourceName(s)) + " > " + destName(t), -100.f, 100.f, 0.f, 0.1f, kPercentBi});
    return d;
  }();
  return defs;
}

int paramIndex(const std::string& id)
{
  const auto& d = paramDefs();
  for (size_t i = 0; i < d.size(); ++i)
    if (d[i].id == id) return int(i);
  return -1;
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

static std::string valueToText(const ParamDef& d, float v, int i)
{
  switch (d.format)
  {
    case kSemis: return std::abs(v) < 0.005f ? "0 st" : (v > 0.f ? "+" : "") + fmt(d.step >= 1.f ? "%.0f st" : "%.2f st", double(v));
    case kSemisInt: return fmt("%.0f st", double(v));
    case kDial: return fmt("%.1f", double(v));
    case kDensity: { static const char* const k[] = {"2", "4", "8"}; return pick(k, i); }
    case kOutputRoute: return i == 0 ? "Instrument" : "Saw L / Sine R";
    case kSync: { static const char* const k[] = {"Off", "Mod Osc"}; return pick(k, i); }
    case kPercent: return fmt("%.0f%%", double(v));
    case kPercentBi: return std::abs(v) < 0.05f ? "0%" : (v > 0.f ? "+" : "") + fmt(std::abs(v) < 10.f ? "%.1f%%" : "%.0f%%", double(v));
    case kLaw: { static const char* const k[] = {"E340", "Fourths", "Fifths", "Harmonics", "Odd", "Undertones", "Metal", "Golden"}; return pick(k, i); }
    case kChaosSrc: { static const char* const k[] = {"Noise", "Ring"}; return pick(k, i); }
    case kBwLaw: { static const char* const k[] = {"6 Steps", "Smooth"}; return pick(k, i); }
    case kPhase: { static const char* const k[] = {"Free", "Align", "Fan"}; return pick(k, i); }
    case kRatio: return "x " + fmt(v < 10.f ? "%.3f" : "%.2f", double(v));
    case kCents: return std::abs(v) < 0.05f ? "0 ct" : (v > 0.f ? "+" : "") + fmt("%.1f ct", double(v));
    case kModKey: { static const char* const k[] = {"Fixed", "Key"}; return pick(k, i); }
    case kModWave: { static const char* const k[] = {"Sine", "Triangle", "Saw", "Square", "Lorenz", "S&H Noise"}; return pick(k, i); }
    case kHz:
      if (v >= 1000.f) return fmt("%.2f kHz", double(v) / 1000.);
      return fmt(v < 10.f ? "%.2f Hz" : "%.0f Hz", double(v));
    case kShift:
    {
      const double h = shiftHz(double(v));
      if (std::abs(h) < 0.005) return "0 Hz";
      return (h > 0. ? "+" : "") + fmt(std::abs(h) < 10. ? "%.2f Hz" : "%.0f Hz", h);
    }
    case kStrike: { static const char* const k[] = {"Click", "Noise", "Crackle", "Scatter"}; return pick(k, i); }
    case kTime:
      if (v < 0.01f) return fmt("%.1f ms", double(v) * 1e3);
      return v < 1.f ? fmt("%.0f ms", double(v) * 1e3) : fmt("%.2f s", double(v));
    case kGateMode: { static const char* const k[] = {"Both", "VCA", "Low Pass"}; return pick(k, i); }
    case kDb: return std::abs(v) < 0.05f ? "0 dB" : (v > 0.f ? "+" : "") + fmt("%.1f dB", double(v));
    case kLoop: { static const char* const k[] = {"Once", "Loop"}; return pick(k, i); }
    case kBody: { static const char* const k[] = {"Cloud", "Plate", "Bell", "Membrane", "Tube", "Stiff Bar"}; return pick(k, i); }
    case kLfoShape: { static const char* const k[] = {"Sine", "Triangle", "Saw", "Square", "S&H"}; return pick(k, i); }
    case kLfoSync: { static const char* const k[] = {"Free", "8 Bars", "4 Bars", "2 Bars", "1 Bar", "1/2", "1/4", "1/8", "1/16", "1/8 T"}; return pick(k, i); }
    case kKeyMode: { static const char* const k[] = {"Poly", "Mono", "Legato"}; return pick(k, i); }
    case kInt: return std::to_string(i);
    case kGlide:
    {
      const double s = glideSeconds(double(v));
      return s < 0.0005 ? "Off" : (s < 1. ? fmt("%.0f ms", s * 1e3) : fmt("%.2f s", s));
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
  if (d.format == kDist)
  {
    if (t.rfind("off", 0) == 0) return 0.f;
    if (t.rfind("gate", 0) == 0) return 1.f;
  }
  if (d.format == kRatio && t.rfind("x", 0) == 0) t = t.substr(1);
  double x = std::atof(t.c_str());
  if ((d.format == kTime || d.format == kGlide) && t.find("ms") != std::string::npos) x /= 1000.0;
  if (d.format == kHz && t.find('k') != std::string::npos) x *= 1000.0;
  if (d.format == kShift) x = (x < 0. ? -100. : 100.) * std::cbrt(std::abs(x) / 2500.);
  if (d.format == kGlide) x = t == "off" ? 0. : 100. * std::cbrt(std::max(x, 0.) / 4.);
  return std::clamp(float(x), d.min, d.max);
}

} // namespace e340
