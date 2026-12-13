// Flat list of the host parameters: every knob of the rack (Rack.h), then the
// globals. The cables are program state, not host parameters.
#pragma once

#include "dsp/Rack.h"

namespace serge
{

struct ParamDesc
{
  enum Kind { Float, Int, Choice };
  std::string id, name;
  float lo, hi, def;
  Kind kind;
  std::vector<std::string> choices;
  bool automatable = true;
  bool instrument = false;      // belongs to the instance: presets leave it
};
enum Global { gVolume, gBendRange, gKeyOctave, gQuality, gUnit, kGlobals };

inline std::vector<std::string> splitChoices(const char* s)
{
  std::vector<std::string> v(1);
  for (; *s; ++s)
    if (*s == '|') v.emplace_back();
    else v.back() += *s;
  return v;
}

inline const std::vector<ParamDesc>& paramList()
{
  static const std::vector<ParamDesc> list = [] {
    std::vector<ParamDesc> v;
    for (const auto& m : rack())
      for (const auto& k : typeDef(m.type).knobs)
      {
        const std::string id = std::string(m.id) + k.id, name = std::string(m.title) + " " + k.name;
        if (k.choices) v.push_back({id, name, k.lo, k.hi, k.def, ParamDesc::Choice, splitChoices(k.choices)});
        else v.push_back({id, name, k.lo, k.hi, k.def, ParamDesc::Float, {}});
      }
    v.push_back({"volume", "Volume", 0, 100, 70, ParamDesc::Float, {}});
    v.push_back({"bendRange", "Bend Range", 0, 24, 2, ParamDesc::Int, {}});
    v.push_back({"keyOctave", "Key Octave", -3, 3, 0, ParamDesc::Int, {}});
    v.push_back({"quality", "Quality", 0, 2, 1, ParamDesc::Choice, {"Eco", "Studio", "High Fidelity"}, false, true});
    v.push_back({"unit", "Unit", 0, 9999, 1, ParamDesc::Int, {}, false, true});
    return v;
  }();
  return list;
}

} // namespace serge
