#include "Params.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Circuits.h"

namespace snr
{

bool ParamDef::isChoice() const
{
  return format == kModel || format == kWireModel || format == kWheelDest || format == kEnvMode
         || format == kOversampling;
}

int wheelDestParam(int dest)
{
  static const int k[kNumWheelDest] = {muffle, color, snappy, decay, tune, wireTone, stick, drive};
  return k[std::clamp(dest, 0, kNumWheelDest - 1)];
}

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define SNR_DEF(id, name, mn, mx, df, st, fmt) d.push_back({#id, name, float(mn), float(mx), float(df), float(st), fmt});
    SNR_PARAMS(SNR_DEF)
#undef SNR_DEF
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

static std::string seconds(double s)
{
  if (s <= 0.f) return "Off";
  if (s < 0.01f) return fmt("%.1f ms", double(s) * 1000.0);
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
      const double hz = tuneHz(v);
      return hz < 100.f ? fmt("%.1f Hz", double(hz)) : fmt("%.0f Hz", double(hz));
    }
    case kDecay: return seconds(decayTime40(v));     // to -40 dB, full hit
    case kWireDecay: return seconds(wireTime40(v));  // to -40 dB
    case kBend: return fmt("+%.1f st", double(bendSemis(v)));
    case kBendTime: return seconds(bendTau(v) * 2.3f); // 90 % relaxed
    case kStick:
    {
      const double w = stickWidth(v);
      return fmt("%.2f ms", double(w) * 1000.0);
    }
    case kModel: return headSpec(i).name;
    case kWireModel:
    {
      static const char* k[] = {"Noise", "Wires", "Spring"};
      return k[std::clamp(i, 0, 2)];
    }
    case kDist: return i <= 0 ? "Off" : i == 1 ? "Gate" : fmt("%.0f", double(i));
    case kResoHead: return fmt("x%.2f", double(resoRatio(v)));
    case kPercent: return fmt("%.0f%%", double(v));
    case kBipolar: return (v > 0.05f ? "+" : "") + fmt("%.0f%%", double(v));
    case kWheelDest:
    {
      static const char* k[] = {"Muffle", "Color", "Snappy", "Decay", "Tune", "Wire Tone", "Stick", "Drive"};
      return k[std::clamp(i, 0, kNumWheelDest - 1)];
    }
    case kTouchTime: return seconds(touchSeconds(v));
    case kFlam: return seconds(flamSeconds(v));
    case kEnvMode: return i ? "Gate" : "One Shot";
    case kRelease: return seconds(releaseSeconds(v));
    case kSemisInt: return fmt("%.0f st", double(v));
    case kAnalog: return v <= 0.0 ? "Ideal" : fmt("%.0f", double(v));
    case kHaasDelay: return fmt("%.1f ms", double(haasSeconds(v)) * 1000.0);
    case kHaasFreq:
    {
      const double hz = double(haasHz(v));
      return hz < 1000.0 ? fmt("%.0f Hz", hz) : fmt("%.2f kHz", hz / 1000.0);
    }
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
  std::string t;
  for (char c : text) t += char(std::tolower(c));
  if (d.format == kDist)
  {
    if (t.rfind("off", 0) == 0) return 0.f;
    if (t.rfind("gate", 0) == 0) return 1.f;
  }
  if (d.format == kFlam && t.rfind("off", 0) == 0) return 0.f;
  // typed in ms / Hz (kHz)
  if (d.format == kHaasDelay)
  {
    const double ms = std::atof(t.c_str());
    if (ms > 0.0) return std::clamp(float(100.0 * std::log(ms) / std::log(40.0)), d.min, d.max);
  }
  if (d.format == kHaasFreq)
  {
    double hz = std::atof(t.c_str());
    if (t.find('k') != std::string::npos) hz *= 1000.0;
    if (hz > 0.0) return std::clamp(float(100.0 * std::log(hz / 80.0) / std::log(100.0)), d.min, d.max);
  }
  if (d.format == kTune)
  {
    // typed in Hz
    const float hz = float(std::atof(text.c_str()));
    if (hz > 0.f) return std::clamp(std::log2(hz / 80.f) / 0.3f, d.min, d.max);
  }
  return std::clamp(float(std::atof(text.c_str())), d.min, d.max);
}

} // namespace snr
