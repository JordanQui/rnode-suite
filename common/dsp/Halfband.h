// Oversampling bricks shared by the suite.
//
//  HalfbandDecimator / HalfbandInterpolator
//    Linear phase halfband FIR (Kaiser windowed sinc), /2 and x2. Every plug-in
//    carried its own copy of the same filter; this one is polyphase: the two
//    input phases live in two delay lines, so the side taps run over contiguous
//    memory and go four (float) or two (double) at a time. Same response, same
//    DC gain of exactly 1.
//    With halfLen = 47, beta = 9: flat to 21 kHz at 48 kHz, 90 dB from 0.56 fs.
//
//  oversamplingFactor
//    What a non-linear stage needs is a RATE, not a factor: "4x" stands for the
//    192 kHz it gives at 48 kHz, and a 192 kHz host already runs there. The
//    factor is lowered so that the engine stays at the rate of the setting, and
//    a project sounds the same and costs the same at every sample rate.
//
//  decimationDelay / oversamplingLatency
//    delay of the decimation chain, for the host to compensate.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <vector>

namespace rnode
{

// index: 0 = 1x, 1 = 2x, 2 = 4x, 3 = 8x (of 44.1 / 48 kHz)
inline int oversamplingFactor(double hostRate, int index)
{
  int f = 1 << std::max(index, 0);
  const double maxRate = 50400.0 * double(f);
  while (f > 1 && hostRate * double(f) > maxRate) f >>= 1;
  return f;
}

// Length of the next control block of an engine that renders ahead into a FIFO.
// `left` samples are wanted before the next MIDI event (or the end of the
// buffer): the blocks are cut so that they end there, and the event then acts
// where it was played. With a fixed length the notes fell on a grid of one
// block, 0.7 ms at a 1.5 kHz control rate.
inline int controlBlock(int left, int nominal, int smallest = 8)
{
  if (left >= 2 * nominal) return nominal;
  if (left > nominal) return (left + 1) / 2;
  return std::max(left, smallest);
}

// the side taps of the filter, oldest first, for a gain of 1/2 (decimator)
inline std::vector<double> halfbandSideTaps(int halfLen, double beta)
{
  const int M = halfLen;
  auto i0 = [](double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 40; ++k)
    {
      term *= (x / (2.0 * k)) * (x / (2.0 * k));
      sum += term;
    }
    return sum;
  };
  std::vector<double> h;
  double side = 0.0;
  for (int k = -M; k <= M; k += 2) // M odd: the odd distances from the centre
  {
    const double r = double(k) / double(M + 1);
    const double w = i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(beta);
    h.push_back(std::sin(3.14159265358979 * k / 2.0) / (3.14159265358979 * k) * w);
    side += h.back();
  }
  for (auto& v : h) v *= 0.5 / side;
  return h;
}

namespace detail
{
// sum of a[i] * b[i]; eight running sums, which the compiler keeps in NEON registers
template <class T>
inline T dot(const T* a, const T* b, int n)
{
  T s[8]{};
  int i = 0;
  for (; i + 8 <= n; i += 8)
    for (int k = 0; k < 8; ++k) s[k] += a[i + k] * b[i + k];
  T r = ((s[0] + s[4]) + (s[2] + s[6])) + ((s[1] + s[5]) + (s[3] + s[7]));
  for (; i < n; ++i) r += a[i] * b[i];
  return r;
}

// delay line read as contiguous memory, oldest sample first
template <class T>
struct Line
{
  std::vector<T> x;
  int n = 1, pos = 0;
  void resize(int len)
  {
    n = len;
    x.assign(size_t(2 * n), T(0));
    pos = 0;
  }
  void clear()
  {
    std::fill(x.begin(), x.end(), T(0));
    pos = 0;
  }
  void push(T v)
  {
    x[size_t(pos)] = x[size_t(pos + n)] = v;
    pos = pos + 1 >= n ? 0 : pos + 1;
  }
  const T* oldest() const { return x.data() + pos; }
};
} // namespace detail

template <class T>
class HalfbandDecimator
{
public:
  // halfLen: taps on each side of the centre (odd). Allocates.
  void design(int halfLen, double beta)
  {
    const auto h = halfbandSideTaps(halfLen, beta);
    taps.assign(h.begin(), h.end());
    late.resize(int(taps.size()));
    early.resize((halfLen - 1) / 2 + 1);
  }
  void reset()
  {
    late.clear();
    early.clear();
  }
  // in: 2n samples, out: n samples (in place allowed)
  void process(const T* in, T* out, int n)
  {
    const int k = int(taps.size());
    for (int i = 0; i < n; ++i)
    {
      early.push(in[2 * i]);
      late.push(in[2 * i + 1]);
      out[i] = T(0.5) * early.oldest()[0] + detail::dot(taps.data(), late.oldest(), k);
    }
  }
  // one output sample from two input samples
  T process(T a, T b)
  {
    early.push(a);
    late.push(b);
    return T(0.5) * early.oldest()[0] + detail::dot(taps.data(), late.oldest(), int(taps.size()));
  }
  // delay in OUTPUT samples
  double delay() const { return double(early.n - 1); }

private:
  std::vector<T> taps;
  detail::Line<T> late, early; // second / first sample of each input pair
};

template <class T>
class HalfbandInterpolator
{
public:
  void design(int halfLen, double beta)
  {
    auto h = halfbandSideTaps(halfLen, beta);
    for (auto& v : h) v *= 2.0;
    taps.assign(h.begin(), h.end());
    line.resize(int(taps.size()));
    centre = int(taps.size()) - 1 - (halfLen - 1) / 2;
  }
  void reset() { line.clear(); }
  // in: n samples, out: 2n samples. One phase is the side taps, the other a
  // pure delay.
  void process(const T* in, T* out, int n)
  {
    const int k = int(taps.size());
    for (int i = 0; i < n; ++i)
    {
      line.push(in[i]);
      out[2 * i] = detail::dot(taps.data(), line.oldest(), k);
      out[2 * i + 1] = line.oldest()[centre];
    }
  }

private:
  std::vector<T> taps;
  detail::Line<T> line;
  int centre = 0;
};

// The cascade of the circuit-level synths (Boucla, Sinthi, Serge): fs * factor
// down to fs, one output sample per call, longer filters.
class Decimator
{
public:
  void setup(int ratioToHost, bool high)
  {
    factor = ratioToHost;
    stages.clear();
    for (int f = factor; f > 1; f /= 2)
    {
      stages.emplace_back();
      if (f == 2) stages.back().design(high ? 95 : 63, high ? 12.0 : 10.0); // the last one: > 120 / > 100 dB
      else stages.back().design(high ? 23 : 15, high ? 11.0 : 9.0);
    }
    buf.assign(size_t(factor), 0.0);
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
    std::copy(in, in + factor, buf.begin());
    int n = factor;
    for (auto& s : stages) s.process(buf.data(), buf.data(), n /= 2);
    return buf[0];
  }
  // total delay, in output (host rate) samples
  double latency() const
  {
    double d = 0.0, scale = 1.0;
    for (size_t k = stages.size(); k-- > 0; scale *= 0.5) d += stages[k].delay() * scale;
    return d;
  }

private:
  std::vector<HalfbandDecimator<double>> stages; // highest rate first
  std::vector<double> buf;
  int factor = 1;
};

// Delay of a decimation chain in host samples. halves: taps per side of the
// stages, the last one (2x -> 1x) first.
inline double decimationDelay(int factor, std::initializer_list<int> halves = {47, 11, 11, 11})
{
  double d = 0.0, scale = 1.0;
  auto h = halves.begin();
  for (int f = factor; f > 1 && h != halves.end(); f >>= 1, ++h, scale *= 0.5) d += 0.5 * double(*h - 1) * scale;
  return d;
}

// what a plug-in with the usual chain tells the host
inline int oversamplingLatency(double hostRate, int index)
{
  return int(std::lround(decimationDelay(oversamplingFactor(hostRate, index))));
}

} // namespace rnode
