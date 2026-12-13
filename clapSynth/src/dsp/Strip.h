// The MDM1 channel strip (studio/modules/drums.scd, \drumStrip, settings of
// the mixer): 4-band EQ (BLowShelf / BPeakEQ / BPeakEQ / BHiShelf, the RBJ
// cookbook biquads of SC, Q = 1/rq), the real Haas (Haas.h), then the pan = translation of the
// stereo field (doubled travel: at +-1 a mono hit is fully on one side, the
// spread keeps its width). Runs at the engine rate, stereo, after the line
// amplifier. EQ, Haas and pan at rest are bypassed.
#pragma once

#include <cmath>

#include "Haas.h"
#include "ScUgens.h"

namespace clp
{

struct EqBand
{
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
  double z1 = 0, z2 = 0;
  void reset() { z1 = z2 = 0; }
  double process(double x)
  {
    const double y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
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
    const double w0 = kTwoPi * std::min(f, 0.45 * sr) / sr;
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
    const double w0 = kTwoPi * std::min(f, 0.45 * sr) / sr;
    const double alpha = std::sin(w0) * 0.5 * rq;
    const double cs = std::cos(w0);
    set(1 + alpha * A, -2 * cs, 1 - alpha * A, 1 + alpha / A, -2 * cs, 1 - alpha / A);
  }
  // magnitude at hz (display)
  double magnitude(double hz, double sr) const
  {
    const double w = kTwoPi * hz / sr;
    const double c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2 * w), s2 = std::sin(2 * w);
    const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
    const double dr = 1 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
    return std::sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
  }
};

struct EqSettings
{
  double freq[4]{120., 500., 2000., 8000.};
  double gain[4]{};
  double q[4]{1., 1., 1., 1.};
};

// coefficients of the 4 bands (band 0 low shelf, 1-2 peaks, 3 high shelf)
inline void eqDesign(const EqSettings& s, double sr, EqBand* bands)
{
  bands[0].shelf(false, s.freq[0], 1.0 / std::max(0.01, s.q[0]), s.gain[0], sr);
  bands[1].peak(s.freq[1], 1.0 / std::max(0.01, s.q[1]), s.gain[1], sr);
  bands[2].peak(s.freq[2], 1.0 / std::max(0.01, s.q[2]), s.gain[2], sr);
  bands[3].shelf(true, s.freq[3], 1.0 / std::max(0.01, s.q[3]), s.gain[3], sr);
}

class Strip
{
public:
  void allocate(double maxRate) { haas.allocate(maxRate); } // message thread

  void setRate(double sampleRate)
  {
    sr = sampleRate;
    haas.setRate(sr);
    smooth = 1. - std::exp(-1. / (0.03 * sr)); // ~ Lag 0.1 (-60 dB)
    reset();
  }

  void reset()
  {
    for (auto& c : eq)
      for (auto& b : c) b.reset();
    init = false;
  }

  struct Settings
  {
    EqSettings eq;
    Haas::Settings haas;
    double pan = 0.;
  };

  // block of n samples, in place
  void process(const Settings& target, double* L, double* R, int n)
  {
    if (!init)
    {
      cur = target;
      init = true;
    }
    // smoothed settings (SC: gains .lag(0.1), pan .lag(0.05))
    const double blockCoef = 1. - std::pow(1. - smooth, double(n));
    auto glide = [&](double& c, double t) { c += blockCoef * (t - c); };
    bool eqOn = false;
    for (int b = 0; b < 4; ++b)
    {
      glide(cur.eq.freq[b], target.eq.freq[b]);
      glide(cur.eq.gain[b], target.eq.gain[b]);
      glide(cur.eq.q[b], target.eq.q[b]);
      eqOn = eqOn || std::abs(cur.eq.gain[b]) > 0.001;
    }
    glide(cur.pan, target.pan);

    if (eqOn)
    {
      EqBand design[4];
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

    haas.process(target.haas, L, R, n);

    // pan: Pan2(L, pan*2-1) + Pan2(R, pan*2+1)
    const double p = clampd(cur.pan, -1., 1.);
    if (std::abs(p) < 1e-5 && target.pan == 0.) return;
    const double aL = (clampd(p * 2. - 1., -1., 1.) + 1.) * kPi * 0.25;
    const double aR = (clampd(p * 2. + 1., -1., 1.) + 1.) * kPi * 0.25;
    const double lToL = std::cos(aL), lToR = std::sin(aL), rToL = std::cos(aR), rToR = std::sin(aR);
    for (int i = 0; i < n; ++i)
    {
      const double l = L[i], r = R[i];
      L[i] = l * lToL + r * rToL;
      R[i] = l * lToR + r * rToR;
    }
  }

private:
  double sr = 48000., smooth = 0.01;
  EqBand eq[2][4];
  Haas haas;
  bool init = false;
  Settings cur;
};

} // namespace clp
