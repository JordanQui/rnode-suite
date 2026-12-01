// Analog models, from evoPlugin / metaSynth / granuSynth:
//  - CvPath        : control voltages are produced at control rate, then go
//                    through a DAC (quantisation), pick up noise and an RC
//                    smoothing, like the Evolver CV path (the "noisy" feel);
//  - OtaLowpass    : OTA cascade with tanh stages (Huovilainen), 2/4 pole,
//                    bass kept at high resonance;
//  - Ssm2044       : the PPG voice filter: 4 pole transconductance cascade,
//                    the bass thins out as the emphasis rises, self
//                    oscillation at the top of the emphasis;
//  - SvfFilter     : zero delay feedback state variable filter with a
//                    saturating integrator (band / high pass modes);
//  - AdaaClipper   : tanh drive with first order antiderivative
//                    anti-aliasing;
//  - Drift         : slow random pitch drift of the oscillators (evo "slop");
//  - Halfband interpolator / decimator: per voice oversampling of the analog
//                    stage, decimation of the mix.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ppg
{

constexpr double kPi = 3.14159265358979;
constexpr double kTwoPi = 6.28318530717959;

inline double clampf(double x, double a, double b) { return std::min(std::max(x, a), b); }
inline double midiToHz(double note) { return 8.1757989 * std::exp2(note / 12.); }

// bounded tanh: Pade approximant, clamped where it reaches 1
inline double fastTanh(double x)
{
  x = clampf(x, -3., 3.);
  const double x2 = x * x;
  return x * (27. + x2) / (27. + 9. * x2);
}

// sin(2 pi phase) from a 4096 point table (error ~ -130 dB)
struct SineTable
{
  static constexpr int kSize = 4096;
  double t[kSize + 1];
  SineTable()
  {
    for (int i = 0; i <= kSize; ++i) t[i] = double(std::sin(6.283185307179586 * double(i) / double(kSize)));
  }
};
inline double sin2pi(double phase)
{
  static const SineTable table;
  phase -= std::floor(phase);
  const double p = phase * double(SineTable::kSize);
  const int i = std::min(int(p), SineTable::kSize - 1);
  const double f = p - double(i);
  return table.t[i] + f * (table.t[i + 1] - table.t[i]);
}

struct Rng
{
  uint32_t s = 0x3779B97Fu;
  double bipolar()
  {
    s = s * 1664525u + 1013904223u;
    return double(int32_t(s)) * 4.6566129e-10;
  }
  double unipolar() { return 0.5 + 0.5 * bipolar(); }
};

// ---------------------------------------------------------------------------
struct CvPath
{
  double y = 0.;
  double noiseLp = 0.;
  Rng rng;

  void reset(double v) { y = v; noiseLp = 0.; }

  // step: held control value. quant: DAC step (0 = none). noise: CV noise
  // amplitude. lp: RC coefficient.
  double process(double step, double quant, double noise, double lp)
  {
    double q = quant > 0. ? std::floor(step / quant + 0.5) * quant : step;
    // DAC noise has some LF emphasis once it reaches the CV
    const double w = rng.bipolar();
    noiseLp += 0.15 * (w - noiseLp);
    q += noise * (0.6 * noiseLp + 0.4 * w);
    y += lp * (q - y);
    return y;
  }
};

// ---------------------------------------------------------------------------
struct OtaLowpass
{
  double s[4]{};
  double t[4]{};
  double lastIn = 0.;

  void reset()
  {
    for (auto& v : s) v = 0.;
    for (auto& v : t) v = 0.;
    s[3] = 0.2; // a real filter never starts from perfect silence
    lastIn = 0.;
  }

  static double loopGain(double res, bool fourPole) { return fourPole ? 4.25 * std::pow(res, 1.2) : 1.75 * res; }

  // ovs: internal oversampling (1 or 2) on top of sr
  double process(double x, double cutoffHz, double k, bool fourPole, double sr, int ovs)
  {
    const double fc = clampf(cutoffHz, 5., 0.45 * sr);
    const double g = 1. - std::exp(-kTwoPi * fc / (double(ovs) * sr));
    double y = 0.;
    for (int os = 0; os < ovs; ++os)
    {
      const double in = (os == 0 && ovs > 1) ? 0.5 * (x + lastIn) : x;
      const double fb = fourPole ? s[3] : s[1];
      // passband compensation: the bass stays with the resonance up
      const double u = fastTanh(1.2 * (in * (1. + k) - k * fb));
      t[0] = fastTanh(s[0]);
      s[0] += g * (u - t[0]);
      t[0] = fastTanh(s[0]);
      t[1] = fastTanh(s[1]);
      s[1] += g * (t[0] - t[1]);
      t[1] = fastTanh(s[1]);
      if (fourPole)
      {
        t[2] = fastTanh(s[2]);
        s[2] += g * (t[1] - t[2]);
        t[2] = fastTanh(s[2]);
        t[3] = fastTanh(s[3]);
        s[3] += g * (t[2] - t[3]);
      }
      y += fourPole ? s[3] : s[1];
    }
    lastIn = x;
    return y / (double(ovs) * 1.2);
  }
};

// ---------------------------------------------------------------------------
// SSM 2044 type 24 dB low pass (PPG Wave 2.x voice filter). Same cascade as
// OtaLowpass but with the chip's behaviour: only a part of the passband loss
// is made up when the emphasis rises (thinner bass), softer input stage,
// self oscillation from ~95 % emphasis.
struct Ssm2044
{
  double s[4]{};
  double lastIn = 0.;

  void reset()
  {
    for (auto& v : s) v = 0.;
    s[3] = 0.05; // a real filter never starts from perfect silence
    lastIn = 0.;
  }

  static double loopGain(double emphasis) { return 4.3 * std::pow(clampf(emphasis, 0., 1.), 1.25); }

  // ovs: internal oversampling (1 or 2) on top of sr
  double process(double x, double cutoffHz, double k, double sr, int ovs)
  {
    const double fc = clampf(cutoffHz, 8., 0.45 * sr);
    const double g = 1. - std::exp(-kTwoPi * fc / (double(ovs) * sr));
    double y = 0.;
    for (int os = 0; os < ovs; ++os)
    {
      const double in = (os == 0 && ovs > 1) ? 0.5 * (x + lastIn) : x;
      const double u = fastTanh(0.9 * (in * (1. + 0.35 * k) - k * s[3]));
      double prev = u;
      for (int i = 0; i < 4; ++i)
      {
        s[i] += g * (prev - fastTanh(s[i]));
        prev = fastTanh(s[i]);
      }
      y += s[3];
    }
    lastIn = x;
    return y / (double(ovs) * 0.9);
  }
};

// ---------------------------------------------------------------------------
struct SvfFilter
{
  double s1 = 0., s2 = 0.;
  void reset() { s1 = s2 = 0.; }

  // res 0..1. highpass: true -> HP output, false -> BP output
  double process(double x, double cutoffHz, double res, bool highpass, double sr)
  {
    const double fc = clampf(cutoffHz, 10., 0.45 * sr);
    const double g = std::tan(kPi * fc / sr);
    const double k = 2. - 1.96 * clampf(res, 0., 1.); // damping
    const double hp = (x - (k + g) * s1 - s2) / (1. + g * (k + g));
    const double v1 = g * hp;
    const double bp = v1 + s1;
    s1 = bp + v1;
    // saturating integrator: the resonance compresses instead of exploding
    s1 = 2. * fastTanh(0.5 * s1);
    const double v2 = g * bp;
    const double lp = v2 + s2;
    s2 = lp + v2;
    return highpass ? hp : bp * (0.5 + 0.5 * k);
  }
};

// ---------------------------------------------------------------------------
struct AdaaClipper
{
  double x1 = 0.0, f1 = 0.0;

  static double logCosh(double x)
  {
    const double ax = std::abs(x);
    return ax + std::log1p(std::exp(-2.0 * ax)) - 0.6931471805599453;
  }
  void reset() { x1 = f1 = 0.0; }
  double process(double in)
  {
    const double x = double(in);
    const double f = logCosh(x);
    const double dx = x - x1;
    const double y = std::abs(dx) > 1e-6 ? (f - f1) / dx : std::tanh(0.5 * (x + x1));
    x1 = x;
    f1 = f;
    return double(y);
  }
};

// ---------------------------------------------------------------------------
// slow random walk, -1..1, new target now and then (evo "Osc Slop")
struct Drift
{
  double value = 0., target = 0.;
  Rng rng;
  double process(double dt)
  {
    if (rng.unipolar() < dt * 1.5) target = rng.bipolar();
    value += (target - value) * (1. - std::exp(-dt / 0.6));
    return value;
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

// /2 decimator
class HalfbandDecimator
{
public:
  void design(int halfLen, double beta)
  {
    M = halfLen;
    N = 2 * M + 1;
    const auto h = halfbandTaps(M, beta);
    taps.clear();
    offsets.clear();
    for (int j = 0; j < N; ++j)
      if (j != M && h[size_t(j)] != 0.0)
      {
        taps.push_back(double(h[size_t(j)]));
        offsets.push_back(j);
      }
    hist.assign(size_t(2 * N), 0.);
    pos = 0;
  }

  void reset()
  {
    std::fill(hist.begin(), hist.end(), 0.);
    pos = 0;
  }

  // in: 2n samples, out: n samples
  void process(const double* in, double* out, int n)
  {
    for (int i = 0; i < n; ++i)
    {
      push(in[2 * i]);
      push(in[2 * i + 1]);
      const double* newest = hist.data() + pos + N;
      double y = 0.5 * newest[-M];
      for (size_t t = 0; t < taps.size(); ++t) y += taps[t] * newest[-offsets[t]];
      out[i] = y;
    }
  }

private:
  void push(double x)
  {
    pos = pos + 1 >= N ? 0 : pos + 1;
    hist[size_t(pos)] = x;
    hist[size_t(pos + N)] = x;
  }

  int M = 1, N = 3, pos = 0;
  std::vector<double> taps;
  std::vector<int> offsets;
  std::vector<double> hist;
};

// x2 interpolator (zero stuffing + the same halfband, polyphase). One output
// phase is a pure delay, the other the odd taps.
class HalfbandInterpolator
{
public:
  void design(int halfLen, double beta)
  {
    M = halfLen;
    const auto h = halfbandTaps(M, beta);
    // y[2n]   = 2 * sum_{j even} h[j] x[n - j/2]   (side taps: M odd -> j - M odd)
    // y[2n+1] = 2 * sum_{j odd}  h[j] x[n - (j-1)/2] (only the centre is non zero)
    taps.clear();
    for (int j = 0; j < 2 * M + 1; j += 2) taps.push_back(double(2.0 * h[size_t(j)]));
    L = int(taps.size());
    centreDelay = (M - 1) / 2;
    hist.assign(size_t(2 * L), 0.);
    pos = 0;
  }

  void reset()
  {
    std::fill(hist.begin(), hist.end(), 0.);
    pos = 0;
  }

  // in: n samples, out: 2n samples
  void process(const double* in, double* out, int n)
  {
    for (int i = 0; i < n; ++i)
    {
      pos = pos + 1 >= L ? 0 : pos + 1;
      hist[size_t(pos)] = in[i];
      hist[size_t(pos + L)] = in[i];
      const double* newest = hist.data() + pos + L; // newest[-d] = x[n - d]
      double y0 = 0.;
      for (int t = 0; t < L; ++t) y0 += taps[size_t(t)] * newest[-t];
      out[2 * i] = y0;
      out[2 * i + 1] = newest[-centreDelay];
    }
  }

private:
  int M = 1, L = 1, centreDelay = 0, pos = 0;
  std::vector<double> taps;
  std::vector<double> hist;
};

// DC blocker, ~10 Hz
struct DcBlocker
{
  double x1 = 0., y1 = 0., r = 0.9987;
  void prepare(double sr) { r = 1. - kTwoPi * 10. / sr; }
  double process(double x)
  {
    const double y = x - x1 + r * y1;
    x1 = x;
    y1 = y;
    return y;
  }
};

} // namespace ppg
