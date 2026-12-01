// Band limited triangle / bipolar pulse (same waveforms and levels as the
// Plaits VariableShapeOscillator they replace): naive waveform + polyBLEP
// (steps) / polyBLAMP (corners) residuals, double precision phase.
//
// Residuals come from an integrated B-spline kernel:
//  - 2 points (linear B-spline): the classic polyBLEP, flattest top end, for
//    an engine at 1x;
//  - 4 points (cubic B-spline): ~37 dB less aliasing, for an oversampled
//    engine (its gentle top end roll-off is then above the audio band).
// The kernel spans 1 (2 points) or 2 (4 points) samples before the
// discontinuity: the output is that many samples late (at the engine rate).
#pragma once

#include <algorithm>
#include <cmath>

namespace meta
{

class BlepOscillator
{
public:
  enum Shape { kTriangle, kPulse };

  void init()
  {
    phase = 0.0;
    freq = 0.f;
    pw = pwPrev = 0.5f;
    high = false;
    for (auto& b : buf) b = 0.f;
  }

  // freq: cycles per sample, ramped from the previous call over the block.
  // width: pulse width 0..1 (pulse only). wide: 4 point kernel.
  void render(Shape shape, float frequency, float width, bool wide, float* out, int n)
  {
    frequency = std::min(frequency, 0.25f);
    width = frequency >= 0.25f ? 0.5f : std::clamp(width, 2.f * frequency, 1.f - 2.f * frequency);
    if (freq <= 0.f) freq = frequency;
    const float df = (frequency - freq) / float(n);
    const float dw = (width - pw) / float(n);
    for (int i = 0; i < n; ++i)
    {
      freq += df;
      pw += dw;
      const double f = double(freq);
      phase += f;
      if (shape == kPulse)
      {
        if (!high && phase >= double(pw))
        {
          const double span = double(pwPrev - pw) + f;
          blep(float((phase - double(pw)) / std::max(span, 1e-9)), 2.f, wide);
          high = true;
        }
        if (phase >= 1.0)
        {
          phase -= 1.0;
          blep(float(phase / f), -2.f, wide);
          high = false;
          if (phase >= double(pw)) // very narrow pulse: both edges in one sample
          {
            blep(float((phase - double(pw)) / f), 2.f, wide);
            high = true;
          }
        }
        buf[2] += high ? 1.f : -1.f;
      }
      else
      {
        const float slope = 8.f * freq; // slope change at each corner, per sample
        if (!high && phase >= 0.5)
        {
          blamp(float((phase - 0.5) / f), -slope, wide);
          high = true;
        }
        if (phase >= 1.0)
        {
          phase -= 1.0;
          blamp(float(phase / f), slope, wide);
          high = false;
        }
        const float p = float(phase);
        buf[2] += high ? 3.f - 4.f * p : -1.f + 4.f * p;
      }
      pwPrev = pw;
      // buf: samples n-2, n-1, n, n+1. Nothing can reach n-2 (4 point kernel)
      // or n-1 (2 point kernel) any more.
      out[i] = wide ? buf[0] : buf[1];
      buf[0] = buf[1];
      buf[1] = buf[2];
      buf[2] = buf[3];
      buf[3] = 0.f;
    }
  }

private:
  // step of height h; t: time since the step, in samples (0..1)
  void blep(float t, float h, bool wide)
  {
    t = std::clamp(t, 0.f, 1.f);
    if (wide)
    {
      const float x0 = t - 1.f, x1 = t; // samples n-1 and n
      const float t2 = t * t, u = 1.f - t;
      buf[0] += h * (t2 * t2 * (1.f / 24.f));
      buf[1] += h * (0.5f + x0 * (2.f / 3.f) - x0 * x0 * x0 * (1.f / 3.f) - x0 * x0 * x0 * x0 * 0.125f);
      buf[2] += h * (-0.5f + x1 * (2.f / 3.f) - x1 * x1 * x1 * (1.f / 3.f) + x1 * x1 * x1 * x1 * 0.125f);
      buf[3] -= h * (u * u * u * u * (1.f / 24.f));
    }
    else
    {
      // linear B-spline: samples n-1 and n
      const float u = 1.f - t;
      buf[1] += h * (0.5f * t * t);
      buf[2] -= h * (0.5f * u * u);
    }
  }

  // slope change of s per sample; t: time since the corner, in samples
  void blamp(float t, float s, bool wide)
  {
    t = std::clamp(t, 0.f, 1.f);
    if (wide)
    {
      const float x0 = t - 1.f, x1 = t, u = 1.f - t;
      auto p5 = [](float v) { const float v2 = v * v; return v2 * v2 * v; };
      buf[0] += s * (p5(t) * (1.f / 120.f));
      buf[1] += s * (7.f / 30.f + 0.5f * x0 + x0 * x0 * (1.f / 3.f) - x0 * x0 * x0 * x0 * (1.f / 12.f) - p5(x0) * (1.f / 40.f));
      buf[2] += s * (7.f / 30.f - 0.5f * x1 + x1 * x1 * (1.f / 3.f) - x1 * x1 * x1 * x1 * (1.f / 12.f) + p5(x1) * (1.f / 40.f));
      buf[3] += s * (p5(u) * (1.f / 120.f));
    }
    else
    {
      const float u = 1.f - t;
      buf[1] += s * (t * t * t * (1.f / 6.f));
      buf[2] += s * (u * u * u * (1.f / 6.f));
    }
  }

  double phase = 0.0;
  float freq = 0.f, pw = 0.5f, pwPrev = 0.5f;
  bool high = false;
  float buf[4]{};
};

} // namespace meta
