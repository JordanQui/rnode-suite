// Flat list of every plug-in parameter (panel knobs, globals, AKS pins, controller
// slots, extension globals), in the order of the host's parameter list and of the preset values.
// Ids and ranges are those of src/dsp/Params.h and tools/make_presets.py.
#pragma once

#include "dsp/Params.h"

#include <string>
#include <vector>

namespace ems
{

struct ParamDesc
{
  enum Kind { Dial, Float, Int, Choice };
  std::string id, name;
  float lo, hi, def;
  Kind kind;
  std::vector<std::string> choices;   // Choice only (value = index)
  bool automatable = true;
};

inline const std::vector<ParamDesc>& paramList()
{
  static const std::vector<ParamDesc> list = [] {
    std::vector<ParamDesc> v;
    for (const auto& k : knobInfo()) v.push_back({k.id, k.name, k.lo, k.hi, k.def, ParamDesc::Dial, {}});
    v.push_back({"volume", "Volume", 0, 100, 70, ParamDesc::Float, {}});
    v.push_back({"bendRange", "Bend Range", 0, 24, 2, ParamDesc::Int, {}});
    v.push_back({"keyOctave", "Key Octave", -3, 3, 0, ParamDesc::Int, {}});
    v.push_back({"trigMode", "Trigger", 0, 2, 1, ParamDesc::Choice, {"Off", "Key Held", "One Shot"}});
    // analog profile: the instrument, not the patch (presets leave them; docs/03)
    v.push_back({"profile", "Profile", 0, 2, 0, ParamDesc::Choice, {"Factory", "Vintage", "Experimental"}, false});
    v.push_back({"seed", "Profile Seed", 0, 9999, 1, ParamDesc::Int, {}, false});
    v.push_back({"quality", "Quality", 0, 2, 1, ParamDesc::Choice, {"Eco", "Normal", "High"}});
    for (int r = 0; r < kRows; ++r)
      for (int c = 0; c < kCols; ++c)
        v.push_back({pinId(r, c), std::string("Pin ") + rowName(r) + " > " + colName(c), 0, 3, 0,
                     ParamDesc::Choice, {"Off", "White", "Red", "Knob"}});
    std::vector<std::string> dests{"None"};
    for (const auto& k : knobInfo()) dests.push_back(k.name);
    static const char* srcNames[kNumCtl] = {"Mod Wheel", "Aftertouch", "Bend", "Velocity"};
    for (int s = 0; s < kNumCtl; ++s)
      for (int n = 0; n < kCtlSlots; ++n)
      {
        const std::string base = std::string(ctlPrefix(s)) + std::to_string(n + 1);
        const std::string label = std::string(srcNames[s]) + " " + std::to_string(n + 1);
        v.push_back({base + "Dest", label + " Destination", 0, float(kNumKnobs), 0, ParamDesc::Choice, dests});
        v.push_back({base + "Amt", label + " Amount", -10, 10, 0, ParamDesc::Float, {}});
      }
    // extension globals (docs/05)
    v.push_back({"env2Trig", "Env2 Trigger", 0, 2, 1, ParamDesc::Choice, {"Off", "Key Held", "One Shot"}});
    v.push_back({"env3Trig", "Env3 Trigger", 0, 2, 1, ParamDesc::Choice, {"Off", "Key Held", "One Shot"}});
    return v;
  }();
  return list;
}

// Program state that is not a host parameter (docs/05): the pins of the
// extended matrix outside the AKS block, and the amount of every knob pin.
// Presets and the plug-in state store them after the parameters (presets only
// the values that differ from the default).
struct StateSlots
{
  std::vector<ParamDesc> list;
  int pin[kXRows][kXCols];   // slot of an extended pin (-1: AKS block, a host parameter)
  int amt[kXRows][kXCols];
};
inline const StateSlots& stateSlots()
{
  static const StateSlots s = [] {
    StateSlots t;
    for (int r = 0; r < kXRows; ++r)
      for (int c = 0; c < kXCols; ++c)
      {
        t.pin[r][c] = -1;
        if (isAksPin(r, c)) continue;
        t.pin[r][c] = int(t.list.size());
        t.list.push_back({pinId(r, c), std::string("Pin ") + rowName(r) + " > " + colName(c), 0, 3, 0,
                          ParamDesc::Choice, {"Off", "White", "Red", "Knob"}, false});
      }
    for (int r = 0; r < kXRows; ++r)
      for (int c = 0; c < kXCols; ++c)
      {
        t.amt[r][c] = int(t.list.size());
        t.list.push_back({pinId(r, c, "amt"), std::string("Amount ") + rowName(r) + " > " + colName(c), -1, 1,
                          kPinAmtDefault, ParamDesc::Float, {}, false});
      }
    return t;
  }();
  return s;
}

// what a preset holds: the parameters, then the state slots
inline const std::vector<ParamDesc>& presetList()
{
  static const std::vector<ParamDesc> list = [] {
    std::vector<ParamDesc> v = paramList();
    const auto& s = stateSlots().list;
    v.insert(v.end(), s.begin(), s.end());
    return v;
  }();
  return list;
}

} // namespace ems
