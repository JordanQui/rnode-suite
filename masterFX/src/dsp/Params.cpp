#include "Params.h"

#include <cmath>
#include <cstdio>

namespace mfx
{

namespace
{
std::vector<std::string> choicesOf(int id)
{
  switch (id)
  {
    case eqType: return {"E", "G"};
    case ratio: return {"2", "4", "10", "LIMIT"};
    case attack: return {"0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms"};
    case release: return {"0.1 s", "0.3 s", "0.6 s", "1.2 s", "AUTO"};
    case scHpf: return {"OFF", "30 Hz", "60 Hz", "90 Hz", "120 Hz", "150 Hz", "185 Hz"};
    case hxMas: return {"MAS 2", "OFF", "MAS 3"};
    case oversampling: return {"1x", "2x", "4x"};
    default: return {};
  }
}

std::vector<ParamDef> buildDefs()
{
  std::vector<ParamDef> d;
#define MFX_DEF(id, name, mn, mx, df, fmt, st, sk) \
  d.push_back({#id, name, float(mn), float(mx), float(df), fmt, st, float(sk), choicesOf(id)});
  MFX_PARAMS(MFX_DEF)
#undef MFX_DEF
  return d;
}

std::string fmt1(const char* f, double v)
{
  char buf[64];
  std::snprintf(buf, sizeof(buf), f, v);
  return buf;
}
} // namespace

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = buildDefs();
  return defs;
}

float defaultValue(int id) { return paramDefs()[size_t(id)].def; }

std::string valueToText(int id, float v)
{
  const auto& d = paramDefs()[size_t(id)];
  switch (d.fmt)
  {
    case kDb:
      if (std::abs(v) < 0.05f) return "0.0 dB";
      return fmt1(v > 0.f ? "+%.1f dB" : "%.1f dB", v);
    case kDbFs: return fmt1("%.1f dBFS", v);
    case kHz: return v >= 1000.f ? fmt1(v >= 10000.f ? "%.1f kHz" : "%.2f kHz", v / 1000.f) : fmt1("%.0f Hz", v);
    case kHpf: return hpfOff(v) ? "OFF" : fmt1("%.0f Hz", v);
    case kQ: return fmt1("Q %.2f", v);
    case kPct: return fmt1("%.0f %%", v);
    case kDial: return fmt1("%.1f", v);
    case kOnOff: return v >= 0.5f ? "ON" : "OFF";
    case kChoice:
    {
      const int i = int(std::lround(v - d.min));
      return i >= 0 && i < int(d.choices.size()) ? d.choices[size_t(i)] : "-";
    }
  }
  return {};
}

float scHpfHz(int i)
{
  static const float hz[kNumScHpf] = {0.f, 30.f, 60.f, 90.f, 120.f, 150.f, 185.f};
  return i > 0 && i < kNumScHpf ? hz[i] : 0.f;
}

// 0..10, 5 = unity, 3 dB per division (+-15 dB)
float hxDriveDb(float dial) { return (dial - 5.f) * 3.f; }

// fader law of the feed mixer: 10 = unity, 5 = -12 dB, 0 = off
float feedGain(float dial)
{
  const float x = std::fmin(std::fmax(dial / 10.f, 0.f), 1.f);
  return x * x;
}

} // namespace mfx
