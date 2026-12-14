// Factory sounds: the reference, and a few settings around it.
#pragma once

#include <utility>
#include <vector>

#include "Params.h"

namespace clp
{

struct FactoryPreset
{
  const char* name;
  std::vector<std::pair<int, float>> set; // over the defaults
};

inline const std::vector<FactoryPreset>& factoryPresets()
{
  static const std::vector<FactoryPreset> p = {
      {"909 Clap", {}}, // the reference clap, to the sample
      {"909 Alive", {{variation, 35.f}}},
      {"Tight", {{spacing, 60.f}, {decay, 45.f}}},
      {"Loose", {{spacing, 175.f}, {variation, 40.f}}},
      {"Long Tail", {{decay, 260.f}}},
      {"Dark", {{tone, -5.f}, {air, -9.f}}},
      {"Bright", {{tone, 3.f}, {air, 6.f}}},
      {"Single Hand", {{hands, 1.f}}},
      {"Crowd", {{hands, 8.f}, {spacing, 130.f}, {decay, 170.f}, {variation, 100.f}}},
  };
  return p;
}

inline std::vector<float> factoryValues(const FactoryPreset& fp)
{
  std::vector<float> v;
  for (const auto& d : paramDefs()) v.push_back(d.def);
  for (const auto& [id, x] : fp.set) v[size_t(id)] = x;
  return v;
}

} // namespace clp
