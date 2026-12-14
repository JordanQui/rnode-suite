// The engine catalogue: the 28 hi-hat / ride / crash engines of the MDM1, then
// the Crucible (WMD curved plate model),
// (studio/modules/drums.scd, ~drumSynthCatalog), in the MDM1 menu order.
// Each engine declares its slots (label, range, travel law, default), its
// pitch reference (the value its fundamental takes at the reference key) and
// its envelope kind (for the editor).
//
// Differences with the MDM1 catalogue:
//  - 909 HH and 808 HH are not the MDM1's: additive models measured on the
//    machines (AdditiveHats.cpp),
//  - the pitch is always played by the keyboard + TUNE (the three engines
//    whose fundamental was a slider, Noise HH / 606 HH / GND, get a pitch
//    reference instead),
//  - the hat filter (HPF / Res / LPF / FEnv / FDec) is a fixed section,
//  - Plaits HH loses PlDec and LPG, Plaits Ride loses LPG: Plaits bypasses its
//    low pass gate for these already enveloped engines, the MDM1 renders are
//    identical to the sample whatever their value,
//  - no Sustain slot: the ADSR engines keep the MDM1 envelope with its
//    sustain fixed (0 = a hat dies after Dec; Plaits HH 1, its own decay
//    shapes it). Holding the sound is the job of AT > VCA (AT Depth / Hit).
#pragma once

#include <string>

namespace hht
{

enum Warp { kLin, kExp, kInt };
enum Unit { uTime, uHz, uPct, uNum, uRatio, uInt, uBits, uSemitones, uFoldHz };
enum PitchUnit { kPitchHz, kPitchMidi };
enum EnvKind { kEnvAdsr, kEnvAsr, kEnvSwell, kEnvRise };
enum Group { kGroupHats, kGroupRides, kGroupCymbal, kGroupCrashes, kGroupModo, kGroupCrucible, kGroupAdditive, kGroupHybridHats, kNumGroups };

struct SlotSpec
{
  const char* label; // short (knob)
  const char* name;  // long (display, tooltip title)
  double min, max, def;
  Warp warp;
  Unit unit;
  const char* tip;
  double value(double pos) const; // fader position 0..1 -> value
  double pos(double value) const; // value -> fader position
  std::string text(double value) const;
};

struct EngineSpec
{
  const char* name;    // menu label (MDM1)
  const char* synth;   // MDM1 SynthDef
  Group group;
  PitchUnit pitchUnit;
  double pitchRef;     // Hz or MIDI note at the reference key, TUNE 0
  double maxHold;      // a held key releases after this (MDM1 fallback), s
  EnvKind env;
  int nSlots;
  SlotSpec slots[9];
  double hpfDef;       // default of the hat filter HPF
  const char* hint;    // one line for the display
  // envelope slots for the editor graph (-1 = none): attack, decay, sustain,
  // release / swell, rise
  int eA, eD, eS, eR;
  // the MDM1 Sustain slot, not shown: its index in the model's slot layout
  // (the slots from there on move up one) and its fixed value
  int susAt = -1;
  double susValue = 0.;
};

// one-shot additive hats (AdditiveHats.cpp)
constexpr int k808Hat = 6, k909Hat = 7;
inline bool isOneShot(int engine) { return engine == k808Hat || engine == k909Hat; }
constexpr int kAdditiveRide = 29;
constexpr int kDustHat = kAdditiveRide + 1;
constexpr int kNumEngines = kDustHat + 1;
const EngineSpec& engineSpec(int index);
const char* groupName(int g);

// the fixed hat filter section (slots 9..13)
const SlotSpec& filterSpec(int i); // i = 0..4

// spec of any of the 14 slots for an engine (slots past nSlots: nullptr)
const SlotSpec* slotSpec(int engine, int slot);

constexpr int kRefNote = 60; // the key that plays every engine at its pitch reference

} // namespace hht
