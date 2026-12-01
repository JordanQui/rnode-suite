// Modulation sources evaluated at control rate: analog-style ADSR (RC
// charge / discharge, like the envelopes of metaSynth) and LFOs.
#pragma once

#include "Analog.h"
#include "Params.h"

namespace granu
{

struct Adsr
{
  enum Stage { kStIdle, kStAttack, kStDecay, kStSustain, kStRelease };
  Stage stage = kStIdle;
  double v = 0.0;

  void reset() { stage = kStIdle; v = 0.0; }
  void gateOn() { stage = kStAttack; } // from the current level (no click)
  void gateOff()
  {
    if (stage != kStIdle) stage = kStRelease;
  }
  bool idle() const { return stage == kStIdle; }

  // times in seconds, sustain 0..1
  double process(double a, double d, double s, double r, double dt)
  {
    switch (stage)
    {
      case kStIdle: v = 0.0; break;
      case kStAttack:
      {
        // RC towards 1.3, reaches 1 after ~a (fast analog-like attack)
        const double tau = std::max(a, 1e-4) / 1.466;
        v = 1.3 + (v - 1.3) * std::exp(-dt / tau);
        if (v >= 1.0)
        {
          v = 1.0;
          stage = kStDecay;
        }
        break;
      }
      case kStDecay:
        v = s + (v - s) * std::exp(-dt * 5.0 / std::max(d, 1e-4));
        if (std::abs(v - s) < 1e-4) stage = kStSustain;
        break;
      case kStSustain: v += (s - v) * (1.0 - std::exp(-dt / 0.01)); break;
      case kStRelease:
        v *= std::exp(-dt * 6.9 / std::max(r, 1e-4));
        if (v < 1e-4)
        {
          v = 0.0;
          stage = kStIdle;
        }
        break;
    }
    return v;
  }
};

struct Lfo
{
  double phase = 0.0, value = 0.0, held = 0.0, from = 0.0, to = 0.0;
  double lastCycle = -1.0;
  Rng rng;

  void restart()
  {
    phase = 0.0;
    newCycle();
  }

  // free rate (Hz)
  double process(int shape, double hz, double dt)
  {
    phase += hz * dt;
    if (phase >= 1.0)
    {
      phase -= std::floor(phase);
      newCycle();
    }
    return shapeValue(shape);
  }

  // locked to a position in cycles (tempo sync: song position / division)
  double processAt(int shape, double cycles)
  {
    const double c = std::floor(cycles);
    if (std::abs(c - lastCycle) > 0.5) newCycle(); // also after a jump / loop of the song
    lastCycle = c;
    phase = double(cycles - c);
    return shapeValue(shape);
  }

private:
  void newCycle()
  {
    held = rng.bipolar();
    from = to;
    to = rng.bipolar();
  }

  double shapeValue(int shape)
  {
    switch (shape)
    {
      case kLfoSine: value = sin2pi(phase); break;
      case kLfoTri: value = 1.0 - 4.0 * std::abs(phase - 0.5); break;
      case kLfoSaw: value = 2.0 * phase - 1.0; break;
      case kLfoRamp: value = 1.0 - 2.0 * phase; break;
      case kLfoSquare: value = phase < 0.5 ? 1.0 : -1.0; break;
      case kLfoSH: value = held; break;
      default: value = from + (to - from) * (0.5 - 0.5 * sin2pi(0.25 + 0.5 * phase)); break;
    }
    return value;
  }
};

} // namespace granu
