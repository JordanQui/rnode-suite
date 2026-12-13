// Real-time oscillators 1-3 (board C, osc1/osc2/osc3.cir).
//
// Reduction (docs/03): the circuit waveforms themselves. spice/extract_osc.py
// stores one period of each output (loaded by its 5k level pot) at 11 Shape
// positions, at the reference frequency, after the alignment of the service
// manual; the frequency is the extracted law against the dial (column open)
// and a column voltage is an exact shift of the dial (both enter the same expo
// base node), divisions per volt measured at the reference dial.
// Band limiting: each period is stored as a mip-map of harmonic-truncated
// copies (one per octave), built once from its FFT; the engine runs
// oversampled and the copy is chosen so that no harmonic passes 0.45 fs.
// Approximation (H-RT1): the waveform shape is the one at the reference
// frequency at every frequency (the flyback lasts ~1 us: its share of the
// period is below 1 % up to ~10 kHz).
#pragma once

#include "Common.h"
#include "Profile.h"
#include "tables/OscTables.h"

#include <complex>
#include <memory>
#include <vector>

namespace ems
{

class OscBank
{
public:
  static constexpr int kLevels = 10;   // harmonics 512, 256, .. 1
  static constexpr int kN = tables::kOscPeriod;
  // table [osc 0..2][output 0..1][shape 0..10][level] -> kN floats
  static const OscBank& get()
  {
    static const OscBank b;
    return b;
  }
  const float* table(int osc, int out, int shape, int level) const
  {
    return data.data() + ((((size_t(osc) * 2 + size_t(out)) * tables::kOscShapes + size_t(shape)) * kLevels + size_t(level)) * kN);
  }

private:
  OscBank()
  {
    data.resize(size_t(3) * 2 * tables::kOscShapes * kLevels * kN);
    const float (*src[3][2])[kN] = {{tables::kOsc1Sine, tables::kOsc1Saw},
                                    {tables::kOsc2Tri, tables::kOsc2Sq},
                                    {tables::kOsc3Tri, tables::kOsc3Sq}};
    std::vector<std::complex<double>> X(kN), Y(kN);
    for (int o = 0; o < 3; ++o)
      for (int k = 0; k < 2; ++k)
        for (int s = 0; s < tables::kOscShapes; ++s)
        {
          for (int i = 0; i < kN; ++i) X[size_t(i)] = src[o][k][s][i];
          fft(X, false);
          for (int L = 0; L < kLevels; ++L)
          {
            const int hmax = (kN / 2) >> L;
            for (int i = 0; i < kN; ++i)
            {
              const int hh = i <= kN / 2 ? i : kN - i;
              Y[size_t(i)] = hh < hmax || (hh == hmax && L == 0) ? X[size_t(i)] : 0.0;
            }
            fft(Y, true);
            float* t = data.data() + ((((size_t(o) * 2 + size_t(k)) * tables::kOscShapes + size_t(s)) * kLevels + size_t(L)) * kN);
            for (int i = 0; i < kN; ++i) t[i] = float(Y[size_t(i)].real());
          }
        }
  }
  static void fft(std::vector<std::complex<double>>& a, bool inverse)
  {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
      size_t bit = n >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
      const double ang = 2 * kPi / double(len) * (inverse ? 1 : -1);
      const std::complex<double> wl(std::cos(ang), std::sin(ang));
      for (size_t i = 0; i < n; i += len)
      {
        std::complex<double> w(1);
        for (size_t j = 0; j < len / 2; ++j)
        {
          const auto u = a[i + j], v = a[i + j + len / 2] * w;
          a[i + j] = u + v;
          a[i + j + len / 2] = u - v;
          w *= wl;
        }
      }
    }
    if (inverse)
      for (auto& x : a) x /= double(n);
  }
  std::vector<float> data;
};

class Oscillator
{
public:
  void setup(int index)
  {
    osc = index;
    const double* t = nominal();
    for (int i = 0; i < tables::kOscDials; ++i) hz[i] = t[i];
  }
  const double* nominal() const { return osc == 0 ? tables::kOsc1Hz : (osc == 1 ? tables::kOsc2Hz : tables::kOsc3Hz); }
  // profile: deviation of log2 f at the sensitivity dials (Profile.h)
  void setDeviation(const double* devOct, const double* dials, int n)
  {
    const double* t = nominal();
    for (int i = 0; i < tables::kOscDials; ++i)
      hz[i] = t[i] * std::exp2(devAt(dials, devOct, n, 0.5 * i));
  }
  const double* law() const { return hz; }
  void prepare(double sampleRate) { fs = sampleRate; bank = &OscBank::get(); phase = 0.0; }
  void reset(double ph = 0.0) { phase = ph; }

  // dial: frequency dial + column shift (divisions); shape: Shape dial.
  // Writes the two outputs (V, at the top of their level pots).
  void process(double dial, double shape, double& out0, double& out1)
  {
    double f = dialTableLog(hz, tables::kOscDials, dial);
    f = clampd(f, 1e-4, 0.45 * fs);
    freq = f;
    // mip level: highest harmonic count below 0.45 fs
    const double hmax = 0.45 * fs / f;
    double lv = std::log2(double(OscBank::kN / 2) / std::max(hmax, 1.0));
    lv = clampd(lv, 0.0, OscBank::kLevels - 1.001);
    const int L = int(lv);
    const double lf = lv - L;
    const double sh = clampd(shape, 0.0, 10.0);
    const int S = std::min(int(sh), tables::kOscShapes - 2);
    const double sf = sh - S;
    const double x = phase * OscBank::kN;
    const int i0 = int(x) & (OscBank::kN - 1);
    const int i1 = (i0 + 1) & (OscBank::kN - 1);
    const double fr = x - std::floor(x);
    for (int k = 0; k < 2; ++k)
    {
      auto rd = [&](int s, int l) {
        const float* t = bank->table(osc, k, s, l);
        return t[i0] + fr * (t[i1] - t[i0]);
      };
      const double a = rd(S, L) + sf * (rd(S + 1, L) - rd(S, L));
      double v = a;
      if (lf > 0.0 && L + 1 < OscBank::kLevels)
      {
        const double b = rd(S, L + 1) + sf * (rd(S + 1, L + 1) - rd(S, L + 1));
        v = a + lf * (b - a);
      }
      (k == 0 ? out0 : out1) = v;
    }
    phase += f / fs;
    phase -= std::floor(phase);
  }
  double frequency() const { return freq; }

private:
  const OscBank* bank = nullptr;
  int osc = 0;
  double fs = 48000.0, phase = 0.0, freq = 0.0;
  double hz[tables::kOscDials] = {};
};

} // namespace ems
