// MasterFX parameters (JUCE independent, shared by the plug-in, the editor and
// the offline tools). Values are stored in native units (dB, Hz, steps).
//
// Signal flow (see Engine.h):
//   INPUT (trim, transistor drive, HPF) -> EQ -> BUS COMPRESSOR / LIMITER
//   -> HARMONICS (Modular Channel 8755 model) -> OUTPUT (level, ceiling)
#pragma once

#include <string>
#include <vector>

namespace mfx
{

enum Fmt
{
  kDb,     // signed dB, 1 decimal
  kDbFs,   // dBFS
  kHz,     // frequency, Hz / kHz
  kHpf,    // frequency, lowest value = OFF
  kQ,      // filter Q
  kPct,    // 0..100 %
  kDial,   // 0..10 hardware dial
  kChoice, // label from ParamDef::choices
  kOnOff   // switch
};

// X(id, name, min, max, default, format, stepped, skewCentre)
// skewCentre: value at the middle of the knob travel (0 = linear)
#define MFX_PARAMS(X)                                                    \
  /* input: line receiver, class A transistor drive, 18 dB/oct HPF */   \
  X(inTrim, "Input Trim", -12, 12, 0, kDb, false, 0)                    \
  X(drive, "Drive", 0, 36, 0, kDb, false, 0)                            \
  X(hpf, "HPF", 10, 350, 10, kHpf, false, 60)                           \
  /* equaliser (4 bands, E / G response) */                             \
  X(eqIn, "EQ In", 0, 1, 1, kOnOff, true, 0)                            \
  X(eqType, "EQ Type", 0, 1, 0, kChoice, true, 0)                       \
  X(hfGain, "HF Gain", -15, 15, 0, kDb, false, 0)                       \
  X(hfFreq, "HF Freq", 1500, 16000, 8000, kHz, false, 5000)             \
  X(hfBell, "HF Bell", 0, 1, 0, kOnOff, true, 0)                        \
  X(hmfGain, "HMF Gain", -15, 15, 0, kDb, false, 0)                     \
  X(hmfFreq, "HMF Freq", 600, 7000, 3000, kHz, false, 2000)             \
  X(hmfQ, "HMF Q", 0.5, 2.5, 1, kQ, false, 0)                           \
  X(lmfGain, "LMF Gain", -15, 15, 0, kDb, false, 0)                     \
  X(lmfFreq, "LMF Freq", 200, 2500, 600, kHz, false, 700)               \
  X(lmfQ, "LMF Q", 0.5, 2.5, 1, kQ, false, 0)                           \
  X(lfGain, "LF Gain", -15, 15, 0, kDb, false, 0)                       \
  X(lfFreq, "LF Freq", 30, 450, 100, kHz, false, 110)                   \
  X(lfBell, "LF Bell", 0, 1, 0, kOnOff, true, 0)                        \
  /* bus compressor (82E26 / 82E27 cards) */                            \
  X(compIn, "Comp In", 0, 1, 1, kOnOff, true, 0)                        \
  X(threshold, "Threshold", -20, 20, 0, kDb, false, 0)                  \
  X(ratio, "Ratio", 0, 3, 1, kChoice, true, 0)                          \
  X(attack, "Attack", 0, 5, 5, kChoice, true, 0)                        \
  X(release, "Release", 0, 4, 4, kChoice, true, 0)                      \
  X(makeup, "Make-Up", 0, 20, 0, kDb, false, 0)                         \
  X(scHpf, "SC HPF", 0, 6, 0, kChoice, true, 0)                         \
  X(mix, "Comp Mix", 0, 100, 100, kPct, false, 0)                       \
  /* harmonics: Overstayer Modular Channel 8755 saturation block */     \
  X(hxIn, "Harmonics In", 0, 1, 1, kOnOff, true, 0)                     \
  X(hxDrive, "Harmonics Drive", 0, 10, 5, kDial, false, 0)              \
  X(hxCurve, "Curve", 0, 1, 1, kOnOff, true, 0)                         \
  X(hxMas, "MAS", 0, 2, 1, kChoice, true, 0)                            \
  X(hxSat, "SAT", 0, 1, 0, kOnOff, true, 0)                             \
  X(hxHex, "HEX", 0, 1, 0, kOnOff, true, 0)                             \
  X(hxSatFeed, "SAT Feed", 0, 10, 10, kDial, false, 0)                  \
  X(hxDryFeed, "Dry Feed", 0, 10, 0, kDial, false, 0)                   \
  /* output: level, transistor output stage clipping at the ceiling */  \
  X(output, "Output", -24, 12, 0, kDb, false, 0)                        \
  X(ceiling, "Ceiling", -12, 0, -0.3, kDbFs, false, 0)                  \
  X(clip, "Clip", 0, 1, 1, kOnOff, true, 0)                             \
  /* analog engine */                                                   \
  X(oversampling, "Oversampling", 0, 2, 1, kChoice, true, 0)            \
  X(analog, "Analog Tolerance", 0, 1, 1, kOnOff, true, 0)               \
  X(noise, "Analog Noise", 0, 1, 0, kOnOff, true, 0)

enum ParamId : int
{
#define MFX_ENUM(id, ...) id,
  MFX_PARAMS(MFX_ENUM)
#undef MFX_ENUM
  kNumParams
};

enum Ratio { kRatio2, kRatio4, kRatio10, kRatioLimit };
enum Release { kRel01, kRel03, kRel06, kRel12, kRelAuto };
enum Mas { kMas2, kMasOff, kMas3 };
enum EqType { kEqE, kEqG };

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def;
  Fmt fmt;
  bool stepped;
  float skewCentre;
  std::vector<std::string> choices;
};

const std::vector<ParamDef>& paramDefs();
std::string valueToText(int paramId, float value);
float defaultValue(int paramId);

// value tables shared by the engine and the editor
constexpr int kNumAttacks = 6, kNumReleases = 5, kNumScHpf = 7;
float scHpfHz(int index); // 0 = off
inline bool hpfOff(float hz) { return hz < 15.5f; }
// hardware dials: 5 = unity for DRIVE, feeds 10 = unity (audio taper)
float hxDriveDb(float dial);
float feedGain(float dial);

} // namespace mfx
