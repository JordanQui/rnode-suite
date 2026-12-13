// Factory sounds (read only, listed before the user presets): only what
// differs from the defaults. Shared by the plug-in and the offline tools.
#pragma once

#include <utility>
#include <vector>

#include "Params.h"

namespace mlt
{

struct FactoryPreset
{
  const char* name;
  std::vector<std::pair<int, float>> values; // parameter -> value
};

enum Tape
{
  tViolins, tStrings, tCello, tFlute, tChoir, tBrass, tHorn, tSax, tClarinet, tOboe, tOrgan, tVibes
};

inline const std::vector<FactoryPreset>& factoryPresets()
{
  const auto frame = [](int a, int b, int c, float pos, std::vector<std::pair<int, float>> more) {
    std::vector<std::pair<int, float>> v = {{tapeA, float(a)}, {tapeB, float(b)}, {tapeC, float(c)}, {track, pos}};
    v.insert(v.end(), more.begin(), more.end());
    return v;
  };
  static const std::vector<FactoryPreset> presets = {
    {"Init", {}},
    // --- the machine as it left the factory: 8 seconds, 35 keys, its frames
    {"M400 Violins", frame(tViolins, tFlute, tCello, 0, {{range, 0.f}})},
    {"M400 Flute", frame(tViolins, tFlute, tCello, 1, {{range, 0.f}, {tone, 3.5f}})},
    {"M400 Cello", frame(tViolins, tFlute, tCello, 2, {{range, 0.f}})},
    {"M400 Choir", frame(tChoir, tStrings, tBrass, 0, {{range, 0.f}, {tone, 4.5f}})},
    {"Violins + Flute", frame(tViolins, tFlute, tCello, 0.5f, {{volume, 8.5f}})},
    {"Flute + Cello", frame(tViolins, tFlute, tCello, 1.5f, {{volume, 8.5f}})},
    {"Choir + Strings", frame(tChoir, tStrings, tBrass, 0.5f, {{volume, 8.5f}})},
    // --- the same machine, less well kept
    {"Tired Violins", frame(tViolins, tFlute, tCello, 0, {{motor, 0.f}, {wow, 62.f}, {flutter, 60.f}, {wear, 80.f}, {tone, 2.6f}, {noise, 45.f}})},
    {"Roadie's Nightmare", frame(tChoir, tViolins, tFlute, 0.4f, {{motor, 0.f}, {wow, 85.f}, {flutter, 85.f}, {wear, 100.f}, {noise, 60.f}, {headGain, 16.f}, {recLevel, 9.f}})},
    {"Heavy Chords CMC-10", frame(tStrings, tBrass, tChoir, 0, {{motor, 0.f}, {wow, 45.f}, {recLevel, 8.f}})},
    // --- strings
    {"Slow Strings", frame(tStrings, tViolins, tCello, 0, {{attack, 0.9f}, {release, 0.9f}, {tapeEnd, 1.f}, {tone, 3.f}})},
    {"Wide Section", frame(tStrings, tViolins, tCello, 0.5f, {{attack, 0.25f}, {release, 0.6f}, {tapeEnd, 1.f}, {spread, 70.f}, {volume, 8.5f}})},
    {"Solo Cello Touch", frame(tCello, tStrings, tHorn, 0, {{velAmp, 45.f}, {velPress, 40.f}, {attack, 0.04f}, {release, 0.12f}, {atDest, float(kDestWow)}, {atAmt, 45.f}})},
    {"Half Speed Cellos", frame(tCello, tStrings, tViolins, 0, {{speed, 0.f}, {attack, 0.1f}, {release, 0.5f}, {tapeEnd, 1.f}, {tone, 5.5f}})},
    // --- winds and brass
    {"Strawberry Flutes", frame(tFlute, tClarinet, tOboe, 0, {{wow, 48.f}, {flutter, 42.f}, {tone, 3.2f}, {recLevel, 6.f}})},
    {"Breathing Flute", frame(tFlute, tClarinet, tOboe, 0, {{velPress, 60.f}, {velAmp, 30.f}, {atDest, float(kDestPad)}, {atAmt, 35.f}, {attack, 0.03f}})},
    {"Woodwind Frame", frame(tClarinet, tOboe, tFlute, 0.5f, {{volume, 8.5f}, {mwDest, float(kDestTrack)}, {mwAmt, 75.f}})},
    {"Film Noir Sax", frame(tSax, tClarinet, tBrass, 0, {{tone, 2.8f}, {wow, 42.f}, {recLevel, 8.f}, {release, 0.1f}})},
    {"Brass Section", frame(tBrass, tHorn, tSax, 0, {{velAmp, 35.f}, {recLevel, 6.f}})},
    {"Hot Brass", frame(tBrass, tHorn, tSax, 0.5f, {{volume, 8.5f}, {recLevel, 14.f}, {headGain, 24.f}, {tone, 5.f}})},
    {"Distant Horns", frame(tHorn, tBrass, tChoir, 0, {{attack, 0.3f}, {release, 0.7f}, {tone, 1.8f}, {tapeEnd, 1.f}})},
    // --- keys
    {"Church Organ", frame(tOrgan, tChoir, tStrings, 0, {{tapeEnd, 1.f}, {wow, 25.f}})},
    {"Organ + Choir", frame(tOrgan, tChoir, tStrings, 0.5f, {{tapeEnd, 1.f}, {attack, 0.12f}, {release, 0.5f}, {volume, 8.5f}})},
    {"Vibraphone", frame(tVibes, tFlute, tClarinet, 0, {{attack, 0.003f}, {release, 0.35f}, {velAmp, 60.f}, {volume, 5.5f}, {tone, 5.f}, {rewind, 0.f}})},
    {"Toy Vibes", frame(tVibes, tFlute, tOboe, 0, {{speed, 2.f}, {attack, 0.003f}, {release, 0.25f}, {wow, 55.f}, {wear, 70.f}, {volume, 5.5f}, {rewind, 0.f}, {velAmp, 50.f}})},
    // --- what the machine never did
    {"Endless Choir", frame(tChoir, tStrings, tOrgan, 0, {{tapeEnd, 1.f}, {attack, 0.8f}, {release, 2.2f}, {spread, 60.f}})},
    {"Pressure Choir", frame(tChoir, tStrings, tFlute, 0, {{tapeEnd, 1.f}, {atDest, float(kDestVca)}, {atAmt, 70.f}, {attack, 0.05f}, {release, 0.6f}})},
    {"Backwards Strings", frame(tStrings, tChoir, tFlute, 0, {{direction, 1.f}, {start, 45.f}, {release, 0.3f}, {rewind, 0.f}})},
    {"Backwards Vibes", frame(tVibes, tFlute, tChoir, 0, {{direction, 1.f}, {start, 72.f}, {release, 0.1f}, {rewind, 0.f}, {volume, 5.8f}, {tone, 5.f}})},
    {"Sliding Heads", frame(tFlute, tChoir, tStrings, 0, {{mwDest, float(kDestTrack)}, {mwAmt, 100.f}, {tapeEnd, 1.f}, {attack, 0.1f}, {release, 0.6f}})},
    {"Overloaded Preamp", frame(tViolins, tStrings, tBrass, 0, {{headGain, 36.f}, {recLevel, 10.f}, {tone, 3.f}, {noise, 35.f}})},
    {"Saturated Tape", frame(tStrings, tViolins, tChoir, 0.5f, {{recLevel, 22.f}, {volume, 8.5f}, {attack, 0.1f}, {release, 0.4f}, {tapeEnd, 1.f}})},
    {"Evolver Mellow", frame(tCello, tBrass, tOrgan, 0, {{distortion, 45.f}, {output, 4.8f}, {tone, 3.f}, {headGain, 18.f}})},
    {"Motor Failure", frame(tChoir, tOrgan, tStrings, 0, {{motor, 0.f}, {wow, 70.f}, {mwDest, float(kDestPitch)}, {mwAmt, -100.f}, {bendRange, 12.f}, {tapeEnd, 1.f}, {release, 0.5f}})},
    // --- under the fingers: pressure opens the VCA, the slide moves the head block
    {"Touch Violins", frame(tViolins, tStrings, tChoir, 0, {{tapeEnd, 1.f}, {atDest, float(kDestVca)}, {atAmt, 85.f}, {slDest, float(kDestTrack)}, {slAmt, 50.f}, {attack, 0.03f}, {release, 0.4f}})},
    {"Touch Flute", frame(tFlute, tClarinet, tChoir, 0, {{tapeEnd, 1.f}, {atDest, float(kDestVca)}, {atAmt, 85.f}, {slDest, float(kDestWow)}, {slAmt, 60.f}, {attack, 0.02f}, {release, 0.2f}, {tone, 3.4f}})},
    {"Touch Choir", frame(tChoir, tStrings, tOrgan, 0, {{tapeEnd, 1.f}, {atDest, float(kDestVca)}, {atAmt, 85.f}, {slDest, float(kDestTrack)}, {slAmt, 50.f}, {attack, 0.08f}, {release, 0.8f}, {spread, 40.f}})},
    {"Touch Cello", frame(tCello, tStrings, tHorn, 0, {{tapeEnd, 1.f}, {atDest, float(kDestPad)}, {atAmt, 75.f}, {slDest, float(kDestWow)}, {slAmt, 60.f}, {attack, 0.03f}, {release, 0.25f}})},
  };
  return presets;
}

// every parameter of a factory sound
inline std::vector<float> factoryValues(const FactoryPreset& fp)
{
  const auto& defs = paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = defs[i].def;
  for (auto [id, val] : fp.values) v[size_t(id)] = val;
  return v;
}

} // namespace mlt
