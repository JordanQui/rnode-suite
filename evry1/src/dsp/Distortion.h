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

#include "Real.h"

#include <algorithm>
#include <cmath>

namespace evry
{

class DistortionGate
{
public:
  static constexpr Real kMakeup = 0.8;

  // amount 0..99: 0 = off (bypass), 1 = gate only, 2..99 = drive + gate
  static Real driveFor(Real amount) { return amount >= 1.5 ? std::pow(10., amount / 50.) : 1.; }

  void setRate(Real sr)
  {
    holdStep = 1. / sr;
    peakDecay = std::exp(-1. / (0.03 * sr));
    openCoef = 1. - std::exp(-1. / (0.0005 * sr));   // 0.5 ms open
    closeCoef = 1. - std::exp(-1. / (0.010 * sr));   // 10 ms close
    reset();
  }

  void reset()
  {
    peak = holdLeft = gateGain = 0.;
    open = false;
    x1 = f1 = xr1 = fr1 = 0.0;
  }

  Real gain() const { return gateGain; }

  // stereo hit (Mutable Elements / Rings): one gate keyed by both sides, a
  // clipper per side
  void processStereo(Real& l, Real& r, Real amount)
  {
    if (amount <= 0.)
    {
      gateGain = 0.;
      open = false;
      x1 = f1 = xr1 = fr1 = 0.0;
      return;
    }
    updateGate(std::max(std::abs(l), std::abs(r)));
    if (amount >= 1.5)
    {
      setDrive(amount);
      l = clipWith(l * drive, x1, f1) * kMakeup;
      r = clipWith(r * drive, xr1, fr1) * kMakeup;
    }
    else
      x1 = f1 = xr1 = fr1 = 0.0;
    l *= gateGain;
    r *= gateGain;
  }

  Real process(Real in, Real amount)
  {
    if (amount <= 0.)
    {
      gateGain = 0.;
      open = false;
      x1 = f1 = 0.0;
      return in;
    }
    // Noise gate keyed by the input. A peak detector with a hold longer than
    // half a period of 20 Hz, hysteresis and a short fade: it does not
    // chatter on the zero crossings of low notes.
    const Real a = std::abs(in);
    if (a >= peak)
    {
      peak = a;
      holdLeft = 0.025;
    }
    else if (holdLeft > 0.)
      holdLeft -= holdStep;
    else
      peak *= peakDecay;
    if (!open && peak > 0.004) open = true;
    else if (open && peak < 0.002) open = false;
    gateGain += (open ? openCoef : closeCoef) * ((open ? 1. : 0.) - gateGain);

    Real y = in;
    if (amount >= 1.5)
    {
      const int step = int(std::lround(amount * 8.)); // the knob moves in whole steps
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

  void updateGate(Real a)
  {
    if (a >= peak)
    {
      peak = a;
      holdLeft = 0.025;
    }
    else if (holdLeft > 0.)
      holdLeft -= holdStep;
    else
      peak *= peakDecay;
    if (!open && peak > 0.004) open = true;
    else if (open && peak < 0.002) open = false;
    gateGain += (open ? openCoef : closeCoef) * ((open ? 1. : 0.) - gateGain);
  }
  void setDrive(Real amount)
  {
    const int step = int(std::lround(amount * 8.));
    if (step != lastStep)
    {
      lastStep = step;
      drive = driveFor(amount);
    }
  }
  static Real clipWith(Real x, double& px, double& pf)
  {
    const double f = logCosh(x);
    const double dx = x - px;
    const double y = std::abs(dx) > 1e-9 ? (f - pf) / dx : std::tanh(0.5 * (x + px));
    px = x;
    pf = f;
    return y;
  }

  // tanh clipper with first-order antiderivative anti-aliasing (ADAA)
  Real clip(Real in)
  {
    const double x = double(in);
    const double f = logCosh(x);
    const double dx = x - x1;
    const double y = std::abs(dx) > 1e-6 ? (f - f1) / dx : std::tanh(0.5 * (x + x1));
    x1 = x;
    f1 = f;
    return Real(y);
  }

  // gate
  Real peak = 0., holdLeft = 0., gateGain = 0.;
  bool open = false;
  Real holdStep = 1. / 48000., peakDecay = 0., openCoef = 1., closeCoef = 1.;
  // drive
  int lastStep = -1;
  Real drive = 1.;
  double x1 = 0.0, f1 = 0.0, xr1 = 0.0, fr1 = 0.0;
};

} // namespace evry
