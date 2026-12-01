// EVRY-1 renders at 96 kHz (kSR): this converts the internal
// stream to the host rate (44.1, 88.2, 96 kHz...). Windowed sinc (Kaiser),
// 2 x 24 taps, 512 phases linearly interpolated, cutoff below the lower of
// the two Nyquist frequencies. At 96 kHz it is bypassed (no latency).
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "Real.h"

namespace evry
{

class Resampler
{
public:
  static constexpr int kHalf = 24, kTaps = 2 * kHalf, kPhases = 512, kHist = 4096, kMask = kHist - 1;

  void prepare(double inRate, double outRate)
  {
    step = inRate / outRate;
    bypass = std::abs(step - 1.0) < 1e-9;
    const double fc = 0.5 * std::min(1.0, outRate / inRate) * 0.91; // cycles per input sample
    const double beta = 8.6;
    auto i0 = [](double x) {
      double sum = 1.0, term = 1.0;
      for (int k = 1; k < 40; ++k)
      {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
      }
      return sum;
    };
    table.assign(size_t((kPhases + 1) * kTaps), 0.0);
    for (int ph = 0; ph <= kPhases; ++ph)
    {
      const double t = double(ph) / kPhases;
      double sum = 0.0;
      double h[kTaps];
      for (int m = 0; m < kTaps; ++m)
      {
        const double u = t + double(kHalf - 1 - m); // distance to tap m
        const double x = 2.0 * fc * u;
        const double sinc = std::abs(x) < 1e-12 ? 1.0 : std::sin(3.141592653589793 * x) / (3.141592653589793 * x);
        const double r = u / kHalf;
        const double w = std::abs(r) < 1.0 ? i0(beta * std::sqrt(1.0 - r * r)) / i0(beta) : 0.0;
        h[m] = sinc * w;
        sum += h[m];
      }
      for (int m = 0; m < kTaps; ++m) table[size_t(ph * kTaps + m)] = h[m] / sum;
    }
    reset();
  }
  void reset()
  {
    std::fill(std::begin(hl), std::end(hl), 0.0);
    std::fill(std::begin(hr), std::end(hr), 0.0);
    wr = 0;
    pos = 0.0;
    avail = 0;
  }
  bool isBypassed() const { return bypass; }
  // input samples needed before n more outputs can be produced
  int needed(int n) const
  {
    const double last = pos + step * double(n - 1);
    const int need = int(std::floor(last)) + kHalf + 1 - avail;
    return std::max(0, need);
  }
  void push(Real l, Real r)
  {
    hl[wr & kMask] = l;
    hr[wr & kMask] = r;
    ++wr;
    ++avail;
  }
  // one output sample (needed() inputs must have been pushed)
  void pull(Real& l, Real& r)
  {
    const int base = int(std::floor(pos));
    const double frac = pos - double(base);
    const double p = frac * kPhases;
    const int ph = std::min(int(p), kPhases - 1);
    const double pf = p - ph;
    const double* h0 = &table[size_t(ph * kTaps)];
    const double* h1 = h0 + kTaps;
    // input index of tap 0: base - (kHalf - 1), relative to the oldest of avail
    const long start = long(wr) - long(avail) + base - (kHalf - 1);
    double sl = 0.0, sr = 0.0;
    for (int m = 0; m < kTaps; ++m)
    {
      const double h = h0[m] + pf * (h1[m] - h0[m]);
      const long idx = start + m;
      sl += h * hl[idx & kMask];
      sr += h * hr[idx & kMask];
    }
    l = Real(sl);
    r = Real(sr);
    pos += step;
    // drop the inputs no tap will read again
    const int drop = std::max(0, int(std::floor(pos)) - kHalf);
    if (drop > 0)
    {
      pos -= drop;
      avail -= drop;
    }
  }

private:
  std::vector<double> table;
  double hl[kHist]{}, hr[kHist]{};
  long wr = 0;
  int avail = 0;
  double pos = 0.0, step = 1.0;
  bool bypass = true;
};

} // namespace evry
