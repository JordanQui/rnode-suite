// Buchla 258C Dual Oscillator, first circuit-level core and explicit
// waveshaper approximation. Source: B2580C (9/3/73), one oscillator shown;
// the second uses the same triangle core with a different waveshape network.
// See docs/08-analyse-258.md for the separation between traced and provisional
// parts. The waveform model must not be mistaken for a validated transistor
// solution of Q6..Q11.
#pragma once

#include "Osc259.h" // shared switched-current triangle core and polyBLAMP

#include <algorithm>
#include <cmath>

namespace boucla
{

enum class Shape258 : uint8_t { SineSaw, SineSquare };

struct Osc258Params
{
  double baseHz = 110.0;
  double pitchCv = 0.0;      // V, trimmed to 1.2 V/oct
  double fmIn = 0.0;         // V, AC-coupled linear FM input
  double fmDepth = 0.0;      // 0..1, panel attenuator
  double shape = 0.0;        // 0 = sine, 1 = shaped endpoint
  double shapeCv = 0.0;      // V at the waveshape jack
};

class Osc258
{
public:
  Shape258 kind = Shape258::SineSaw;
  TriangleCore core;

  void setup(double sampleRate, Shape258 shapeKind, Rng* rng)
  {
    fs = sampleRate;
    kind = shapeKind;
    // Both 258 cores use a 4.7 nF integrator (C3/C11); equal-slope and scale
    // trims are represented by their residual errors after calibration.
    core.P.vth = 2.5;
    core.P.square = 4.0;
    core.P.td = 200e-9; // provisional switching delay, see docs/08
    if (rng)
    {
      core.P.mismatch = 0.004 * rng->gauss();
      scaleError = 0.002 * rng->gauss();
    }
    reset();
  }

  void reset()
  {
    core.reset();
    fmHp = fmPrev = 0.0;
    lastTri = lastSine = lastOut = 0.0;
  }
  void setSampleRate(double sampleRate) { fs = sampleRate; }

  double step(const Osc258Params& p)
  {
    const double dt = 1.0 / fs;
    // The 258C FM input is AC-coupled (C1 4.7 uF, R16 33 kOhm). Its current
    // sums after the exponential pair, hence frequency changes linearly.
    const double tau = 4.7e-6 * 33e3;
    const double alpha = tau / (tau + dt);
    fmHp = alpha * (fmHp + p.fmIn - fmPrev);
    fmPrev = p.fmIn;
    const double fExpo = p.baseHz * std::exp2(p.pitchCv / (1.2 * (1.0 + scaleError)));
    const double f = std::clamp(fExpo * (1.0 + std::clamp(p.fmDepth, 0.0, 1.0) * fmHp / 5.0), 0.01, 30000.0);
    double tri, sq;
    core.step(f, dt, 0.0, tri, sq);
    lastTri = tri;
    // The transistor pair Q7/Q8 rounds the triangle. A static differential
    // pair transfer is used until its bias network is independently solved.
    const double s = jfetSine(tri, core.P.vth);
    lastSine = 5.0 * s;

    // The 258's panel path crossfades the sine with the second shaped path.
    // Endpoint spectra are bounded, smooth approximations of the Q9..Q11
    // network. The saw side includes even harmonics; the square side is odd.
    double endpoint;
    if (kind == Shape258::SineSaw)
    {
      const double v = std::clamp(core.value() / core.P.vth, -1.5, 1.5);
      const double phase = core.direction() > 0 ? (v + 1.0) * 0.25 : (3.0 - v) * 0.25;
      const double a = kTwoPi * phase;
      endpoint = 1.25 * (std::sin(a) - 0.5 * std::sin(2.0 * a) +
                         std::sin(3.0 * a) / 3.0 - 0.25 * std::sin(4.0 * a));
    }
    else
    {
      endpoint = std::tanh(3.0 * s) / std::tanh(3.0);
    }
    const double mix = std::clamp(p.shape + p.shapeCv / 10.0, 0.0, 1.0);
    lastOut = 5.0 * ((1.0 - mix) * s + mix * endpoint);
    return lastOut;
  }

  double triangle() const { return lastTri; }
  double sine() const { return lastSine; }
  double output() const { return lastOut; }
  double fmState() const { return fmHp; }

private:
  double fs = 192000.0, scaleError = 0.0;
  double fmHp = 0.0, fmPrev = 0.0;
  double lastTri = 0.0, lastSine = 0.0, lastOut = 0.0;
};

class Dual258
{
public:
  Osc258 osc[2];

  void setup(double sampleRate, Rng* rng)
  {
    osc[0].setup(sampleRate, Shape258::SineSaw, rng);
    osc[1].setup(sampleRate, Shape258::SineSquare, rng);
  }
  void setSampleRate(double sampleRate)
  {
    osc[0].setSampleRate(sampleRate);
    osc[1].setSampleRate(sampleRate);
  }
  void reset() { for (auto& o : osc) o.reset(); }
  void step(const Osc258Params (&p)[2])
  {
    for (int k = 0; k < 2; ++k) osc[k].step(p[k]);
  }
};

} // namespace boucla
