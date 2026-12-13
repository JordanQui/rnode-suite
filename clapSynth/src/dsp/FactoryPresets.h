// Factory sounds (read only, listed before the user presets). Each one is an
// engine at its MDM1 defaults, then slot values (in the units of the slot)
// and other parameters. Shared by the plug-in and the offline renderer.
#pragma once

#include <utility>
#include <vector>

#include "Catalog.h"
#include "Params.h"

namespace clp
{

struct FactoryPreset
{
  const char* name;
  int engine;
  std::vector<std::pair<int, float>> slots;  // slot index (0..9) -> value
  std::vector<std::pair<int, float>> values; // parameter -> value
};

inline const std::vector<FactoryPreset>& factoryPresets()
{
  // burst engines: 0 Decay, 1 Hands, 2 Spread, then the engine's own slots
  static const std::vector<FactoryPreset> presets = {
    {"Init", kBurst, {}, {}},
    // --- Burst Clap: 3 Curve, 4 Jitter, 5 Burst Decay, 6 Tone, 7 Color, 8 Width
    {"Tight Clap", kBurst, {{0, 0.09f}, {1, 3.f}, {2, 0.007f}, {5, 0.004f}, {6, 0.55f}},
     {{bodyPitch, 420.f}, {bodyLength, 0.008f}}},
    {"Crowd Clap", kBurst, {{0, 0.35f}, {1, 8.f}, {2, 0.013f}, {4, 1.f}, {5, 0.012f}, {7, 0.9f}, {8, 0.65f}}, {{spread, 25.f}, {bodyLevel1, 25.f}, {bodyLevel2, 18.f}}},
    {"Flam Clap", kBurst, {{0, 0.16f}, {1, 2.f}, {2, 0.032f}, {5, 0.012f}}, {}},
    {"Rush Clap", kBurst, {{0, 0.25f}, {1, 8.f}, {2, 0.022f}, {3, -0.6f}, {5, 0.01f}, {6, 0.6f}}, {}},
    {"Nasal Clap", kBurst, {{0, 0.15f}, {6, 0.35f}, {7, 0.15f}, {8, 0.1f}}, {}},
    {"Finger Snap", kBurst, {{0, 0.05f}, {1, 1.f}, {5, 0.003f}, {6, 0.62f}, {7, 0.f}, {8, 0.18f}},
     {{bodyPitch, 1100.f}, {bodyHarm2, 2.f}, {bodyLength, 0.018f}, {bodyBend, 10.f}}},
    // soft hits: fewer hands, shorter and darker (MDM1 vel sliders)
    {"Velocity Clap", kBurst, {{0, 0.28f}, {1, 6.f}}, {{velParam(0), 0.4f}, {velParam(1), 0.7f}, {velParam(6), 0.35f}}},
    // the mod wheel lengthens the tail and opens the band
    {"Wheel Room", kBurst, {{0, 0.1f}}, {{wheelParam(0), 0.55f}, {wheelParam(8), 0.35f}}},
    // --- Dly Clap: 3 Time, 4 Rate, 5 Depth, 6 Shape, 7 Feedback, 8 Tone, 9 Mix
    {"Comb Clap", kDelay, {}, {}},
    {"Metal Comb", kDelay, {{3, 0.0011f}, {4, 340.f}, {5, 0.25f}, {7, 0.65f}}, {}},
    {"Flanged Clap", kDelay, {{0, 0.4f}, {3, 0.002f}, {4, 1.5f}, {5, 0.8f}, {6, 0.25f}, {7, 0.55f}}, {}},
    {"Echo Hands", kDelay, {{0, 0.12f}, {1, 2.f}, {3, 0.045f}, {5, 0.05f}, {7, 0.6f}, {9, 0.55f}}, {}},
    // --- LFO Clap: 1 Rate, 2 Ratio, 3 Length, 4 Skew, 5 Sharp, 6 Tone, 7 Swirl, 8 Res
    {"LFO Clap", kLfo, {}, {}},
    {"Zip Clap", kLfo, {{0, 0.15f}, {1, 45.f}, {2, 4.f}, {3, 0.12f}, {5, 0.4f}, {7, 0.8f}, {8, 0.55f}}, {}},
    {"Bouncing Clap", kLfo, {{0, 0.1f}, {1, 160.f}, {2, 0.25f}, {3, 0.2f}, {5, 0.7f}}, {}},
    // --- Ring Clap: 3 Ring, 4 Band, 5 Scatter, 6 Shape, 7 Drop
    {"Ring Clap", kRing, {}, {{bodyPitch, 350.f}, {bodyHarm2, 2.f}}},
    {"Tuned Clap", kRing, {{3, 1.f}, {4, 0.12f}, {5, 0.f}, {7, 0.f}},
     {{voiceMode, 1.f}, {bodyPitch, 350.f}, {bodyHarm2, 2.f}, {bodyBend, 0.f}}},
    {"Falling Clap", kRing, {{0, 0.5f}, {3, 0.9f}, {4, 0.25f}, {6, 0.5f}, {7, 1.f}}, {{bodyPitch, 350.f}, {bodyHarm2, 2.f}, {bodyBend, 50.f}}},
    // --- Grain Clap: 3 Density, 4 Grain, 5 Pitch, 6 Range, 7 Air
    {"Grain Clap", kGrain, {}, {}},
    {"Glass Hands", kGrain, {{0, 0.5f}, {3, 900.f}, {4, 0.018f}, {5, 4200.f}, {7, 0.05f}}, {}},
    {"Gravel", kGrain, {{0, 0.3f}, {1, 6.f}, {3, 500.f}, {4, 0.0015f}, {5, 1100.f}, {6, 1.f}}, {}},
    // --- Spring Clap: 3 Dispersion, 4 Ring, 5 Wobble, 6 Rate, 7 Shape, 8 Tone, 9 Mix
    {"Spring Clap", kSpring, {}, {}},
    {"Boing Clap", kSpring, {{1, 1.f}, {3, 0.006f}, {4, 0.6f}, {5, 0.5f}, {6, 5.f}, {9, 0.9f}}, {}},
    {"Zap Clap", kSpring, {{0, 0.08f}, {3, 0.0005f}, {4, 0.05f}, {5, 0.7f}, {6, 60.f}, {8, 0.7f}, {9, 1.f}}, {}},
    // --- Vox Clap: 3 Vowel, 4 Move, 5 Size, 6 Res, 7 Wobble, 8 Rate
    {"Vox Clap", kVox, {}, {}},
    {"Wah Wah Hands", kVox, {{0, 0.6f}, {3, 1.f}, {4, -0.8f}, {6, 0.75f}, {7, 0.8f}, {8, 6.f}}, {}},
    {"Giant Mouth", kVox, {{0, 0.4f}, {2, 0.018f}, {4, 0.9f}, {5, -0.8f}, {6, 0.7f}}, {}},
    // --- Crush Clap: 3 Sample Rate, 4 Bits, 5 Depth, 6 Rate, 7 Shape, 8 Tone
    {"Crush Clap", kCrush, {}, {}},
    {"8-Bit Clap", kCrush, {{3, 14000.f}, {4, 8.f}, {5, 0.f}}, {}},
    {"Broken Sampler", kCrush, {{0, 0.35f}, {3, 3500.f}, {4, 3.f}, {5, 0.6f}, {6, 18.f}, {7, 1.f}}, {}},
    // --- Rimshot: 1 Tone, 2 Drive, 3 Bend, 4 Metal, 5 Body, 6 Snap, 7 Stick
    {"Rimshot", kRimshot, {}, {}},
    {"Dry Rim", kRimshot, {{0, 0.03f}, {1, 0.8f}, {4, 0.f}, {5, 0.f}, {6, 0.f}}, {}},
    {"Claves", kRimshot, {{0, 0.12f}, {1, 0.2f}, {2, 0.f}, {3, 0.f}, {4, 0.f}, {5, 0.f}, {6, 0.f}, {7, 0.3f}}, {{tune, 12.f}}},
    {"Iron Hoop", kRimshot, {{0, 0.25f}, {4, 1.f}, {5, 0.6f}}, {}},
    // --- Modo Rim: 1 Cross, 2 Rim, 3 Body, 4 Wires, 5 Stick
    {"Modo Rim", kModoRim, {}, {}},
    {"Cross Stick", kModoRim, {{0, 0.07f}, {1, 0.f}, {2, 0.35f}, {3, 0.3f}, {4, 0.f}, {5, 0.7f}}, {}},
    {"Full Rimshot", kModoRim, {{0, 0.3f}, {1, 1.f}, {3, 0.8f}, {4, 0.8f}}, {}},
    // --- chaos -------------------------------------------------------------------
    {"Henon Agogo", kHenon, {}, {}},
    {"Henon Clave", kHenon, {{0, 0.08f}, {1, 1.f}, {2, 1.f}, {3, 0.8f}}, {{output, 10.f}}},
    {"Logistic", kLogistic, {}, {}},
    {"Laser Map", kLogistic, {{0, 0.2f}, {1, 0.2f}, {2, 1.f}, {3, 16.f}, {4, 0.05f}}, {}},
    // --- metal (Mutable) -----------------------------------------------------------
    {"Plaits Cowbell", kPlaitsModal, {}, {}},
    {"Plaits Block", kPlaitsModal, {{0, 0.25f}, {1, 0.35f}, {2, 0.2f}, {3, 0.05f}}, {}},
    {"Braids Bell", kBraidsBell, {}, {}},
    {"Braids Broken Bell", kBraidsBell, {{0, 0.55f}, {1, 0.9f}, {3, 5.f}, {4, 3.f}, {5, 0.4f}}, {}},
    // --- strip, distortion -----------------------------------------------------------
    {"Dirty Clap", kBurst, {{0, 0.14f}}, {{distortion, 45.f}, {output, 6.f}}},
    {"Gated Crowd", kBurst, {{0, 0.8f}, {1, 8.f}, {2, 0.012f}, {4, 0.8f}, {7, 0.8f}}, {{distortion, 75.f}, {output, 5.5f}}},
    {"Wide Haas Clap", kBurst, {{0, 0.22f}, {7, 0.6f}}, {{haasMix, 60.f}, {haasDelay, 0.012f}, {output, 5.8f}}},
    // --- the sines of the hands ------------------------------------------------------
    {"Noise Only Clap", kBurst, {}, {{bodyLevel1, 0.f}, {bodyLevel2, 0.f}}},
    {"Deep Palms", kBurst, {{0, 0.16f}, {2, 0.014f}, {6, 0.35f}},
     {{bodyPitch, 130.f}, {bodyLevel1, 85.f}, {bodyHarm2, 2.f}, {bodyLevel2, 45.f}, {bodyLength, 0.022f}, {bodyBend, 35.f}}},
    {"Wood Hands", kBurst, {{0, 0.07f}, {1, 3.f}, {2, 0.013f}, {5, 0.003f}},
     {{bodyPitch, 290.f}, {bodyHarm1, 3.f}, {bodyLevel1, 75.f}, {bodyHarm2, 8.f}, {bodyLevel2, 40.f}, {bodyLength, 0.016f}, {bodyBend, 5.f}}},
    {"Harmonic Ladder", kBurst, {{0, 0.12f}, {1, 8.f}, {2, 0.02f}, {4, 0.1f}, {5, 0.004f}},
     {{bodyPitch, 220.f}, {bodyHarm1, 2.f}, {bodyLevel1, 80.f}, {bodyHarm2, 3.f}, {bodyLevel2, 50.f}, {bodyLength, 0.025f}, {bodyBend, 0.f}, {bodyClimb, 1.f}}},
    {"FM Slap", kBurst, {{0, 0.1f}, {1, 3.f}, {2, 0.012f}},
     {{bodyPitch, 180.f}, {bodyLevel1, 90.f}, {bodyHarm2, 7.f}, {bodyLevel2, 0.f}, {bodyLength, 0.02f}, {bodyBend, 25.f}, {bodyFm, 60.f}}},
    {"Laser Hands", kSpring, {{0, 0.1f}, {1, 4.f}, {2, 0.022f}},
     {{bodyPitch, 400.f}, {bodyLevel1, 70.f}, {bodyHarm2, 5.f}, {bodyLevel2, 35.f}, {bodyLength, 0.03f}, {bodyBend, 100.f}, {bodyClimb, -1.f}}},
    {"Bit Choir", kCrush, {{0, 0.2f}, {1, 6.f}, {2, 0.018f}, {3, 6000.f}, {4, 4.f}},
     {{bodyPitch, 262.f}, {bodyHarm1, 2.f}, {bodyLevel1, 70.f}, {bodyHarm2, 3.f}, {bodyLevel2, 55.f}, {bodyLength, 0.028f}, {bodyBend, 0.f}, {bodyClimb, 2.f}}},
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
    v[size_t(slotParam(s))] = float(spec ? spec->pos(spec->def) : 0.);
  }
  for (auto [s, val] : fp.slots)
    if (const SlotSpec* spec = slotSpec(fp.engine, s)) v[size_t(slotParam(s))] = float(spec->pos(double(val)));
  for (auto [id, val] : fp.values) v[size_t(id)] = val;
  return v;
}

} // namespace clp
