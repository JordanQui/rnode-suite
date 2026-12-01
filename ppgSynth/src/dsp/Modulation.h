// Modulation sources: the PPG envelopes and LFO.
//
// The PPG Wave computes its envelopes in software and sends them through a
// DAC: in "PPG Steps" mode the envelopes advance in 2 ms ticks and their
// output is rounded to 8 bits (fast decays and the wave sweeps they drive
// move in audible steps). "Smooth" runs them at the control rate.
#pragma once

#include "Analog.h"
#include "Params.h"

namespace ppg
{

struct PpgEnvelope
{
  enum Stage { kStIdle, kStAttack, kStDecay, kStSustain, kStRelease };
  static constexpr double kTick = 0.002;
  Stage stage = kStIdle;
  double v = 0., out = 0., tickAcc = 0.;

  void reset()
  {
    stage = kStIdle;
    v = out = 0.;
    tickAcc = 0.;
  }
  void gateOn()
  {
    stage = kStAttack; // from the current level (a stolen voice does not click)
    tickAcc = kTick;   // first tick right away
  }
  void gateOff()
  {
    if (stage != kStIdle) stage = kStRelease;
  }
  bool idle() const { return stage == kStIdle; }

  // times in seconds, sustain 0..1. Attack is linear, decay and release are
  // exponential (time = to ~ -60 dB for the release).
  double process(double a, double d, double s, double r, double dt, bool stepped)
  {
    if (!stepped)
    {
      advance(a, d, s, r, dt);
      out = v;
      return out;
    }
    tickAcc += dt;
    while (tickAcc >= kTick)
    {
      tickAcc -= kTick;
      advance(a, d, s, r, kTick);
      out = std::round(v * 255.) / 255.;
    }
    if (stage == kStIdle) out = 0.;
    return out;
  }

private:
  void advance(double a, double d, double s, double r, double dt)
  {
    switch (stage)
    {
      case kStIdle: v = 0.; break;
      case kStAttack:
        v += dt / std::max(a, 1e-4);
        if (v >= 1.)
        {
          v = 1.;
          stage = kStDecay;
        }
        break;
      case kStDecay:
        v = s + (v - s) * std::exp(-dt * 5. / std::max(d, 1e-4));
        if (std::abs(v - s) < 1e-4)
        {
          v = s;
          stage = kStSustain;
        }
        break;
      case kStSustain: v += (s - v) * (1. - std::exp(-dt / 0.01)); break;
      case kStRelease:
        v *= std::exp(-dt * 6.9 / std::max(r, 1e-4));
        if (v < 1e-4)
        {
          v = 0.;
          stage = kStIdle;
        }
        break;
    }
  }
};

// LFO: phase 0..1, shapes of the PPG (triangle, saw down / up, square, sample
// & hold) + sine
struct Lfo
{
  double phase = 0., held = 0.;
  Rng rng;

  void restart(double ph = 0.)
  {
    phase = ph;
    held = rng.bipolar();
  }

  // free running: advances by hz * dt
  void advance(double hz, double dt)
  {
    phase += hz * dt;
    if (phase >= 1.)
    {
      phase -= std::floor(phase);
      held = rng.bipolar();
    }
  }

  // tempo sync: the phase is given (song position), S&H on every wrap
  void setPhase(double ph)
  {
    if (ph < phase) held = rng.bipolar();
    phase = ph;
  }

  double value(int shape) const
  {
    switch (shape)
    {
      case kLfoTri: return phase < 0.25 ? 4. * phase : (phase < 0.75 ? 2. - 4. * phase : 4. * phase - 4.);
      case kLfoSawDown: return 1. - 2. * phase;
      case kLfoSawUp: return 2. * phase - 1.;
      case kLfoSquare: return phase < 0.5 ? 1. : -1.;
      case kLfoSH: return held;
      default: return sin2pi(phase);
    }
  }
};

} // namespace ppg
