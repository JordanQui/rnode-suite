// Shared parts of the synth ports (Synths.cpp, SynthsMi.cpp, SynthsPi.cpp):
// SC helpers and the Base of every SynthDef (adsr EnvGen with doneAction 2,
// freq2, Rand, the output level), see Synths.h.
#pragma once

#include <algorithm>
#include <cmath>
#include <new>
#include <utility>

#include "ScUgens.h"
#include "Synths.h"

namespace evry
{
namespace sb
{
inline double clip(double x, double lo, double hi) { return std::min(std::max(x, lo), hi); }
inline double ll(double x, double a, double b, double c, double d) { return linlin(x, a, b, c, d); }
inline double le(double x, double a, double b, double c, double d) { return linexp(x, a, b, c, d); }
// .range(lo, hi) of a bipolar UGen
inline double range(double y, double lo, double hi) { return y * (hi - lo) * 0.5 + (hi + lo) * 0.5; }

// SinOsc.ar with a control rate frequency when only the first sample of the
// block is read (an input of a UGen that reads IN0)
struct SinFirst
{
  double ph = 0.0;
  double next(double hz)
  {
    const double y = std::sin(ph);
    ph = sc_wrap(ph + hz * kRadPerSample * kB, 0.0, kTwoPiD);
    return y;
  }
};

// ---------------------------------------------------------------------------
// What every SynthDef has: the adsr EnvGen with doneAction 2, freq2 =
// freq * bend.midiratio, Rand(-1, 1), the output level amp.lag(rls)
struct Base : Synth
{
  Taus rng;
  KrAdsr env;
  Kr envK, f2, level;
  LagK outLag;
  PanGains pg;
  double randPos = 0.0;

  void base(const Ctl& c, uint32_t seed)
  {
    rng.seed(seed);
    randPos = rng.rand(-1.0, 1.0);
    env.start();
    envK = Kr{};
    f2 = Kr{};
    level = Kr{};
    outLag = LagK{};
    pg = PanGains{};
    (void)c;
  }
  // per block: gate, freq2, the envelope
  void head(const Ctl& c, double a, double d, double s, double r, bool useRls = true)
  {
    if (!c.gate) env.release();
    f2.set(c.freq * midiratio(c.bend));
    const double ts = c.timeScale;
    envK.set(env.next(a * ts, d * ts, s, (useRls ? c.rls : r) * ts));
  }
  double e(int i) const { return envK.at(i); }
  // amp.lag(rls) * k
  void outLevel(const Ctl& c, double k) { level.set(outLag.next(c.amp, c.rls) * k); }
  // Out.ar(out, Pan2.ar(sig, Rand(-1, 1) * pan, amp.lag(rls) * k))
  void panOut(const Ctl& c, const double* sig, double k, double* L, double* R)
  {
    pg.block(randPos * c.pan, outLag.next(c.amp, c.rls) * k);
    for (int i = 0; i < kB; ++i)
    {
      L[i] = sig[i] * pg.left(i);
      R[i] = sig[i] * pg.right(i);
    }
  }
  bool alive() const { return !env.finished(); }
};

// XFade2.ar(a, b, pan) with a control rate pan (gains ramped)
struct XFadeK
{
  PanGains g;
  void block(double pan) { g.block(pan, 1.0); }
  double mix(double a, double b, int i) const { return a * g.left(i) + b * g.right(i); }
};


// constructs a synth in the voice storage
constexpr size_t kArena = 1u << 20; // 1 MB per voice

template <class T, class... A>
Synth* make(void* mem, A&&... args)
{
  static_assert(sizeof(T) <= kArena, "synth larger than the voice storage");
  static_assert(alignof(T) <= 64, "alignment");
  return new (mem) T(std::forward<A>(args)...);
}

} // namespace sb

// the families of the other files (index inside the family)
Synth* constructMi(int index, void* mem); // mpe_mi_synths.scd, 48
Synth* constructPi(int index, void* mem); // mpe_piano_synths.scd, 22

} // namespace evry
