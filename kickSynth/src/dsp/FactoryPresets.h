// Factory sounds (read only, listed before the user presets): every engine
// with the defaults of its MDM1 sliders, then designed kicks. A sound gives
// its engine values in native units (they become fader positions), and any
// other parameter by id. Shared by the plug-in and the offline renderer.
#pragma once

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "Kicks.h"
#include "Params.h"

namespace kck
{

struct FactoryPreset
{
  std::string name;
  std::vector<std::pair<int, float>> values;
};

// engine + every slot (engine default, then the given values by key) + others
inline FactoryPreset kickPreset(const char* name, int eng, std::initializer_list<std::pair<const char*, float>> engineValues,
                                std::initializer_list<std::pair<int, float>> others = {})
{
  FactoryPreset fp{name, {}};
  fp.values.emplace_back(engine, float(eng));
  const auto& spec = engineSpec(eng);
  for (int k = 0; k < kNumSlots; ++k)
  {
    float pos = 0.5f;
    if (k < int(spec.params.size()))
    {
      const auto& p = spec.params[size_t(k)];
      float v = p.def;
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
    v.push_back(kickPreset("Init", kMiKick, {}));
    // the 13 engines of the MDM1 kick track, as they come up in its menu
    for (int e = 0; e < kNumEngines; ++e) v.push_back(kickPreset(engineSpec(e).name, e, {}));

    v.push_back(kickPreset("808 Long Boom", k808Bd,
                           {{"decay", 3.2f}, {"tone", 0.35f}, {"attack", 0.2f}, {"sweep", 2.5f}, {"pitchDecay", 0.06f}}));
    v.push_back(kickPreset("909 Punch", k909Bd,
                           {{"decay", 0.45f}, {"attack", 0.7f}, {"sweep", 3.f}, {"pitchDecay", 0.12f}, {"tone", 0.6f}}));
    v.push_back(kickPreset("Gabber 909", k909Bd,
                           {{"decay", 0.6f}, {"attack", 0.8f}, {"sweep", 6.f}, {"pitchDecay", 0.08f}, {"tone", 0.8f}},
                           {{distortion, 70.f}, {output, 5.2f}}));
    v.push_back(kickPreset("Hard Zap", kMiKick,
                           {{"decay", 0.5f}, {"fm", 0.45f}, {"drive", 3.f}, {"pitchAmt", 60.f}, {"pitchDecay", 0.03f}},
                           {{distortion, 45.f}, {output, 5.6f}}));
    v.push_back(kickPreset("Tight Techno", kSh4dBd,
                           {{"decay", 0.3f}, {"sub", 0.5f}, {"attack", 0.5f}, {"pitchAmt", 6.f}, {"pitchDecay", 0.04f},
                            {"punch", 0.7f}}));
    v.push_back(kickPreset("Deep Sub", k808Bd, {{"decay", 2.5f}, {"tone", 0.15f}, {"attack", 0.1f}, {"sweep", 1.2f}},
                           {{tune, -3.f}, {lowGain, 3.f}, {lowFreq, 80.f}}));
    v.push_back(kickPreset("Click Kick", kMiKick,
                           {{"decay", 0.3f}, {"click", 0.8f}, {"pitchAmt", 400.f}, {"pitchDecay", 0.0008f}}));
    v.push_back(kickPreset("Plaits Thump", kPlaitsBd,
                           {{"harm", 0.3f}, {"timbre", 0.35f}, {"morph", 0.6f}, {"decay", 0.6f}, {"pitchAmt", 18.f},
                            {"pitchDecay", 0.05f}}));
    v.push_back(kickPreset("Plaits Overdrive", kPlaitsBd, {{"harm", 0.9f}, {"timbre", 0.6f}, {"morph", 0.4f}}));
    v.push_back(kickPreset("Braids Lo-Fi", kBraidsBd,
                           {{"timbre", 0.6f}, {"color", 0.4f}, {"decim", 4.f}, {"bits", 3.f}, {"ws", 0.5f}}));
    v.push_back(kickPreset("Modo Jazz Kick", kModoBd,
                           {{"decay", 1.f}, {"reso", 0.7f}, {"muffle", 0.15f}, {"shell", 0.6f}, {"beater", 0.2f},
                            {"strikePos", 0.4f}}));
    v.push_back(kickPreset("Modo Rock Kick", kModoBd, {{"decay", 0.5f}, {"muffle", 0.6f}, {"beater", 0.85f}}));
    v.push_back(kickPreset("Phys Felt", kPhysBd, {{"decay", 0.7f}, {"tension", 0.3f}, {"beater", 0.1f}, {"shell", 0.5f}}));
    v.push_back(kickPreset("EFM Metal Kick", kMdEfmBd, {{"fmRatio", 3.5f}, {"fmAmt", 6.f}, {"fmDecay", 0.12f}}));
    v.push_back(kickPreset("Membrane Tom Kick", kMembrane, {{"decay", 0.9f}, {"tension", 0.75f}, {"loss", 0.3f}},
                           {{tune, 5.f}}));
    // velocity: soft hits get less attack and a shorter sweep
    v.push_back(kickPreset("Velocity 909", k909Bd, {{"attack", 0.6f}, {"sweep", 3.f}},
                           {{velParam(1), 0.6f}, {velParam(4), 0.35f}, {velAmp, 70.f}}));
    // mod wheel: opens the sweep and lengthens the body
    v.push_back(kickPreset("Wheel Sweep", kMiKick, {{"pitchAmt", 2.f}},
                           {{wheelParam(6), 0.5f}, {wheelParam(0), 0.35f}, {wheelParam(1), 0.4f}}));
    // aftertouch holds the boom under the finger
    v.push_back(kickPreset("Touch Boom", k808Bd, {{"decay", 1.2f}}, {{touchDepth, 1.f}, {touchTime, 0.12f}}));
    v.push_back(kickPreset("Distorted Rumble", k808Bd, {{"decay", 4.f}, {"tone", 0.6f}},
                           {{distortion, 60.f}, {output, 5.f}, {highGain, -8.f}}));
    v.push_back(kickPreset("Wide Kick", kModoBd, {{"beater", 0.7f}},
                           {{spread, 35.f}, {haasMix, 60.f}, {haasFreq, 1500.f}}));
    return v;
  }();
  return presets;
}

} // namespace kck
