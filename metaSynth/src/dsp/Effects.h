// Shared back end, at the host rate: Resochord (6 tuned resonators), stereo
// delay, FDN reverb.
#pragma once

#include <vector>

#include "Analog.h"
#include "Params.h"

namespace meta
{

// 4 point Hermite interpolation in a circular buffer (pos may be fractional)
inline float readHermite(const std::vector<float>& b, int size, float pos)
{
  while (pos < 0.f) pos += float(size);
  int i1 = int(pos);
  if (i1 >= size) // a tiny negative position rounds to size once wrapped
  {
    i1 -= size;
    pos -= float(size);
  }
  const float f = pos - float(i1);
  const int i0 = i1 == 0 ? size - 1 : i1 - 1;
  const int i2 = i1 + 1 >= size ? i1 + 1 - size : i1 + 1;
  const int i3 = i2 + 1 >= size ? i2 + 1 - size : i2 + 1;
  const float y0 = b[size_t(i0)], y1 = b[size_t(i1)], y2 = b[size_t(i2)], y3 = b[size_t(i3)];
  const float c1 = 0.5f * (y2 - y0);
  const float c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3;
  const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
  return ((c3 * f + c2) * f + c1) * f + y1;
}

inline float readLinear(const std::vector<float>& b, int size, float pos)
{
  while (pos < 0.f) pos += float(size);
  const int i0 = int(pos) % size;
  const int i1 = i0 + 1 >= size ? 0 : i0 + 1;
  const float f = pos - std::floor(pos);
  return b[size_t(i0)] + f * (b[size_t(i1)] - b[size_t(i0)]);
}

// ---------------------------------------------------------------------------
// Resochord: six feedback comb resonators ("strings") tuned to a chord on the
// played note. The chord degrees go through the tuning table, so a just
// intonation tuning gives just chords.
// Balance without gain loss: the resonated signal is level matched to the
// direct one (slow loudness follower, held while the input is silent so the
// strings ring out). The resonated signal stays very correlated with the
// direct one, so MIX is a linear crossfade: same level at every position. Damping low-pass and a soft saturation inside each loop (like
// the tuned feedback of evoPlugin), strings spread across the stereo field.
struct Resochord
{
  static constexpr int kStrings = 6;
  std::vector<float> buf[kStrings];
  int size = 0, w = 0;
  float sr = 48000.f;
  float delay[kStrings]{};
  float lp[kStrings]{};
  Smooth2 mixSm;
  bool idle = true;
  float dryPow = 0.f, wetPow = 0.f, makeup = 4.f; // level matching
  // a comb resonates at 0 Hz too: DC (pulse waves) is kept out of the strings,
  // and out of the level measurements (the output stage removes it anyway)
  DcBlocker inDc, wetDc[2], dryDc[2];

  void prepare(float sampleRate)
  {
    sr = sampleRate;
    size = int(sr / 15.f) + 8;
    for (auto& b : buf) b.assign(size_t(size), 0.f);
    for (auto* d : {&inDc, &wetDc[0], &wetDc[1], &dryDc[0], &dryDc[1]}) d->prepare(sr);
    reset();
  }
  void reset()
  {
    for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f);
    for (int i = 0; i < kStrings; ++i)
    {
      delay[i] = sr / 110.f;
      lp[i] = 0.f;
    }
    w = 0;
    dryPow = wetPow = 0.f;
    makeup = 4.f;
    mixSm.reset(0.f);
    idle = true;
  }

  // tuning: MIDI note -> pitch table, rootKey: MIDI note, offset: semitones.
  // live: a curve drives MIX, the strings keep ringing even at MIX 0
  void process(float* l, float* r, int n, const float* tuning, int rootKey, float offset, int chord, float decaySec,
               float damp, float mix, bool live)
  {
    mix = clampf(mix, 0.f, 1.f);
    if (!live && mix < 1e-4f && mixSm.b < 1e-5f)
    {
      // off: the strings are emptied once, so they restart clean
      if (!idle)
      {
        for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f);
        for (auto& v : lp) v = 0.f;
        idle = true;
      }
      mixSm.reset(0.f);
      return;
    }
    idle = false;
    static const float pans[kStrings] = {-0.8f, 0.8f, -0.45f, 0.45f, -0.15f, 0.15f};
    const float* iv = chordIntervals(chord);
    const float c0 = 1.f - std::pow(0.92f * clampf(damp, 0.f, 1.f), 48000.f / sr); // loop low-pass coefficient (48 kHz pole)
    float target[kStrings], g[kStrings], inGain[kStrings], gl[kStrings], gr[kStrings], c[kStrings];
    for (int s = 0; s < kStrings; ++s)
    {
      const float whole = std::round(iv[s]);
      const float pitch = tuning[std::clamp(rootKey + int(whole), 0, 127)] + (iv[s] - whole) + offset;
      const float hz = clampf(midiToHz(pitch), 20.f, sr * 0.2f);
      const float w0 = kTwoPi * hz / sr;
      // the damping never closes below 2.5x the string pitch (a high string
      // still rings), and the loop is tuned with the exact phase delay of
      // the low-pass at the string pitch
      c[s] = std::max(c0, 1.f - std::exp(-2.5f * w0));
      const float pole = 1.f - c[s];
      const float lpDelay = std::atan2(pole * std::sin(w0), 1.f - pole * std::cos(w0)) / w0;
      target[s] = clampf(sr / hz - lpDelay, 2.f, float(size - 4));
      g[s] = std::pow(10.f, -3.f * (sr / hz) / (sr * std::max(decaySec, 0.01f)));
      inGain[s] = 0.5f * std::sqrt(std::max(1.f - g[s] * g[s], 1e-6f));
      const float a = (pans[s] + 1.f) * kPi * 0.25f;
      gl[s] = std::cos(a);
      gr[s] = std::sin(a);
    }
    const float glide = 1.f - std::exp(-1.f / (0.015f * sr));
    const float mixCoef = smoothCoef(1.f / sr, 0.01f);
    const float powCoef = 1.f - std::exp(-1.f / (0.3f * sr));
    const float gainCoef = 1.f - std::exp(-1.f / (0.4f * sr));
    for (int i = 0; i < n; ++i)
    {
      const float m = mixSm.process(mix, mixCoef);
      const float in = inDc.process(0.5f * (l[i] + r[i]));
      float wl = 0.f, wr = 0.f;
      for (int s = 0; s < kStrings; ++s)
      {
        delay[s] += glide * (target[s] - delay[s]);
        const float y = readHermite(buf[s], size, float(w) - delay[s]);
        lp[s] += c[s] * (y - lp[s]);
        buf[s][size_t(w)] = in * inGain[s] + fastTanh(g[s] * lp[s]);
        wl += y * gl[s];
        wr += y * gr[s];
      }
      if (++w >= size) w = 0;
      wl = wetDc[0].process(0.3f * wl);
      wr = wetDc[1].process(0.3f * wr);
      // level matching, only while there is a direct signal to compare with
      const float ml = dryDc[0].process(l[i]), mr = dryDc[1].process(r[i]);
      dryPow += powCoef * (0.5f * (ml * ml + mr * mr) - dryPow);
      wetPow += powCoef * (0.5f * (wl * wl + wr * wr) - wetPow);
      if (dryPow > 1e-7f)
      {
        const float match = clampf(std::sqrt(dryPow / std::max(wetPow, 1e-12f)), 0.25f, 16.f);
        makeup += gainCoef * (match - makeup);
      }
      const float gd = 1.f - m, gw = m * makeup;
      l[i] = l[i] * gd + wl * gw;
      r[i] = r[i] * gd + wr * gw;
    }
  }
};

// ---------------------------------------------------------------------------
// Stereo delay with cross feedback (ping-pong), tape-like time glide, darker
// and softly saturated repeats.
struct StereoDelay
{
  std::vector<float> buf[2];
  int size = 0, w = 0;
  float sr = 48000.f, cur = 0.f, smooth = 0.f;
  float lp[2]{}, hp[2]{};
  float lpCoef = 0.f, hpCoef = 0.f, paramCoef = 0.f;
  Smooth2 mixSm, fbSm;

  void prepare(float sampleRate)
  {
    sr = sampleRate;
    size = int(sr * 2.1f) + 8;
    for (auto& b : buf) b.assign(size_t(size), 0.f);
    smooth = 1.f - std::exp(-1.f / (0.12f * sr));
    lpCoef = 1.f - std::exp(-kTwoPi * 5500.f / sr);
    hpCoef = 1.f - std::exp(-kTwoPi * 60.f / sr);
    paramCoef = smoothCoef(1.f / sr, 0.008f);
    reset();
  }
  void reset()
  {
    for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f);
    w = 0;
    cur = 0.3f * sr;
    lp[0] = lp[1] = hp[0] = hp[1] = 0.f;
  }

  void process(float* l, float* r, int n, float seconds, float fb, float mix)
  {
    const float target = clampf(seconds * sr, 4.f, float(size - 4));
    fb = clampf(fb, 0.f, 1.f) * 0.97f;
    mix = clampf(mix, 0.f, 1.f);
    if (mix < 1e-4f && mixSm.b < 1e-5f && fb < 1e-4f && fbSm.b < 1e-5f)
    {
      // bypassed: the line is still written so it restarts without old echoes
      for (int i = 0; i < n; ++i)
      {
        buf[0][size_t(w)] = buf[1][size_t(w)] = 0.f;
        if (++w >= size) w = 0;
      }
      mixSm.reset(0.f);
      fbSm.reset(0.f);
      return;
    }
    for (int i = 0; i < n; ++i)
    {
      const float m = mixSm.process(mix, paramCoef);
      const float f = fbSm.process(fb, paramCoef);
      cur += smooth * (target - cur);
      const float dl = readHermite(buf[0], size, float(w) - cur);
      const float dr = readHermite(buf[1], size, float(w) - cur);
      float fx[2] = {dr, dl}; // cross feedback
      for (int c = 0; c < 2; ++c)
      {
        lp[c] += lpCoef * (fx[c] - lp[c]);
        hp[c] += hpCoef * (lp[c] - hp[c]);
        fx[c] = fastTanh(1.1f * (lp[c] - hp[c])) * (1.f / 1.1f);
      }
      buf[0][size_t(w)] = l[i] + f * fx[0];
      buf[1][size_t(w)] = 0.35f * r[i] + f * fx[1];
      if (++w >= size) w = 0;
      l[i] += m * dl;
      r[i] += m * dr;
    }
  }
};

// ---------------------------------------------------------------------------
// 8 line feedback delay network, Hadamard matrix, damping per line, slow
// modulation of the line lengths, input diffusion.
struct FdnReverb
{
  static constexpr int kLines = 8;
  std::vector<float> line[kLines];
  int size[kLines]{};
  int w[kLines]{};
  float len[kLines]{};
  float lp[kLines]{};
  float sr = 48000.f;
  float lfo = 0.f;
  Smooth2 mixSm;
  float gSm[kLines]{}; // feedback gains and damping, smoothed per sample
  float cSm = 1.f;
  bool idle = true;
  // input allpass diffusers, 4 per channel
  std::vector<float> ap[2][4];
  int apLen[2][4]{}, apPos[2][4]{};

  void prepare(float sampleRate)
  {
    sr = sampleRate;
    static const int base[kLines] = {1433, 1601, 1867, 2053, 2251, 2399, 2617, 2833};
    const float k = sr / 48000.f;
    for (int i = 0; i < kLines; ++i)
    {
      len[i] = float(base[i]) * k;
      size[i] = int(len[i]) + 64;
      line[i].assign(size_t(size[i]), 0.f);
    }
    static const int apBase[2][4] = {{142, 107, 379, 277}, {151, 113, 397, 263}};
    for (int c = 0; c < 2; ++c)
      for (int j = 0; j < 4; ++j)
      {
        apLen[c][j] = std::max(1, int(float(apBase[c][j]) * k));
        ap[c][j].assign(size_t(apLen[c][j]), 0.f);
      }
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
    mixSm.reset(0.f);
    idle = true;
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

  // live: a curve drives MIX, the reverb keeps running (no frozen tail that
  // comes back when the mix goes up again)
  void process(float* l, float* r, int n, float decaySec, float damp, float mix, bool live)
  {
    mix = clampf(mix, 0.f, 1.f);
    if (!live && mix < 1e-4f && mixSm.b < 1e-5f)
    {
      // off: emptied once, restarts clean
      if (!idle)
      {
        reset();
        idle = true;
      }
      return;
    }
    const float mixCoef = smoothCoef(1.f / sr, 0.012f);
    // a size / damp move must not make the recirculating signal jump: the
    // gains glide (20 ms) instead of stepping at every block
    const float glide = smoothCoef(1.f / sr, 0.02f);
    float g[kLines];
    for (int i = 0; i < kLines; ++i) g[i] = std::pow(10.f, -3.f * len[i] / (sr * std::max(decaySec, 0.05f)));
    // the pole is set for 48 kHz and carried to the host rate: used as it is, the
    // cutoff followed the rate and the tail was brighter at 96 and 192 kHz
    const float c = float(1) - std::pow(float(0.85) * clampf(damp, float(0), float(1)), float(48000) / sr);
    if (idle)
    {
      for (int i = 0; i < kLines; ++i) gSm[i] = g[i];
      cSm = c;
      idle = false;
    }
    const float lfoInc = 0.37f / sr;
    for (int i = 0; i < n; ++i)
    {
      const float m = mixSm.process(mix, mixCoef);
      cSm += glide * (c - cSm);
      lfo += lfoInc;
      if (lfo >= 1.f) lfo -= 1.f;
      const float inL = diffuse(0, l[i]), inR = diffuse(1, r[i]);
      float y[kLines];
      for (int k = 0; k < kLines; ++k)
      {
        const float mod = 6.f * sin2pi(lfo + float(k) * 0.125f) * (sr / 48000.f);
        const float v = readHermite(line[k], size[k], float(w[k]) - len[k] - mod - float(8) * (sr / float(48000)));
        lp[k] += cSm * (v - lp[k]);
        gSm[k] += glide * (g[k] - gSm[k]);
        y[k] = lp[k] * gSm[k];
      }
      // fast Walsh-Hadamard transform, normalised
      for (int h = 1; h < kLines; h <<= 1)
        for (int a = 0; a < kLines; a += 2 * h)
          for (int b = a; b < a + h; ++b)
          {
            const float u = y[b], v = y[b + h];
            y[b] = u + v;
            y[b + h] = u - v;
          }
      const float norm = 0.35355339f;
      float outL = 0.f, outR = 0.f;
      for (int k = 0; k < kLines; ++k)
      {
        const float in = (k & 1) ? inR : inL;
        line[k][size_t(w[k])] = y[k] * norm + in * 0.5f;
        if (++w[k] >= size[k]) w[k] = 0;
        if (k & 1) outR += lp[k];
        else outL += lp[k];
      }
      l[i] = l[i] * (1.f - 0.3f * m) + m * 0.45f * outL;
      r[i] = r[i] * (1.f - 0.3f * m) + m * 0.45f * outR;
    }
  }
};

} // namespace meta
