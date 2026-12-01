// Factory sounds of EVRY-1 (read only, listed before the user presets):
//  - every synth of the pool with the settings of its SynthDef (ctrl1 /
//    ctrl2 defaults, rls), named "Family - Synth";
//  - herb_*: sounds in the spirit of Herbie Hancock's synthesizers (Head
//    Hunters, Sextant, Thrust, Mwandishi, Future Shock...), built from the
//    synths of the pool, the mpeStrip and the back end.
// A sound gives any parameter by id. Shared by the plug-in and the renderer.
#pragma once

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "Params.h"
#include "Synths.h"

namespace evry
{

struct FactoryPreset
{
  std::string name;
  std::vector<std::pair<int, Real>> values;
};

inline int synthIndex(const char* def)
{
  for (int i = 0; i < numSynths(); ++i)
    if (std::string(synthSpec(i).def) == def) return i;
  return 0;
}

// a synth with the settings of its SynthDef, then the given parameters
inline FactoryPreset sound(const std::string& name, const char* def, std::initializer_list<std::pair<int, Real>> others = {})
{
  FactoryPreset fp{name, {}};
  const int idx = synthIndex(def);
  fp.values.emplace_back(synth, Real(idx));
  fp.values.emplace_back(ctrl1, synthSpec(idx).ctrl1);
  fp.values.emplace_back(ctrl2, synthSpec(idx).ctrl2);
  for (auto& v : others) fp.values.push_back(v);
  return fp;
}

inline const std::vector<FactoryPreset>& factoryPresets()
{
  static const std::vector<FactoryPreset> list = [] {
    std::vector<FactoryPreset> l;
    l.push_back(sound("Init", "roli_kaivoY001"));
    // ---- herb_: Herbie Hancock's synthesizers --------------------------------
    // Chameleon (Head Hunters, 1973): the ARP Odyssey bass, fat and resonant
    l.push_back(sound("herb_chameleon_bass", "roli_pulse_moog",
                      {{ctrl1, 0.42}, {release, 0.5}, {spread, 10}, {lowGain, 3}, {mid1Gain, -2}, {distortion, 12},
                       {pressCurve, 0.3}, {voices, 4}}));
    // Head Hunters: the funky Clavinet, bright and short
    l.push_back(sound("herb_headhunters_clav", "roli_juno_pluck",
                      {{release, 0.6}, {spread, 30}, {mid2Freq, 2400}, {mid2Gain, 5}, {highGain, 3}, {lowGain, -4},
                       {haasMix, 15}, {pressCurve, 0.5}}));
    // Mwandishi / Crossings: the Rhodes through a chorus (and an echo)
    l.push_back(sound("herb_mwandishi_rhodes", "roli_plaits_fm",
                      {{ctrl1, 0.35}, {release, 1.4}, {spread, 45}, {chorusMix, 45}, {chorusDepth, 35}, {chorusFb, 10},
                       {highGain, -3}, {lowGain, 2}, {pressCurve, 0.4}}));
    // Sextant (1973): the ARP 2600, cosmic and moving
    l.push_back(sound("herb_sextant_arp2600", "roli_oregon_moog",
                      {{release, 2.2}, {spread, 70}, {chorusMix, 35}, {chorusDepth, 50}, {haasMix, 40},
                       {haasDelay, 18}, {slideCurve, 0.2}}));
    // Sextant / Hornets: the ring modulator
    l.push_back(sound("herb_sextant_ringmod", "roli_sh4d_ring",
                      {{ctrl1, 0.6}, {release, 1.2}, {spread, 60}, {haasMix, 30}, {distortion, 6}}));
    // Butterfly (Thrust, 1974): the string ensemble
    l.push_back(sound("herb_butterfly_strings", "roli_juno_strings",
                      {{release, 1.3}, {spread, 80}, {chorusMix, 55}, {chorusDepth, 60}, {chorusFb, 25},
                       {haasMix, 25}, {highGain, -2}}));
    // Hang Up Your Hang Ups (Man-Child, 1975): the PWM pad
    l.push_back(sound("herb_hangup_pwm", "roli_juno_pwm",
                      {{release, 0.8}, {spread, 60}, {mid1Gain, 2}, {chorusMix, 25}, {pressCurve, 0.2}}));
    // Thrust / Actual Proof: the ARP lead, synced and pushed
    l.push_back(sound("herb_thrust_lead", "roli_mini_sync",
                      {{ctrl1, 0.45}, {release, 0.7}, {spread, 15}, {distortion, 18}, {mid2Gain, 3}, {voices, 2},
                       {haasMix, 20}}));
    // Rockit (Future Shock, 1983): the stabs
    l.push_back(sound("herb_rockit_stab", "roli_juno_brass",
                      {{release, 0.6}, {spread, 35}, {distortion, 30}, {highGain, 4}, {lowGain, 2},
                       {haasMix, 30}, {pressCurve, 0.4}}));
    // I Thought It Was You (Sunlight, 1978): the vocoder
    l.push_back(sound("herb_vocoder_formant", "roli_plaits_speech",
                      {{ctrl1, 0.4}, {release, 1.1}, {spread, 50}, {chorusMix, 50}, {chorusDepth, 40},
                       {mid1Gain, 3}}));
    // Future Shock: the digital FM bell
    l.push_back(sound("herb_future_shock_bell", "roli_bessel_fm",
                      {{release, 0.9}, {spread, 55}, {chorusMix, 20}, {highGain, 2}}));
    // Spank-a-Lee (Thrust): the synth bass
    l.push_back(sound("herb_spank_bass", "roli_juno_bass",
                      {{release, 0.5}, {spread, 5}, {distortion, 22}, {lowGain, 4}, {mid2Gain, 2}, {voices, 4},
                       {pressCurve, 0.3}}));
    // ---- the pool, each synth as its SynthDef ---------------------------------
    for (int i = 0; i < numSynths(); ++i)
    {
      const auto& s = synthSpec(i);
      // Bessel Klank saturates in the studio too (Klank driven far above 0 dBFS):
      // its preset is trimmed so it does not hit the output stage
      if (std::string(s.def) == "roli_bessel_klank")
        l.push_back(sound(std::string(s.group) + " - " + s.name, s.def, {{output, 3.2}}));
      else
        l.push_back(sound(std::string(s.group) + " - " + s.name, s.def));
    }
    return l;
  }();
  return list;
}

} // namespace evry
