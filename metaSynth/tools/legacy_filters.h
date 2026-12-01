// Previous lowpass (explicit Huovilainen OTA cascade, one sample delay in the
// resonance loop), kept only so the quality bench can compare against it.
#pragma once
#include "dsp/Analog.h"
namespace meta {
struct LegacyOtaLowpass
{
  float s[4]{};
  float t[4]{};
  float lastIn = 0.f;

  void reset()
  {
    for (auto& v : s) v = 0.f;
    for (auto& v : t) v = 0.f;
    s[3] = 0.2f; // a real filter never starts from perfect silence
    lastIn = 0.f;
  }

  static float loopGain(float res, bool fourPole) { return fourPole ? 4.25f * std::pow(res, 1.2f) : 1.75f * res; }

  // ovs: internal oversampling (1 or 2) on top of sr
  float process(float x, float cutoffHz, float k, bool fourPole, float sr, int ovs)
  {
    const float fc = clampf(cutoffHz, 5.f, 0.45f * sr);
    const float g = 1.f - std::exp(-kTwoPi * fc / (float(ovs) * sr));
    float y = 0.f;
    for (int os = 0; os < ovs; ++os)
    {
      const float in = (os == 0 && ovs > 1) ? 0.5f * (x + lastIn) : x;
      const float fb = fourPole ? s[3] : s[1];
      // passband compensation: the bass stays with the resonance up
      const float u = fastTanh(1.2f * (in * (1.f + k) - k * fb));
      t[0] = fastTanh(s[0]);
      s[0] += g * (u - t[0]);
      t[0] = fastTanh(s[0]);
      t[1] = fastTanh(s[1]);
      s[1] += g * (t[0] - t[1]);
      t[1] = fastTanh(s[1]);
      if (fourPole)
      {
        t[2] = fastTanh(s[2]);
        s[2] += g * (t[1] - t[2]);
        t[2] = fastTanh(s[2]);
        t[3] = fastTanh(s[3]);
        s[3] += g * (t[2] - t[3]);
      }
      y += fourPole ? s[3] : s[1];
    }
    lastIn = x;
    return y / (float(ovs) * 1.2f);
  }
};
} // namespace meta
