// Factory programs (read only, listed before the user presets): Init, then
// settings for every mode and quality of the module. A program gives the
// parameters it changes, the others keep their defaults. FREEZE is a
// performance control: never stored, never recalled. Shared by the plug-in
// and the offline renderer.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "Params.h"

namespace cld
{

struct FactoryPreset
{
  std::string name;
  std::vector<std::pair<int, float>> values;
};

inline const std::vector<FactoryPreset>& factoryPresets()
{
  static const std::vector<FactoryPreset> presets = {
      {"Init", {}},
      // --- granular -------------------------------------------------------
      {"Grain Cloud",
       {{position, 40}, {size, 55}, {density, 80}, {texture, 60}, {dryWet, 60}, {spread, 70}, {reverb, 30}}},
      {"Clocked Grains", {{position, 15}, {size, 30}, {density, 22}, {texture, 30}, {dryWet, 70}, {spread, 50}}},
      {"Octave Shimmer",
       {{position, 30}, {size, 70}, {pitch, 12}, {density, 85}, {texture, 85}, {dryWet, 55}, {spread, 80},
        {feedback, 35}, {reverb, 60}}},
      {"Sub Octave Haze",
       {{position, 25}, {size, 65}, {pitch, -12}, {density, 75}, {texture, 70}, {dryWet, 60}, {spread, 60}, {reverb, 50}}},
      {"Pad Wash",
       {{position, 55}, {size, 90}, {density, 90}, {texture, 92}, {dryWet, 80}, {spread, 100}, {feedback, 20},
        {reverb, 70}}},
      {"Fifth Sparkle",
       {{position, 10}, {size, 18}, {pitch, 7}, {density, 88}, {texture, 40}, {dryWet, 45}, {spread, 90}, {reverb, 35}}},
      // --- stretch ----------------------------------------------------------
      {"Tape Stretch",
       {{mode, kStretch}, {position, 50}, {size, 70}, {pitch, -5}, {density, 30}, {texture, 45}, {dryWet, 70}}},
      {"Pitch Up a Fifth",
       {{mode, kStretch}, {position, 0}, {size, 40}, {pitch, 7}, {density, 0}, {texture, 50}, {dryWet, 50}}},
      {"Slow Smear",
       {{mode, kStretch}, {position, 80}, {size, 95}, {pitch, -12}, {density, 70}, {texture, 30}, {dryWet, 75},
        {reverb, 45}}},
      // --- looping delay ----------------------------------------------------
      {"Looping Echo",
       {{mode, kLooping}, {position, 35}, {size, 50}, {density, 20}, {texture, 45}, {dryWet, 45}, {feedback, 50},
        {reverb, 20}}},
      {"Dub Loop",
       {{mode, kLooping}, {position, 60}, {size, 50}, {density, 35}, {texture, 32}, {dryWet, 50}, {feedback, 65},
        {reverb, 35}}},
      {"Octave Delay",
       {{mode, kLooping}, {position, 25}, {size, 60}, {pitch, 12}, {density, 10}, {texture, 60}, {dryWet, 40},
        {feedback, 40}}},
      // --- spectral ---------------------------------------------------------
      {"Spectral Smear",
       {{mode, kSpectral}, {position, 20}, {size, 50}, {density, 60}, {texture, 40}, {dryWet, 70}, {reverb, 30}}},
      {"Spectral Robot", {{mode, kSpectral}, {position, 5}, {size, 65}, {density, 50}, {texture, 85}, {dryWet, 80}}},
      {"Formant Drift",
       {{mode, kSpectral}, {position, 40}, {size, 80}, {pitch, -7}, {density, 75}, {texture, 55}, {dryWet, 70},
        {reverb, 40}}},
      // --- lo-fi qualities --------------------------------------------------
      {"Lo-Fi Grains",
       {{quality, k8Mono}, {position, 35}, {size, 60}, {density, 70}, {texture, 50}, {dryWet, 65}, {spread, 60}}},
      {"Long 8-bit Clouds",
       {{quality, k8Stereo}, {position, 70}, {size, 80}, {density, 85}, {texture, 75}, {dryWet, 70}, {spread, 70},
        {reverb, 50}}},
      {"Crushed Loop",
       {{mode, kLooping}, {quality, k8Mono}, {position, 45}, {size, 40}, {density, 15}, {texture, 40}, {dryWet, 55},
        {feedback, 55}}},
  };
  return presets;
}

} // namespace cld
