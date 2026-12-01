#include "Params.h"

#include "Tuning.h"
#include "Wavetables.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ppg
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

static double c01(double v) { return std::clamp(v, 0., 100.) / 100.; }

double cutoffHz(double v) { return 20. * std::pow(1000., c01(v)); }
double envSeconds(double v) { return 0.001 * std::pow(20000., c01(v)); }
double lfoHz(double v) { return 0.02 * std::pow(2500., c01(v)); }
double lfoDelaySeconds(double v) { const double x = c01(v); return 5. * x * x; }
double delaySeconds(double v) { return 0.005 * std::pow(400., c01(v)); }
double decaySeconds(double v) { return 0.1 * std::pow(300., c01(v)); }

static const double kDivBeats[kNumDivs] = {16.0, 8.0,  4.0,       2.0,  4.0 / 3.0, 1.5,   1.0,       2.0 / 3.0,
                                           0.75, 0.5,  1.0 / 3.0, 0.375, 0.25,     1.0 / 6.0, 0.125, 1.0 / 12.0};
static const char* const kDivNames[kNumDivs] = {"4 bars", "2 bars", "1 bar", "1/2",   "1/2T", "1/4.",  "1/4",   "1/4T",
                                                "1/8.",   "1/8",    "1/8T",  "1/16.", "1/16", "1/16T", "1/32", "1/32T"};
double divBeats(int i) { return kDivBeats[std::clamp(i, 0, kNumDivs - 1)]; }
const char* divName(int i) { return kDivNames[std::clamp(i, 0, kNumDivs - 1)]; }

const char* waveLabel(int position)
{
  switch (position)
  {
    case 60: return "TRI";
    case 61: return "PULSE";
    case 62: return "SQUARE";
    case 63: return "SAW";
    default: return "";
  }
}

// ---------------------------------------------------------------------------
const char* sourceName(int s)
{
  static const char* n[kNumSources] = {"LFO 1", "LFO 2",    "ENV 1",        "ENV 3",           "MOD WHEEL", "VELOCITY",
                                       "KEY",   "BEND (X)", "PRESSURE (Z)", "TIMBRE (Y) CC74", "RANDOM"};
  return n[std::clamp(s, 0, kNumSources - 1)];
}
const char* sourceShort(int s)
{
  static const char* n[kNumSources] = {"LFO 1", "LFO 2",   "ENV 1",    "ENV 3",     "MOD WHEEL", "VELOCITY",
                                       "KEY",   "BEND  X", "PRESS  Z", "TIMBRE  Y", "RANDOM"};
  return n[std::clamp(s, 0, kNumSources - 1)];
}
const char* destName(int d)
{
  static const char* n[kNumDests] = {"Wave A", "Wave B",   "Pitch", "Pitch B",  "A/B Mix",   "Cutoff",
                                     "Emphasis", "Level", "Pan",   "LFO Rate", "LFO Amount"};
  return n[std::clamp(d, 0, kNumDests - 1)];
}
const char* destShort(int d)
{
  static const char* n[kNumDests] = {"WAVE A", "WAVE B", "PITCH", "PITCH B", "A/B MIX", "CUTOFF",
                                     "EMPH",   "LEVEL",  "PAN",   "LFO RT",  "LFO AMT"};
  return n[std::clamp(d, 0, kNumDests - 1)];
}
int destParam(int d)
{
  static const int p[kNumDests] = {waveA, waveB, -1, -1, -1, cutoff, emphasis, level, -1, lfoRate, -1};
  return p[std::clamp(d, 0, kNumDests - 1)];
}
bool sourceIsBipolar(int s) { return s == kSrcLfo1 || s == kSrcLfo2 || s == kSrcKey || s == kSrcBend || s == kSrcRandom; }

// ---------------------------------------------------------------------------
static std::vector<std::string> choicesFor(const std::string& id)
{
  if (id == "wavetable")
  {
    std::vector<std::string> t;
    for (int i = 0; i < kNumTables; ++i) t.push_back(tableName(i));
    return t;
  }
  if (id == "oscDac") return {"PPG 8-bit", "Clean"};
  if (id == "waveScan") return {"Stepped", "Smooth"};
  if (id == "env3Dest") return {"Pitch A+B", "Pitch B", "Waves A+B", "Waves B"};
  if (id == "envClock") return {"PPG Steps", "Smooth"};
  if (id == "lfoShape" || id == "lfo2Shape") return {"Triangle", "Saw Down", "Saw Up", "Square", "S&H", "Sine"};
  if (id == "lfoSync") return {"Free", "Key", "Tempo"};
  if (id == "lfoDiv" || id == "arpDiv")
  {
    std::vector<std::string> d;
    for (int i = 0; i < kNumDivs; ++i) d.push_back(divName(i));
    return d;
  }
  if (id == "lfo2Key" || id == "arpHold") return {"Off", "On"};
  if (id == "arpMode") return {"Off", "Up", "Down", "Up/Down", "Random", "Order"};
  if (id == "chorusMode") return {"Off", "I", "II", "I+II"};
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
#define PPG_DEF(id, name, mn, mx, df, f, st) d.push_back({#id, name, double(mn), double(mx), double(df), f, st, {}});
    PPG_PARAMS(PPG_DEF)
#undef PPG_DEF
    static const char* srcId[kNumSources] = {"lfo1", "lfo2", "env1", "env3", "mw", "vel",
                                             "key",  "bend", "press", "timbre", "rnd"};
    static const char* srcLabel[kNumSources] = {"LFO 1", "LFO 2",    "Env 1",        "Env 3",      "Mod Wheel", "Velocity",
                                                "Key",   "Bend (X)", "Pressure (Z)", "Timbre (Y)", "Random"};
    static const char* dstId[kNumDests] = {"waveA", "waveB", "pitch", "pitchB", "mix",   "cutoff",
                                           "emph",  "level", "pan",   "lfoRate", "lfoAmt"};
    for (int s = 0; s < kNumSources; ++s)
      for (int t = 0; t < kNumDests; ++t)
        d.push_back({std::string("m_") + srcId[s] + "_" + dstId[t], std::string(srcLabel[s]) + " > " + destName(t),
                     -100., 100., 0., kMod, false, {}});
    // init sound: MPE timbre (Y) scans both oscillators through the table,
    // pressure (Z) opens the filter
    d[size_t(modParam(kSrcTimbre, kDstWaveA))].def = 40.;
    d[size_t(modParam(kSrcTimbre, kDstWaveB))].def = 40.;
    d[size_t(modParam(kSrcPressure, kDstCutoff))].def = 25.;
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
    case kPlain:
    case kPercent: return std::to_string(int(std::lround(v)));
    case kBipolar:
    {
      const int i = int(std::lround(v));
      return i > 0 ? "+" + std::to_string(i) : std::to_string(i);
    }
    case kWave:
    {
      const int i = int(std::lround(v));
      const char* l = waveLabel(i);
      return *l ? std::string(l) : std::to_string(i);
    }
    case kSemis:
    {
      const int i = int(std::lround(v));
      return (i > 0 ? "+" : "") + std::to_string(i) + " st";
    }
    case kCents:
    {
      const int i = int(std::lround(v));
      return (i > 0 ? "+" : "") + std::to_string(i) + " ct";
    }
    case kOctave:
    {
      const int i = int(std::lround(v));
      return i == 0 ? std::string("0") : (i > 0 ? "+" : "") + std::to_string(i) + " oct";
    }
    case kCutoff:
    {
      const double hz = cutoffHz(v);
      return hz >= 1000. ? fmt("%.1fk", hz / 1000.0) : fmt("%.0f", hz);
    }
    case kTime:
    case kDlyTime:
    case kDecay:
    {
      const double s = d.fmt == kTime ? envSeconds(v) : d.fmt == kDlyTime ? delaySeconds(v) : decaySeconds(v);
      if (s < 1.) return fmt(s < 0.01 ? "%.1f ms" : "%.0f ms", s * 1000.0);
      return fmt(s < 10. ? "%.2f s" : "%.1f s", s);
    }
    case kLfoRate:
    {
      const double hz = lfoHz(v);
      return hz < 1. ? fmt("%.2f s", 1.0 / hz) : fmt(hz < 10. ? "%.2f Hz" : "%.1f Hz", double(hz));
    }
    case kLfoDelay:
    {
      const double s = lfoDelaySeconds(v);
      if (s < 0.001) return "0";
      return s < 1. ? fmt("%.0f ms", s * 1000.0) : fmt("%.2f s", double(s));
    }
    case kChoice:
    {
      const int i = std::clamp(int(std::lround(v - d.min)), 0, int(d.choices.size()) - 1);
      return d.choices.empty() ? std::to_string(i) : d.choices[size_t(i)];
    }
    case kMod:
    {
      if (std::abs(v) < 0.05) return "0";
      return fmt(std::abs(v) < 10. ? "%+.1f%%" : "%+.0f%%", double(v));
    }
  }
  return {};
}

} // namespace ppg
