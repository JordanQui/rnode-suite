#include "Params.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace krypt
{

static std::string fmt(const char* f, double v)
{
  char b[64];
  std::snprintf(b, sizeof b, f, v);
  return b;
}

std::string noteName(int note)
{
  static const char* n[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  return std::string(n[((note % 12) + 12) % 12]) + std::to_string(note / 12 - 2); // C1 = 36 (Ableton / Maschine)
}

static float c01(float v) { return std::clamp(v, 0.f, 100.f) / 100.f; }

float grainSeconds(float v) { return 0.004f * std::pow(250.f, c01(v)); }
float cutoffHz(float v) { return 20.f * std::pow(1000.f, c01(v)); }
bool decayHold(float v) { return v >= 99.5f; }
float decaySeconds(float v) { return 0.01f * std::pow(1000.f, c01(v)); }
float fdecaySeconds(float v) { return 0.005f * std::pow(1000.f, c01(v)); }
float fenvOctaves(float v) { return 6.f * std::clamp(v, -100.f, 100.f) / 100.f; }
float revSizeSeconds(float v) { return 0.2f * std::pow(60.f, c01(v)); }
float pitchJitterSemis(float v) { const float x = c01(v); return 12.f * x * x; }
float timeJitterSeconds(float v) { const float x = c01(v); return 0.25f * x * x; }

static const int kSlices[] = {2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64};
int sliceCount(int i) { return kSlices[std::clamp(i, 0, 10)]; }
static const double kLoopBeats[] = {0.0, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0};
double loopBeatsOf(int i) { return kLoopBeats[std::clamp(i, 0, 7)]; }
static const double kLfoLens[] = {0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0};
double lfoLenBeats(int i) { return kLfoLens[std::clamp(i, 0, 8)]; }

double autoLoopBeats(double seconds)
{
  if (!(seconds > 0.0)) return 4.0;
  for (int k = 0; k <= 8; ++k)
  {
    const double beats = double(1 << k);
    const double bpm = beats * 60.0 / seconds;
    if (bpm >= 85.0 && bpm < 170.0) return beats;
    if (bpm >= 170.0) return beats; // very short: one beat (or less) per sample
  }
  return 256.0;
}

Region playRegion(float startBase, float endBase, float startN, int mode, int slicesIndex, double minLen)
{
  const bool toEnd = endBase >= 0.9995f;
  const double sN = std::clamp(double(startN), 0.0, 1.0);
  Region r;
  r.lo = sN;
  const double len = std::max(0.0, double(endBase) - double(startBase));
  r.hi = toEnd ? 1.0 : std::min(1.0, sN + len);
  if (mode == kModeSlice)
  {
    const double q = double(sliceCount(slicesIndex));
    const double sl = std::min(q - 1.0, std::floor(sN * q));
    r.lo = sl / q;
    if (!toEnd) r.hi = std::min(1.0, std::max(std::ceil(r.hi * q - 1e-9) / q, (sl + 1.0) / q));
  }
  minLen = std::clamp(minLen, 0.0, 1.0);
  if (r.hi - r.lo < minLen)
  {
    r.hi = std::min(1.0, r.lo + minLen);
    r.lo = std::max(0.0, r.hi - minLen);
  }
  return r;
}

const char* dynName(int d)
{
  static const char* n[kNumDyn] = {"Start", "Pitch", "Speed", "Grain", "Pan", "Cutoff", "Reverb Size", "Reverb Send"};
  return n[std::clamp(d, 0, kNumDyn - 1)];
}
const char* dynShort(int d)
{
  static const char* n[kNumDyn] = {"START", "PITCH", "SPEED", "GRAIN", "PAN", "CUTOFF", "SIZE", "SEND"};
  return n[std::clamp(d, 0, kNumDyn - 1)];
}

// ---------------------------------------------------------------------------
static std::vector<std::string> choicesFor(const std::string& id)
{
  if (id == "noteMode") return {"One Shot", "Gate"};
  if (id == "normalize" || id == "reverse" || id == "mute" || id == "solo") return {"Off", "On"};
  if (id == "lfo1Dest" || id == "lfo2Dest")
  {
    std::vector<std::string> d{"Off"};
    for (int i = 0; i < kNumDyn; ++i) d.push_back(dynName(i));
    return d;
  }
  if (id == "lfo1Len" || id == "lfo2Len")
    return {"1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars"};
  if (id == "lfo1Shape" || id == "lfo2Shape") return {"Sine", "Triangle", "Saw", "Square", "S&H", "Smooth"};
  if (id == "mode") return {"Grain", "Slice", "Tape"};
  if (id == "slices")
  {
    std::vector<std::string> d;
    for (int i = 0; i <= 10; ++i) d.push_back(std::to_string(sliceCount(i)));
    return d;
  }
  if (id == "bars") return {"Auto", "1 beat", "2 beats", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars"};
  return {};
}

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define KRYPT_DEF(id, name, mn, mx, df, f, st) d.push_back({#id, name, float(mn), float(mx), float(df), f, st, {}});
    KRYPT_GLOBALS(KRYPT_DEF)
#undef KRYPT_DEF
    static const char* dynId[kNumDyn] = {"start", "pitch", "speed", "grain", "pan", "cutoff", "size", "send"};
    for (int i = 0; i < kNumDyn; ++i)
      d.push_back({std::string("rng_") + dynId[i], std::string(dynName(i)) + " Range", 0.f, 100.f, 0.f, kRange, false,
                   {}});
    for (int i = 0; i < kNumDyn; ++i)
      d.push_back({std::string("phs_") + dynId[i], std::string(dynName(i)) + " Phase", 0.f, 100.f, 0.f, kPhase, false,
                   {}});
    struct Field
    {
      const char* id;
      const char* name;
      float mn, mx, df;
      Fmt f;
      bool st;
    };
    static const Field fields[] = {
#define KRYPT_FIELD(id, name, mn, mx, df, f, st) {#id, name, float(mn), float(mx), float(df), f, st},
        KRYPT_PAD_PARAMS(KRYPT_FIELD)
#undef KRYPT_FIELD
    };
    for (int p = 0; p < kNumPads; ++p)
      for (const auto& f : fields)
      {
        char pid[32];
        std::snprintf(pid, sizeof pid, "p%02d_%s", p + 1, f.id);
        d.push_back({pid, "Pad " + std::to_string(p + 1) + " " + f.name, f.mn, f.mx, f.df, f.f, f.st, {}});
      }
    for (auto& p : d)
      if (p.fmt == kChoice)
      {
        // pad fields: the choices of the field name
        const auto us = p.id.find('_');
        const std::string key = (p.id.size() > 4 && p.id[0] == 'p' && us == 3) ? p.id.substr(4) : p.id;
        p.choices = choicesFor(key);
      }
    return d;
  }();
  return defs;
}

std::string valueToText(int id, float v)
{
  const auto& d = paramDefs()[size_t(id)];
  switch (d.fmt)
  {
    case kPlain: return std::to_string(int(std::lround(v)));
    case kPercent: return std::to_string(int(std::lround(v)));
    case kBipolar:
    {
      const int i = int(std::lround(v));
      return i > 0 ? "+" + std::to_string(i) : std::to_string(i);
    }
    case kSemis:
      if (d.stepped)
      {
        const int i = int(std::lround(v));
        return (i > 0 ? "+" : "") + std::to_string(i) + " st";
      }
      return std::abs(v) < 0.05f ? std::string("0.0 st") : fmt("%+.1f st", double(v));
    case kStart: return fmt("%.1f%%", double(v));
    case kSpeed:
    {
      const float x = v / 100.f;
      return std::abs(x) < 0.005f ? std::string("FREEZE") : fmt("%+.2fx", double(x));
    }
    case kGrain:
    {
      const float s = grainSeconds(v);
      return s < 1.f ? fmt(s < 0.1f ? "%.1f ms" : "%.0f ms", s * 1000.0) : fmt("%.2f s", double(s));
    }
    case kPan:
    {
      const int i = int(std::lround(v));
      if (i == 0) return "C";
      return (i < 0 ? "L" : "R") + std::to_string(std::abs(i));
    }
    case kCutoff:
    {
      const float hz = cutoffHz(v);
      return hz >= 1000.f ? fmt("%.1fk", hz / 1000.0) : fmt("%.0f", hz);
    }
    case kRevSize:
    {
      const float s = revSizeSeconds(v);
      return fmt(s < 10.f ? "%.2f s" : "%.1f s", s);
    }
    case kDecay:
    {
      if (decayHold(v)) return "HOLD";
      const float s = decaySeconds(v);
      if (s < 1.f) return fmt("%.0f ms", s * 1000.0);
      return fmt("%.2f s", s);
    }
    case kFDecay:
    {
      const float s = fdecaySeconds(v);
      if (s < 1.f) return fmt("%.0f ms", s * 1000.0);
      return fmt("%.2f s", s);
    }
    case kFEnv:
    {
      const float o = fenvOctaves(v);
      return std::abs(o) < 0.01f ? std::string("0 oct") : fmt("%+.1f oct", double(o));
    }
    case kPJitter: return fmt("+-%.2f st", double(pitchJitterSemis(v)));
    case kTJitter: return fmt("%.0f ms", timeJitterSeconds(v) * 1000.0);
    case kRange: return std::to_string(int(std::lround(v))) + "%";
    case kPhase: return std::to_string(int(std::lround(v * 1.8f))) + " deg";
    case kLfoPhase: return std::to_string(int(std::lround(v * 3.6f))) + " deg";
    case kChoice:
    {
      const int i = std::clamp(int(std::lround(v - d.min)), 0, int(d.choices.size()) - 1);
      return d.choices.empty() ? std::to_string(i) : d.choices[size_t(i)];
    }
    case kNote: return noteName(int(std::lround(v)));
  }
  return {};
}

} // namespace krypt
