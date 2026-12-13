// The real Haas effect of the MDM1 channel strip (studio/modules/drums.scd,
// \drumStrip), taken over from kickSynth: a crossover (SC LPF / HPF, 2nd
// order Butterworth) splits each side, the lows stay put, the highs of the
// right side are delayed (DelayC, cubic), then an equal power XFade2 with
// the dry signal. Runs at the engine rate after the hit position, the
// filters in double whatever the sample type. Mix 0 = bypassed (bit-exact,
// no cost).
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "Circuits.h"

namespace snr
{

class Haas
{
public:
  struct Settings
  {
    double mix = 0., delay = 0.015, freq = 700.;
  };

  // the delay line for the highest engine rate (message thread, prepare)
  void allocate(double maxRate) { line.assign(size_t(0.05 * maxRate) + 8, 0.); }

  // no allocation: may run on the audio thread (oversampling change)
  void setRate(double sampleRate)
  {
    sr = sampleRate;
    smooth = 1. - std::exp(-1. / (0.03 * sr)); // ~ Lag 0.1 (-60 dB), like the kick strip
    reset();
  }

  void reset()
  {
    for (auto& f : xo) f.reset();
    std::fill(line.begin(), line.end(), 0.);
    wpos = 0;
    init = false;
    running = false;
    xoFreq = -1.;
  }

  // block of n samples, in place
  void process(const Settings& target, real* L, real* R, int n)
  {
    if (!init)
    {
      cur = target;
      init = true;
    }
    const double blockCoef = 1. - std::pow(1. - smooth, double(n));
    cur.mix += blockCoef * (target.mix - cur.mix);
    cur.delay += blockCoef * (target.delay - cur.delay);
    cur.freq = target.freq;
    const double mix = std::clamp<double>(cur.mix, 0., 1.);
    if (mix <= 0.0005 && target.mix <= 0.0005)
    {
      // off: nothing runs; the next fade in starts from a clean line
      if (running)
      {
        reset();
        init = true;
      }
      return;
    }
    running = true;

    const double fx = std::clamp<double>(cur.freq, 80., 8000.);
    if (std::abs(fx - xoFreq) > 1e-9)
    {
      xoFreq = fx;
      xo[0].setLpf(fx, sr);
      xo[1].setHpf(fx, sr);
      xo[2].setLpf(fx, sr);
      xo[3].setHpf(fx, sr);
    }
    const double xa = mix * kPi * 0.5; // XFade2(dry, wet, mix * 2 - 1)
    const double dryAmp = std::cos(xa), wetAmp = std::sin(xa);
    const double dSamples = std::clamp<double>(cur.delay, 0.001, 0.04) * sr;
    const int size = std::min(int(line.size()), int(0.05 * sr) + 8);
    for (int i = 0; i < n; ++i)
    {
      const double l = double(L[i]), r = double(R[i]);
      const double loL = xo[0].lpf(l), hiL = xo[1].hpf(l);
      const double loR = xo[2].lpf(r), hiR = xo[3].hpf(r);
      line[size_t(wpos)] = real(hiR);
      const double rp = double(wpos) - dSamples;
      const double fl = std::floor(rp);
      const double t = rp - fl;
      int idx = int(fl) - 1;
      while (idx < 0) idx += size;
      const double y0 = double(line[size_t(idx % size)]), y1 = double(line[size_t((idx + 1) % size)]),
                   y2 = double(line[size_t((idx + 2) % size)]), y3 = double(line[size_t((idx + 3) % size)]);
      // DelayC: cubic interpolation
      const double c0 = y1, c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2. * y2 - 0.5 * y3,
                   c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
      const double hiRd = ((c3 * t + c2) * t + c1) * t + c0;
      wpos = (wpos + 1) % size;
      L[i] = real(l * dryAmp + (loL + hiL) * wetAmp);
      R[i] = real(r * dryAmp + (loR + hiRd) * wetAmp);
    }
  }

private:
  // LPF.ar / HPF.ar of SC: 2nd order Butterworth
  struct Butter
  {
    double y1 = 0., y2 = 0., a0 = 1., b1 = 0., b2 = 0.;
    void reset() { y1 = y2 = 0.; }
    void setLpf(double f, double rate)
    {
      const double w = std::clamp<double>(f, 1., 0.49 * rate) * (2.0 * kPi) / rate * 0.5;
      const double C = 1. / std::tan(w), C2 = C * C, s2C = C * 1.4142135623730951;
      a0 = 1. / (1. + s2C + C2);
      b1 = -2. * (1. - C2) * a0;
      b2 = -(1. - s2C + C2) * a0;
    }
    void setHpf(double f, double rate)
    {
      const double w = std::clamp<double>(f, 1., 0.49 * rate) * (2.0 * kPi) / rate * 0.5;
      const double C = std::tan(w), C2 = C * C, s2C = C * 1.4142135623730951;
      a0 = 1. / (1. + s2C + C2);
      b1 = 2. * (1. - C2) * a0;
      b2 = -(1. - s2C + C2) * a0;
    }
    double lpf(double in)
    {
      const double y0 = in + b1 * y1 + b2 * y2;
      const double out = a0 * (y0 + 2. * y1 + y2);
      y2 = y1;
      y1 = y0;
      return out;
    }
    double hpf(double in)
    {
      const double y0 = in + b1 * y1 + b2 * y2;
      const double out = a0 * (y0 - 2. * y1 + y2);
      y2 = y1;
      y1 = y0;
      return out;
    }
  };

  double sr = 48000., smooth = 0.01, xoFreq = -1.;
  Butter xo[4];
  std::vector<real> line;
  int wpos = 0;
  bool init = false, running = false;
  Settings cur;
};

} // namespace snr
