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
  constexpr int D = 1, R = 2; // (no Sustain slot)
  static const std::vector<FactoryPreset> presets = {
    {"Init", 0, {}, {}},
    // --- hats ----------------------------------------------------------------
    {"808 Closed", k808Hat, {}, {}},
    {"808 Open", k808Hat, {{0, 0.57f}}, {}},
    {"909 Closed", k909Hat, {{0, 0.05f}}, {}},
    {"909 Open", k909Hat, {{0, 0.5f}}, {}},
    {"606 Tick", 4, {{D, 0.035f}, {3, 0.45f}}, {}},
    {"707 Hat", 5, {}, {}},
    {"MI Hat Bright", 0, {{3, 0.82f}, {4, 0.12f}}, {}},
    {"Plaits Hat", 2, {}, {}},
    {"Plaits Hat Long", 2, {{2, 0.85f}, {1, 0.7f}}, {}},
    {"Phys Hat", 8, {}, {}},
    {"Modo Closed", 25, {}, {}},
    {"Modo Open", 25, {{3, 0.8f}, {D, 0.9f}, {R, 0.45f}}, {}},
    {"Modo Pedal Chick", 25, {{3, 0.f}, {D, 0.025f}, {4, 0.85f}}, {}},
    {"SH4d Bright", 9, {{3, 0.7f}}, {}},
    {"EFM Hat", 10, {}, {}},
    {"EFM Cymbal", 11, {}, {}},
    {"GND Air", 12, {{0, 0.35f}, {1, 0.05f}}, {}},
    {"Noise Hat", 1, {}, {}},
    {"Lorenz Chaos", 3, {{1, 0.8f}, {2, 0.9f}}, {}},
    // velocity: soft hits are shorter and darker (MDM1 vel sliders)
    {"Velocity Hat", k808Hat, {{0, 0.2f}}, {{velParam(0), 0.35f}, {velParam(1), 0.2f}}},
    // mod wheel opens the hat
    {"Wheel Opens", k909Hat, {{0, 0.045f}}, {{wheelParam(0), 0.5f}}},
    // filter envelope from above: a "tss" that closes
    {"Filter Sweep Hat", k808Hat, {{0, 0.4f}, {kSlotLpf, 2500.f}, {kSlotRes, 0.35f}, {kSlotFenv, 0.4f}, {kSlotFdec, 0.15f}},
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
    {"Braids Crushed", 19, {{3, 0.25f}, {5, 6.f}, {6, 3.f}, {7, 0.4f}}, {}},
    // --- crashes ---------------------------------------------------------------
    {"Acoustic Crash", 20, {}, {}},
    {"808 Crash", 21, {}, {}},
    {"909 Crash", 22, {}, {}},
    {"FM Crash", 23, {}, {}},
    {"Modo Crash", 27, {}, {}},
    // --- Crucible (WMD curved plate model): 0 Size, 1 Decay, 2 Tone, 3 Excite,
    // 4 Deform, 5 Model, 6 Strike (edge .. bell), 7 Hand, 8 Choke time ------------
    {"Crucible Cymbal", 28, {}, {}},
    {"Crucible Ride", 28, {{0, 0.6f}, {1, 0.8f}, {2, 0.55f}, {3, 0.2f}, {4, 0.2f}, {6, 0.4f}}, {{voiceMode, 1.f}}},
    {"Crucible Ride Bell", 28, {{0, 0.6f}, {1, 0.8f}, {2, 0.6f}, {3, 0.15f}, {4, 0.1f}, {6, 1.f}}, {{voiceMode, 1.f}}},
    {"Crucible Crash", 28, {{0, 0.7f}, {1, 0.8f}, {2, 0.7f}, {3, 0.9f}, {4, 0.85f}, {6, 0.f}}, {{voiceMode, 1.f}}},
    {"Crucible Cracked", 28, {{1, 0.75f}, {3, 0.6f}, {4, 0.6f}, {5, 2.f}}, {{voiceMode, 1.f}}},
    // hats: the key is the pedal (HAND): tap = closed, hold = open
    {"Crucible Hat", 28, {{0, 0.15f}, {1, 0.45f}, {2, 0.85f}, {3, 0.35f}, {4, 0.2f}, {7, 1.f}, {8, 0.03f}},
     {{tune, 12.f}}},
    {"Crucible Hat Closed", 28, {{0, 0.15f}, {1, 0.25f}, {2, 0.8f}, {3, 0.3f}, {4, 0.1f}}, {{tune, 12.f}}},
    {"Crucible Plate Gong", 28, {{0, 0.9f}, {1, 0.85f}, {2, 0.4f}, {3, 0.55f}, {4, 0.5f}, {5, 3.f}, {6, 0.6f}},
     {{voiceMode, 1.f}, {tune, -12.f}}},
    {"Reverse Crash", 20, {{1, 1.6f}, {0, 2.5f}}, {}},
    {"Build-Up Riser", 24, {{0, 4.f}}, {}},
    // --- the Evolver distortion stage ---------------------------------------------
    {"Dirty Hat", k909Hat, {}, {{distortion, 55.f}, {output, 6.2f}}},
    {"Gated Crash", 22, {{0, 6.f}}, {{distortion, 80.f}, {output, 5.5f}}},
    {"Spread Hats", k808Hat, {{0, 0.09f}}, {{spread, 70.f}}},
    {"Istanbul Bow", kAdditiveRide, {}, {{voiceMode, 1.f}}},
    {"Istanbul Mallet Wash", kAdditiveRide, {{0, 0.22f}, {1, 0.7f}, {5, 9.f}}, {{voiceMode, 1.f}}},
    {"Istanbul Fold", kAdditiveRide, {{2, 1.65f}, {4, 7000.f}}, {{voiceMode, 1.f}}},
    {"Dust Hat", kDustHat, {}, {}},
    {"Eroded Open Hat", kDustHat, {{0, 0.18f}, {1, 0.26f}, {2, 0.95f}, {4, 0.92f},
                                  {5, 2700.f}, {6, 0.16f}, {7, 1.4f}, {8, 0.75f}}, {}},
    // (at the end: the program numbers of the others do not move)
    {"909 Hat", k909Hat, {}, {}}, // as measured
    {"808 Half Open", k808Hat, {{0, 0.2f}}, {}},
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
