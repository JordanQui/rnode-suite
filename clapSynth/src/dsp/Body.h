// The body of the hands (not in the MDM1): noise alone is thin, so every hand
// of a clap also strikes two sines, harmonics of one pitch. They belong to the
// hands only: each pair has its own short envelope and the tail never feeds
// them, nor do they go through the combs and the spring (which would smear them
// over the tail). They join the noise in front of the engine's tanh, so both
// saturate together.
//  - harmonic 1..16 and level of each sine, PITCH = harmonic 1 at C4,
//  - LENGTH of a pair, BEND: pitch fall (+) or rise (-) at every hand,
//  - CLIMB: every hand plays the harmonics n steps further (folded in 1..16),
//  - FM: sine 2 moves the phase of sine 1, even when its own level is 0.
// No random draw: with both levels at 0 the engines are the MDM1 ones, bit for
// bit.
#pragma once

#include <algorithm>
#include <cmath>

#include "ScUgens.h"

namespace clp
{

struct BodyParams
{
  double hz = 330.; // harmonic 1, keyboard / tune / bend included
  double level[2]{0., 0.};
  int harm[2]{1, 3};
  double length = 0.012, bend = 0., fm = 0.;
  int climb = 0;
  bool on() const { return level[0] > 0. || level[1] > 0.; }
};

class Body
{
public:
  static constexpr int kMaxHarm = 16;
  // harmonic of hand k: climbs and comes back inside 1..16
  static int harmonic(int h, int climb, int k)
  {
    constexpr int period = 2 * (kMaxHarm - 1);
    int x = (h - 1 + climb * k) % period;
    if (x < 0) x += period;
    return 1 + (x < kMaxHarm ? x : period - x);
  }

  // a new hit
  void reset(const BodyParams& p)
  {
    for (auto& h : hands) h.on = false;
    live = count = 0;
    active = p.on();
    length = p.length;
  }
  // a hand that claps `delay` seconds from now. maxLength: hands that follow
  // each other very fast (LFO Clap) may not pile up
  void strike(double delay, double gain, const Rate& r, double timeTol, double maxLength = 1.)
  {
    const int k = count++;
    if (!active) return;
    Hand& h = hands[k % N];
    if (!h.on) ++live;
    h = Hand{};
    h.on = true;
    h.index = k;
    h.wait = int(std::lround(delay * r.sr));
    h.gain = gain;
    const double len = std::max(std::min(length * timeTol, maxLength), 0.0005) * r.sr;
    h.fall = std::exp(kCurve / len);
    h.bendFall = std::exp(-1. / std::max(0.15 * len, 0.0003 * r.sr));
    tuneHand(h, r);
  }
  // settings, once per block
  void block(const BodyParams& p, const double* tuneTol, const Rate& r)
  {
    active = p.on();
    if (!active)
    {
      for (auto& h : hands) h.on = false;
      live = 0;
      return;
    }
    s = p;
    length = p.length;
    tol[0] = tuneTol[0];
    tol[1] = tuneTol[1];
    bendAmt = std::exp2(2. * p.bend) - 1.; // +-2 octaves
    fmIndex = p.fm * 4. / kTwoPi;          // up to 4 rad
    second = p.level[1] > 0. || p.fm > 0.;
    if (live > 0)
      for (auto& h : hands)
        if (h.on) tuneHand(h, r);
  }
  double next()
  {
    if (live == 0) return 0.;
    const auto& sine = SineTable::get();
    double y = 0.;
    for (auto& h : hands)
    {
      if (!h.on) continue;
      if (h.wait > 0)
      {
        --h.wait;
        continue;
      }
      // the SC curve -4 of the hands: exponential, really 0 at the end
      const double e = (h.env - kEnd) * kNorm;
      if (e <= 0.)
      {
        h.on = false;
        --live;
        continue;
      }
      const double b = 1. + bendAmt * h.bend;
      double v = 0., m = 0.;
      if (second)
      {
        m = sine.at(h.phase[1]);
        v = m * h.level[1];
        h.phase[1] += std::min(h.inc[1] * b, 0.45);
        h.phase[1] -= std::floor(h.phase[1]);
      }
      double ph = h.phase[0] + m * fmIndex * e;
      ph -= std::floor(ph);
      v += sine.at(ph) * h.level[0];
      h.phase[0] += std::min(h.inc[0] * b, 0.45);
      h.phase[0] -= std::floor(h.phase[0]);
      y += v * e * h.gain;
      h.env *= h.fall;
      h.bend *= h.bendFall;
    }
    return y;
  }

private:
  static constexpr int N = 8;
  static constexpr double kCurve = -4., kEnd = 0.01831563888873418, kNorm = 1. / (1. - kEnd);
  struct Hand
  {
    bool on = false;
    int index = 0, wait = 0;
    double gain = 1., env = 1., fall = 0., bend = 1., bendFall = 0.;
    double phase[2]{0., 0.}, inc[2]{0., 0.}, level[2]{0., 0.};
  };
  void tuneHand(Hand& h, const Rate& r) const
  {
    for (int i = 0; i < 2; ++i)
    {
      const double f = s.hz * double(harmonic(s.harm[i], s.climb, h.index)) * tol[i];
      h.inc[i] = f * r.inv;
      // a harmonic above the audio band fades out instead of folding back
      h.level[i] = s.level[i] * clampd((20000. - f) / 6000., 0., 1.);
    }
  }

  Hand hands[N];
  BodyParams s;
  double tol[2]{1., 1.};
  double length = 0.012, bendAmt = 0., fmIndex = 0.;
  int live = 0, count = 0;
  bool active = false, second = false;
};

} // namespace clp
