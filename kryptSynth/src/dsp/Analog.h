// Small DSP helpers shared by the engine (from granuSynth / evoPlugin):
//  - fast tanh, table sine, random generator, hash noise;
//  - SvfLowpass  : zero delay feedback state variable low-pass (TPT), the
//                  Krypt sampler filter: 12 dB, resonance, gently saturated
//                  band state so that high resonance stays musical;
//  - halfband FIR taps (mip levels of the samples);
//  - DC blocker.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace krypt
{

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float clampf(float x, float a, float b) { return std::min(std::max(x, a), b); }

// bounded tanh: Pade approximant, clamped where it reaches 1
inline float fastTanh(float x)
{
  x = clampf(x, -3.f, 3.f);
  const float x2 = x * x;
  return x * (27.f + x2) / (27.f + 9.f * x2);
}

// sin(2 pi phase) from a 4096 point table (error ~ -130 dB)
struct SineTable
{
  static constexpr int kSize = 4096;
  float t[kSize + 1];
  SineTable()
  {
    for (int i = 0; i <= kSize; ++i) t[i] = float(std::sin(6.283185307179586 * double(i) / double(kSize)));
  }
};
inline float sin2pi(float phase)
{
  static const SineTable table;
  phase -= std::floor(phase);
  const float p = phase * float(SineTable::kSize);
  const int i = std::min(int(p), SineTable::kSize - 1);
  const float f = p - float(i);
  return table.t[i] + f * (table.t[i + 1] - table.t[i]);
}

struct Rng
{
  uint32_t s = 0x3779B97Fu;
  float bipolar()
  {
    s = s * 1664525u + 1013904223u;
    return float(int32_t(s)) * 4.6566129e-10f;
  }
  float unipolar() { return 0.5f + 0.5f * bipolar(); }
  uint32_t next()
  {
    s = s * 1664525u + 1013904223u;
    return s;
  }
};

// stateless noise: same value for the same (index, seed), -1..1
inline float hashNoise(int64_t index, uint32_t seed)
{
  uint64_t x = uint64_t(index) * 0x9E3779B97F4A7C15ull + uint64_t(seed) * 0xBF58476D1CE4E5B9ull;
  x ^= x >> 31;
  x *= 0x94D049BB133111EBull;
  x ^= x >> 29;
  return float(int32_t(uint32_t(x >> 32))) * 4.6566129e-10f;
}

// ---------------------------------------------------------------------------
// TPT state variable low-pass (Simper / Zavalishin), 12 dB/oct. res 0 = flat
// (Butterworth), 1 = near self oscillation.
struct SvfLowpass
{
  float s1 = 0.f, s2 = 0.f;
  void reset() { s1 = s2 = 0.f; }

  static float gOf(float cutoffHz, float sr) { return std::tan(kPi * clampf(cutoffHz, 10.f, 0.45f * sr) / sr); }
  static float kOf(float res) { return 1.4142136f - 1.38f * clampf(res, 0.f, 1.f); }

  float process(float x, float g, float k)
  {
    const float hp = (x - (k + g) * s1 - s2) / (1.f + g * (k + g));
    const float v1 = g * hp;
    const float bp = v1 + s1;
    s1 = bp + v1;
    // saturating integrator: the resonance compresses instead of exploding
    s1 = 2.f * fastTanh(0.5f * s1);
    const float v2 = g * bp;
    const float lp = v2 + s2;
    s2 = lp + v2;
    return lp;
  }
};

// ---------------------------------------------------------------------------
// Halfband FIR (Kaiser windowed sinc), linear phase, DC gain 1. h has 2M+1
// taps; M odd: every even offset from the centre is zero.
inline std::vector<double> halfbandTaps(int M, double beta)
{
  const int N = 2 * M + 1;
  auto i0 = [](double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 40; ++k)
    {
      term *= (x / (2.0 * k)) * (x / (2.0 * k));
      sum += term;
    }
    return sum;
  };
  std::vector<double> h(size_t(N), 0.0);
  double side = 0.0;
  for (int j = 0; j < N; ++j)
  {
    const int k = j - M;
    if (k == 0 || (k % 2) == 0) continue;
    const double r = double(k) / double(M + 1);
    const double w = i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(beta);
    h[size_t(j)] = std::sin(3.14159265358979 * k / 2.0) / (3.14159265358979 * k) * w;
    side += h[size_t(j)];
  }
  for (auto& v : h) v *= 0.5 / side;
  h[size_t(M)] = 0.5;
  return h;
}

// DC blocker, ~10 Hz
struct DcBlocker
{
  float x1 = 0.f, y1 = 0.f, r = 0.9987f;
  void prepare(float sr) { r = 1.f - kTwoPi * 10.f / sr; }
  void reset() { x1 = y1 = 0.f; }
  float process(float x)
  {
    const float y = x - x1 + r * y1;
    x1 = x;
    y1 = y;
    return y;
  }
};

} // namespace krypt
