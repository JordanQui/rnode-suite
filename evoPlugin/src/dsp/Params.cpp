#include "Params.h"
#include "MacroOsc.h"
#include "Tuning.h"

#include <algorithm>
#include <cstdio>

namespace evo
{

// ===========================================================================
// Parameter tables
// ===========================================================================

static const char* const kDestNames[] = {
  "Off",
  "Osc1 Freq", "Osc2 Freq", "Osc3 Freq", "Osc4 Freq", "Osc All Freq",
  "Osc1 Level", "Osc2 Level", "Osc3 Level", "Osc4 Level", "Osc All Level", "Noise Level",
  "Osc1 Shape/PW", "Osc2 Shape/PW", "Osc1+2 Shape/PW",
  "Osc3 Harmonics", "Osc3 Timbre", "Osc3 Morph", "Osc4 Harmonics", "Osc4 Timbre", "Osc4 Morph",
  "FM 4>3", "FM 3>4", "Ring 4>3", "Ring 3>4",
  "Osc1 Pan", "Osc2 Pan", "Osc3 Pan", "Osc4 Pan",
  "Filter Freq", "Filter L Freq", "Filter R Freq", "Filter Split", "Resonance", "Filter L Res", "Filter R Res",
  "Highpass",
  "VCA Level", "Output Pan", "Distortion",
  "Feedback Freq", "Feedback Amt",
  "Filter Env Amt", "Filter Env Attack", "Filter Env Decay", "Filter Env Release",
  "Amp Env Amt", "Amp Env Attack", "Amp Env Decay", "Amp Env Release",
  "Env3 Amt", "Env3 Attack", "Env3 Decay", "Env3 Release",
  "All Envs Amt", "All Envs Attack", "All Envs Decay", "All Envs Release",
  "LFO1 Freq", "LFO2 Freq", "LFO3 Freq", "LFO4 Freq", "All LFOs Freq",
  "LFO1 Amt", "LFO2 Amt", "LFO3 Amt", "LFO4 Amt", "All LFOs Amt",
  "Mod 1 Amount", "Mod 2 Amount", "Mod 3 Amount", "Mod 4 Amount",
  "Delay Time 1", "Delay Time 2", "Delay Time 3", "Delay Time All",
  "Delay Amt 1", "Delay Amt 2", "Delay Amt 3", "Delay Amt All", "Delay FB 1", "Delay FB 2",
  "Chorus Mix", "Haas Delay",
  "Clock Mul",
  "LFO1 Morph", "LFO2 Morph", "LFO3 Morph", "LFO4 Morph", "All LFOs Morph",
  "LFO1 Sym", "LFO2 Sym", "LFO3 Sym", "LFO4 Sym", "All LFOs Sym"};
static_assert(sizeof(kDestNames) / sizeof(kDestNames[0]) == kNumDests);

static const char* const kSrcNames[] = {
  "Off",
  "LFO 1", "LFO 2", "LFO 3", "LFO 4",
  "Filter Env", "Amp Env", "Env 3",
  "Velocity", "Note Number", "Pitch Bend", "Mod Wheel", "Pressure", "Breath", "Foot", "Expression",
  "MPE Timbre",
  "Noise", "Osc 3", "Osc 4",
  "Seq 1", "Seq 2", "Seq 3", "Seq 4", "Ext Peak", "Ext Env Fol"};
static_assert(sizeof(kSrcNames) / sizeof(kSrcNames[0]) == kNumSources);

const std::vector<MenuGroup>& destGroups()
{
  static const std::vector<MenuGroup> g = {
    {dO1Freq, "OSC PITCH"}, {dO1Lvl, "OSC LEVEL"}, {dO1PW, "OSC SHAPE / MI MACRO"}, {dFM43, "FM / RING"},
    {dO1Pan, "OSC PAN"}, {dFilter, "FILTER"}, {dVca, "AMP / OUTPUT"}, {dFbFreq, "FEEDBACK"},
    {dE1Amt, "FILTER ENV"}, {dE2Amt, "AMP ENV"}, {dE3Amt, "ENV 3"}, {dEAllAmt, "ALL ENVELOPES"},
    {dL1f, "LFO"}, {dM1Amt, "MOD SLOT AMOUNTS"}, {dDt1, "DELAY"}, {dChorusMix, "EFFECTS"}, {dClockMul, "CLOCK"}, {dL1Morph, "LFO SHAPE"}};
  return g;
}

const std::vector<MenuGroup>& sourceGroups()
{
  static const std::vector<MenuGroup> g = {{sLfo1, "LFO"},        {sFiltEnv, "ENVELOPES"},
                                           {sVelocity, "MIDI"},    {sTimbre, "MPE"},
                                           {sNoise, "AUDIO / RANDOM"}};
  return g;
}

static const char* const kClockDivNames[] = {"2n", "4n", "8n", "8H", "8s", "8t", "16n",
                                              "16H", "16s", "16t", "32n", "32t", "64t"};
static const float kClockMults[] = {0.5f, 1, 2, 2, 2, 3, 4, 4, 4, 6, 8, 12, 24};
static const char* const kSyncNames[] = {"s32", "s16", "s8", "s4", "s2", "s1", "st2", "st4",
                                         "st8", "st16", "s6", "s3", "s15", "s05", "st3", "st6"};

static std::string noteName(int v)
{
  static const char* n[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  return std::string(n[v % 12]) + std::to_string(v / 12);
}

const std::vector<ParamDef>& paramDefs()
{
  static const std::vector<ParamDef> defs = [] {
    std::vector<ParamDef> d;
#define EVO_DEF(id, name, mn, mx, df, lab) d.push_back({#id, name, mn, mx, df, lab});
    EVO_PARAMS(EVO_DEF)
#undef EVO_DEF
    for (int s = 0; s < 4; ++s)
      for (int k = 0; k < 16; ++k)
        d.push_back({"seq" + std::to_string(s + 1) + "_" + std::to_string(k + 1),
                     "Seq" + std::to_string(s + 1) + " Step " + std::to_string(k + 1), 0, 101, 0,
                     kNone});
    return d;
  }();
  return defs;
}

std::string valueToText(const ParamDef& d, int v)
{
  switch (d.labels)
  {
    case kNote: return noteName(v);
    case kAnalogShape:
      if (v == 0) return "Saw";
      if (v == 1) return "Tri";
      if (v == 2) return "Saw-Tri";
      return "P" + std::to_string(v - 3);
    case kOffOn: return v ? "On" : "Off";
    case kShapeSeq: return v ? "Seq " + std::to_string(v) : "Off";
    case kKeyMode:
    {
      static const char* k[] = {"Low", "Low Retrig", "High", "High Retrig", "Last", "Last Retrig"};
      return k[std::clamp(v, 0, 5)];
    }
    case kPoles: return v ? "4-Pole" : "2-Pole";
    case kPan:
    {
      static const char* k[] = {"St1", "St2", "St3", "Rs1", "Rs2", "Rs3", "Mono"};
      return k[std::clamp(v, 0, 6)];
    }
    case kEnvShape: return v ? "Lin" : "Exp";
    case kDest: return kDestNames[std::clamp(v, 0, kNumDests - 1)];
    case kSrc: return kSrcNames[std::clamp(v, 0, kNumSources - 1)];
    case kLfoFreq:
    case kDelayTime:
      if (v > 150) return kSyncNames[std::clamp(v - 151, 0, 15)];
      return std::to_string(v);
    case kLfoShape:
    {
      static const char* k[] = {"Tri", "Rev Saw", "Saw", "Pulse", "Random", "Morph"};
      return k[std::clamp(v, 0, 5)];
    }
    case kClockDiv: return kClockDivNames[std::clamp(v, 0, 12)];
    case kTuning: return tuningName(v);
    case kPanPos: return v == 0 ? std::string("C") : (v < 0 ? "L" + std::to_string(-v) : "R" + std::to_string(v));
    case kAnalogWave:
    {
      static const char* k[] = {"Evolver", "MI Morph", "MI Slope", "MI Var Saw", "MI Sine FB", "MI Chip Tri"};
      return k[std::clamp(v, 0, 5)];
    }
    case kMacroModel: return macroModelName(v);
    case kMacroOut: return v ? "Aux" : "Out";
    case kMacroTrig: return v ? "Free" : "Note";
    case kChorusMode:
    {
      static const char* k[] = {"Off", "I", "II", "I+II"};
      return k[std::clamp(v, 0, 3)];
    }
    case kHaasTime:
    {
      if (v <= 0) return "Off";
      char b[16];
      std::snprintf(b, sizeof(b), "%.1fms", double(v) * 0.1);
      return b;
    }
    case kHaasSide: return v ? "Delay R" : "Delay L";
    case kOversampling:
    {
      static const char* k[] = {"1x", "2x", "4x", "8x"};
      return k[std::clamp(v, 0, 3)];
    }
    case kKey:
    {
      static const char* k[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
      return k[std::clamp(v, 0, 11)];
    }
    case kVoiceMode:
    {
      static const char* k[] = {"Mono", "Poly", "MPE"};
      return k[std::clamp(v, 0, 2)];
    }
    case kGlideMode:
    {
      static const char* k[] = {"Fixed Rate", "Fixed Time", "Rate Legato", "Time Legato", "Exp (Evolver)"};
      return k[std::clamp(v, 0, 4)];
    }
    case kTrigMode:
    {
      static const char* k[] = {"All", "Seq", "MIDI", "MIDI Reset", "Key Run", "Key Run Reset"};
      return k[std::clamp(v, 0, 5)];
    }
    default:
      if (d.id.rfind("seq", 0) == 0 && v == 101) return "rst";
      return std::to_string(v);
  }
}

const char* destName(int d) { return kDestNames[std::clamp(d, 0, kNumDests - 1)]; }
const char* sourceName(int s) { return kSrcNames[std::clamp(s, 0, kNumSources - 1)]; }

std::vector<std::string> labelsFor(LabelSet set, int min, int max)
{
  std::vector<std::string> out;
  if (set == kNone) return out;
  ParamDef d{"", "", min, max, min, set};
  for (int v = min; v <= max; ++v) out.push_back(valueToText(d, v));
  return out;
}

} // namespace evo
