// Analog models, taken from evoPlugin and adapted:
//  - CvPath        : control voltages are produced at control rate, then go
//                    through a DAC (quantisation), pick up noise and an RC
//                    smoothing, like the Evolver CV path (the "noisy" feel);
//  - OtaLowpass    : OTA cascade with tanh stages (Huovilainen), 2/4 pole,
//                    bass kept at high resonance, zero delay feedback solver;
//  - SvfFilter     : zero delay feedback state variable filter with a
//                    saturating integrator (band / high pass modes);
//  - AdaaClipper   : tanh drive with first order antiderivative
//                    anti-aliasing;
//  - EvoDistortion : the Evolver's distortion + noise gate stage;
//  - Drift         : slow random pitch drift of the oscillators (evo "slop");
//  - HalfbandDecimator : decimation of the oversampled engine.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace meta
{

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float clampf(float x, float a, float b) { return std::min(std::max(x, a), b); }
inline float midiToHz(float note) { return 8.1757989f * std::exp2(note / 12.f); }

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

// critically damped smoother (two one-poles in series): no jump and no
// corner, a step becomes an S curve. k = 1 - exp(-dt / tau).
struct Smooth2
{
  float a = 0.f, b = 0.f;
  void reset(float v) { a = b = v; }
  float process(float x, float k)
  {
    a += k * (x - a);
    b += k * (a - b);
    return b;
  }
};
inline float smoothCoef(float dt, float tau) { return 1.f - std::exp(-dt / tau); }

struct Rng
{
  uint32_t s = 0x3779B97Fu;
  float bipolar()
  {
    s = s * 1664525u + 1013904223u;
    return float(int32_t(s)) * 4.6566129e-10f;
  }
  float unipolar() { return 0.5f + 0.5f * bipolar(); }
};

// ---------------------------------------------------------------------------
struct CvPath
{
  float y = 0.f;
  float noiseLp = 0.f;
  Rng rng;

  void reset(float v) { y = v; noiseLp = 0.f; }

  // step: held control value. quant: DAC step (0 = none). noise: CV noise
  // amplitude. lp: RC coefficient.
  float process(float step, float quant, float noise, float lp)
  {
    float q = quant > 0.f ? std::floor(step / quant + 0.5f) * quant : step;
    // DAC noise has some LF emphasis once it reaches the CV
    const float w = rng.bipolar();
    noiseLp += 0.15f * (w - noiseLp);
    q += noise * (0.6f * noiseLp + 0.4f * w);
    y += lp * (q - y);
    return y;
  }
};

// ---------------------------------------------------------------------------
// tanh(v) / v of the bounded tanh above, as num / den (1 / |v| where it is clamped)
inline void tanhRatio(float v, float& num, float& den)
{
  const float a = std::abs(v);
  if (a >= 3.f)
  {
    num = 1.f;
    den = a;
    return;
  }
  const float v2 = v * v;
  num = 27.f + v2;
  den = 27.f + 9.f * v2;
}
inline float tanhRatio(float v)
{
  float n, d;
  tanhRatio(v, n, d);
  return n / d;
}

// OTA cascade lowpass (Huovilainen model: every stage is an OTA integrator
// with tanh, input stage saturates, global resonance loop from stage 4 or
// stage 2), solved with zero delay feedback: trapezoidal integrators with
// prewarped cutoff, the resonance loop solved in the same sample (no unit
// delay), every tanh linearised around its operating point and the solution
// refined (iterations). Cutoff and resonance are then right at any rate, up
// to the top of the audio band: the sound no longer depends on oversampling.
struct OtaLowpass
{
  float s[4]{}; // integrator states
  float y[4]{}; // stage outputs (operating points of the next sample)
  float u = 0.f;
  float lastIn = 0.f;

  void reset()
  {
    for (auto& v : s) v = 0.f;
    for (auto& v : y) v = 0.f;
    s[3] = 0.2f; // a real filter never starts from perfect silence
    u = lastIn = 0.f;
  }

  static float loopGain(float res, bool fourPole) { return fourPole ? 4.25f * std::pow(res, 1.2f) : 1.75f * res; }

  // ovs: internal oversampling (1 or 2) on top of sr
  float process(float x, float cutoffHz, float k, bool fourPole, float sr, int ovs, int iterations = 2)
  {
    const float rate = float(ovs) * sr;
    const float fc = clampf(cutoffHz, 5.f, 0.45f * rate);
    const float G = std::tan(kPi * fc / rate);
    float out = 0.f;
    for (int os = 0; os < ovs; ++os)
    {
      const float in = (os == 0 && ovs > 1) ? 0.5f * (x + lastIn) : x;
      out += fourPole ? step<4>(in, G, k, iterations) : step<2>(in, G, k, iterations);
    }
    lastIn = x;
    return out / (float(ovs) * 1.2f);
  }

private:
  template <int N>
  float step(float in, float G, float k, int iterations)
  {
    // passband compensation: the bass stays with the resonance up
    const float drive = 1.2f * in * (1.f + k);
    const float kk = 1.2f * k;
    // Stage i: y = s + G (w_(i-1) - w_i) with w = tanh(y) ~ y T(y_est),
    // T = num / den, w_(-1) = tanh(u). Then w_i = num_i r_i c_i and
    // y_i = den_i r_i c_i with c_i = s_i + G w_(i-1), r_i = 1 / (den_i + G num_i):
    // every c_i is affine in u, the resonance loop is solved for u.
    // Operating points: the states first (best guess of this sample), then
    // the solution itself.
    float nu, du, num[N], den[N];
    tanhRatio(u, nu, du);
    for (int i = 0; i < N; ++i) tanhRatio(s[i], num[i], den[i]);
    for (int it = 0; it < iterations; ++it)
    {
      float r[N];
      for (int i = 0; i < N; ++i) r[i] = 1.f / (den[i] + G * num[i]);
      float P = s[0], Q = G * nu / du; // c_0 = P + Q u
      float Pc[N], Qc[N];
      for (int i = 0; i < N; ++i)
      {
        Pc[i] = P;
        Qc[i] = Q;
        if (i + 1 < N)
        {
          const float gw = G * num[i] * r[i];
          P = s[i + 1] + gw * P;
          Q = gw * Q;
        }
      }
      // resonance loop: u = drive - kk y_(N-1)
      const float yr = den[N - 1] * r[N - 1];
      u = (drive - kk * yr * Pc[N - 1]) / (1.f + kk * yr * Qc[N - 1]);
      for (int i = 0; i < N; ++i) y[i] = den[i] * r[i] * (Pc[i] + Qc[i] * u);
      if (it + 1 < iterations)
      {
        tanhRatio(u, nu, du);
        for (int i = 0; i < N; ++i) tanhRatio(y[i], num[i], den[i]);
      }
    }
    for (int i = 0; i < N; ++i) s[i] = 2.f * y[i] - s[i];
    return y[N - 1];
  }
};

// ---------------------------------------------------------------------------
struct SvfFilter
{
  float s1 = 0.f, s2 = 0.f;
  void reset() { s1 = s2 = 0.f; }

  // res 0..1. highpass: true -> HP output, false -> BP output
  float process(float x, float cutoffHz, float res, bool highpass, float sr)
  {
    const float fc = clampf(cutoffHz, 10.f, 0.45f * sr);
    const float g = std::tan(kPi * fc / sr);
    const float k = 2.f - 1.96f * clampf(res, 0.f, 1.f); // damping
    const float hp = (x - (k + g) * s1 - s2) / (1.f + g * (k + g));
    const float v1 = g * hp;
    const float bp = v1 + s1;
    s1 = bp + v1;
    // saturating integrator: the resonance compresses instead of exploding
    s1 = 2.f * fastTanh(0.5f * s1);
    const float v2 = g * bp;
    const float lp = v2 + s2;
    s2 = lp + v2;
    return highpass ? hp : bp * (0.5f + 0.5f * k);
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
  float process(float in)
  {
    const double x = double(in);
    const double f = logCosh(x);
    const double dx = x - x1;
    const double y = std::abs(dx) > 1e-6 ? (f - f1) / dx : std::tanh(0.5 * (x + x1));
    x1 = x;
    f1 = f;
    return float(y);
  }
};

// ---------------------------------------------------------------------------
// The Evolver's distortion stage (evoPlugin DistortionGate), per voice after
// the amp envelope: tanh drive up to +40 dB (amount 100) with first order
// ADAA, makeup 0.8, and the built-in noise gate: a very fast peak detector
// (25 ms hold, 30 ms decay), hysteresis -48 / -54 dB, 0.5 ms open / 10 ms
// close, that chops the tails into crackles like on the hardware.
// Differences, for automation by the curves: the amount is ramped per sample
// and the stage fades in over amount 0..2 (the Evolver steps from "gate only"
// at 1 to the drive at 2), and the gate keys on the louder channel (the
// Evolver keys on the left one, before its pan; here the pan comes first).
struct EvoDistortion
{
  // a MetaSynth voice is ~12 dB quieter than an Evolver voice at its A/D
  // (Init: peak 0.11 / rms 0.06 against 0.42 / 0.24, meta_quality --dist):
  // the stage works at the Evolver level so the drive and the gate act the same
  static constexpr float kLevel = 4.f;
  float peak = 0.f, holdLeft = 0.f, gateGain = 0.f;
  bool open = false;
  float amount = 0.f; // at the end of the last block
  AdaaClipper clip[2];

  void reset()
  {
    peak = holdLeft = gateGain = amount = 0.f;
    open = false;
    clip[0].reset();
    clip[1].reset();
  }
  static float drive(float a) { return std::pow(10.f, a / 50.f); }
  static float wet(float a) { return std::min(1.f, a * 0.5f); }

  // amount 0..100, reached at the end of the block; snap: no ramp (voice
  // starting from silence)
  void process(float* l, float* r, int n, float target, float sr, bool snap)
  {
    target = clampf(target, 0.f, 100.f);
    if (snap) amount = target;
    if (target <= 0.f && amount <= 0.f)
    {
      gateGain = 0.f;
      open = false;
      return;
    }
    if (amount <= 0.f)
    {
      // switched on while playing: the gate starts open (no fade in from
      // silence), it closes at once if the signal is under its threshold
      open = true;
      gateGain = 1.f;
      peak = holdLeft = 0.f;
    }
    const float dtS = 1.f / sr;
    const float decay = std::exp(-1.f / (0.03f * sr));
    const float kOpen = 1.f - std::exp(-1.f / (0.0005f * sr));
    const float kClose = 1.f - std::exp(-1.f / (0.010f * sr));
    const float d0 = drive(amount), d1 = drive(target);
    const float makeup = 0.8f / kLevel;
    const float inv = 1.f / float(n);
    for (int i = 0; i < n; ++i)
    {
      const float t = float(i + 1) * inv;
      const float xl = l[i] * kLevel, xr = r[i] * kLevel;
      const float a = std::max(std::abs(xl), std::abs(xr));
      if (a >= peak)
      {
        peak = a;
        holdLeft = 0.025f;
      }
      else if (holdLeft > 0.f)
        holdLeft -= dtS;
      else
        peak *= decay;
      if (!open && peak > 0.004f) open = true;
      else if (open && peak < 0.002f) open = false;
      gateGain += (open ? kOpen : kClose) * ((open ? 1.f : 0.f) - gateGain);

      const float g = d0 + (d1 - d0) * t;
      const float w = wet(amount + (target - amount) * t);
      const float yl = clip[0].process(xl * g) * makeup * gateGain;
      const float yr = clip[1].process(xr * g) * makeup * gateGain;
      l[i] += w * (yl - l[i]);
      r[i] += w * (yr - r[i]);
    }
    amount = target;
  }
};

// ---------------------------------------------------------------------------
// slow random walk, -1..1, new target now and then (evo "Osc Slop")
struct Drift
{
  float value = 0.f, target = 0.f;
  Rng rng;
  float process(float dt)
  {
    if (rng.unipolar() < dt * 1.5f) target = rng.bipolar();
    value += (target - value) * (1.f - std::exp(-dt / 0.6f));
    return value;
  }
};

// ---------------------------------------------------------------------------
// Halfband FIR decimator (Kaiser windowed sinc), /2. Linear phase.
class HalfbandDecimator
{
public:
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

  // in: 2n samples, out: n samples
  void process(const float* in, float* out, int n)
  {
    for (int i = 0; i < n; ++i)
    {
      push(in[2 * i]);
      push(in[2 * i + 1]);
      const float* newest = hist.data() + pos + N;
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

// DC blocker, ~10 Hz
struct DcBlocker
{
  float x1 = 0.f, y1 = 0.f, r = 0.9987f;
  void prepare(float sr) { r = 1.f - kTwoPi * 10.f / sr; }
  float process(float x)
  {
    const float y = x - x1 + r * y1;
    x1 = x;
    y1 = y;
    return y;
  }
};

} // namespace meta
