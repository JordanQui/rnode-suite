#include "Params.h"

#include "Tuning.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace granu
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

static double c01(double v) { return std::clamp(v, 0.0, 100.0) / 100.0; }

double sprayAmount(double v) { const double x = c01(v); return x * x * x; }
double scanSpeed(double v)
{
  const double s = std::clamp(v, -100.0, 100.0) / 100.0;
  return 2.0 * s * std::abs(s);
}
double grainSeconds(double v) { return 0.005 * std::pow(1000.0, c01(v)); }
double grainHz(double v) { return 0.2 * std::pow(2500.0, c01(v)); }
static const double kDivBeats[kNumGrainDivs] = {8.0,    4.0,     2.0,    1.5,      1.0,   0.75,
                                                2.0 / 3.0, 0.5, 0.375, 1.0 / 3.0, 0.25, 0.1875,
                                                1.0 / 6.0, 0.125, 1.0 / 12.0, 0.0625, 0.03125, 0.015625};
static const char* const kDivNames[kNumGrainDivs] = {"2 bars", "1 bar", "1/2",   "1/4.",  "1/4",  "1/8.",
                                                     "1/4T",   "1/8",   "1/16.", "1/8T",  "1/16", "1/32.",
                                                     "1/16T",  "1/32",  "1/32T", "1/64",  "1/128", "1/256"};
static const double kLfoBeats[kNumLfoDivs] = {64.0, 32.0, 16.0, 8.0,       4.0,  3.0,   2.0,       1.5,   4.0 / 3.0,
                                              1.0,  0.75, 2.0 / 3.0, 0.5, 0.375, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125};
static const char* const kLfoNames[kNumLfoDivs] = {"16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2.",
                                                   "1/2",     "1/4.",   "1/2T",   "1/4",    "1/8.",  "1/4T",
                                                   "1/8",     "1/16.",  "1/8T",   "1/16",   "1/16T", "1/32"};
static const double kScanBeats[kNumScanDivs] = {256.0, 128.0, 64.0, 48.0, 32.0, 24.0, 16.0,
                                                12.0,  8.0,   4.0,  2.0,  1.0,  0.5,  0.25};
static const char* const kScanNames[kNumScanDivs] = {"64 bars", "32 bars", "16 bars", "12 bars", "8 bars",
                                                     "6 bars",  "4 bars",  "3 bars",  "2 bars",  "1 bar",
                                                     "1/2",     "1/4",     "1/8",     "1/16"};
double lfoDivBeats(int i) { return kLfoBeats[std::clamp(i, 0, kNumLfoDivs - 1)]; }
const char* lfoDivName(int i) { return kLfoNames[std::clamp(i, 0, kNumLfoDivs - 1)]; }
double scanDivBeats(int i) { return kScanBeats[std::clamp(i, 0, kNumScanDivs - 1)]; }
const char* scanDivName(int i) { return kScanNames[std::clamp(i, 0, kNumScanDivs - 1)]; }

double grainDivBeats(int i) { return kDivBeats[std::clamp(i, 0, kNumGrainDivs - 1)]; }
const char* grainDivName(int i) { return kDivNames[std::clamp(i, 0, kNumGrainDivs - 1)]; }

double pitchSpraySemis(double v) { const double x = c01(v); return 12.0 * x * x; }
double cutoffHz(double v) { return 20.0 * std::pow(1000.0, c01(v)); }
double envSeconds(double v) { return 0.001 * std::pow(20000.0, c01(v)); }
double lfoHz(double v) { return 0.02 * std::pow(2000.0, c01(v)); }
double delaySeconds(double v) { return 0.005 * std::pow(400.0, c01(v)); }
double decaySeconds(double v) { return 0.1 * std::pow(300.0, c01(v)); }
int fftSizeOf(double v) { return 512 << std::clamp(int(std::lround(v)), 0, 4); }

// ---------------------------------------------------------------------------
const char* sourceName(int s)
{
  static const char* n[kNumSources] = {"LFO 1",    "LFO 2",     "AUX ENV",        "MOD WHEEL",       "VELOCITY",
                                       "KEY",      "BEND (X)",  "PRESSURE (Z)",   "TIMBRE (Y) CC74", "RANDOM"};
  return n[std::clamp(s, 0, kNumSources - 1)];
}
const char* sourceShort(int s)
{
  static const char* n[kNumSources] = {"LFO 1",    "LFO 2",    "AUX ENV",   "MOD WHEEL", "VELOCITY",
                                       "KEY",      "BEND  X",  "PRESS  Z",  "TIMBRE  Y", "RANDOM"};
  return n[std::clamp(s, 0, kNumSources - 1)];
}
const char* destName(int d)
{
  static const char* n[kNumDests] = {"Position", "Spray", "Scan", "Grain Size", "Grain Rate", "Pitch", "Pan Spray",
                                     "Amp Threshold", "Phase Smear", "Freeze", "Fold", "Cutoff", "Resonance",
                                     "Level"};
  return n[std::clamp(d, 0, kNumDests - 1)];
}
const char* destShort(int d)
{
  static const char* n[kNumDests] = {"POS",    "SPRAY", "SCAN",   "SIZE", "RATE",   "PITCH", "PAN",
                                     "THRESH", "SMEAR", "FREEZE", "FOLD", "CUTOFF", "RESO",  "LEVEL"};
  return n[std::clamp(d, 0, kNumDests - 1)];
}
int destParam(int d)
{
  static const int p[kNumDests] = {position, spray, scan, grainSize, grainRate, -1, panSpray, threshold, phaseSmear,
                                   freeze, fold, cutoff, reso, level};
  return p[std::clamp(d, 0, kNumDests - 1)];
}
bool sourceIsBipolar(int s) { return s == kSrcLfo1 || s == kSrcLfo2 || s == kSrcKey || s == kSrcBend || s == kSrcRandom; }

// ---------------------------------------------------------------------------
static std::vector<std::string> choicesFor(const std::string& id)
{
  if (id == "scanSync") return {"Free", "Key", "Legato"};
  if (id == "engine") return {"Granular", "Spectral"};
  if (id == "grainSync" || id == "scanTempo" || id == "lfo1Sync" || id == "lfo2Sync") return {"Off", "On"};
  if (id == "lfo1Div" || id == "lfo2Div")
  {
    std::vector<std::string> d;
    for (int i = 0; i < kNumLfoDivs; ++i) d.push_back(lfoDivName(i));
    return d;
  }
  if (id == "scanDiv")
  {
    std::vector<std::string> d;
    for (int i = 0; i < kNumScanDivs; ++i) d.push_back(scanDivName(i));
    return d;
  }
  if (id == "grainDiv")
  {
    std::vector<std::string> d;
    for (int i = 0; i < kNumGrainDivs; ++i) d.push_back(grainDivName(i));
    return d;
  }
  if (id == "compress" || id == "formantLock" || id == "normalize" || id == "lfo1Key" || id == "lfo2Key")
    return {"Off", "On"};
  if (id == "fftSize") return {"512", "1024", "2048", "4096", "8192"};
  if (id == "fltType") return {"LP24", "LP12", "BP", "HP"};
  if (id == "lfo1Shape" || id == "lfo2Shape") return {"Sine", "Triangle", "Saw", "Ramp", "Square", "S&H", "Smooth"};
  if (id == "playMode") return {"Poly", "MPE", "Mono"};
  if (id == "oversampling") return {"1x", "2x", "4x"};
  if (id == "tuning")
  {
    std::vector<std::string> t;
    for (int i = 0; i < kNumTunings; ++i) t.push_back(tuningName(i));
    return t;
  }
  if (id == "tuningRoot") return {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  return {};
}

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define GRANU_DEF(id, name, mn, mx, df, f, st) d.push_back({#id, name, float(mn), float(mx), float(df), f, st, {}});
    GRANU_PARAMS(GRANU_DEF)
#undef GRANU_DEF
    for (int s = 0; s < kNumSources; ++s)
      for (int t = 0; t < kNumDests; ++t)
      {
        static const char* srcId[kNumSources] = {"lfo1", "lfo2", "aux", "mw", "vel", "key", "bend", "press", "timbre",
                                                 "rnd"};
        static const char* dstId[kNumDests] = {"pos",   "spray",  "scan", "size",   "rate", "pitch", "pan",
                                               "thresh", "smear", "freeze", "fold", "cutoff", "reso", "level"};
        std::string srcName = sourceName(s);
        if (s == kSrcTimbre) srcName = "Timbre (Y)";
        else if (s == kSrcPressure) srcName = "Pressure (Z)";
        else if (s == kSrcBend) srcName = "Bend (X)";
        else if (s == kSrcAux) srcName = "Aux Env";
        else if (s == kSrcModWheel) srcName = "Mod Wheel";
        else if (s == kSrcVelocity) srcName = "Velocity";
        else if (s == kSrcKey) srcName = "Key";
        else if (s == kSrcRandom) srcName = "Random";
        d.push_back({std::string("m_") + srcId[s] + "_" + dstId[t], srcName + " > " + destName(t), -100.f, 100.f, 0.f,
                     kMod, false, {}});
      }
    // init sound: the mod wheel scans the grain position (the classic use),
    // MPE pressure opens the filter, MPE timbre (Y) widens the spray
    d[size_t(modParam(kSrcModWheel, kDstPosition))].def = 50.f;
    d[size_t(modParam(kSrcPressure, kDstCutoff))].def = 25.f;
    d[size_t(modParam(kSrcTimbre, kDstSpray))].def = 30.f;
    for (auto& p : d)
      if (p.fmt == kChoice) p.choices = choicesFor(p.id);
    return d;
  }();
  return defs;
}

std::string valueToText(int id, double v)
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
    case kPos: return fmt("%.1f%%", double(v));
    case kSpray:
    {
      const double a = sprayAmount(v) * 100.0;
      return fmt(a < 1.0 ? "%.2f%%" : "%.1f%%", double(a));
    }
    case kScan:
    {
      const double s = scanSpeed(v);
      return std::abs(s) < 0.0005 ? std::string("STOP") : fmt("%+.2fx", double(s));
    }
    case kSize:
    {
      const double s = grainSeconds(v);
      return s < 1.0 ? fmt(s < 0.1 ? "%.1f ms" : "%.0f ms", s * 1000.0) : fmt("%.2f s", double(s));
    }
    case kRate:
    {
      const double h = grainHz(v);
      return fmt(h < 10.0 ? "%.2f Hz" : (h < 100.0 ? "%.1f Hz" : "%.0f Hz"), double(h));
    }
    case kDirection:
    {
      const int f = int(std::lround(v));
      if (f >= 100) return "FWD";
      if (f <= 0) return "REV";
      return std::to_string(f) + "% F";
    }
    case kPitchSpray: return fmt("+-%.2f st", double(pitchSpraySemis(v)));
    case kSemis:
      if (d.stepped)
      {
        const int i = int(std::lround(v));
        return (i > 0 ? "+" : "") + std::to_string(i) + " st";
      }
      return fmt(std::abs(v) < 0.05 ? "%.1f st" : "%+.1f st", std::abs(v) < 0.05 ? 0.0 : double(v));
    case kCents:
    {
      const int i = int(std::lround(v));
      return (i > 0 ? "+" : "") + std::to_string(i) + " ct";
    }
    case kNote: return noteName(int(std::lround(v)));
    case kCutoff:
    {
      const double hz = cutoffHz(v);
      return hz >= 1000.0 ? fmt("%.1fk", hz / 1000.0) : fmt("%.0f", hz);
    }
    case kTime:
    case kDlyTime:
    case kDecay:
    {
      const double s = d.fmt == kTime ? envSeconds(v) : d.fmt == kDlyTime ? delaySeconds(v) : decaySeconds(v);
      if (s < 1.0) return fmt("%.0f ms", s * 1000.0);
      return fmt(s < 10.0 ? "%.2f s" : "%.1f s", s);
    }
    case kLfoRate:
    {
      const double hz = lfoHz(v);
      return hz < 1.0 ? fmt("%.2f s", 1.0 / hz) : fmt(hz < 10.0 ? "%.2f Hz" : "%.1f Hz", double(hz));
    }
    case kChoice:
    {
      const int i = std::clamp(int(std::lround(v - double(d.min))), 0, int(d.choices.size()) - 1);
      return d.choices.empty() ? std::to_string(i) : d.choices[size_t(i)];
    }
    case kMod:
    {
      if (std::abs(v) < 0.05) return "0";
      return fmt(std::abs(v) < 10.0 ? "%+.1f%%" : "%+.0f%%", double(v));
    }
  }
  return {};
}

} // namespace granu
