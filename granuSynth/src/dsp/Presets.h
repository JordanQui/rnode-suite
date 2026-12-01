// Factory programs: parameter values (differences from the defaults). They
// never carry a sample: the sample chosen in the browser stays.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace granu
{

struct FactoryPreset
{
  std::string name;
  std::vector<std::pair<int, float>> values;
};

const std::vector<FactoryPreset>& factoryPresets();

} // namespace granu
