#include "Params.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace cld
{

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define CLD_DEF(id, name, mn, mx, df, st, fmt, ex) \
  d.push_back({#id, name, float(mn), float(mx), float(df), float(st), fmt, ex});
    CLD_PARAMS(CLD_DEF)
#undef CLD_DEF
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

const char* modeName(int m)
{
  static const char* k[] = {"Granular", "Stretch", "Looping Delay", "Spectral"};
  return k[std::clamp(m, 0, kNumModes - 1)];
}

const char* modeShortName(int m)
{
  static const char* k[] = {"GRAIN", "STRETCH", "LOOP", "SPECTRAL"};
  return k[std::clamp(m, 0, kNumModes - 1)];
}

const char* qualityName(int q)
{
  static const char* k[] = {"16 bit stereo", "16 bit mono", "8 bit stereo", "8 bit mono"};
  return k[std::clamp(q, 0, kNumQualities - 1)];
}

const char* potRole(int m, int id)
{
  switch (std::clamp(m, 0, kNumModes - 1))
  {
    case kGranular:
      switch (id)
      {
        case position: return "Where the grains are taken in the recording buffer (0 = the most recent audio)";
        case size: return "Grain size";
        case pitch: return "Transposition of the grains";
        case density: return "Grain rate. Noon = no grains; left of noon = regular (clock-like) grains, faster to "
                             "the left; right of noon = random grains, denser to the right";
        case texture: return "Grain envelope: square > triangle > smooth bell, then the diffuser blurs the cloud "
                             "past 3/4";
        default: break;
      }
      break;
    case kStretch:
      switch (id)
      {
        case position: return "Where the stretched window is read in the buffer";
        case size: return "Window size of the WSOLA engine (short = granular, long = smooth)";
        case pitch: return "Transposition without changing the speed";
        case density: return "Diffusion amount";
        case texture: return "Filter: low-pass to the left of noon, high-pass to the right";
        default: break;
      }
      break;
    case kLooping:
      switch (id)
      {
        case position: return "Delay time / loop start (when frozen: the loop)";
        case size: return "Loop length when frozen, pitch shifter window otherwise";
        case pitch: return "Pitch shifter on the delayed signal";
        case density: return "Diffusion amount";
        case texture: return "Filter: low-pass to the left of noon, high-pass to the right";
        default: break;
      }
      break;
    case kSpectral:
      switch (id)
      {
        case position: return "Which FFT frame of the buffer is played back";
        case size: return "Spectral warp (formant shift)";
        case pitch: return "Transposition of the spectrum";
        case density: return "Refresh rate of the spectrum, phase randomisation at the extremes";
        case texture: return "Spectral quantisation: removes the weakest partials (towards a 'vocoder' sound)";
        default: break;
      }
      break;
    default: break;
  }
  return "";
}

const char* modeHint(int m)
{
  switch (std::clamp(m, 0, kNumModes - 1))
  {
    case kGranular: return "Overlapping grains from the recording buffer: 32 to 57 grains (by quality), "
                           "square / triangle / bell windows, random or clocked.";
    case kStretch: return "Pitch shifter / time stretcher: WSOLA, the window locks onto the waveform "
                          "(correlation search).";
    case kLooping: return "Looping delay with a pitch shifter. FREEZE captures the loop, SIZE sets its length.";
    case kSpectral: return "Phase vocoder: FFT frames of the input, frozen, warped, quantised, randomised. No "
                           "recording buffer.";
    default: return "";
  }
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
    case kMode: return modeName(i);
    case kQuality: return qualityName(i);
    case kPercent: return fmt("%.0f%%", double(v));
    case kSemis:
      if (std::abs(v) < 0.005f) return "0.00 st";
      return (v > 0.f ? "+" : "") + fmt("%.2f st", double(v));
    case kDb:
      if (std::abs(v) < 0.05f) return "0.0 dB";
      return (v > 0.f ? "+" : "") + fmt("%.1f dB", double(v));
    case kToggle: return i ? "On" : "Off";
  }
  return fmt("%.2f", double(v));
}

float textToValue(const ParamDef& d, const std::string& text)
{
  if (d.isChoice())
  {
    const auto labels = choiceLabels(d);
    for (size_t k = 0; k < labels.size(); ++k)
      if (labels[k] == text) return d.min + float(k);
  }
  if (d.format == kToggle)
  {
    if (text == "On" || text == "on") return 1.f;
    if (text == "Off" || text == "off") return 0.f;
  }
  const float v = float(std::atof(text.c_str()));
  return std::clamp(v, d.min, d.max);
}

} // namespace cld
