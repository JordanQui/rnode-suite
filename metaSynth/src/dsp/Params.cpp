#include "Params.h"

#include "Tuning.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace meta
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
  return std::string(n[((note % 12) + 12) % 12]) + std::to_string(note / 12 - 1);
}

float cutoffHz(float v) { return 20.f * std::pow(1000.f, std::clamp(v, 0.f, 100.f) / 100.f); }
float ampSeconds(float v) { return 0.001f * std::pow(20000.f, std::clamp(v, 0.f, 100.f) / 100.f); }
float delaySeconds(float v) { return 0.005f * std::pow(400.f, std::clamp(v, 0.f, 100.f) / 100.f); }
float decaySeconds(float v) { return 0.1f * std::pow(300.f, std::clamp(v, 0.f, 100.f) / 100.f); }

float rateHz(float v)
{
  // 0 -> 1 / 600 s, 120 -> 40 Hz
  return (1.f / 600.f) * std::pow(40.f * 600.f, std::clamp(v, 0.f, kRateFreeMax) / kRateFreeMax);
}

static int syncIndex(float v) { return std::clamp(int(v - kRateFreeMax), 0, kNumSyncRates - 1); }

float syncBeats(float v)
{
  static const float beats[kNumSyncRates] = {256, 128, 64, 32, 16, 8, 4, 2, 1, 0.5f, 0.25f, 0.125f,
                                             1.5f, 0.75f, 2.f / 3.f, 1.f / 3.f};
  return beats[syncIndex(v)];
}

const char* syncName(float v)
{
  static const char* names[kNumSyncRates] = {"64 bars", "32 bars", "16 bars", "8 bars", "4 bars", "2 bars",
                                             "1 bar",   "1/2",     "1/4",     "1/8",    "1/16",   "1/32",
                                             "1/4 dot", "1/8 dot", "1/4 tri", "1/8 tri"};
  return names[syncIndex(v)];
}

const char* chordName(int c)
{
  static const char* names[kNumChords] = {"Unison", "Octaves", "Fifths", "Major", "Minor", "Sus4",
                                          "Maj7",   "Min7",    "Dom7",   "Min9",  "Add9",  "Dim",
                                          "Aug",    "Quartal", "Cluster", "Harmonics"};
  return names[std::clamp(c, 0, kNumChords - 1)];
}

const float* chordIntervals(int c)
{
  static const float t[kNumChords][6] = {
      {0, 0.04f, -0.05f, 0.08f, -0.09f, 0.11f}, // unison, slightly detuned strings
      {0, 12, 24, -12, 0.05f, 12.05f},
      {0, 7, 12, 19, 24, 31},
      {0, 4, 7, 12, 16, 19},
      {0, 3, 7, 12, 15, 19},
      {0, 5, 7, 12, 17, 19},
      {0, 4, 7, 11, 12, 16},
      {0, 3, 7, 10, 12, 15},
      {0, 4, 7, 10, 12, 16},
      {0, 3, 7, 10, 14, 19},
      {0, 4, 7, 14, 16, 19},
      {0, 3, 6, 9, 12, 15},
      {0, 4, 8, 12, 16, 20},
      {0, 5, 10, 15, 20, 25},
      {0, 1, 2, 3, 4, 5},
      {0, 12, 19, 24, 28, 31},
  };
  return t[std::clamp(c, 0, kNumChords - 1)];
}

static std::vector<std::string> choicesFor(const std::string& id)
{
  auto ends = [&](const char* s) {
    const std::string e(s);
    return id.size() >= e.size() && id.compare(id.size() - e.size(), e.size(), e) == 0;
  };
  if (ends("FltType")) return {"LP 24", "LP 12", "BP", "HP"};
  if (ends("KeyTrack")) return {"Off", "On"};
  if (ends("Key")) return {"Drone", "Key"};
  if (id == "playMode") return {"Mono", "Poly"};
  if (id == "oversampling") return {"1x", "2x", "4x", "8x"};
  if (id == "tuning")
  {
    std::vector<std::string> t;
    for (int i = 0; i < kNumTunings; ++i) t.push_back(tuningName(i));
    return t;
  }
  if (id == "tuningRoot") return {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  if (ends("_mode")) return {"Off", "Absolute", "Relative"};
  if (ends("_trig")) return {"Free", "Retrig", "One-shot"};
  return {};
}

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define META_DEF(id, name, mn, mx, df, f, st) d.push_back({#id, name, float(mn), float(mx), float(df), f, st, {}});
    META_FADERS(META_DEF)
    META_SETTINGS(META_DEF)
#undef META_DEF
    // section B starts from another sound than A, so the two can be heard
    auto setDef = [&](int id, float v) { d[size_t(id)].def = v; };
    setDef(bS1Pitch, -12.f);
    setDef(bS2Pitch, 7.02f);
    setDef(bS3Pitch, 24.f);
    setDef(bS1Lvl, 0.f);
    setDef(bS2Lvl, 0.f);
    setDef(bTriLvl, 45.f);
    setDef(bPlsLvl, 30.f);
    setDef(bPlsWidth, 30.f);
    setDef(bCutoff, 62.f);
    setDef(bRes, 35.f);
    setDef(aPan, -15.f);
    setDef(bPan, 15.f);

    // curve settings
    d.reserve(d.size() + size_t(kNumFaders * kCurveFields));
    for (int f = 0; f < kNumFaders; ++f)
    {
      const ParamDef fd = d[size_t(f)]; // a copy: push_back below may reallocate d
      d.push_back({fd.id + "_mode", fd.name + " Curve", 0, 2, 0, kChoice, true, {}});
      d.push_back({fd.id + "_trig", fd.name + " Curve Trigger", 0, 2, 0, kChoice, true, {}});
      d.push_back({fd.id + "_rate", fd.name + " Curve Rate", 0, kRateMax, 54, kRate, false, {}});
      d.push_back({fd.id + "_depth", fd.name + " Curve Depth", -100, 100, 100, kDepth, false, {}});
    }
    for (auto& p : d)
      if (p.fmt == kChoice) p.choices = choicesFor(p.id);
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
    case kSemis: return fmt(std::abs(v) < 0.05f ? "%.1f" : "%+.1f", std::abs(v) < 0.05f ? 0.0 : double(v));
    case kPan:
    {
      const int p = int(std::lround(v));
      return p == 0 ? std::string("C") : (p < 0 ? "L" : "R") + std::to_string(std::abs(p));
    }
    case kNote: return noteName(int(std::lround(v)));
    case kCutoff:
    {
      const float hz = cutoffHz(v);
      return hz >= 1000.f ? fmt("%.1fk", hz / 1000.0) : fmt("%.0f", hz);
    }
    case kAmpTime:
    case kDlyTime:
    case kDecay:
    {
      const float s = d.fmt == kAmpTime ? ampSeconds(v) : d.fmt == kDlyTime ? delaySeconds(v) : decaySeconds(v);
      if (s < 1.f) return fmt("%.0f ms", s * 1000.0);
      return fmt(s < 10.f ? "%.2f s" : "%.1f s", s);
    }
    case kChord: return chordName(int(std::lround(v)));
    case kChoice:
    {
      const int i = std::clamp(int(std::lround(v - d.min)), 0, int(d.choices.size()) - 1);
      return d.choices.empty() ? std::to_string(i) : d.choices[size_t(i)];
    }
    case kRate:
    {
      if (rateIsSync(v)) return syncName(v);
      const float hz = rateHz(v);
      if (hz < 1.f)
      {
        const float s = 1.f / hz;
        return s >= 60.f ? fmt("%.1f min", s / 60.0) : fmt(s >= 10.f ? "%.1f s" : "%.2f s", s);
      }
      return fmt(hz >= 10.f ? "%.1f Hz" : "%.2f Hz", hz);
    }
    case kDepth: return std::to_string(int(std::lround(v))) + "%";
  }
  return {};
}

std::string shortName(int f)
{
  static const char* section[kSectionFaders] = {"PITCH 1", "PITCH 2", "PITCH 3", "LEVEL 1", "LEVEL 2", "LEVEL 3",
                                                "FM",      "PITCH",   "LEVEL",   "PITCH",   "WIDTH",   "LEVEL",
                                                "NOISE",   "DRIVE",   "CUTOFF",  "RESO",    "LEVEL",   "PAN"};
  if (f < 2 * kSectionFaders) return section[f % kSectionFaders];
  switch (f)
  {
    case abMix: return "A / B";
    case ringMod: return "RING";
    case distortion: return "DIST";
    case resoChord: return "CHORD";
    case resoPitch: return "PITCH";
    case resoDecay: return "DECAY";
    case resoDamp: return "DAMP";
    case resoMix: return "MIX";
    case dlyTime: return "TIME";
    case dlyFb: return "FDBK";
    case dlyMix: return "MIX";
    case revSize: return "SIZE";
    case revDamp: return "DAMP";
    case revMix: return "MIX";
    default: return paramDefs()[size_t(f)].name;
  }
}

} // namespace meta
