// Shared back end at the host rate (from metaSynth): stereo ping-pong delay,
// 8 line FDN reverb.
#pragma once

#include <vector>

#include "Analog.h"

namespace granu
{

// 4 point Hermite interpolation in a circular buffer (pos may be fractional)
inline double readHermite(const std::vector<double>& b, int size, double pos)
{
  while (pos < 0.0) pos += double(size);
  const int i1 = int(pos);
  const double f = pos - double(i1);
  const int i0 = i1 == 0 ? size - 1 : i1 - 1;
  const int i2 = i1 + 1 >= size ? i1 + 1 - size : i1 + 1;
  const int i3 = i2 + 1 >= size ? i2 + 1 - size : i2 + 1;
  const double y0 = b[size_t(i0)], y1 = b[size_t(i1)], y2 = b[size_t(i2)], y3 = b[size_t(i3)];
  const double c1 = 0.5 * (y2 - y0);
  const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
  const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
  return ((c3 * f + c2) * f + c1) * f + y1;
}

inline double readLinear(const std::vector<double>& b, int size, double pos)
{
  while (pos < 0.0) pos += double(size);
  const int i0 = int(pos) % size;
  const int i1 = i0 + 1 >= size ? 0 : i0 + 1;
  const double f = pos - std::floor(pos);
  return b[size_t(i0)] + f * (b[size_t(i1)] - b[size_t(i0)]);
}

// ---------------------------------------------------------------------------
// Stereo delay with cross feedback (ping-pong), tape-like time glide, darker
// and softly saturated repeats.
struct StereoDelay
{
  std::vector<double> buf[2];
  int size = 0, w = 0;
  double sr = 48000.0, cur = 0.0, smooth = 0.0;
  double lp[2]{}, hp[2]{};
  double lpCoef = 0.0, hpCoef = 0.0, paramCoef = 0.0;
  double mixSm = 0.0, fbSm = 0.0;

  void prepare(double sampleRate)
  {
    sr = sampleRate;
    size = int(sr * 2.1) + 8;
    for (auto& b : buf) b.assign(size_t(size), 0.0);
    smooth = 1.0 - std::exp(-1.0 / (0.12 * sr));
    lpCoef = 1.0 - std::exp(-kTwoPi * 5500.0 / sr);
    hpCoef = 1.0 - std::exp(-kTwoPi * 60.0 / sr);
    paramCoef = 1.0 - std::exp(-1.0 / (0.01 * sr));
    reset();
  }
  void reset()
  {
    for (auto& b : buf) std::fill(b.begin(), b.end(), 0.0);
    w = 0;
    cur = 0.3 * sr;
    lp[0] = lp[1] = hp[0] = hp[1] = 0.0;
  }

  void process(double* l, double* r, int n, double seconds, double fb, double mix)
  {
    const double target = clampf(seconds * sr, 4.0, double(size - 4));
    fb = clampf(fb, 0.0, 1.0) * 0.97;
    mix = clampf(mix, 0.0, 1.0);
    if (mix < 1e-4 && mixSm < 1e-4 && fb < 1e-4 && fbSm < 1e-4)
    {
      // bypassed: the line is still written so it restarts without old echoes
      for (int i = 0; i < n; ++i)
      {
        buf[0][size_t(w)] = buf[1][size_t(w)] = 0.0;
        if (++w >= size) w = 0;
      }
      mixSm = fbSm = 0.0;
      return;
    }
    for (int i = 0; i < n; ++i)
    {
      mixSm += paramCoef * (mix - mixSm);
      fbSm += paramCoef * (fb - fbSm);
      cur += smooth * (target - cur);
      const double dl = readLinear(buf[0], size, double(w) - cur);
      const double dr = readLinear(buf[1], size, double(w) - cur);
      double fx[2] = {dr, dl}; // cross feedback
      for (int c = 0; c < 2; ++c)
      {
        lp[c] += lpCoef * (fx[c] - lp[c]);
        hp[c] += hpCoef * (lp[c] - hp[c]);
        fx[c] = fastTanh(1.1 * (lp[c] - hp[c])) * (1.0 / 1.1);
      }
      buf[0][size_t(w)] = l[i] + fbSm * fx[0];
      buf[1][size_t(w)] = 0.35 * r[i] + fbSm * fx[1];
      if (++w >= size) w = 0;
      l[i] += mixSm * dl;
      r[i] += mixSm * dr;
    }
  }
};

// ---------------------------------------------------------------------------
// 8 line feedback delay network, Hadamard matrix, damping per line, slow
// modulation of the line lengths, input diffusion.
struct FdnReverb
{
  static constexpr int kLines = 8;
  std::vector<double> line[kLines];
  int size[kLines]{};
  int w[kLines]{};
  double len[kLines]{};
  double lp[kLines]{};
  double sr = 48000.0;
  double lfo = 0.0;
  double mixSm = 0.0;
  // input allpass diffusers, 4 per channel
  std::vector<double> ap[2][4];
  int apLen[2][4]{}, apPos[2][4]{};

  void prepare(double sampleRate)
  {
    sr = sampleRate;
    static const int base[kLines] = {1433, 1601, 1867, 2053, 2251, 2399, 2617, 2833};
    const double k = sr / 48000.0;
    for (int i = 0; i < kLines; ++i)
    {
      len[i] = double(base[i]) * k;
      size[i] = int(len[i]) + 64;
      line[i].assign(size_t(size[i]), 0.0);
    }
    static const int apBase[2][4] = {{142, 107, 379, 277}, {151, 113, 397, 263}};
    for (int c = 0; c < 2; ++c)
      for (int j = 0; j < 4; ++j)
      {
        apLen[c][j] = std::max(1, int(double(apBase[c][j]) * k));
        ap[c][j].assign(size_t(apLen[c][j]), 0.0);
      }
    reset();
  }
  void reset()
  {
    for (int i = 0; i < kLines; ++i)
    {
      std::fill(line[i].begin(), line[i].end(), 0.0);
      w[i] = 0;
      lp[i] = 0.0;
    }
    for (auto& ch : ap)
      for (auto& a : ch) std::fill(a.begin(), a.end(), 0.0);
    for (auto& ch : apPos)
      for (auto& p : ch) p = 0;
  }

  double diffuse(int c, double x)
  {
    for (int j = 0; j < 4; ++j)
    {
      auto& b = ap[c][j];
      int& p = apPos[c][j];
      const double d = b[size_t(p)];
      const double v = x + 0.6 * d;
      b[size_t(p)] = v;
      x = d - 0.6 * v;
      if (++p >= apLen[c][j]) p = 0;
    }
    return x;
  }

  void process(double* l, double* r, int n, double decaySec, double damp, double mix)
  {
    mix = clampf(mix, 0.0, 1.0);
    if (mix < 1e-4 && mixSm < 1e-4)
    {
      mixSm = 0.0;
      return;
    }
    const double mixCoef = 1.0 - std::exp(-1.0 / (0.01 * sr));
    double g[kLines];
    for (int i = 0; i < kLines; ++i) g[i] = std::pow(10.0, -3.0 * len[i] / (sr * std::max(decaySec, 0.05)));
    // the pole is set for 48 kHz and carried to the host rate: used as it is, the
    // cutoff followed the rate and the tail was brighter at 96 and 192 kHz
    const double c = double(1) - std::pow(double(0.85) * clampf(damp, double(0), double(1)), double(48000) / sr);
    const double lfoInc = 0.37 / sr;
    for (int i = 0; i < n; ++i)
    {
      mixSm += mixCoef * (mix - mixSm);
      lfo += lfoInc;
      if (lfo >= 1.0) lfo -= 1.0;
      const double inL = diffuse(0, l[i]), inR = diffuse(1, r[i]);
      double y[kLines];
      for (int k = 0; k < kLines; ++k)
      {
        const double mod = 6.0 * sin2pi(lfo + double(k) * 0.125) * (sr / 48000.0);
        const double v = readLinear(line[k], size[k], double(w[k]) - len[k] - mod - double(8) * (sr / double(48000)));
        lp[k] += c * (v - lp[k]);
        y[k] = lp[k] * g[k];
      }
      // fast Walsh-Hadamard transform, normalised
      for (int h = 1; h < kLines; h <<= 1)
        for (int a = 0; a < kLines; a += 2 * h)
          for (int b = a; b < a + h; ++b)
          {
            const double u = y[b], v = y[b + h];
            y[b] = u + v;
            y[b + h] = u - v;
          }
      const double norm = 0.35355339;
      double outL = 0.0, outR = 0.0;
      for (int k = 0; k < kLines; ++k)
      {
        const double in = (k & 1) ? inR : inL;
        line[k][size_t(w[k])] = y[k] * norm + in * 0.5;
        if (++w[k] >= size[k]) w[k] = 0;
        if (k & 1) outR += lp[k];
        else outL += lp[k];
      }
      l[i] = l[i] * (1.0 - 0.3 * mixSm) + mixSm * 0.45 * outL;
      r[i] = r[i] * (1.0 - 0.3 * mixSm) + mixSm * 0.45 * outR;
    }
  }
};

} // namespace granu
