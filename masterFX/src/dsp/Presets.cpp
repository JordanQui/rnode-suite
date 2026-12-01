#include "Presets.h"

namespace mfx
{

const std::vector<Program>& factoryPrograms()
{
  static const std::vector<Program> progs = {
      {"Init", {}},
      // classic mix bus glue: 4:1, slow attack keeps the transients, AUTO release
      {"Bus Glue 4:1", {{threshold, -3.f}, {ratio, kRatio4}, {attack, 5}, {release, kRelAuto}, {makeup, 3.f}}},
      // gentle 2:1 on the whole mix, a touch of air, sub rumble cut, the
      // sidechain ignores the kick fundamental
      {"Gentle Master 2:1",
       {{threshold, -6.f},
        {ratio, kRatio2},
        {attack, 4},
        {release, kRelAuto},
        {makeup, 2.f},
        {hpf, 20.f},
        {hfGain, 1.5f},
        {hfFreq, 12000.f},
        {scHpf, 3}}},
      // parallel punch: fast 10:1 slammed, blended under the dry mix
      {"Parallel Punch 10:1",
       {{threshold, -8.f}, {ratio, kRatio10}, {attack, 3}, {release, kRel01}, {makeup, 10.f}, {mix, 40.f}}},
      // the bus compressor as a limiter: fastest attack, AUTO release, the
      // class A stage driven into it, output transistors at the ceiling
      {"Limiter Loud",
       {{drive, 12.f},
        {threshold, 6.f},
        {ratio, kRatioLimit},
        {attack, 0},
        {release, kRelAuto},
        {makeup, 8.f},
        {scHpf, 2},
        {ceiling, -0.3f}}},
      {"Transistor Limit",
       {{drive, 24.f},
        {threshold, 5.f},
        {ratio, kRatioLimit},
        {attack, 0},
        {release, kRel03},
        {makeup, 8.f},
        {hxMas, kMas2},
        {hxDrive, 6.f},
        {ceiling, -0.5f}}},
      // 8755 harmonics on the master
      {"8755 MAS Sheen",
       {{threshold, -2.f}, {ratio, kRatio2}, {attack, 5}, {makeup, 2.f}, {hxMas, kMas3}, {hxDrive, 6.5f}}},
      {"8755 SAT Parallel",
       {{threshold, -2.f},
        {ratio, kRatio4},
        {makeup, 3.f},
        {hxSat, 1.f},
        {hxDrive, 7.f},
        {hxSatFeed, 6.5f},
        {hxDryFeed, 9.f}}},
      {"8755 HEX Crush Blend",
       {{threshold, -4.f},
        {ratio, kRatio4},
        {attack, 3},
        {makeup, 4.f},
        {hxHex, 1.f},
        {hxMas, kMas2},
        {hxDrive, 6.f},
        {hxSatFeed, 4.f},
        {hxDryFeed, 10.f}}},
  };
  return progs;
}

std::vector<float> programValues(int index)
{
  std::vector<float> v(static_cast<size_t>(kNumParams));
  for (int i = 0; i < kNumParams; ++i) v[size_t(i)] = defaultValue(i);
  const auto& progs = factoryPrograms();
  if (index >= 0 && index < int(progs.size()))
    for (const auto& [id, val] : progs[size_t(index)].values) v[size_t(id)] = val;
  return v;
}

} // namespace mfx
