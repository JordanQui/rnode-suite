// State variable filter with a saturating resonance, shared by the suite.
//
// Zero delay feedback (trapezoidal integrators). What limits a real one (OTA or
// op-amp with diodes across the resonance path) is its damping, which grows with
// the amplitude of the band-pass state:
//     hp = x - lp - (k + c bp^2) bp
// The resonance compresses, a signal far from the cutoff stays clean and the
// behaviour is the same at every sample rate.
//
// It replaces `s1 = 2 tanh(s1 / 2)` applied to the state after every sample.
// That is a leak whose strength is per SAMPLE: twice as strong at twice the
// rate, and relative to the filter's own motion stronger as the cutoff goes
// down, so it distorted the bass of every sound.
#pragma once

#include <cmath>

namespace rnode
{

template <class T>
struct SatSvf
{
  T s1 = 0, s2 = 0;
  void reset() { s1 = s2 = 0; }

  // damping coefficient c that compresses as the old state clipper did at
  // 1 kHz when running at `rate`: the presets keep their resonance
  static constexpr double limiterFor(double rate) { return rate / (24.0 * 3.14159265358979 * 1000.0); }

  struct Out
  {
    T lp, bp, hp;
  };
  // g = tan(pi fc / fs), k = damping at low level (2 = none, 0 = self oscillation)
  inline Out process(T x, T g, T k, T c)
  {
    // the band-pass output with the damping of the state, then with its own:
    // the damping is never negative, so each pass is a stable linear filter
    const T e = g * (x - s2) + s1;
    T kk = k + c * s1 * s1;
    T bp = e / (T(1) + g * (kk + g));
    kk = k + c * bp * bp;
    bp = e / (T(1) + g * (kk + g));
    const T v1 = bp - s1;
    s1 = bp + v1;
    const T v2 = g * bp;
    const T lp = v2 + s2;
    s2 = lp + v2;
    return {lp, bp, x - lp - kk * bp};
  }
};

} // namespace rnode
