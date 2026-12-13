// Factory kits (read only, listed before the user presets). Values on top of
// the parameter defaults, written in physical units (Hz, seconds, octaves)
// and converted to knob positions. Shared by the plug-in and the renderer.
#pragma once

#include <cmath>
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

namespace kit
{
inline float lg(float x, float base) { return std::log(x) / std::log(base); }
inline float hz(float f) { return std::clamp(10.f * lg(f / 20.f, 100.f), 0.f, 10.f); }
inline float t60(float s) { return std::clamp(10.f * lg(s / 0.04f, 100.f), 0.f, 10.f); }
inline float oct(float o) { return std::clamp(10.f * std::pow(o / 4.f, 2.f / 3.f), 0.f, 10.f); }
inline float sweepT(float s) { return std::clamp(10.f * lg(s / 0.005f, 100.f), 0.f, 10.f); }
inline float punch(float s) { return std::clamp(10.f * lg(s / 0.0001f, 50.f), 0.f, 10.f); }
inline float attack(float s) { return std::clamp(10.f * lg(s / 0.0001f, 1500.f), 0.f, 10.f); }
inline float cymT(float s) { return std::clamp(10.f * lg(s / 0.03f, 100.f), 0.f, 10.f); }
inline float tone(float f) { return std::clamp(10.f * lg(f / 200.f, 30.f), 0.f, 10.f); }

// one ringing voice: pitch, ring time, sweep (octaves, time), punch, level
inline void drum(std::vector<std::pair<int, float>>& v, int voice, float f, float t, float sw, float swT, float pu,
                 float lev)
{
  v.push_back({drumParam(voice, kSlotTune), hz(f)});
  v.push_back({drumParam(voice, kSlotDecay), t60(t)});
  v.push_back({drumParam(voice, kSlotSweep), oct(sw)});
  v.push_back({drumParam(voice, kSlotSweepTime), sweepT(swT)});
  v.push_back({drumParam(voice, kSlotPunch), punch(pu)});
  v.push_back({drumParam(voice, kSlotLevel), lev});
}
inline void cymbal(std::vector<std::pair<int, float>>& v, float at, float dec, float toneHz, float lev)
{
  v.push_back({cyAttack, attack(at)});
  v.push_back({cyDecay, cymT(dec)});
  v.push_back({cyTone, tone(toneHz)});
  v.push_back({cyLevel, lev});
}
} // namespace kit

inline const std::vector<FactoryPreset>& factoryPresets()
{
  using namespace kit;
  static const std::vector<FactoryPreset> presets = [] {
    std::vector<FactoryPreset> k;
    k.push_back({"Init", {}});
    {
      // the box as it comes: no sweeps (nothing patched), trimmers half way
      std::vector<std::pair<int, float>> v;
      drum(v, 0, 62.f, 0.45f, 0.f, 0.02f, 0.0015f, 7.f);
      drum(v, 1, 175.f, 0.35f, 0.f, 0.02f, 0.0008f, 6.f);
      drum(v, 2, 310.f, 0.12f, 0.f, 0.02f, 0.0004f, 6.5f);
      v.push_back({snSnap, 3.5f});
      cymbal(v, 0.0002f, 0.22f, 2500.f, 5.5f);
      v.push_back({drive, 6.f});
      k.push_back({"D-1000 Stock", v});
    }
    {
      std::vector<std::pair<int, float>> v;
      drum(v, 0, 47.f, 0.9f, 1.8f, 0.025f, 0.004f, 9.f);
      drum(v, 1, 95.f, 0.6f, 1.2f, 0.03f, 0.002f, 6.5f);
      drum(v, 2, 205.f, 0.2f, 0.6f, 0.012f, 0.0006f, 7.f);
      v.push_back({snSnap, 6.f});
      cymbal(v, 0.0002f, 0.09f, 5000.f, 5.f);
      v.push_back({drive, 7.f});
      k.push_back({"Heavy Tube Kick", v});
    }
    {
      // long booms, tight snare, closed hat
      std::vector<std::pair<int, float>> v;
      drum(v, 0, 50.f, 1.6f, 0.9f, 0.03f, 0.003f, 8.f);
      drum(v, 1, 130.f, 0.7f, 0.5f, 0.03f, 0.0015f, 6.5f);
      drum(v, 2, 240.f, 0.16f, 0.5f, 0.01f, 0.0004f, 6.5f);
      v.push_back({snSnap, 7.f});
      cymbal(v, 0.0001f, 0.05f, 6500.f, 5.5f);
      v.push_back({drive, 4.5f});
      k.push_back({"Starved Electro", v});
    }
    {
      std::vector<std::pair<int, float>> v;
      drum(v, 0, 58.f, 0.5f, 1.4f, 0.02f, 0.0025f, 10.f);
      drum(v, 1, 150.f, 0.4f, 1.f, 0.02f, 0.0015f, 9.f);
      drum(v, 2, 260.f, 0.15f, 0.8f, 0.01f, 0.0008f, 9.5f);
      v.push_back({snSnap, 8.f});
      cymbal(v, 0.0003f, 0.3f, 2000.f, 8.f);
      v.push_back({drive, 9.5f});
      v.push_back({distortion, 22.f});
      v.push_back({output, 6.f});
      k.push_back({"Blown Preamp", v});
    }
    {
      // hand percussion: high rings, little sweep, short punch
      std::vector<std::pair<int, float>> v;
      drum(v, 0, 290.f, 0.22f, 0.25f, 0.008f, 0.0003f, 7.f);
      drum(v, 1, 430.f, 0.18f, 0.25f, 0.008f, 0.0003f, 6.5f);
      drum(v, 2, 820.f, 0.09f, 0.1f, 0.005f, 0.0002f, 6.f);
      v.push_back({snSnap, 1.5f});
      cymbal(v, 0.0001f, 0.04f, 4000.f, 4.5f);
      k.push_back({"Tube Bongos", v});
    }
    {
      // fast deep sweeps: lasers and zaps
      std::vector<std::pair<int, float>> v;
      drum(v, 0, 70.f, 0.35f, 4.f, 0.012f, 0.001f, 7.f);
      drum(v, 1, 220.f, 0.3f, 3.2f, 0.03f, 0.0006f, 6.5f);
      drum(v, 2, 400.f, 0.12f, 2.5f, 0.006f, 0.0003f, 6.f);
      v.push_back({snSnap, 2.f});
      cymbal(v, 0.002f, 0.12f, 3000.f, 5.f);
      k.push_back({"Zaps", v});
    }
    {
      // the cymbal swells ("whoosh"), drums ring long and low
      std::vector<std::pair<int, float>> v;
      drum(v, 0, 41.f, 2.2f, 0.6f, 0.08f, 0.005f, 7.5f);
      drum(v, 1, 82.f, 1.4f, 0.4f, 0.08f, 0.004f, 6.5f);
      drum(v, 2, 165.f, 0.6f, 0.3f, 0.05f, 0.002f, 6.f);
      v.push_back({snSnap, 4.f});
      cymbal(v, 0.09f, 1.8f, 1200.f, 6.5f);
      v.push_back({drive, 5.5f});
      k.push_back({"Whoosh", v});
    }
    {
      // high, long rings near oscillation: tube pings and bells
      std::vector<std::pair<int, float>> v;
      drum(v, 0, 523.f, 1.2f, 0.f, 0.02f, 0.0002f, 6.f);
      drum(v, 1, 784.f, 0.9f, 0.f, 0.02f, 0.0002f, 5.5f);
      drum(v, 2, 1250.f, 0.5f, 0.f, 0.02f, 0.0001f, 5.f);
      v.push_back({snSnap, 0.f});
      cymbal(v, 0.0001f, 0.6f, 6000.f, 4.5f);
      v.push_back({drive, 4.f});
      k.push_back({"Metal Pings", v});
    }
    {
      // sub booms for the low end
      std::vector<std::pair<int, float>> v;
      drum(v, 0, 32.f, 3.f, 1.f, 0.04f, 0.005f, 8.5f);
      drum(v, 1, 44.f, 2.f, 1.5f, 0.05f, 0.005f, 7.5f);
      drum(v, 2, 180.f, 0.3f, 1.f, 0.02f, 0.001f, 6.f);
      v.push_back({snSnap, 5.f});
      cymbal(v, 0.0002f, 0.15f, 3500.f, 5.f);
      v.push_back({drive, 6.5f});
      v.push_back({output, 5.8f});
      k.push_back({"Sub Drop", v});
    }
    {
      // a tired unit: dried out reservoir cap, 60 Hz mains, hot preamp
      std::vector<std::pair<int, float>> v;
      drum(v, 0, 66.f, 0.55f, 0.7f, 0.02f, 0.002f, 8.f);
      drum(v, 1, 160.f, 0.4f, 0.5f, 0.02f, 0.001f, 7.f);
      drum(v, 2, 280.f, 0.14f, 0.4f, 0.01f, 0.0005f, 7.5f);
      v.push_back({snSnap, 6.f});
      cymbal(v, 0.0004f, 0.18f, 2200.f, 6.f);
      v.push_back({hum, 75.f});
      v.push_back({mains, 1.f});
      v.push_back({drive, 8.f});
      v.push_back({output, 6.f});
      k.push_back({"Hum Box", v});
    }
    return k;
  }();
  return presets;
}

} // namespace d1k
