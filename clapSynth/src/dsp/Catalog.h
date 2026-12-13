// The engine catalogue: the 14 engines of the MDM1 Clap track
// (studio/modules/drums.scd, ~drumSynthOptions[4] and ~drumSynthCatalog), in
// the MDM1 order (the engine index is the one the MDM1 snapshots store).
// Each engine declares its slots (label, range, travel law, default), its
// pitch reference (the value its fundamental takes at the reference key).
//
// Differences with the MDM1 catalogue:
//  - the reference key is C4 (60) for every tuned engine (the MDM1 plays
//    Ring Clap and Modo Rim there, the others at C1),
//  - the noise claps have no fundamental: like in the MDM1 every key plays
//    them the same, but TUNE and the pitch bend move their colour,
//  - Plaits Modal loses LPG: Plaits bypasses its low pass gate for this
//    already enveloped engine, the slider did nothing,
//  - Henon is trimmed by -23 dB (see trim).
#pragma once

#include <string>

namespace clp
{

enum Warp { kLin, kExp, kInt };
enum Unit { uTime, uHz, uPct, uNum, uRatio, uInt, uBits, uDepth };
enum PitchUnit { kPitchHz, kPitchMidi, kPitchNone };
enum Group { kGroupClaps, kGroupRims, kGroupChaos, kGroupMetal, kNumGroups };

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
  PitchUnit pitchUnit; // kPitchNone: noise clap, the key does not move it
  double pitchRef;     // Hz or MIDI note at the reference key, TUNE 0
  int nSlots;
  SlotSpec slots[10];
  const char* hint;    // one line for the display
  double trim = 1.;    // level of the engine in the plug-in / in the MDM1
};

constexpr int kNumEngines = 14;
enum EngineId
{
  kBurst, kRimshot, kHenon, kLogistic, kPlaitsModal, kDelay, kLfo, kRing, kGrain, kSpring, kBraidsBell, kModoRim, kVox,
  kCrush
};
const EngineSpec& engineSpec(int index);
// the engines made of hands: their hands also strike the two sines (Body.h)
inline bool hasHands(int engine) { return engineSpec(engine).group == kGroupClaps; }
const char* groupName(int g);
// the engines by family (the menu and its < > buttons): position -> index
int menuEngine(int position);
int menuPosition(int engine);

// spec of a slot for an engine (slots past nSlots: nullptr)
const SlotSpec* slotSpec(int engine, int slot);
std::string timeText(double seconds);
std::string hzText(double hz);

constexpr int kRefNote = 60;     // the key that plays every tuned engine at its pitch reference
constexpr double kMaxHold = 2.0; // MDM1 fallback: a held key releases after this, s

} // namespace clp
