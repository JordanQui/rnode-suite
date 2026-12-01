// Reference: evoPlugin's DistortionGate (src/dsp/Modules.h), verbatim, so
// meta_quality --dist can check that MetaSynth's EvoDistortion is the same
// stage sample for sample.
#pragma once

#include <cmath>

namespace evoref
{

struct DistortionGate
{
  // gate
  float peak = 0.f;
  float holdLeft = 0.f;
  bool open = false;
  float gateGain = 0.f;
  // drive
  float lastAmount = -1.f, drive = 1.f;
  double x1[2]{}, f1[2]{};

  static double logCosh(double x)
  {
    const double ax = std::abs(x);
    return ax + std::log1p(std::exp(-2.0 * ax)) - 0.6931471805599453;
  }

  float clip(float in, int ch)
  {
    const double x = double(in);
    const double f = logCosh(x);
    const double dx = x - x1[ch];
    const double y = std::abs(dx) > 1e-6 ? (f - f1[ch]) / dx : std::tanh(0.5 * (x + x1[ch]));
    x1[ch] = x;
    f1[ch] = f;
    return float(y);
  }

  void process(float& l, float& r, float amount, float sr)
  {
    if (amount <= 0.f)
    {
      gateGain = 0.f;
      open = false;
      return;
    }
    const float a = std::abs(l);
    if (a >= peak)
    {
      peak = a;
      holdLeft = 0.025f;
    }
    else if (holdLeft > 0.f)
      holdLeft -= 1.f / sr;
    else
      peak *= std::exp(-1.f / (0.03f * sr));
    if (!open && peak > 0.004f) open = true;
    else if (open && peak < 0.002f) open = false;
    const float t = open ? 0.0005f : 0.010f; // 0.5 ms open, 10 ms close
    gateGain += (1.f - std::exp(-1.f / (t * sr))) * ((open ? 1.f : 0.f) - gateGain);

    if (amount >= 1.5f)
    {
      if (amount != lastAmount)
      {
        lastAmount = amount;
        drive = std::pow(10.f, amount / 50.f); // up to +40 dB
      }
      const float makeup = 0.8f;
      l = clip(l * drive, 0) * makeup;
      r = clip(r * drive, 1) * makeup;
    }
    l *= gateGain;
    r *= gateGain;
  }
};

} // namespace evoref
