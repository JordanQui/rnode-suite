// Melowtronc parameters (RNODE MLT-400): a Mellotron 400 and what it lacked.
//  - TAPES: the three tracks of the frame, the position of the head block,
//  - PANEL: the knobs of the M400 (volume, tone, pitch),
//  - MOTOR: capstan servo, wow, flutter; TAPE: start, end, direction, rewind,
//  - KEYS: pad contact, velocity (the M400 has none), uneven adjustment,
//  - ELECTRONICS: recording level, head gain, noise,
//  - EXPRESSION: aftertouch, wheel, slide, breath and foot pedal, one
//    destination each; note by note with an MPE controller,
//  - the Evolver's distortion, the output, tuning tables, oversampling.
// No "Analog" parameter: the machine is always the analog one.
// JUCE-independent so the offline tools can use it.
#pragma once

#include <string>
#include <vector>

namespace mlt
{

// X-macro: ID, display name, min, max, default, step, format
#define MLT_PARAMS(X)                                                        \
  /* --- the tape frame -------------------------------------------------- */ \
  X(tapeA, "Track A", 0, 12, 0, 1, kTape)                                    \
  X(tapeB, "Track B", 0, 12, 3, 1, kTape)                                    \
  X(tapeC, "Track C", 0, 12, 2, 1, kTape)                                    \
  X(track, "Head Position", 0, 2, 0, 0.001f, kTrack)                         \
  /* --- control panel of the M400 --------------------------------------- */ \
  X(volume, "Volume", 0, 10, 7, 0.01f, kDial)                                \
  X(tone, "Tone", 0, 10, 4, 0.01f, kDial)                                    \
  X(pitch, "Pitch", -15, 15, 0, 0.01f, kSpeedPct)                            \
  /* --- capstan ----------------------------------------------------------- */ \
  X(motor, "Motor Control", 0, 1, 1, 1, kMotor)                              \
  X(wow, "Wow", 0, 100, 35, 0.1f, kPercent)                                  \
  X(flutter, "Flutter", 0, 100, 35, 0.1f, kPercent)                          \
  X(speed, "Tape Speed", 0, 2, 1, 1, kSpeed)                                 \
  X(tune, "Transpose", -24, 24, 0, 0.01f, kSemis)                            \
  X(bendRange, "Bend Range", 0, 24, 2, 1, kSemisInt)                         \
  /* --- tapes --------------------------------------------------------------- */ \
  X(start, "Tape Start", 0, 100, 0, 0.1f, kPercent)                          \
  X(tapeEnd, "Tape End", 0, 1, 0, 1, kTapeEnd)                               \
  X(direction, "Direction", 0, 1, 0, 1, kDirection)                          \
  X(rewind, "Rewind", 0, 1, 1, 1, kRewind)                                   \
  X(range, "Keyboard", 0, 1, 1, 1, kRange)                                   \
  /* --- keys ------------------------------------------------------------------ */ \
  X(attack, "Attack", 0.002f, 4, 0.012f, 0, kTime)                           \
  X(release, "Release", 0.005f, 6, 0.035f, 0, kTime)                         \
  X(velAmp, "Vel > Level", 0, 100, 0, 0.1f, kPercent)                        \
  X(velPress, "Vel > Press", 0, 100, 0, 0.1f, kPercent)                      \
  X(wear, "Key Wear", 0, 100, 35, 0.1f, kPercent)                            \
  X(spread, "Spread", 0, 100, 0, 0.1f, kPercent)                             \
  /* --- tape recording, heads, amplifiers ----------------------------------- */ \
  X(recLevel, "Rec Level", -6, 24, 3, 0.1f, kDb)                             \
  X(headGain, "Head Gain", 0, 42, 12, 0.1f, kDb)                              \
  X(noise, "Noise", 0, 100, 25, 0.1f, kPercent)                              \
  /* --- expression --------------------------------------------------------------- */ \
  X(atDest, "AT Dest", 0, 8, 0, 1, kDest)                                    \
  X(atAmt, "AT Amount", -100, 100, 100, 0.1f, kPercentBi)                      \
  X(mwDest, "Wheel Dest", 0, 8, 6, 1, kDest)                                 \
  X(mwAmt, "Wheel Amount", -100, 100, 50, 0.1f, kPercentBi)                  \
  X(brDest, "Breath Dest", 0, 8, 1, 1, kDest)                                \
  X(brAmt, "Breath Amount", -100, 100, 100, 0.1f, kPercentBi)                \
  X(ftDest, "Foot Dest", 0, 8, 1, 1, kDest)                                  \
  X(ftAmt, "Foot Amount", -100, 100, 100, 0.1f, kPercentBi)                  \
  /* MPE: slide (CC74, Y axis), play mode, range of the bend of each note */ \
  X(slDest, "Slide Dest", 0, 8, 0, 1, kDest)                                 \
  X(slAmt, "Slide Amount", -100, 100, 100, 0.1f, kPercentBi)                 \
  X(playMode, "Play Mode", 0, 1, 1, 1, kPlayMode)                            \
  X(mpeBendRange, "MPE Bend Range", 1, 96, 48, 1, kSemisInt)                 \
  /* --- back end ------------------------------------------------------------------- */ \
  X(distortion, "Distortion", 0, 99, 0, 1, kDist)                            \
  X(output, "Output", 0, 10, 6.5f, 0.01f, kDial)                             \
  X(tuning, "Tuning", 0, 17, 0, 1, kTuning)                                  \
  X(tuningRoot, "Tuning Root", 0, 11, 0, 1, kKey)                            \
  X(oversampling, "Oversampling", 0, 2, 1, 1, kOversampling)

enum ParamId : int
{
#define MLT_ENUM(id, name, mn, mx, df, st, fmt) id,
  MLT_PARAMS(MLT_ENUM)
#undef MLT_ENUM
  kNumParams
};

enum Format
{
  kTape, kTrack, kDial, kSpeedPct, kMotor, kPercent, kPercentBi, kSpeed, kSemis, kSemisInt, kTapeEnd, kDirection,
  kRewind, kRange, kTime, kDb, kDest, kPlayMode, kDist, kTuning, kKey, kOversampling
};

constexpr int kNumTapes = 12;        // built-in tapes
constexpr int kUserTape = kNumTapes; // a folder of the user, one per track
const char* tapeName(int index);

enum Motor { kCmc10 = 0, kSms2 = 1 };

// destinations of the controllers
enum Dest { kDestOff, kDestVca, kDestPad, kDestPitch, kDestTrack, kDestTone, kDestWow, kDestFlutter, kDestHead };

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def, step;
  Format format;
  bool isChoice() const;
  bool isExp() const { return format == kTime; } // exponential travel
};

const std::vector<ParamDef>& paramDefs();
std::vector<std::string> choiceLabels(const ParamDef& d); // for selectors
std::string valueToText(const ParamDef& d, float value);
float textToValue(const ParamDef& d, const std::string& text);

// knob position (0..1) of a value, and back, following the travel law
float toPos(const ParamDef& d, float value);
float fromPos(const ParamDef& d, float pos);

} // namespace mlt
