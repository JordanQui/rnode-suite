// Factory programs: parameter values + drawn curves.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "Curve.h"

namespace meta
{

struct FactoryPreset
{
  std::string name;
  std::vector<std::pair<int, float>> values;      // differences from the defaults
  std::vector<std::pair<int, CurvePoints>> curves; // faders with a drawn curve
};

const std::vector<FactoryPreset>& factoryPresets();

// curve every fader starts with (before anything is drawn)
CurvePoints defaultCurve(int fader);

} // namespace meta
