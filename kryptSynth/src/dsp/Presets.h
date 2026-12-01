// Factory kits: parameter values (differences from the defaults). They never
// carry samples: the samples of the pads stay (a kit of the user's database
// is built at the first start).
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace krypt
{

struct FactoryKit
{
  std::string name;
  std::vector<std::pair<int, float>> values;
};

const std::vector<FactoryKit>& factoryKits();

} // namespace krypt
