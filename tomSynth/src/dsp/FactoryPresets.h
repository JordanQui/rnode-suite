// Factory sounds (read only, listed before the user presets): every engine
// with the defaults of its MDM1 sliders, then designed toms. A sound gives
// its engine values in native units (they become fader positions), and any
// other parameter by id. Shared by the plug-in and the offline renderer.
#pragma once

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "Toms.h"
#include "Params.h"

namespace tom
{

struct FactoryPreset
{
  std::string name;
  std::vector<std::pair<int, Real>> values;
};

// engine + every slot (engine default, then the given values by key) + others
inline FactoryPreset tomPreset(const char* name, int eng, std::initializer_list<std::pair<const char*, Real>> engineValues,
                               std::initializer_list<std::pair<int, Real>> others = {})
{
  FactoryPreset fp{name, {}};
  fp.values.emplace_back(engine, Real(eng));
  const auto& spec = engineSpec(eng);
  for (int k = 0; k < kNumSlots; ++k)
  {
    Real pos = 0.5;
    if (k < int(spec.params.size()))
    {
      const auto& p = spec.params[size_t(k)];
      Real v = p.def;
      for (auto& [key, value] : engineValues)
        if (std::string(key) == p.key) v = value;
      pos = slotPosition(p, v);
    }
    fp.values.emplace_back(slotParam(k), pos);
  }
  for (auto& o : others) fp.values.push_back(o);
  return fp;
}

inline const std::vector<FactoryPreset>& factoryPresets()
{
  static const std::vector<FactoryPreset> presets = [] {
    std::vector<FactoryPreset> v;
    v.push_back(tomPreset("Init", kTomAnalog, {}));
    // the 15 engines of the MDM1 tom track, as they come up in its menu
    for (int e = 0; e < kNumEngines; ++e) v.push_back(tomPreset(engineSpec(e).name, e, {}));

    v.push_back(tomPreset("808 Floor Tom", k808Tom, {{"decay", 1.4}, {"tone", 0.3}, {"pitchAmt", 1.5}},
                          {{tune, -7.}}));
    v.push_back(tomPreset("808 Disco Tom", k808Tom, {{"decay", 0.9}, {"pitchAmt", 8.}, {"pitchDecay", 0.25}}));
    v.push_back(tomPreset("909 Rack Tom", k909Tom, {{"decay", 0.35}, {"attack", 0.6}, {"tone", 0.65}}));
    v.push_back(tomPreset("909 Crushed", k909Tom, {{"decay", 0.5}, {"attack", 0.8}, {"drive", 3.2}},
                          {{distortion, 55.}, {output, 5.2}}));
    v.push_back(tomPreset("707 Short", k707Tom, {{"decay", 0.15}, {"click", 0.6}}));
    v.push_back(tomPreset("Synth Zap Tom", kTomAnalog, {{"decay", 0.4}, {"pitchAmt", 18.}, {"pitchDecay", 0.03}}));
    v.push_back(tomPreset("SH4d Metal Tom", kSh4dTom, {{"fmRatio", 3.7}, {"fmAmt", 5.}, {"fmDecay", 0.15}}));
    v.push_back(tomPreset("EFM Rim", kMdEfmSd, {{"decay", 0.08}, {"fmRatio", 5.2}, {"snappy", 0.2}}));
    v.push_back(tomPreset("Phys Felt Tom", kPhysTom, {{"decay", 0.8}, {"tension", 0.3}, {"stick", 0.1}, {"shell", 0.5}}));
    v.push_back(tomPreset("Membrane Deep", kMembrTom, {{"tension", 0.02}, {"decay", 1.5}, {"tone", 0.3}}));
    v.push_back(tomPreset("Bessel Drift", kBesselTom, {{"decay", 1.5}, {"detune", 0.3}, {"drift", 0.4}}));
    v.push_back(tomPreset("Elements Wood", kElemTom, {{"geom", 0.6}, {"bright", 0.35}, {"damp", 0.5}, {"mallet", 0.2}}));
    v.push_back(tomPreset("Rings Bell Tom", kRingsTom, {{"struct", 0.7}, {"bright", 0.7}, {"damp", 0.5}}));
    v.push_back(tomPreset("Plaits Tabla", kPlaitsTom, {{"harm", 0.7}, {"timbre", 0.3}, {"morph", 0.25}, {"decay", 0.4}}));
    v.push_back(tomPreset("Braids Lo-Fi Tom", kBraidsTom, {{"timbre", 0.6}, {"decim", 4.}, {"bits", 3.}, {"ws", 0.5}}));
    v.push_back(tomPreset("Modo Jazz Tom", kModoTom,
                          {{"decay", 1.2}, {"reso", 0.7}, {"muffle", 0.15}, {"stick", 0.3}, {"strikePos", 0.4}}));
    v.push_back(tomPreset("Modo Rock Tom", kModoTom, {{"decay", 0.6}, {"muffle", 0.6}, {"stick", 0.85}}));
    // velocity: soft hits get less attack and a shorter sweep
    v.push_back(tomPreset("Velocity 909", k909Tom, {{"attack", 0.6}},
                          {{velParam(1), 0.6}, {velParam(2), 0.35}, {velAmp, 70.}}));
    // mod wheel: opens the sweep and lengthens the body
    v.push_back(tomPreset("Wheel Sweep", kTomAnalog, {{"pitchAmt", 1.}},
                          {{wheelParam(1), 0.5}, {wheelParam(0), 0.35}}));
    // aftertouch holds the tom under the finger
    v.push_back(tomPreset("Touch Tom", k808Tom, {{"decay", 1.2}}, {{touchDepth, 1.}, {touchTime, 0.12}}));
    v.push_back(tomPreset("Wide Toms", kModoTom, {{"stick", 0.7}}, {{spread, 60.}, {haasMix, 40.}, {haasFreq, 1500.}}));
    return v;
  }();
  return presets;
}

} // namespace tom
