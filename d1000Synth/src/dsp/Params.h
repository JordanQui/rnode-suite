// D-1K parameters: the four voices of the D-1000 played as MIDI pads, the mix
// preamp, the inside of the box. JUCE-independent (offline renderer).
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace d1k
{

// X-macro: ID, display name, min, max, default, step, format
#define D1K_DRUM_PARAMS(X, p, P, tune, decay, sweep, sweepTime, punch, level, note)            \
  X(p##Tune, P " Tune", 0, 10, tune, 0.001f, kTune)                                              \
  X(p##Decay, P " Decay", 0, 10, decay, 0.01f, kDecay)                                           \
  X(p##Sweep, P " Sweep", 0, 10, sweep, 0.01f, kSweep)                                           \
  X(p##SweepTime, P " Sweep Time", 0, 10, sweepTime, 0.01f, kSweepTime)                          \
  X(p##Punch, P " Punch", 0, 10, punch, 0.01f, kPunch)                                           \
  X(p##Level, P " Level", 0, 10, level, 0.01f, kFader)                                           \
  X(p##Note, P " Note", 0, 127, note, 1, kNote)

#define D1K_PARAMS(X)                                                                         \
  D1K_DRUM_PARAMS(X, d1, "Drum 1", 2.07f, 5.9f, 3.f, 3.5f, 7.f, 7.f, 36)                      \
  D1K_DRUM_PARAMS(X, d2, "Drum 2", 4.06f, 5.3f, 2.f, 4.f, 5.f, 6.f, 45)                       \
  D1K_DRUM_PARAMS(X, sn, "Snare", 5.1f, 3.7f, 1.5f, 3.f, 3.f, 6.5f, 38)                       \
  X(snSnap, "Snare Snap", 0, 10, 5, 0.01f, kFader)                                            \
  X(cyAttack, "Cymbal Attack", 0, 10, 1, 0.01f, kAttack)                                      \
  X(cyDecay, "Cymbal Decay", 0, 10, 4.5f, 0.01f, kCymDecay)                                   \
  X(cyTone, "Cymbal Tone", 0, 10, 6, 0.01f, kTone)                                            \
  X(cyLevel, "Cymbal Level", 0, 10, 5.5f, 0.01f, kFader)                                      \
  X(cyNote, "Cymbal Note", 0, 127, 42, 1, kNote)                                              \
  /* --- mix output: the tube preamp ---------------------------------------- */            \
  X(drive, "Preamp Drive", 0, 10, 5, 0.01f, kDrive)                                           \
  X(output, "Output", 0, 10, 7, 0.01f, kFader)                                                \
  X(distortion, "Distortion", 0, 99, 0, 1, kDist)                                             \
  /* --- inside ------------------------------------------------------------- */             \
  X(velSens, "Vel Sens", 0, 100, 70, 0.1f, kPercent)                                          \
  X(hum, "Hum", 0, 100, 15, 0.1f, kPercent)                                                   \
  X(mains, "Mains", 0, 1, 0, 1, kMains)                                                       \
  X(oversampling, "Oversampling", 0, 2, 1, 1, kOversampling)

enum ParamId : int
{
#define D1K_ENUM(id, name, mn, mx, df, st, fmt) id,
  D1K_PARAMS(D1K_ENUM)
#undef D1K_ENUM
  kNumParams
};

enum Format
{
  kFader, kTune, kDecay, kSweep, kSweepTime, kPunch, kNote, kAttack, kCymDecay, kTone, kDrive, kDist, kPercent,
  kMains, kOversampling
};

// the three ringing voices share a parameter layout: offset from d1Tune
constexpr int kDrumStride = d2Tune - d1Tune;
enum DrumSlot { kSlotTune = 0, kSlotDecay, kSlotSweep, kSlotSweepTime, kSlotPunch, kSlotLevel, kSlotNote };
constexpr int drumParam(int voice, int slot) { return d1Tune + voice * kDrumStride + slot; }
static_assert(snTune == d1Tune + 2 * kDrumStride, "drum parameter layout");

constexpr int kNumVoices = 4; // DRUM 1, DRUM 2, SNARE, CYMBAL
inline const char* voiceName(int v)
{
  static const char* n[] = {"DRUM 1", "DRUM 2", "SNARE", "CYMBAL"};
  return n[std::clamp(v, 0, 3)];
}
constexpr int noteParam(int v) { return v < 3 ? drumParam(v, kSlotNote) : cyNote; }
constexpr int levelParam(int v) { return v < 3 ? drumParam(v, kSlotLevel) : cyLevel; }

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def, step;
  Format format;
  bool isChoice() const { return format == kMains || format == kOversampling; }
};

const std::vector<ParamDef>& paramDefs();
std::vector<std::string> choiceLabels(const ParamDef& d);
std::string valueToText(const ParamDef& d, float value);
float textToValue(const ParamDef& d, const std::string& text);
std::string noteName(int note);

// ---------------------------------------------------------------------------
// Panel scales: knob (0..10) -> physical quantity
inline float k01(float v) { return std::clamp(v, 0.f, 10.f) / 10.f; }
// TUNE: the CV range of the hardware, below 20 Hz to above 2 kHz
inline float tuneHz(float v) { return 20.f * std::pow(100.f, k01(v)); }
inline float hzToTune(float hz) { return 10.f * std::log(std::max(hz, 1.f) / 20.f) / std::log(100.f); }
// DECAY: 60 dB ring time (small signal, at the knob's pitch) 40 ms .. 4 s
inline float decayT60(float v) { return 0.04f * std::pow(100.f, k01(v)); }
// SWEEP: tune CV patched from a decaying envelope, up to 4 octaves above
inline float sweepOct(float v) { return 4.f * std::pow(k01(v), 1.5f); }
inline float sweepTau(float v) { return 0.005f * std::pow(100.f, k01(v)); }
// PUNCH: trigger coupling capacitor -> base pulse time constant 0.1 .. 5 ms
inline float punchTau(float v) { return 0.0001f * std::pow(50.f, k01(v)); }
// CYMBAL
inline float cymAttack(float v) { return 0.0001f * std::pow(1500.f, k01(v)); }
inline float cymDecay(float v) { return 0.03f * std::pow(100.f, k01(v)); }
inline float cymToneHz(float v) { return 200.f * std::pow(30.f, k01(v)); }
// levels: audio taper pots
inline float levelGain(float v) { const float x = k01(v); return x * x; }
// preamp input trimmer: x0.1 .. x4 (x1 at 5)
inline float driveGain(float v) { return 0.1f * std::pow(40.f, k01(v)) / (0.1f * std::sqrt(40.f)) * 1.f; }

} // namespace d1k
