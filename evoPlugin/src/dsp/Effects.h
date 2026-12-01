// Effects after the Evolver output (not on the hardware), and the
// decimators of the oversampled engine.
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "Modules.h"

namespace evo
{

// ---------------------------------------------------------------------------
// Halfband FIR decimator (Kaiser windowed sinc), /2. Linear phase.
class HalfbandDecimator
{
public:
  // halfLen: taps on each side of the centre (odd). beta: Kaiser window.
  void design(int halfLen, double beta)
  {
    M = halfLen;
    N = 2 * M + 1;
    auto i0 = [](double x) {
      double sum = 1.0, term = 1.0;
      for (int k = 1; k < 40; ++k)
      {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
      }
      return sum;
    };
    taps.clear();
    offsets.clear();
    double side = 0.0;
    std::vector<double> h(size_t(N), 0.0);
    for (int j = 0; j < N; ++j)
    {
      const int k = j - M;
      if (k == 0 || (k % 2) == 0) continue;
      const double r = double(k) / double(M + 1);
      const double w = i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(beta);
      h[size_t(j)] = std::sin(3.14159265358979 * k / 2.0) / (3.14159265358979 * k) * w;
      side += h[size_t(j)];
    }
    for (int j = 0; j < N; ++j)
      if (h[size_t(j)] != 0.0)
      {
        taps.push_back(float(h[size_t(j)] * 0.5 / side)); // DC gain exactly 1
        offsets.push_back(j);
      }
    hist.assign(size_t(2 * N), 0.f);
    pos = 0;
  }

  void reset()
  {
    std::fill(hist.begin(), hist.end(), 0.f);
    pos = 0;
  }

  // in: 2n samples, out: n samples (in-place allowed)
  void process(const float* in, float* out, int n)
  {
    for (int i = 0; i < n; ++i)
    {
      push(in[2 * i]);
      push(in[2 * i + 1]);
      const float* newest = hist.data() + pos + N; // x[t - j] = newest[-j]
      float y = 0.5f * newest[-M];
      for (size_t t = 0; t < taps.size(); ++t) y += taps[t] * newest[-offsets[t]];
      out[i] = y;
    }
  }

private:
  void push(float x)
  {
    pos = pos + 1 >= N ? 0 : pos + 1;
    hist[size_t(pos)] = x;
    hist[size_t(pos + N)] = x;
  }

  int M = 1, N = 3, pos = 0;
  std::vector<float> taps;
  std::vector<int> offsets;
  std::vector<float> hist;
};

// ---------------------------------------------------------------------------
// Juno-60 style chorus: two bucket brigade lines swept in antiphase by a
// triangle LFO, left = dry + line 1, right = dry + line 2.
//   I    : 0.513 Hz, 1.66 .. 5.35 ms
//   II   : 0.863 Hz, 1.66 .. 5.35 ms
//   I+II : 9.75 Hz,  3.3 .. 3.7 ms (fast, shallow)
// The BBD path has its AC coupling (the bass stays dry and centred), its
// anti-alias / reconstruction low-pass, a soft compander saturation and a
// little hiss. Mix 100 % = the Juno: dry + BBD at the same level.
struct JunoChorus
{
  std::vector<float> buf[2];
  int size = 0, w = 0;
  float sr = 48000.f;
  float phase = 0.f;
  float center = 3.5f, depth = 1.85f, rate = 0.513f, mixSm = 0.f;
  // filter states and coefficients in double (120 Hz one-pole and biquad
  // poles sit close to 1 at high engine rates)
  double pre[2]{}, hp[2]{};
  double hpCoef = 0.0;
  double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
  double z1[2]{}, z2[2]{};
  double preCoef = 0.0;
  float smooth = 0.f;
  uint32_t seed = 0x2545F491u;

  void prepare(float sampleRate)
  {
    sr = sampleRate;
    size = int(sr * 0.012f) + 8;
    for (auto& b : buf) b.assign(size_t(size), 0.f);
    w = 0;
    constexpr double kTwoPiD = 6.283185307179586;
    const double srd = sr;
    preCoef = 1.0 - std::exp(-kTwoPiD * 12000.0 / srd);
    hpCoef = 1.0 - std::exp(-kTwoPiD * 120.0 / srd);
    smooth = 1.f - std::exp(-1.f / (0.03f * sr));
    // RBJ low-pass, 8.5 kHz, Q 0.707 (BBD reconstruction filter)
    const double w0 = kTwoPiD * std::min(8500.0, 0.45 * srd) / srd;
    const double alpha = std::sin(w0) / (2.0 * 0.70710678);
    const double c = std::cos(w0);
    const double a0 = 1.0 + alpha;
    b0 = (1.0 - c) * 0.5 / a0;
    b1 = (1.0 - c) / a0;
    b2 = b0;
    a1 = -2.0 * c / a0;
    a2 = (1.0 - alpha) / a0;
    reset();
  }

  void reset()
  {
    for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f);
    for (int c = 0; c < 2; ++c) pre[c] = hp[c] = z1[c] = z2[c] = 0.0;
    mixSm = 0.f;
  }

  float read(int ch, float delaySamples) const
  {
    float rp = float(w) - delaySamples;
    if (rp < 0.f) rp += float(size);
    const int i0 = int(rp);
    const int i1 = i0 + 1 >= size ? 0 : i0 + 1;
    const float f = rp - float(i0);
    const auto& b = buf[ch];
    return b[size_t(i0)] + f * (b[size_t(i1)] - b[size_t(i0)]);
  }

  void process(float* l, float* r, int n, int mode, float mix)
  {
    static const float rates[4] = {0.513f, 0.513f, 0.863f, 9.75f};
    static const float centers[4] = {3.505f, 3.505f, 3.505f, 3.5f};
    static const float depths[4] = {1.845f, 1.845f, 1.845f, 0.2f};
    const int m = std::clamp(mode, 0, 3);
    const float targetMix = m == 0 ? 0.f : clampf(mix, 0.f, 1.f);
    if (m == 0 && mixSm < 1e-5f)
    {
      mixSm = 0.f;
      return;
    }
    const float msToSamples = 0.001f * sr;
    for (int i = 0; i < n; ++i)
    {
      mixSm += smooth * (targetMix - mixSm);
      center += smooth * (centers[m] - center);
      depth += smooth * (depths[m] - depth);
      rate += smooth * (rates[m] - rate);
      phase += rate / sr;
      if (phase >= 1.f) phase -= 1.f;
      const float tri = 4.f * std::abs(phase - 0.5f) - 1.f;
      const float d[2] = {(center + depth * tri) * msToSamples, (center - depth * tri) * msToSamples};
      float* io[2] = {l + i, r + i};
      seed = seed * 1664525u + 1013904223u;
      const float hiss = float(int32_t(seed)) * 4.6566e-10f * 1e-4f;
      for (int c = 0; c < 2; ++c)
      {
        const float x = *io[c];
        pre[c] += preCoef * (double(x) - pre[c]);
        buf[c][size_t(w)] = float(pre[c]);
        // compander / BBD saturation, then the reconstruction filter
        const double v = double(fastTanh(1.4f * read(c, d[c])) * (1.f / 1.4f) + hiss);
        double y = b0 * v + z1[c];
        z1[c] = b1 * v - a1 * y + z2[c];
        z2[c] = b2 * v - a2 * y;
        hp[c] += hpCoef * (y - hp[c]);
        y -= hp[c];
        *io[c] = x + float(y) * mixSm;
      }
      if (++w >= size) w = 0;
    }
  }
};

// ---------------------------------------------------------------------------
// Haas delay: one channel delayed by 0..30 ms (precedence effect widening).
struct HaasDelay
{
  std::vector<float> buf[2];
  int size = 0, w = 0;
  float sr = 48000.f, cur = 0.f, smooth = 0.f;

  void prepare(float sampleRate)
  {
    sr = sampleRate;
    size = int(sr * 0.04f) + 8; // 30 ms + modulation headroom
    for (auto& b : buf) b.assign(size_t(size), 0.f);
    smooth = 1.f - std::exp(-1.f / (0.05f * sr));
    reset();
  }

  void reset()
  {
    for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f);
    w = 0;
    cur = 0.f;
  }

  // ms: delay time, side: 0 delays the left channel, 1 the right one
  void process(float* l, float* r, int n, float ms, int side)
  {
    const float target = clampf(ms, 0.f, 35.f) * 0.001f * sr;
    float* ch[2] = {l, r};
    const int s = side ? 1 : 0;
    for (int i = 0; i < n; ++i)
    {
      cur += smooth * (target - cur);
      buf[0][size_t(w)] = l[i];
      buf[1][size_t(w)] = r[i];
      if (cur > 1e-3f)
      {
        float rp = float(w) - cur;
        if (rp < 0.f) rp += float(size);
        const int i0 = int(rp);
        const int i1 = i0 + 1 >= size ? 0 : i0 + 1;
        const float f = rp - float(i0);
        const auto& b = buf[s];
        ch[s][i] = b[size_t(i0)] + f * (b[size_t(i1)] - b[size_t(i0)]);
      }
      if (++w >= size) w = 0;
    }
  }
};

// ---------------------------------------------------------------------------
// Analog output stage of the Evolver (DAC -> output op-amps / coupling
// caps), at the host rate, scaled by the Analog Character amount: a slight
// lift of the low end (~+0.6 dB around 90 Hz at nominal) and a gentle top
// roll-off (high shelf, ~-1 dB from ~14 kHz). amount 0 = bypass.
struct AnalogOutput
{
  struct Biquad
  {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1[2]{}, z2[2]{};
    double process(double x, int c)
    {
      const double y = b0 * x + z1[c];
      z1[c] = b1 * x - a1 * y + z2[c];
      z2[c] = b2 * x - a2 * y;
      return y;
    }
    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }
  };
  Biquad low, high;
  float lastAmount = -1.f, lastSr = 0.f;

  // RBJ cookbook peaking / high shelf (S = 1)
  static void peak(Biquad& q, double sr, double f, double Q, double dB)
  {
    const double A = std::pow(10.0, dB / 40.0), w = 6.283185307179586 * f / sr;
    const double al = std::sin(w) / (2.0 * Q), cw = std::cos(w), a0 = 1.0 + al / A;
    q.b0 = (1.0 + al * A) / a0;
    q.b1 = -2.0 * cw / a0;
    q.b2 = (1.0 - al * A) / a0;
    q.a1 = -2.0 * cw / a0;
    q.a2 = (1.0 - al / A) / a0;
  }
  static void highShelf(Biquad& q, double sr, double f, double dB)
  {
    const double A = std::pow(10.0, dB / 40.0), w = 6.283185307179586 * f / sr;
    const double cw = std::cos(w), al = std::sin(w) / 2.0 * std::sqrt(2.0), sA = 2.0 * std::sqrt(A) * al;
    const double a0 = (A + 1.0) - (A - 1.0) * cw + sA;
    q.b0 = A * ((A + 1.0) + (A - 1.0) * cw + sA) / a0;
    q.b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw) / a0;
    q.b2 = A * ((A + 1.0) + (A - 1.0) * cw - sA) / a0;
    q.a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw) / a0;
    q.a2 = ((A + 1.0) - (A - 1.0) * cw - sA) / a0;
  }

  void reset()
  {
    low.reset();
    high.reset();
  }

  // amount: 0..2 (1 = nominal)
  void process(float* l, float* r, int n, float amount, float sr)
  {
    if (amount <= 0.f)
    {
      if (lastAmount != 0.f) reset();
      lastAmount = 0.f;
      return;
    }
    if (amount != lastAmount || sr != lastSr)
    {
      lastAmount = amount;
      lastSr = sr;
      peak(low, sr, 90.0, 0.7, 0.6 * amount);
      highShelf(high, sr, std::min(14000.0, 0.4 * double(sr)), -1.0 * amount);
    }
    for (int i = 0; i < n; ++i)
    {
      l[i] = float(high.process(low.process(double(l[i]), 0), 0));
      r[i] = float(high.process(low.process(double(r[i]), 1), 1));
    }
  }
};

} // namespace evo
