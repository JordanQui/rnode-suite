// Band limited read of a recorded sound at a fractional position, shared by the
// sample players of the suite (GranuSynth, KryptSynth).
//
// Windowed sinc (Kaiser), 12 points, 256 phases, linear interpolation between
// phases. It replaces a 4 point Hermite polynomial. Measured on a transposed
// sine at 44.1 kHz (images and aliases under the note): 5 kHz -46 -> -66 dB,
// 8 kHz -33 -> -73 dB, 12 kHz -22 -> -69 dB, 15 kHz -15 -> -63 dB. That residue
// was a grain on every bright sound that was not played at its own pitch.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rnode
{

class SincReader
{
public:
  static constexpr int kTaps = 12, kHalf = kTaps / 2, kPhases = 256;

  // f: fraction 0..1 after sample d[0]. Reads d[-5] .. d[6].
  static inline float read(const float* d, double f)
  {
    float h[kTaps];
    kernel(f, h);
    return dot(d - (kHalf - 1), h);
  }
  static inline void read2(const float* a, const float* b, double f, float& l, float& r)
  {
    float h[kTaps];
    kernel(f, h);
    l = dot(a - (kHalf - 1), h);
    r = dot(b - (kHalf - 1), h);
  }
  // call once off the audio thread: the table is built on first use
  static void warmUp() { (void)table(); }

private:
  using Table = std::array<std::array<float, kTaps>, kPhases + 1>;

  static inline void kernel(double f, float* h)
  {
    const Table& t = table();
    const double p = f * kPhases;
    const int i = std::min(int(p), kPhases - 1);
    const float q = float(p - i);
    const float *a = t[size_t(i)].data(), *b = t[size_t(i) + 1].data();
    for (int k = 0; k < kTaps; ++k) h[k] = a[k] + q * (b[k] - a[k]);
  }
  static inline float dot(const float* x, const float* h)
  {
    float s[4]{};
    for (int k = 0; k < kTaps; k += 4)
      for (int j = 0; j < 4; ++j) s[j] += x[k + j] * h[k + j];
    return (s[0] + s[2]) + (s[1] + s[3]);
  }
  static const Table& table()
  {
    static const Table t = [] {
      auto i0 = [](double x) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k)
        {
          term *= (x / (2.0 * k)) * (x / (2.0 * k));
          sum += term;
        }
        return sum;
      };
      constexpr double kPi = 3.14159265358979323846, kBeta = 6.0, kCut = 0.94;
      Table out{};
      for (int p = 0; p <= kPhases; ++p)
      {
        const double f = double(p) / kPhases;
        double sum = 0.0, h[kTaps];
        for (int k = 0; k < kTaps; ++k)
        {
          const double u = double(k - (kHalf - 1)) - f, x = kPi * kCut * u, r = u / kHalf;
          h[k] = (std::abs(x) < 1e-12 ? 1.0 : std::sin(x) / x) * i0(kBeta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(kBeta);
          sum += h[k];
        }
        for (int k = 0; k < kTaps; ++k) out[size_t(p)][size_t(k)] = float(h[k] / sum);
      }
      return out;
    }();
    return t;
  }
};

} // namespace rnode
