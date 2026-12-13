// Double-precision halfband FIR decimation cascade (x2, x4, x8, x16), from the RNODE suite (bouclaSynth/src/dsp/Oversampling.h).
// Each stage: linear-phase halfband, Kaiser window. The last stage (down to the
// host rate) carries the real anti-aliasing requirement and is long; earlier
// stages only need to protect the band that the following stages fold.
// Group delay is reported for latency compensation.
#pragma once

#include <cmath>
#include <vector>

namespace serge
{

class HalfbandDecimator
{
public:
  // halfLen: odd number of taps on each side of the centre. beta: Kaiser.
  void design(int halfLen, double beta)
  {
    if (halfLen % 2 == 0) ++halfLen;
    M = halfLen;
    N = 2 * M + 1;
    auto i0 = [](double x) {
      double sum = 1.0, term = 1.0;
      for (int k = 1; k < 60; ++k)
      {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
      }
      return sum;
    };
    taps.clear();
    offs.clear();
    double side = 0.0;
    std::vector<double> h(size_t(N), 0.0);
    for (int j = 0; j < N; ++j)
    {
      const int k = j - M;
      if (k == 0 || (k % 2) == 0) continue;
      const double r = double(k) / double(M + 1);
      const double w = i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(beta);
      h[size_t(j)] = std::sin(3.14159265358979323846 * k / 2.0) / (3.14159265358979323846 * k) * w;
      side += h[size_t(j)];
    }
    for (int j = 0; j < N; ++j)
      if (h[size_t(j)] != 0.0)
      {
        taps.push_back(h[size_t(j)] * 0.5 / side); // DC gain exactly 1
        offs.push_back(j);
      }
    hist.assign(size_t(2 * N), 0.0);
    pos = 0;
  }
  void reset()
  {
    std::fill(hist.begin(), hist.end(), 0.0);
    pos = 0;
  }
  // two input samples -> one output sample
  double process(double a, double b)
  {
    push(a);
    push(b);
    const double* newest = hist.data() + pos + N;
    double y = 0.5 * newest[-M];
    for (size_t t = 0; t < taps.size(); ++t) y += taps[t] * newest[-offs[t]];
    return y;
  }
  // group delay in input samples
  double delay() const { return double(M); }

private:
  void push(double x)
  {
    pos = pos + 1 >= N ? 0 : pos + 1;
    hist[size_t(pos)] = x;
    hist[size_t(pos + N)] = x;
  }
  int M = 1, N = 3, pos = 0;
  std::vector<double> taps;
  std::vector<int> offs;
  std::vector<double> hist;
};

// Cascade from fs*factor down to fs.
class Decimator
{
public:
  void setup(int ratioToHost, bool high)
  {
    stages.clear();
    nStages = 0;
    for (int f = ratioToHost; f > 1; f /= 2) ++nStages;
    stages.resize(size_t(nStages));
    // stage 0 runs at the highest rate. The last stage gets the long filter.
    for (int s = 0; s < nStages; ++s)
    {
      const bool last = s == nStages - 1;
      if (last)
        stages[size_t(s)].design(high ? 95 : 63, high ? 12.0 : 10.0); // >120 / >100 dB
      else
        stages[size_t(s)].design(high ? 23 : 15, high ? 11.0 : 9.0);
    }
    buf.assign(size_t(ratioToHost), 0.0);
    factor = ratioToHost;
  }
  void reset()
  {
    for (auto& s : stages) s.reset();
  }
  int ratio() const { return factor; }
  // in: `factor` samples, returns one
  double process(const double* in)
  {
    if (factor == 1) return in[0];
    int n = factor;
    for (int i = 0; i < n; ++i) buf[size_t(i)] = in[i];
    for (int s = 0; s < nStages; ++s)
    {
      for (int i = 0; i < n / 2; ++i) buf[size_t(i)] = stages[size_t(s)].process(buf[size_t(2 * i)], buf[size_t(2 * i + 1)]);
      n /= 2;
    }
    return buf[0];
  }
  // total group delay, in output (host-rate) samples
  double latency() const
  {
    double d = 0.0;
    double scale = 1.0 / factor;
    for (int s = 0; s < nStages; ++s)
    {
      d += stages[size_t(s)].delay() * scale;
      scale *= 2.0;
    }
    return d;
  }

private:
  std::vector<HalfbandDecimator> stages;
  std::vector<double> buf;
  int nStages = 0, factor = 1;
};

} // namespace serge
