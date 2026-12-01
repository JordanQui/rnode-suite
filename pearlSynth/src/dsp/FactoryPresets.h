// Factory sounds (read only, listed before the user presets). Values on top
// of the parameter defaults. Shared by the plug-in and the offline renderer.
#pragma once

#include <utility>
#include <vector>

#include "Params.h"

namespace prl
{

struct FactoryPreset
{
  const char* name;
  std::vector<std::pair<int, float>> values;
};

inline const std::vector<FactoryPreset>& factoryPresets()
{
  static const std::vector<FactoryPreset> presets = {
    {"Init", {}},
    // classic: FM tom, short downward sweep
    {"Syncussion Tom", {{mode, 1}, {tune, 4.3f}, {decay, 4.6f}, {width, 5.f}, {sweepDir, kSweepDown},
                        {sweepSpeed, 5.2f}, {sweepRange, 2.6f}}},
    // the "beeyooo": long, deep downward sweep
    {"Beeyoo", {{mode, 1}, {tune, 5.6f}, {decay, 6.4f}, {width, 4.f}, {sweepDir, kSweepDown},
                {sweepSpeed, 2.6f}, {sweepRange, 6.2f}}},
    {"Deep Kick", {{mode, 0}, {tune, 2.4f}, {decay, 3.6f}, {width, 3.2f}, {sweepDir, kSweepDown},
                   {sweepSpeed, 7.6f}, {sweepRange, 4.2f}, {oscReset, 1}, {drive, 62}, {cmos, 18}}},
    {"Simmons Kick", {{mode, 3}, {tune, 2.9f}, {decay, 3.8f}, {width, 6.f}, {sweepDir, kSweepOff},
                      {oscReset, 1}, {velSens, 85}}},
    {"Laser Up", {{mode, 1}, {tune, 5.f}, {decay, 6.f}, {width, 3.f}, {sweepDir, kSweepUp},
                  {sweepSpeed, 3.8f}, {sweepRange, 7.f}}},
    {"Metal Clang", {{mode, 1}, {tune, 6.4f}, {decay, 5.2f}, {width, 7.f}, {sweepDir, kSweepDown},
                     {sweepSpeed, 6.f}, {sweepRange, 1.5f}, {fmDepth, 92}, {osc2Offset, 5.3f}}},
    // mode E with the filter closed: the "explosion" of the early 80s shows
    {"Explosion", {{mode, 4}, {tune, 2.6f}, {decay, 8.2f}, {width, 2.5f}, {sweepDir, kSweepDown},
                   {sweepSpeed, 2.f}, {sweepRange, 3.f}, {fmDepth, 85}}},
    {"Noise Snare", {{mode, 2}, {tune, 5.4f}, {decay, 3.9f}, {width, 4.f}, {sweepDir, kSweepDown},
                     {sweepSpeed, 7.f}, {sweepRange, 2.f}, {noiseBlend, 55}}},
    {"Hi-Hat", {{mode, 5}, {tune, 9.f}, {decay, 2.4f}, {width, 6.f}, {sweepDir, kSweepOff}, {keyTrack, 40}}},
    {"Zap Noise", {{mode, 5}, {tune, 6.f}, {decay, 4.5f}, {width, 3.f}, {sweepDir, kSweepDown},
                   {sweepSpeed, 5.f}, {sweepRange, 8.f}, {spread, 80}}},
    {"Random Perc S&H", {{mode, 1}, {tune, 5.8f}, {decay, 3.6f}, {width, 5.f}, {sweepDir, kSweepDown},
                         {sweepSpeed, 6.f}, {sweepRange, 1.8f}, {sampleHold, 1}, {lfoSpeed, 6.5f},
                         {shLevel, 60}}},
    {"Wobble Bass", {{mode, 0}, {tune, 3.1f}, {decay, 6.5f}, {width, 4.5f}, {sweepDir, kSweepOff},
                     {lfoWave, kLfoTri}, {lfoSpeed, 4.3f}, {lfoDepth, 1.6f}, {envMode, kEnvGate},
                     {glide, 25}, {resonance, 35}}},
    {"FM Bell Keys", {{mode, 1}, {tune, 5.f}, {decay, 7.2f}, {width, 6.f}, {sweepDir, kSweepOff},
                      {fmDepth, 38}, {osc2Offset, 1.f}, {envMode, kEnvGate}, {vintage, 10}}},
    {"Vowel Pluck", {{mode, 2}, {tune, 4.6f}, {decay, 5.f}, {width, 8.f}, {sweepDir, kSweepOff},
                     {spread, 85}, {resonance, 55}, {output, 9.f}}},
    {"Trill Perc", {{mode, 1}, {tune, 5.2f}, {decay, 5.8f}, {width, 5.f}, {sweepDir, kSweepDown},
                    {sweepSpeed, 4.f}, {sweepRange, 2.f}, {lfoWave, kLfoSquare}, {lfoSpeed, 8.2f},
                    {lfoDepth, 3.f}}},
    // the Evolver distortion stage: the tom driven hard, the gate cuts its tail
    {"Dirty Tom", {{mode, 1}, {tune, 4.3f}, {decay, 4.6f}, {width, 5.f}, {sweepDir, kSweepDown},
                   {sweepSpeed, 5.2f}, {sweepRange, 2.6f}, {distortion, 55}, {output, 6.2f}}},
    // long noise burst clipped to a square-ish hiss and chopped by the gate
    {"Gated Noise", {{mode, 5}, {tune, 7.f}, {decay, 7.f}, {width, 5.f}, {sweepDir, kSweepOff},
                     {distortion, 85}, {output, 5.5f}}},
  };
  return presets;
}

} // namespace prl
