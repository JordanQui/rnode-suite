// Factory programs: a name and the values that differ from the defaults.
#pragma once

#include <utility>
#include <vector>

#include "Params.h"

namespace mfx
{

struct Program
{
  const char* name;
  std::vector<std::pair<int, float>> values;
};

const std::vector<Program>& factoryPrograms();
// full value list of a program (defaults + overrides)
std::vector<float> programValues(int index);
// settings a program does not change (engine quality, the user's output level)
inline bool isPerformanceSetting(int id) { return id == oversampling || id == noise; }

} // namespace mfx
