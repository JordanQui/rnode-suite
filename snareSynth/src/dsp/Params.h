// SnareSynth parameters: one snare drum voice, played from MIDI like a track
// of the MDM1 drum machine (studio/modules/drums.scd). Groups:
//  - HEAD: the batter head (or the circuit standing for it) and its pitch bend,
//  - STICK: what hits it (hardness, contact click, rim),
//  - SNARES: the wires under the resonant head,
//  - back end: the Evolver's distortion + noise gate (evoPlugin), level,
//  - INSIDE: the drum itself (resonant head, muffling, shell) and the circuit,
//  - PLAY / PERFORMANCE: what the MDM1 adds on top of an engine (velocity
//    depths, mod wheel, aftertouch on the VCA, hit spread) plus keyboard bits.
// JUCE-independent so the offline renderer can use it.
#pragma once

#include <string>
#include <vector>

namespace snr
{

// X-macro: ID, display name, min, max, default, step, format
#define SNR_PARAMS(X)                                                         \
  /* --- HEAD ------------------------------------------------------------ */ \
  X(model, "Head Model", 0, 5, 3, 1, kModel)                                   \
  X(tune, "Tune", 0, 10, 5, 0.001f, kTune)                                     \
  X(decay, "Decay", 0, 10, 4.5f, 0.01f, kDecay)                                \
  X(color, "Color", 0, 10, 5, 0.01f, kFader)                                   \
  X(tension, "Tension", 0, 10, 5, 0.01f, kFader)                               \
  X(body, "Body", 0, 10, 7, 0.01f, kFader)                                     \
  X(bend, "Bend", 0, 10, 3, 0.01f, kBend)                                      \
  X(bendTime, "Bend Time", 0, 10, 4, 0.01f, kBendTime)                         \
  /* --- STICK ----------------------------------------------------------- */ \
  X(stick, "Stick", 0, 10, 6, 0.01f, kStick)                                   \
  X(snap, "Snap", 0, 10, 3.5f, 0.01f, kFader)                                  \
  X(rim, "Rim", 0, 10, 0, 0.01f, kFader)                                       \
  /* --- SNARES (wires) -------------------------------------------------- */ \
  X(wireModel, "Wire Model", 0, 2, 1, 1, kWireModel)                           \
  X(snappy, "Snappy", 0, 10, 6, 0.01f, kFader)                                 \
  X(wireDecay, "Wire Decay", 0, 10, 5, 0.01f, kWireDecay)                      \
  X(wireTone, "Wire Tone", 0, 10, 5.5f, 0.01f, kFader)                         \
  X(wireTension, "Wire Tension", 0, 10, 5, 0.01f, kFader)                      \
  /* --- back end: the Evolver's distortion + noise gate, level ---------- */ \
  X(distortion, "Distortion", 0, 99, 0, 1, kDist)                              \
  X(output, "Output", 0, 10, 7, 0.01f, kFader)                                 \
  /* --- INSIDE: the drum and the circuit -------------------------------- */ \
  X(resoHead, "Reso Head", 0, 100, 55, 0.1f, kResoHead)                        \
  X(muffle, "Muffle", 0, 100, 15, 0.1f, kPercent)                              \
  X(shell, "Shell", 0, 100, 30, 0.1f, kPercent)                                \
  X(drive, "Drive", 0, 100, 25, 0.1f, kPercent)                                \
  X(drift, "Drift", 0, 100, 35, 0.1f, kPercent)                                \
  /* --- PERFORMANCE: the MDM1 track ------------------------------------- */ \
  X(velLevel, "Vel > Level", 0, 100, 85, 0.1f, kPercent)                       \
  X(velStick, "Vel > Stick", -100, 100, 40, 0.1f, kBipolar)                    \
  X(velBend, "Vel > Bend", -100, 100, 50, 0.1f, kBipolar)                      \
  X(velSnappy, "Vel > Snappy", -100, 100, 0, 0.1f, kBipolar)                   \
  X(wheelDest, "Wheel Dest", 0, 7, 0, 1, kWheelDest)                           \
  X(wheelDepth, "Wheel Depth", -100, 100, 60, 0.1f, kBipolar)                  \
  X(touchDepth, "Touch > VCA", -100, 100, 0, 0.1f, kBipolar)                   \
  X(touchTime, "Touch Hit", 0, 100, 73, 0.1f, kTouchTime)                      \
  X(spread, "Hit Spread", 0, 100, 0, 0.1f, kPercent)                           \
  /* --- PLAY: keyboard -------------------------------------------------- */ \
  X(keyTrack, "Key Track", 0, 100, 100, 0.1f, kPercent)                        \
  X(envMode, "Note Off", 0, 1, 0, 1, kEnvMode)                                 \
  X(release, "Release", 0, 100, 60, 0.1f, kRelease)                            \
  X(flam, "Flam", 0, 100, 0, 0.1f, kFlam)                                      \
  X(bendRange, "Bend Range", 0, 24, 2, 1, kSemisInt)                           \
  X(oversampling, "Oversampling", 0, 2, 2, 1, kOversampling)                   \
  /* not MDM1: the analog character of evoPlugin (VCO jitter, OTA VCA, A/D \
     front end, output stage). Always 100, not a host parameter */  \
  X(analog, "Analog Character", 0, 100, 100, 0.1f, kAnalog)                    \
  /* the Haas of the MDM1 strip (appended: older indices do not move);  \
     defaults 15 ms / 700 Hz like kickSynth had */                        \
  X(haasMix, "Haas", 0, 100, 0, 0.1f, kPercent)                                \
  X(haasDelay, "Haas Delay", 0, 100, 73.41f, 0.01f, kHaasDelay)                \
  X(haasFreq, "Haas Freq", 0, 100, 47.1f, 0.01f, kHaasFreq)

enum ParamId : int
{
#define SNR_ENUM(id, name, mn, mx, df, st, fmt) id,
  SNR_PARAMS(SNR_ENUM)
#undef SNR_ENUM
  kNumParams
};

enum Format
{
  kFader, kTune, kDecay, kWireDecay, kBend, kBendTime, kStick, kModel, kWireModel, kDist, kResoHead, kPercent,
  kBipolar, kWheelDest, kTouchTime, kFlam, kEnvMode, kRelease, kSemisInt, kOversampling, kAnalog,
  kHaasDelay, kHaasFreq
};

enum HeadModel { kHead808 = 0, kHead909, kHeadMi, kHeadModal, kHeadFm, kHeadRing, kNumHeadModels };
enum WireModel { kWireNoise = 0, kWireWires, kWireSpring, kNumWireModels };
enum EnvMode { kEnvOneShot = 0, kEnvGate = 1 };
// mod wheel destinations (MDM1: a depth per parameter; here one destination)
enum WheelDest { kWdMuffle = 0, kWdColor, kWdSnappy, kWdDecay, kWdTune, kWdWireTone, kWdStick, kWdDrive, kNumWheelDest };
int wheelDestParam(int dest); // WheelDest -> ParamId

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def, step;
  Format format;
  bool isChoice() const;
};

const std::vector<ParamDef>& paramDefs();
std::vector<std::string> choiceLabels(const ParamDef& d); // for selectors
std::string valueToText(const ParamDef& d, float value);
float textToValue(const ParamDef& d, const std::string& text);

} // namespace snr
