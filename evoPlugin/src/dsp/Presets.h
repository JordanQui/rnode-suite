// Development patches used ONLY by the offline renderer (tools/render.cpp) to
// compare the model with the recordings in assets/. They are not loaded by
// the plug-in, which only shows the user's presets.
// The percussive ones are voiced from the reference
// recordings in assets/ (kick: self-oscillating 4-pole filter pinged with a
// pitch envelope, ~130 Hz -> 50 Hz in 80 ms; hi-hat: noise + distortion whose
// noise gate chops the tail).
#pragma once

#include <utility>
#include <vector>

#include "Params.h"

namespace evo
{

struct Preset
{
  const char* name;
  std::vector<std::pair<int, int>> values; // on top of defaults
};

inline const std::vector<Preset>& factoryPresets()
{
  static const std::vector<Preset> presets = {
    {"Init", {}},
    {"Basic Saw", {{o1Level, 50}, {o2Level, 50}, {o2Fine, 6}, {lpfFreq, 120}, {lpfEnvAmt, 30},
                   {lpfRes, 20}, {lpfDecay, 60}, {lpfSustain, 40}}},
    {"Kick (asset)", {{o1Level, 0}, {o2Level, 0}, {lpfFreq, 38}, {lpfRes, 100}, {lpf4Pole, 1},
                      {lpfKeyAmt, 72}, {lpfEnvAmt, 12}, {lpfAttack, 0}, {lpfDecay, 54},
                      {lpfSustain, 0}, {lpfRelease, 54}, {vcaAttack, 0}, {vcaDecay, 69},
                      {vcaSustain, 0}, {vcaRelease, 69}}},
    {"Hi-Hat Dist (asset)", {{o1Level, 0}, {o2Level, 0}, {noiseVol, 100}, {lpfFreq, 164},
                             {hpfFreq, 75}, {vcaDecay, 56}, {vcaSustain, 0}, {vcaRelease, 56},
                             {distortion, 60}, {outHack, 6}, {voiceVol, 22}}},
    {"Feedback Sine (asset)", {{o1Shape, 1}, {o2Shape, 1}, {o1Freq, 25}, {o2Freq, 25},
                               {e3Dest, dOAllFreq}, {e3Amt, 36}, {e3Decay, 44}, {e3Release, 44},
                               {lpfFreq, 90}, {lpfEnvAmt, 40}, {lpfDecay, 50}, {fbFreq, 13},
                               {fbLevel, 80}, {vcaDecay, 65}, {vcaSustain, 0}, {vcaRelease, 65}}},
    {"Digital Grit", {{o1Level, 0}, {o2Level, 0}, {o3Level, 70}, {o4Level, 70}, {o3Shape, 34},
                      {o4Shape, 61}, {o4Fine, 8}, {fm43, 20}, {lpfFreq, 110}, {lpfEnvAmt, 35},
                      {lpfDecay, 55}, {lpfRes, 40}, {dTime1, 120}, {dLevel1, 35}, {dFb1, 40}}},
  };
  return presets;
}

} // namespace evo
