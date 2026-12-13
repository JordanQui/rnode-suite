// emsSynth program parameters: the Synthi AKS front panel, its pin matrix and
// the MIDI additions. JUCE-independent (the offline renderer and the preset
// generator tools/make_presets.py read this file).
//
// Panel knobs use the Synthi's own dial units, 0..10 (pan 0 = left .. 10 =
// right, VR32 on the output board; filter 0 = low pass, 5 = flat, 10 = high
// pass, VR29). The engine converts dial positions with the control laws measured
// on the circuits (docs/02): the dials are the panel, not normalised values.
//
// Matrix: a pin per (row, column). Rows (sources) 1..13 as on the AKS; 14..16
// replace the reverb and the joystick (out of scope, user decision 2026-12-05)
// with MIDI sources (not EMS: docs/04):
//   14 KEY      note pitch + pitch bend, tuned per destination column (the
//               engine scales it so that one semitone is one semitone on
//               columns I, J, K and N, like a calibrated keyboard)
//   15 MOD WHL  0 .. +3 V
//   16 AFTERT   0 .. +3 V (channel pressure, or the highest poly pressure)
// The extended matrix adds (docs/05) 34 VELOCITY (0 .. +3 V, held from the
// note-on), 35 GATE (+3 V while a key is down), 36 BREATH (CC2) and 37 FOOT
// (CC4), 0 .. +3 V: macros from MIDI knobs.
// Columns (destinations) A..P without B (meter), G and M (reverb): 13 columns.
// Pin values: 0 empty, 1 white (2k7 5 %), 2 red (2k7 2 %, "precision").
//
// Controller mappings (not EMS): mod wheel, aftertouch, pitch bend and velocity
// each move up to two panel knobs by an amount in dial units (bend: both ways;
// velocity: sampled at note-on). Bend also moves row 14 by +- bendRange.
#pragma once

#include <array>
#include <string>

namespace ems
{

// X-macro: ID, display name, min, max, default
#define EMS_KNOBS(X)                                         \
  /* Oscillator 1 (sine / ramp) */                           \
  X(o1Freq, "Osc1 Frequency", 0, 10, 6)                      \
  X(o1Shape, "Osc1 Shape", 0, 10, 5)                         \
  X(o1Sine, "Osc1 Sine Level", 0, 10, 0)                     \
  X(o1Saw, "Osc1 Saw Level", 0, 10, 0)                       \
  /* Oscillator 2 (ramp-triangle / pulse) */                 \
  X(o2Freq, "Osc2 Frequency", 0, 10, 6)                      \
  X(o2Shape, "Osc2 Shape", 0, 10, 5)                         \
  X(o2Tri, "Osc2 Triangle Level", 0, 10, 0)                  \
  X(o2Sq, "Osc2 Square Level", 0, 10, 0)                     \
  /* Oscillator 3 (low frequency) */                         \
  X(o3Freq, "Osc3 Frequency", 0, 10, 5)                      \
  X(o3Shape, "Osc3 Shape", 0, 10, 5)                         \
  X(o3Tri, "Osc3 Triangle Level", 0, 10, 0)                  \
  X(o3Sq, "Osc3 Square Level", 0, 10, 0)                     \
  /* Noise */                                                \
  X(nzColour, "Noise Colour", 0, 10, 5)                      \
  X(nzLevel, "Noise Level", 0, 10, 0)                        \
  /* Input amplifiers (host audio input) */                  \
  X(in1Level, "Input1 Level", 0, 10, 0)                      \
  X(in2Level, "Input2 Level", 0, 10, 0)                      \
  /* Filter / oscillator */                                  \
  X(fFreq, "Filter Frequency", 0, 10, 5)                     \
  X(fResp, "Filter Response", 0, 10, 0)                      \
  X(fLevel, "Filter Level", 0, 10, 0)                        \
  /* Ring modulator */                                       \
  X(rmLevel, "Ring Mod Level", 0, 10, 0)                     \
  /* Envelope shaper */                                      \
  X(eAttack, "Env Attack", 0, 10, 0)                         \
  X(eOn, "Env On", 0, 10, 0)                                 \
  X(eDecay, "Env Decay", 0, 10, 3)                           \
  X(eOff, "Env Off", 0, 10, 10)                              \
  X(eTrap, "Env Trapezoid Level", 0, 10, 0)                  \
  X(eSignal, "Env Signal Level", 0, 10, 0)                   \
  /* Output channels */                                      \
  X(out1Level, "Out1 Level", 0, 10, 0)                       \
  X(out1Filter, "Out1 Filter", 0, 10, 5)                     \
  X(out1Pan, "Out1 Pan", 0, 10, 5)                           \
  X(out2Level, "Out2 Level", 0, 10, 0)                       \
  X(out2Filter, "Out2 Filter", 0, 10, 5)                     \
  X(out2Pan, "Out2 Pan", 0, 10, 5)                           \
  /* ---- extensions (docs/05): Synthi 100 complement */     \
  X(o4Freq, "Osc4 Frequency", 0, 10, 6)                      \
  X(o4Shape, "Osc4 Shape", 0, 10, 5)                         \
  X(o4Sine, "Osc4 Sine Level", 0, 10, 0)                     \
  X(o4Saw, "Osc4 Saw Level", 0, 10, 0)                       \
  X(o5Freq, "Osc5 Frequency", 0, 10, 6)                      \
  X(o5Shape, "Osc5 Shape", 0, 10, 5)                         \
  X(o5Tri, "Osc5 Triangle Level", 0, 10, 0)                  \
  X(o5Sq, "Osc5 Square Level", 0, 10, 0)                     \
  X(o6Freq, "Osc6 Frequency", 0, 10, 5)                      \
  X(o6Shape, "Osc6 Shape", 0, 10, 5)                         \
  X(o6Tri, "Osc6 Triangle Level", 0, 10, 0)                  \
  X(o6Sq, "Osc6 Square Level", 0, 10, 0)                     \
  X(n2Colour, "Noise2 Colour", 0, 10, 5)                     \
  X(n2Level, "Noise2 Level", 0, 10, 0)                       \
  X(f2Freq, "Filter2 Frequency", 0, 10, 5)                   \
  X(f2Resp, "Filter2 Response", 0, 10, 0)                    \
  X(f2Level, "Filter2 Level", 0, 10, 0)                      \
  X(hpFreq, "HP Filter Frequency", 0, 10, 3)                 \
  X(hpResp, "HP Filter Response", 0, 10, 0)                  \
  X(hpLevel, "HP Filter Level", 0, 10, 0)                    \
  X(e2Attack, "Env2 Attack", 0, 10, 0)                       \
  X(e2On, "Env2 On", 0, 10, 0)                               \
  X(e2Decay, "Env2 Decay", 0, 10, 3)                         \
  X(e2Off, "Env2 Off", 0, 10, 10)                            \
  X(e2Trap, "Env2 Trapezoid Level", 0, 10, 0)                \
  X(e2Signal, "Env2 Signal Level", 0, 10, 0)                 \
  X(e3Attack, "Env3 Attack", 0, 10, 0)                       \
  X(e3On, "Env3 On", 0, 10, 0)                               \
  X(e3Decay, "Env3 Decay", 0, 10, 3)                         \
  X(e3Off, "Env3 Off", 0, 10, 10)                            \
  X(e3Trap, "Env3 Trapezoid Level", 0, 10, 0)                \
  X(e3Signal, "Env3 Signal Level", 0, 10, 0)                 \
  X(rm2Level, "Ring Mod2 Level", 0, 10, 0)                   \
  X(sl1Rate, "Slew1 Time", 0, 10, 3)                         \
  X(sl2Rate, "Slew2 Time", 0, 10, 3)                         \
  /* ---- extensions: not EMS */                             \
  X(rndRate, "Random Rate", 0, 10, 0)                        \
  X(rndGlide, "Random Glide", 0, 10, 0)                      \
  X(rndLevel, "Random Level", 0, 10, 0)                      \
  X(cmbFreq, "Comb Frequency", 0, 10, 5)                     \
  X(cmbFb, "Comb Feedback", 0, 10, 5)                        \
  X(cmbDamp, "Comb Damping", 0, 10, 3)                       \
  X(cmbLevel, "Comb Level", 0, 10, 0)                        \
  X(fldFold, "Folder Gain", 0, 10, 3)                        \
  X(fldSym, "Folder Symmetry", 0, 10, 5)                     \
  X(fldLevel, "Folder Level", 0, 10, 0)                      \
  X(fxDrive, "FX Drive", 0, 10, 0)                           \
  X(fxBias, "FX Drive Bias", 0, 10, 5)

// Plugin parameters (not on the AKS panel)
#define EMS_GLOBALS(X)                                       \
  X(volume, "Volume", 0, 100, 70)  /* 0.5 dB / step, 70 = 0 dB, 0 = mute */ \
  X(bendRange, "Bend Range", 0, 24, 2)                       \
  X(keyOctave, "Key Octave", -3, 3, 0)                       \
  X(trigMode, "Trigger", 0, 2, 1)                            \
  X(profile, "Profile", 0, 2, 0)                             \
  X(seed, "Profile Seed", 0, 9999, 1)                        \
  X(quality, "Quality", 0, 2, 1)                             \
  X(env2Trig, "Env2 Trigger", 0, 2, 1)                       \
  X(env3Trig, "Env3 Trigger", 0, 2, 1)

// trigMode: 0 off (the envelope runs only from its own cycle / the matrix),
//           1 note-on fires the Attack button, the key held keeps it pressed,
//           2 note-on fires it, release ignored (one shot)
// profile:  0 Factory, 1 Vintage, 2 Experimental (component draws from seed)
// quality:  0 eco, 1 normal, 2 high (oversampling and model order)
// env2Trig / env3Trig: as trigMode, for envelopes 2 and 3 (docs/05)

enum Knob : int
{
#define EMS_ENUM(id, name, lo, hi, def) k_##id,
  EMS_KNOBS(EMS_ENUM)
#undef EMS_ENUM
  kNumKnobs
};

struct KnobInfo
{
  const char* id;
  const char* name;
  float lo, hi, def;
};

inline const std::array<KnobInfo, kNumKnobs>& knobInfo()
{
  static const std::array<KnobInfo, kNumKnobs> t{{
#define EMS_INFO(id, name, lo, hi, def) {#id, name, float(lo), float(hi), float(def)},
      EMS_KNOBS(EMS_INFO)
#undef EMS_INFO
  }};
  return t;
}

// ---------------------------------------------------------------- matrix
// AKS block: rows 1..16 x the 13 AKS columns (plugin parameters "pin03H").
// Extended matrix (docs/05): the same resistive network with the rows and
// columns of the added modules; pins outside the AKS block are program state
// (id "pinRRCC", row and column numbers from 1), not host parameters.
constexpr int kRows = 16;
constexpr int kCols = 13;
constexpr int kXRows = 37;
constexpr int kXCols = 43;
// AKS column letters kept by the plugin
constexpr const char* kColLetters = "ACDEFHIJKLNOP";
// module family of a row / column: 0 AKS, 1 Synthi 100 complement (AKS circuits),
// 2 Synthi 100 function without schematic, 3 not EMS, 4 MIDI
inline const char* rowName(int r)
{
  static const char* n[kXRows] = {
      "Output 1", "Output 2", "Osc 1", "Osc 2", "Osc 3 Square", "Osc 3 Triangle", "Noise", "Input 1", "Input 2",
      "Filter", "Trapezoid", "Env Signal", "Ring Mod", "KEY", "Mod Wheel", "Aftertouch",
      // extensions
      "Osc 4", "Osc 5", "Osc 6 Square", "Osc 6 Triangle", "Noise 2", "Filter 2", "HP Filter", "Trapezoid 2",
      "Env 2 Signal", "Trapezoid 3", "Env 3 Signal", "Ring Mod 2", "Slew 1", "Slew 2", "Random", "Comb",
      "Folder", "Velocity", "Gate", "Breath", "Foot"};
  return n[r];
}
inline int rowGroup(int r)
{
  static const int g[kXRows] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4,
                                1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4};
  return g[r];
}
inline const char* colName(int c)
{
  static const char* n[kXCols] = {
      "Output 1", "Output 2", "Env Input", "Ring In A", "Ring In B", "Filter In", "Osc 1 Freq", "Osc 2 Freq",
      "Osc 3 Freq", "Env Decay", "Filter Freq", "Out 1 Level", "Out 2 Level",
      // extensions: audio inputs
      "Filter 2 In", "HP In", "Env 2 Input", "Env 3 Input", "Ring 2 In A", "Ring 2 In B", "Slew 1 In",
      "Slew 2 In", "Comb In", "Folder In",
      // frequencies (KEY tracked)
      "Osc 4 Freq", "Osc 5 Freq", "Osc 6 Freq", "Filter 2 Freq", "HP Freq", "Comb Freq",
      // times
      "Env 2 Decay", "Env 3 Decay",
      // control of panel dials (1 V = 1 division)
      "Osc 1 Shape", "Osc 2 Shape", "Osc 3 Shape", "Osc 4 Shape", "Osc 5 Shape", "Filter Response",
      "Filter 2 Response", "HP Response", "Noise Colour", "Comb Feedback", "Folder Gain", "Random Rate"};
  return n[c];
}
inline int colGroup(int c)
{
  static const int g[kXCols] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                1, 2, 1, 1, 1, 1, 2, 2, 3, 3,
                                1, 1, 1, 1, 2, 3,
                                1, 1,
                                3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3};
  return g[c];
}
inline bool isAksPin(int row, int col) { return row < kRows && col < kCols; }
// parameter id of a pin: "pin03H" (AKS block: row 3, column H), "pin2114"
// (extended: row 21, column 14)
// prefix "amt": the amount of a knob pin (same numbering)
inline std::string pinId(int row, int col, const char* prefix = "pin")
{
  char b[8];
  b[0] = prefix[0]; b[1] = prefix[1]; b[2] = prefix[2];
  b[3] = char('0' + (row + 1) / 10);
  b[4] = char('0' + (row + 1) % 10);
  if (isAksPin(row, col))
  {
    b[5] = kColLetters[col];
    b[6] = 0;
  }
  else
  {
    b[5] = char('0' + (col + 1) / 10);
    b[6] = char('0' + (col + 1) % 10);
    b[7] = 0;
  }
  return b;
}
// inverse of pinId (false if the id is not a pin)
inline bool parsePinId(const std::string& id, int& row, int& col, const char* prefix = "pin")
{
  if (id.size() < 6 || id.size() > 7 || id.compare(0, 3, prefix) != 0) return false;
  auto dig = [](char ch) { return ch >= '0' && ch <= '9' ? ch - '0' : -100; };
  row = dig(id[3]) * 10 + dig(id[4]) - 1;
  if (id.size() == 6)
  {
    col = -1;
    for (int c = 0; c < kCols; ++c)
      if (kColLetters[c] == id[5]) col = c;
    return row >= 0 && row < kRows && col >= 0;
  }
  col = dig(id[5]) * 10 + dig(id[6]) - 1;
  return row >= 0 && row < kXRows && col >= 0 && col < kXCols && !isAksPin(row, col);
}
// Pin values: 0 empty, 1 white (2k7 5 %), 2 red (2k7 2 %), 3 knob pin (not
// EMS, docs/05): a buffer with a bipolar amount (-1 .. +1, "amtRRC" ids,
// program state) behind the same 2k7; the buffer does not load the row, so a
// knob pin's amount does not change the other routes of its source. On a
// frequency column fed by KEY, the amount scales the key tracking.
enum Pin : int { kPinNone = 0, kPinWhite = 1, kPinRed = 2, kPinKnob = 3 };
constexpr float kPinAmtDefault = 0.5f;

// ------------------------------------------------------- controller maps
// Sources and slots: id prefix, display name. Each slot has <prefix><n>Dest
// (0 = none, else 1 + Knob) and <prefix><n>Amt (dial units, -10..10).
constexpr int kCtlSlots = 2;
inline const char* ctlPrefix(int s)
{
  static const char* p[4] = {"mw", "at", "bd", "vel"};
  return p[s];
}
constexpr int kNumCtl = 4;

} // namespace ems
