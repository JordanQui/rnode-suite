// Halfband FIR decimator of the oversampled engine (from evoPlugin, via pearlSynth).
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "Real.h"

namespace snr
{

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
        taps.push_back(real(h[size_t(j)] * 0.5 / side)); // DC gain exactly 1
        offsets.push_back(j);
      }
    hist.assign(size_t(2 * N), 0.0);
    pos = 0;
  }

  void reset()
  {
    std::fill(hist.begin(), hist.end(), 0.0);
    pos = 0;
  }

  // in: 2n samples, out: n samples (in-place allowed)
  void process(const real* in, real* out, int n)
  {
    for (int i = 0; i < n; ++i)
    {
      push(in[2 * i]);
      push(in[2 * i + 1]);
      const real* newest = hist.data() + pos + N; // x[t - j] = newest[-j]
      real y = 0.5 * newest[-M];
      for (size_t t = 0; t < taps.size(); ++t) y += taps[t] * newest[-offsets[t]];
      out[i] = y;
    }
  }

private:
  void push(real x)
  {
    pos = pos + 1 >= N ? 0 : pos + 1;
    hist[size_t(pos)] = x;
    hist[size_t(pos + N)] = x;
  }

  int M = 1, N = 3, pos = 0;
  std::vector<real> taps;
  std::vector<int> offsets;
  std::vector<real> hist;
};

} // namespace snr
