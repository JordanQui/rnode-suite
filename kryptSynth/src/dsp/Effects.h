// Pad reverb (Krypt: every voice has its own reverb size and level). The 8
// line FDN of metaSynth / granuSynth, wet only, with an idle state: a pad
// that has not been sent anything for a while and whose tail has died out
// costs nothing.
#pragma once

#include <vector>

#include "Analog.h"

namespace krypt
{

inline float readLinear(const std::vector<float>& b, int size, float pos)
{
  while (pos < 0.f) pos += float(size);
  const int i0 = int(pos) % size;
  const int i1 = i0 + 1 >= size ? 0 : i0 + 1;
  const float f = pos - std::floor(pos);
  return b[size_t(i0)] + f * (b[size_t(i1)] - b[size_t(i0)]);
}

// 8 line feedback delay network, Hadamard matrix, damping per line, slow
// modulation of the line lengths, input diffusion.
struct PadReverb
{
  static constexpr int kLines = 8;
  std::vector<float> line[kLines];
  int size[kLines]{};
  int w[kLines]{};
  float len[kLines]{};
  float lp[kLines]{};
  float sr = 48000.f;
  float lfo = 0.f;
  std::vector<float> ap[2][4];
  int apLen[2][4]{}, apPos[2][4]{};
  bool idle = true;
  int quiet = 0;        // samples with neither input nor audible output
  float decaySm = 1.f;  // smoothed decay time (size changes glide)

  void prepare(float sampleRate, int index)
  {
    sr = sampleRate;
    static const int base[kLines] = {1433, 1601, 1867, 2053, 2251, 2399, 2617, 2833};
    const float k = sr / 48000.f;
    // every pad sits a little apart: 16 reverbs do not ring on the same modes
    const float spread = 1.f + 0.031f * float(index % 8) - (index >= 8 ? 0.012f : 0.f);
    for (int i = 0; i < kLines; ++i)
    {
      len[i] = float(base[i]) * k * spread;
      size[i] = int(len[i]) + 64;
      line[i].assign(size_t(size[i]), 0.f);
    }
    static const int apBase[2][4] = {{142, 107, 379, 277}, {151, 113, 397, 263}};
    for (int c = 0; c < 2; ++c)
      for (int j = 0; j < 4; ++j)
      {
        apLen[c][j] = std::max(1, int(float(apBase[c][j]) * k * spread));
        ap[c][j].assign(size_t(apLen[c][j]), 0.f);
      }
    lfo = 0.13f * float(index);
    reset();
  }

  void reset()
  {
    for (int i = 0; i < kLines; ++i)
    {
      std::fill(line[i].begin(), line[i].end(), 0.f);
      w[i] = 0;
      lp[i] = 0.f;
    }
    for (auto& ch : ap)
      for (auto& a : ch) std::fill(a.begin(), a.end(), 0.f);
    for (auto& ch : apPos)
      for (auto& p : ch) p = 0;
    idle = true;
    quiet = 0;
  }

  float diffuse(int c, float x)
  {
    for (int j = 0; j < 4; ++j)
    {
      auto& b = ap[c][j];
      int& p = apPos[c][j];
      const float d = b[size_t(p)];
      const float v = x + 0.6f * d;
      b[size_t(p)] = v;
      x = d - 0.6f * v;
      if (++p >= apLen[c][j]) p = 0;
    }
    return x;
  }

  // adds the wet signal of inL / inR into outL / outR (gain `wet`)
  void process(const float* inL, const float* inR, float* outL, float* outR, int n, float decaySec, float damp,
               float wet, bool hasInput)
  {
    if (hasInput) idle = false;
    if (idle) return;
    decaySm += 0.05f * (std::max(decaySec, 0.05f) - decaySm);
    float g[kLines];
    for (int i = 0; i < kLines; ++i) g[i] = std::pow(10.f, -3.f * len[i] / (sr * decaySm));
    // the pole is set for 48 kHz and carried to the host rate: used as it is, the
    // cutoff followed the rate and the tail was brighter at 96 and 192 kHz
    const float c = float(1) - std::pow(float(0.85) * clampf(damp, float(0), float(1)), float(48000) / sr);
    const float lfoInc = 0.37f / sr;
    float peak = 0.f;
    for (int i = 0; i < n; ++i)
    {
      lfo += lfoInc;
      if (lfo >= 1.f) lfo -= 1.f;
      const float a = hasInput ? inL[i] : 0.f, b = hasInput ? inR[i] : 0.f;
      const float dl = diffuse(0, a), dr = diffuse(1, b);
      float y[kLines];
      for (int k = 0; k < kLines; ++k)
      {
        const float mod = 6.f * sin2pi(lfo + float(k) * 0.125f) * (sr / 48000.f);
        const float v = readLinear(line[k], size[k], float(w[k]) - len[k] - mod - float(8) * (sr / float(48000)));
        lp[k] += c * (v - lp[k]);
        y[k] = lp[k] * g[k];
      }
      // fast Walsh-Hadamard transform, normalised
      for (int h = 1; h < kLines; h <<= 1)
        for (int s = 0; s < kLines; s += 2 * h)
          for (int t = s; t < s + h; ++t)
          {
            const float u = y[t], v = y[t + h];
            y[t] = u + v;
            y[t + h] = u - v;
          }
      float oL = 0.f, oR = 0.f;
      for (int k = 0; k < kLines; ++k)
      {
        const float in = (k & 1) ? dr : dl;
        line[k][size_t(w[k])] = y[k] * 0.35355339f + in * 0.5f;
        if (++w[k] >= size[k]) w[k] = 0;
        if (k & 1) oR += lp[k];
        else oL += lp[k];
      }
      oL *= 0.45f * wet;
      oR *= 0.45f * wet;
      outL[i] += oL;
      outR[i] += oR;
      peak = std::max(peak, std::max(std::abs(oL), std::abs(oR)));
    }
    // idle once the tail is inaudible (and nothing came in for a while)
    if (hasInput || peak > 2e-6f) quiet = 0;
    else if ((quiet += n) > int(sr * 0.25f))
    {
      reset();
      idle = true;
    }
  }
};

} // namespace krypt
