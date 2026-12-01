// Factory kits (read only, listed before the user presets). Values on top of
// the parameter defaults. Shared by the plug-in and the offline renderer.
#pragma once

#include <utility>
#include <vector>

#include "Params.h"

namespace d1k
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
  };
  return presets;
}

} // namespace d1k
