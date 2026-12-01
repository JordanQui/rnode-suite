// The MDM1 channel strip (studio/modules/drums.scd, \drumStrip, settings of
// the mixer): 4-band EQ (BLowShelf / BPeakEQ / BPeakEQ / BHiShelf, the RBJ
// cookbook biquads of SC, Q = 1/rq), real Haas effect (crossover: the lows
// stay put, the highs of the right side are delayed, equal power XFade2 with
// the dry signal), pan = translation of the stereo field (doubled travel:
// at +-1 a mono hit is fully on one side, the spread keeps its width).
// Runs at the engine rate, stereo.
#pragma once

#include <cmath>
#include <vector>

#include "Ugens.h"

namespace kck
{

struct Biquad
{
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
  double z1 = 0, z2 = 0;
  void reset() { z1 = z2 = 0; }
  real process(real x)
  {
    const double y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return real(y);
  }
  void set(double nb0, double nb1, double nb2, double na0, double na1, double na2)
  {
    b0 = nb0 / na0;
    b1 = nb1 / na0;
    b2 = nb2 / na0;
    a1 = na1 / na0;
    a2 = na2 / na0;
  }
  // BLowShelf.ar(in, freq, rs, db) / BHiShelf (rs = 1/S)
  void shelf(bool high, double f, double rs, double db, double sr)
  {
    const double A = std::pow(10.0, db / 40.0);
    const double w0 = kTwoPiD * std::min(f, 0.45 * sr) / sr;
    const double cs = std::cos(w0), sn = std::sin(w0);
    const double alpha = sn * 0.5 * std::sqrt(std::max(0.0, (A + 1.0 / A) * (rs - 1.0) + 2.0));
    const double sA = 2.0 * std::sqrt(A) * alpha;
    if (!high)
      set(A * ((A + 1) - (A - 1) * cs + sA), 2 * A * ((A - 1) - (A + 1) * cs), A * ((A + 1) - (A - 1) * cs - sA),
          (A + 1) + (A - 1) * cs + sA, -2 * ((A - 1) + (A + 1) * cs), (A + 1) + (A - 1) * cs - sA);
    else
      set(A * ((A + 1) + (A - 1) * cs + sA), -2 * A * ((A - 1) + (A + 1) * cs), A * ((A + 1) + (A - 1) * cs - sA),
          (A + 1) - (A - 1) * cs + sA, 2 * ((A - 1) - (A + 1) * cs), (A + 1) - (A - 1) * cs - sA);
  }
  // BPeakEQ.ar(in, freq, rq, db)
  void peak(double f, double rq, double db, double sr)
  {
    const double A = std::pow(10.0, db / 40.0);
    const double w0 = kTwoPiD * std::min(f, 0.45 * sr) / sr;
    const double alpha = std::sin(w0) * 0.5 * rq;
    const double cs = std::cos(w0);
    set(1 + alpha * A, -2 * cs, 1 - alpha * A, 1 + alpha / A, -2 * cs, 1 - alpha / A);
  }
  // magnitude at hz (display)
  double magnitude(double hz, double sr) const
  {
    const double w = kTwoPiD * hz / sr;
    const double c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2 * w), s2 = std::sin(2 * w);
    const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
    const double dr = 1 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
    return std::sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
  }
};

struct EqSettings
{
  real freq[4]{120., 500., 2000., 8000.};
  real gain[4]{};
  real q[4]{1., 1., 1., 1.};
};

// coefficients of the 4 bands (band 0 low shelf, 1-2 peaks, 3 high shelf)
inline void eqDesign(const EqSettings& s, double sr, Biquad* bands)
{
  bands[0].shelf(false, s.freq[0], 1.0 / std::max(real(0.01), s.q[0]), s.gain[0], sr);
  bands[1].peak(s.freq[1], 1.0 / std::max(real(0.01), s.q[1]), s.gain[1], sr);
  bands[2].peak(s.freq[2], 1.0 / std::max(real(0.01), s.q[2]), s.gain[2], sr);
  bands[3].shelf(true, s.freq[3], 1.0 / std::max(real(0.01), s.q[3]), s.gain[3], sr);
}

class Strip
{
public:
  void prepare(real sampleRate, real maxRate)
  {
    sr = sampleRate;
    delay.assign(size_t(0.05 * maxRate) + 8, 0.);
    smooth = 1. - std::exp(-1. / (0.03 * sr)); // ~ Lag 0.1 (-60 dB)
    reset();
  }

  void reset()
  {
    for (auto& c : eq)
      for (auto& b : c) b.reset();
    for (auto& f : xo) f.reset();
    std::fill(delay.begin(), delay.end(), 0.);
    wpos = 0;
    init = false;
  }

  struct Settings
  {
    EqSettings eq;
    real haasMix = 0., haasDelay = 0.015, haasFreq = 700., pan = 0.;
  };

  // block of n samples, in place
  void process(const Settings& target, real* L, real* R, int n)
  {
    if (!init)
    {
      cur = target;
      init = true;
    }
    // smoothed settings (SC: gains .lag(0.1), pan .lag(0.05))
    const real blockCoef = 1. - std::pow(1. - smooth, real(n));
    auto glide = [&](real& c, real t) { c += blockCoef * (t - c); };
    bool eqOn = false;
    for (int b = 0; b < 4; ++b)
    {
      glide(cur.eq.freq[b], target.eq.freq[b]);
      glide(cur.eq.gain[b], target.eq.gain[b]);
      glide(cur.eq.q[b], target.eq.q[b]);
      eqOn = eqOn || std::abs(cur.eq.gain[b]) > 0.001;
    }
    glide(cur.haasMix, target.haasMix);
    glide(cur.haasDelay, target.haasDelay);
    glide(cur.pan, target.pan);
    cur.haasFreq = target.haasFreq;

    if (eqOn)
    {
      Biquad design[4];
      eqDesign(cur.eq, sr, design);
      for (int c = 0; c < 2; ++c)
        for (int b = 0; b < 4; ++b)
        {
          eq[c][b].b0 = design[b].b0;
          eq[c][b].b1 = design[b].b1;
          eq[c][b].b2 = design[b].b2;
          eq[c][b].a1 = design[b].a1;
          eq[c][b].a2 = design[b].a2;
        }
      for (int i = 0; i < n; ++i)
        for (int b = 0; b < 4; ++b)
        {
          L[i] = eq[0][b].process(L[i]);
          R[i] = eq[1][b].process(R[i]);
        }
    }

    // Haas: L = lo + hi, R = lo + hi delayed (DelayC), XFade2 with the dry
    const real fx = clampr(cur.haasFreq, 80., 8000.);
    xo[0].setLpf(fx, sr);
    xo[1].setHpf(fx, sr);
    xo[2].setLpf(fx, sr);
    xo[3].setHpf(fx, sr);
    const real mix = clampr(cur.haasMix, 0., 1.);
    const real xa = (mix * 2. - 1. + 1.) * kPi * 0.25;
    const real dryAmp = std::cos(xa), wetAmp = std::sin(xa);
    const real dSamples = clampr(cur.haasDelay, 0.001, 0.04) * sr;
    const int size = int(delay.size());
    // pan: Pan2(L, pan*2-1) + Pan2(R, pan*2+1)
    const real p = clampr(cur.pan, -1., 1.);
    const real aL = (clampr(p * 2. - 1., -1., 1.) + 1.) * kPi * 0.25;
    const real aR = (clampr(p * 2. + 1., -1., 1.) + 1.) * kPi * 0.25;
    const real lToL = std::cos(aL), lToR = std::sin(aL), rToL = std::cos(aR), rToR = std::sin(aR);
    for (int i = 0; i < n; ++i)
    {
      real l = L[i], r = R[i];
      // the crossover always runs so that the Haas fades in without a click
      const real loL = xo[0].lpf(l), hiL = xo[1].hpf(l);
      const real loR = xo[2].lpf(r), hiR = xo[3].hpf(r);
      delay[size_t(wpos)] = hiR;
      const real rp = real(wpos) - dSamples;
      const real fl = std::floor(rp);
      const real t = rp - fl;
      auto at = [&](int k) {
        int idx = int(fl) + k;
        while (idx < 0) idx += size;
        return delay[size_t(idx % size)];
      };
      const real y0 = at(-1), y1 = at(0), y2 = at(1), y3 = at(2);
      // DelayC: cubic interpolation
      const real c0 = y1, c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2. * y2 - 0.5 * y3,
                  c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
      const real hiRd = ((c3 * t + c2) * t + c1) * t + c0;
      wpos = (wpos + 1) % size;
      if (mix > 0.0005)
      {
        l = l * dryAmp + (loL + hiL) * wetAmp;
        r = r * dryAmp + (loR + hiRd) * wetAmp;
      }
      L[i] = l * lToL + r * rToL;
      R[i] = l * lToR + r * rToR;
    }
  }

private:
  real sr = 48000., smooth = 0.01;
  Biquad eq[2][4];
  Sos xo[4];
  std::vector<real> delay;
  int wpos = 0;
  bool init = false;
  Settings cur;
};

} // namespace kck
