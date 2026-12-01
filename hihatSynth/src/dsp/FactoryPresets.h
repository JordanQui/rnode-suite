// Factory sounds (read only, listed before the user presets). Each one is an
// engine at its MDM1 defaults, then slot values (in the units of the slot)
// and other parameters. Shared by the plug-in and the offline renderer.
#pragma once

#include <utility>
#include <vector>

#include "Catalog.h"
#include "Params.h"

namespace hht
{

struct FactoryPreset
{
  const char* name;
  int engine;
  std::vector<std::pair<int, float>> slots;  // slot index (0..13) -> value
  std::vector<std::pair<int, float>> values; // parameter -> value
};

inline const std::vector<FactoryPreset>& factoryPresets()
{
  // slot indices of the ADSR engines
  constexpr int A = 0, D = 1, S = 2, R = 3;
  static const std::vector<FactoryPreset> presets = {
    {"Init", 0, {}, {}},
    // --- hats ----------------------------------------------------------------
    {"808 Closed", 6, {}, {}},
    {"808 Open", 6, {{D, 0.55f}, {R, 0.25f}, {4, 0.62f}}, {}},
    {"909 Closed", 7, {{D, 0.06f}}, {}},
    {"909 Open", 7, {{D, 0.5f}, {R, 0.3f}, {5, 0.3f}}, {}},
    {"606 Tick", 4, {{D, 0.035f}, {4, 0.45f}}, {}},
    {"707 Hat", 5, {}, {}},
    {"MI Hat Bright", 0, {{4, 0.82f}, {5, 0.12f}}, {}},
    {"Plaits Hat", 2, {}, {}},
    {"Plaits Hat Long", 2, {{2, 0.85f}, {1, 0.7f}}, {}},
    {"Phys Hat", 8, {}, {}},
    {"Modo Closed", 25, {}, {}},
    {"Modo Open", 25, {{4, 0.8f}, {D, 0.9f}, {R, 0.45f}}, {}},
    {"Modo Pedal Chick", 25, {{4, 0.f}, {D, 0.025f}, {5, 0.85f}}, {}},
    {"SH4d Bright", 9, {{4, 0.7f}}, {}},
    {"EFM Hat", 10, {}, {}},
    {"EFM Cymbal", 11, {}, {}},
    {"GND Air", 12, {{0, 0.35f}, {1, 0.05f}}, {}},
    {"Noise Hat", 1, {}, {}},
    {"Lorenz Chaos", 3, {{1, 0.8f}, {2, 0.9f}}, {}},
    // velocity: soft hits are shorter and darker (MDM1 vel sliders)
    {"Velocity Hat", 6, {{D, 0.22f}}, {{velParam(D), 0.6f}, {velParam(4), 0.35f}}},
    // mod wheel opens the hat (decay and release)
    {"Wheel Opens", 7, {{D, 0.05f}}, {{wheelParam(D), 0.55f}, {wheelParam(R), 0.45f}}},
    // filter envelope from above: a "tss" that closes
    {"Filter Sweep Hat", 6, {{D, 0.3f}, {kSlotLpf, 2500.f}, {kSlotRes, 0.35f}, {kSlotFenv, 0.4f}, {kSlotFdec, 0.15f}},
     {}},
    // --- rides ---------------------------------------------------------------
    {"Acoustic Ride", 13, {}, {}},
    {"808 Ride", 14, {}, {}},
    {"909 Ride", 15, {}, {}},
    {"707 Ride", 16, {}, {}},
    {"FM Ride", 17, {}, {}},
    {"Plaits Ride", 18, {}, {}},
    {"Modo Ride", 26, {}, {}},
    {"Modo Ride Bell", 26, {{2, 0.85f}, {1, 0.9f}}, {}},
    // --- cymbal ----------------------------------------------------------------
    {"Braids Cymbal", 19, {}, {}},
    {"Braids Crushed", 19, {{3, 0.25f}, {6, 6.f}, {7, 3.f}, {8, 0.4f}}, {}},
    // --- crashes ---------------------------------------------------------------
    {"Acoustic Crash", 20, {}, {}},
    {"808 Crash", 21, {}, {}},
    {"909 Crash", 22, {}, {}},
    {"FM Crash", 23, {}, {}},
    {"Modo Crash", 27, {}, {}},
    {"Reverse Crash", 20, {{1, 1.6f}, {0, 2.5f}}, {}},
    {"Build-Up Riser", 24, {{0, 4.f}}, {}},
    // --- the Evolver distortion stage ---------------------------------------------
    {"Dirty Hat", 7, {{D, 0.12f}}, {{distortion, 55.f}, {output, 6.2f}}},
    {"Gated Crash", 22, {{0, 6.f}}, {{distortion, 80.f}, {output, 5.5f}}},
    {"Spread Hats", 6, {{D, 0.1f}}, {{spread, 70.f}}},
  };
  return presets;
}

// every parameter of a factory sound
inline std::vector<float> factoryValues(const FactoryPreset& fp)
{
  const auto& defs = paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = defs[i].def;
  v[engine] = float(fp.engine);
  for (int s = 0; s < kNumSlots; ++s)
  {
    const SlotSpec* spec = slotSpec(fp.engine, s);
    const double d = spec ? spec->def : 0.;
    v[size_t(slotParam(s))] = float(s < kNumEngineSlots ? (spec ? spec->pos(d) : 0.) : d);
  }
  v[hpf] = float(engineSpec(fp.engine).hpfDef);
  for (auto [s, val] : fp.slots)
    if (const SlotSpec* spec = slotSpec(fp.engine, s))
      v[size_t(slotParam(s))] = s < kNumEngineSlots ? float(spec->pos(double(val))) : val;
  for (auto [id, val] : fp.values) v[size_t(id)] = val;
  return v;
}

} // namespace hht
