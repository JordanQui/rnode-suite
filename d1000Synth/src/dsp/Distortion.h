// The Evolver's distortion stage, taken from evoPlugin (Modules.h,
// DistortionGate): a tanh clipper, drive 0 .. +40 dB, with first-order
// antiderivative anti-aliasing, and the noise gate that comes with it on the
// Evolver (very fast peak detector with hold and hysteresis: it chops the
// driven tails into crackles and closes abruptly).
//
// Same place in the chain as on the Evolver: after the VCA, before the
// volume (VCA > distortion > level), so the Level fader stays a volume.
// Mono here, and run at the oversampled engine rate: ADAA plus 4x leaves
// nothing measurable of the aliasing of a +40 dB clipper.
#pragma once

#include <cmath>

namespace d1k
{

class DistortionGate
{
public:
  static constexpr float kMakeup = 0.8f;

  // amount 0..99: 0 = off (bypass), 1 = gate only, 2..99 = drive + gate
  static float driveFor(float amount) { return amount >= 1.5f ? std::pow(10.f, amount / 50.f) : 1.f; }

  void setRate(float sr)
  {
    holdStep = 1.f / sr;
    peakDecay = std::exp(-1.f / (0.03f * sr));
    openCoef = 1.f - std::exp(-1.f / (0.0005f * sr));   // 0.5 ms open
    closeCoef = 1.f - std::exp(-1.f / (0.010f * sr));   // 10 ms close
    reset();
  }

  void reset()
  {
    peak = holdLeft = gateGain = 0.f;
    open = false;
    x1 = f1 = 0.0;
  }

  float gain() const { return gateGain; }

  float process(float in, float amount)
  {
    if (amount <= 0.f)
    {
      gateGain = 0.f;
      open = false;
      x1 = f1 = 0.0;
      return in;
    }
    // Noise gate keyed by the input. A peak detector with a hold longer than
    // half a period of 20 Hz, hysteresis and a short fade: it does not
    // chatter on the zero crossings of low notes.
    const float a = std::abs(in);
    if (a >= peak)
    {
      peak = a;
      holdLeft = 0.025f;
    }
    else if (holdLeft > 0.f)
      holdLeft -= holdStep;
    else
      peak *= peakDecay;
    if (!open && peak > 0.004f) open = true;
    else if (open && peak < 0.002f) open = false;
    gateGain += (open ? openCoef : closeCoef) * ((open ? 1.f : 0.f) - gateGain);

    float y = in;
    if (amount >= 1.5f)
    {
      const int step = int(std::lround(amount * 8.f)); // the knob moves in whole steps
      if (step != lastStep)
      {
        lastStep = step;
        drive = driveFor(amount);
      }
      y = clip(in * drive) * kMakeup;
    }
    else
      x1 = f1 = 0.0;
    return y * gateGain;
  }

private:
  // log(cosh(x)), the antiderivative of tanh, overflow-safe
  static double logCosh(double x)
  {
    const double ax = std::abs(x);
    return ax + std::log1p(std::exp(-2.0 * ax)) - 0.6931471805599453;
  }

  // tanh clipper with first-order antiderivative anti-aliasing (ADAA)
  float clip(float in)
  {
    const double x = double(in);
    const double f = logCosh(x);
    const double dx = x - x1;
    const double y = std::abs(dx) > 1e-6 ? (f - f1) / dx : std::tanh(0.5 * (x + x1));
    x1 = x;
    f1 = f;
    return float(y);
  }

  // gate
  float peak = 0.f, holdLeft = 0.f, gateGain = 0.f;
  bool open = false;
  float holdStep = 1.f / 48000.f, peakDecay = 0.f, openCoef = 1.f, closeCoef = 1.f;
  // drive
  int lastStep = -1;
  float drive = 1.f;
  double x1 = 0.0, f1 = 0.0;
};

} // namespace d1k
