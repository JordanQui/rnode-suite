#include "Presets.h"

#include "Params.h"

namespace krypt
{

namespace
{
using Values = std::vector<std::pair<int, float>>;

void pad(Values& v, int p, int field, float value) { v.emplace_back(padParam(p, field), value); }
void all(Values& v, int field, float value)
{
  for (int p = 0; p < kNumPads; ++p) pad(v, p, field, value);
}
} // namespace

const std::vector<FactoryKit>& factoryKits()
{
  static const std::vector<FactoryKit> list = [] {
    std::vector<FactoryKit> l;
    l.push_back({"Init", {}});

    {
      // the Krypt way: velocity moves start, pitch, cutoff and the reverb send
      Values v{{revMix, 55}, {modRange(kDynStart), 25}, {modRange(kDynPitch), 8}, {modRange(kDynCutoff), 35},
               {modPhase(kDynCutoff), 30}, {modRange(kDynSend), 40}, {lfo1Dest, 1 + kDynCutoff}, {lfo1Len, 5},
               {lfo1Depth, 30}, {lfo1Spread, 40}, {lfo2Dest, 1 + kDynPan}, {lfo2Len, 4}, {lfo2Shape, kLfoTri},
               {lfo2Depth, 60}, {lfo2Spread, 100}};
      for (int p = 3; p < 8; ++p) pad(v, p, pf_send, 12.f + 6.f * float(p - 3));
      pad(v, 0, pf_decay, 72);
      pad(v, 2, pf_decay, 48);
      l.push_back({"Krypt Velocity", v});
    }
    {
      // every pad plays one slice of its loop, velocity picks another one
      Values v{{modRange(kDynStart), 70}, {modPhase(kDynStart), 50}, {smooth, 40}, {timeJitter, 10}, {revMix, 35}};
      all(v, pf_mode, kModeSlice);
      for (int p = 0; p < kNumPads; ++p)
      {
        pad(v, p, pf_start, (float(p) + 0.5f) / 16.f * 100.f);
        pad(v, p, pf_end, (float(p) + 1.f) / 16.f * 100.f); // one slice (16 slices)
      }
      l.push_back({"Slice Mangler", v});
    }
    {
      Values v{{smooth, 100}, {pitchJitter, 20}, {timeJitter, 35}, {revMix, 70},
               {lfo1Dest, 1 + kDynSpeed}, {lfo1Len, 6}, {lfo1Shape, kLfoSmooth}, {lfo1Depth, 40}, {lfo1Spread, 100},
               {lfo2Dest, 1 + kDynGrain}, {lfo2Len, 7}, {lfo2Shape, kLfoSine}, {lfo2Depth, 50}, {lfo2Spread, 60}};
      for (int p = 0; p < kNumPads; ++p)
      {
        pad(v, p, pf_speed, 20.f + float((p * 7) % 9) * 5.f);
        pad(v, p, pf_grain, 72.f + float(p % 4) * 6.f);
        pad(v, p, pf_send, 40);
        pad(v, p, pf_size, 75);
        pad(v, p, pf_pan, float((p % 5) - 2) * 30.f);
      }
      l.push_back({"Granular Drift", v});
    }
    {
      Values v{{modRange(kDynGrain), 50}, {modRange(kDynStart), 40}, {smooth, 30}, {revMix, 40}};
      for (int p = 0; p < kNumPads; ++p)
      {
        pad(v, p, pf_speed, 0);
        pad(v, p, pf_grain, 20.f + float(p % 6) * 5.f);
        pad(v, p, pf_decay, 45);
        pad(v, p, pf_start, float((p * 37) % 100));
      }
      l.push_back({"Freeze Stutter", v});
    }
    {
      Values v{{revMix, 30}};
      all(v, pf_mode, kModeTape);
      all(v, pf_decay, 70);
      all(v, pf_cutoff, 85);
      all(v, pf_reso, 20);
      all(v, pf_fenv, 30);
      all(v, pf_fdecay, 30);
      l.push_back({"Tape Kit", v});
    }
    {
      Values v{{modRange(kDynStart), 50}, {modRange(kDynPitch), 30}, {modRange(kDynSpeed), 40},
               {modPhase(kDynSpeed), 100}, {modRange(kDynGrain), 60}, {modPhase(kDynGrain), 50},
               {modRange(kDynCutoff), 60}, {modRange(kDynSend), 50}, {modPhase(kDynSend), 100}, {revMix, 60}};
      l.push_back({"Velocity Morph", v});
    }
    {
      Values v{{revMix, 75}, {revDamp, 30}};
      for (int p = 0; p < kNumPads; ++p)
      {
        pad(v, p, pf_reverse, float(p & 1));
        pad(v, p, pf_send, 60);
        pad(v, p, pf_size, 85);
        pad(v, p, pf_decay, 70);
      }
      l.push_back({"Reverse Space", v});
    }
    {
      // a slow LFO moves the start of every pad: each hit somewhere else
      Values v{{lfo1Dest, 1 + kDynStart}, {lfo1Len, 8}, {lfo1Shape, kLfoSmooth}, {lfo1Depth, 60}, {lfo1Spread, 100},
               {revMix, 50}};
      all(v, pf_send, 20);
      all(v, pf_decay, 62);
      l.push_back({"LFO Scan", v});
    }
    return l;
  }();
  return list;
}

} // namespace krypt
