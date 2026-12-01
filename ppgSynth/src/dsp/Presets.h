// Factory programs: parameter values (differences from the defaults).
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace ppg
{

struct FactoryPreset
{
  std::string name;
  std::vector<std::pair<int, double>> values;
};

const std::vector<FactoryPreset>& factoryPresets();

} // namespace ppg
