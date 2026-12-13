// The MI synths of the studio (studio/modules/synths/mpe_mi_synths.scd):
// 6 Mutable Instruments oscillators x 8 variations, played by the strike
// (vel) AND the depth of the press (amp):
//   ~miHit   = EnvGen.kr(Env.perc(0.002, dec, 1, -4), gate) * vel.lag(0.005)
//   ~miDrive = ((hit * hitAmt) + amp.lag(0.04)).clip(0, 1)
//   ~miAmp   = (((amp.lag(rls) * 0.85) + (hit * 0.55)) * k).clip(0, k * 1.4)
//   ~miAtt   = vel.linexp(0.01, 1, slow, 0.001)
// then Balance2 (stereo modules) or Pan2 at the level ~miAmp.
#include "MiUgens.h"
#include "SynthBase.h"

namespace evry
{
namespace
{
using namespace sb;

// Lag UGens of a SynthDef, taken in the order of the code (the same path
// every block)
struct Lags
{
  LagK l[24];
  int n = 0;
  void begin() { n = 0; }
  double operator()(double x, double t) { return l[std::min(n++, 23)].next(x, t); }
};

// hit / drive / output level of the MI synths
struct MiBase : Base
{
  PercEnv hitEnv;
  LagK velLag, driveLag, outLag2;
  Lags lag;
  double hit = 0.0, drive = 0.0;
  Kr outAmp;
  void miStart(const Ctl& c, uint32_t seed)
  {
    base(c, seed);
    hitEnv.start(kKR);
  }
  // per block, before the envelope: ~miHit, ~miDrive, ~miAmp
  void miBlock(const Ctl& c, double hitDec, double k, double hitAmt = 1.0)
  {
    lag.begin();
    hit = hitEnv.next(0.002, hitDec, -4.0) * velLag.next(c.vel, 0.005);
    drive = clip((hit * hitAmt) + driveLag.next(c.amp, 0.04), 0.0, 1.0);
    outAmp.set(clip(((outLag2.next(c.amp, c.rls) * 0.85) + (hit * 0.55)) * k, 0.0, k * 1.4));
  }
  static double att(const Ctl& c, double slow) { return le(c.vel, 0.01, 1, slow, 0.001); }
  // Balance2.ar(l, r, Rand(-1, 1) * pan, outAmp)
  void balanceOut(const Ctl& c, const double* l, const double* r, double* L, double* R)
  {
    pg.block(randPos * c.pan, outAmp);
    for (int i = 0; i < kB; ++i)
    {
      L[i] = l[i] * pg.left(i);
      R[i] = r[i] * pg.right(i);
    }
  }
  // the aux output is silent for this sound: out + aux in the centre
  void monoOut(const Ctl& c, const double* l, const double* r, double* L, double* R)
  {
    double m[kB];
    for (int i = 0; i < kB; ++i) m[i] = l[i] + r[i];
    panOutAmp(c, m, L, R);
  }
  // Pan2.ar(sig, Rand(-1, 1) * pan, outAmp)
  void panOutAmp(const Ctl& c, const double* sig, double* L, double* R)
  {
    pg.block(randPos * c.pan, outAmp);
    for (int i = 0; i < kB; ++i)
    {
      L[i] = sig[i] * pg.left(i);
      R[i] = sig[i] * pg.right(i);
    }
  }
};

// ===========================================================================
// mi_plaits: MiPlaits(pitch, engine, harm, timbre, morph, Trig1.kr(gate,
// 0.003), drive, 0, 0, 0, decay, vel.linlin(lpgLo, lpgHi)), Balance2
// ===========================================================================

enum Src { kDrive, kModL, kC1L, kPress };

struct PlSpec
{
  int engine;
  double hitDec, attSlow, k;
  Src harm, timbre, morph;
  double decLo, decHi; // ctrl2.linlin(lo, hi), or mod (string / modal)
  bool decayFromMod;
  double lpgLo, lpgHi;
  bool mono = false; // the aux output is (nearly) silent: centred mono out + aux
};

const PlSpec kPl[8] = {
    {0, 0.25, 0.06, 0.8, kC1L, kModL, kDrive, 0.2, 0.9, false, 0.15, 0.9},     // va
    {1, 0.22, 0.05, 0.75, kDrive, kModL, kC1L, 0.2, 0.8, false, 0.1, 0.85},    // ws
    {2, 0.35, 0.04, 0.8, kModL, kDrive, kC1L, 0.25, 0.85, false, 0.1, 0.9},    // fm
    {5, 0.28, 0.06, 0.8, kC1L, kModL, kPress, 0.2, 0.85, false, 0.15, 0.9},    // wt
    {7, 0.3, 0.05, 0.8, kModL, kC1L, kPress, 0.2, 0.8, false, 0.2, 0.9},       // speech
    {10, 0.4, 0.03, 0.85, kModL, kPress, kC1L, 0.3, 0.95, false, 0.1, 0.85, true},   // particle
    {11, 0.15, 0.02, 0.85, kC1L, kPress, kDrive, 0.3, 0.98, true, 0.1, 0.8, true},   // string
    {12, 0.12, 0.02, 0.85, kC1L, kDrive, kPress, 0.35, 0.99, true, 0.05, 0.75, true}, // modal
};

struct MiPl : MiBase
{
  PlSpec s;
  MiPlaits pl;
  Trig1K trig;
  LagK pressLag;
  explicit MiPl(const PlSpec& sp) : s(sp) {}
  void start(const Ctl& c, uint32_t seed) override
  {
    miStart(c, seed);
    pl.start();
  }
  double src(Src k, const Ctl& c, double press)
  {
    switch (k)
    {
      case kDrive: return drive;
      case kModL: return lag(c.mod, 0.05);
      case kC1L: return lag(c.ctrl1, 0.1);
      default: return press;
    }
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    miBlock(c, s.hitDec, s.k);
    head(c, att(c, s.attSlow), 0.2, 1.0, 0.0);
    const double press = pressLag.next(c.amp, 0.05);
    MiPlaits::In in;
    in.pitch = cpsmidi(f2);
    in.engine = s.engine;
    in.harm = src(s.harm, c, press);
    in.timbre = src(s.timbre, c, press);
    in.morph = src(s.morph, c, press);
    in.trigger = trig.next(c.gate ? 1.0 : 0.0, 0.003);
    in.level = drive;
    in.decay = s.decayFromMod ? lag(ll(c.mod, 0, 1, s.decLo, s.decHi), 0.08) : ll(c.ctrl2, 0, 1, s.decLo, s.decHi);
    in.lpgColour = ll(c.vel, 0, 1, s.lpgLo, s.lpgHi);
    double o[kB], a[kB];
    pl.block(in, o, a);
    for (int i = 0; i < kB; ++i)
    {
      o[i] *= e(i);
      a[i] *= e(i);
    }
    if (s.mono) monoOut(c, o, a, L, R);
    else balanceOut(c, o, a, L, R);
    return alive();
  }
};

// ===========================================================================
// mi_braids: MiBraids(pitch, timbre, color, model, Trig1.kr(gate, 0.003),
// resamp 1), the envelope, a BMoog for some, tanh, Pan2
// ===========================================================================

enum class Br { Sub, Sync, Swarm, Harmo, Fbfm, Bowed, Bell, Wtbl };

template <Br K>
struct MiBr : MiBase
{
  MiBraids br;
  Trig1K trig;
  LagK pressLag, cutLag, bellLag;
  BMoog filt;
  RingzA ringz;
  Kr hitK;
  void start(const Ctl& c, uint32_t seed) override
  {
    miStart(c, seed);
    br.start(K == Br::Wtbl ? 2 : 1, braids);
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    MiBraids::In in;
    in.trig = 0.0;
    double press = 0.0;
    switch (K)
    {
      case Br::Sub:
        miBlock(c, 0.25, 0.6);
        head(c, att(c, 0.05), 0.2, 1.0, 0.0);
        in.timbre = lag(c.mod, 0.05);
        in.color = lag(c.ctrl1, 0.1);
        in.model = 6;
        break;
      case Br::Sync:
        miBlock(c, 0.2, 0.6);
        head(c, att(c, 0.04), 0.15, 1.0, 0.0);
        in.timbre = drive;
        in.color = lag(c.mod, 0.05);
        in.model = 8;
        break;
      case Br::Swarm:
        miBlock(c, 0.5, 0.55);
        press = pressLag.next(c.amp, 0.05);
        head(c, att(c, 0.12), 0.25, 1.0, 0.0);
        in.timbre = lag(c.mod, 0.06);
        in.color = lag(c.ctrl1, 0.1);
        in.model = 14;
        break;
      case Br::Harmo:
        miBlock(c, 0.35, 0.6);
        head(c, att(c, 0.08), 0.2, 1.0, 0.0);
        in.timbre = lag(c.mod, 0.05);
        in.color = drive;
        in.model = 24;
        break;
      case Br::Fbfm:
        miBlock(c, 0.3, 0.55);
        head(c, att(c, 0.03), 0.2, 1.0, 0.0);
        in.timbre = drive;
        in.color = lag(c.mod, 0.05);
        in.model = 26;
        break;
      case Br::Bowed:
        miBlock(c, 0.45, 0.7);
        head(c, att(c, 0.1), 0.25, 1.0, 0.0);
        in.timbre = drive;
        in.color = lag(c.mod, 0.06);
        in.model = 29;
        break;
      case Br::Bell:
        miBlock(c, 0.1, 0.75);
        press = pressLag.next(c.amp, 0.05);
        head(c, 0.001, 0.2, 1.0, 0.0);
        in.timbre = lag(c.vel, 0.01);
        in.color = lag(c.mod, 0.06);
        in.model = 32;
        break;
      case Br::Wtbl:
        miBlock(c, 0.3, 0.6);
        press = pressLag.next(c.amp, 0.05);
        head(c, att(c, 0.05), 0.2, 1.0, 0.0);
        in.timbre = lag(c.mod, 0.05);
        in.color = lag(c.ctrl1, 0.1);
        in.model = 37;
        in.decim = int(std::round(ll(c.ctrl2, 0, 1, 1, 8)));
        in.bits = int(std::round(ll(press, 0, 1, 0, 3)));
        in.ws = ll(c.vel, 0, 1, 0, 0.6);
        break;
    }
    in.pitch = cpsmidi(f2);
    in.trig = trig.next(c.gate ? 1.0 : 0.0, 0.003);
    double sig[kB];
    br.block(in, sig);
    for (int i = 0; i < kB; ++i) sig[i] *= e(i);
    switch (K)
    {
      case Br::Sub:
        filt.block(cutLag.next(clip(f2 * le(drive, 0.001, 1, 1.2, 10), 60, 16000), 0.03), 0.15 + (c.ctrl2 * 0.3), 0);
        for (int i = 0; i < kB; ++i) sig[i] = std::tanh(filt.next(sig[i]));
        break;
      case Br::Sync:
        filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 1.5, 9), 60, 16000), 0.04), 0.12 + (c.ctrl1 * 0.35), 0);
        for (int i = 0; i < kB; ++i) sig[i] = std::tanh(filt.next(sig[i]));
        break;
      case Br::Swarm:
        filt.block(cutLag.next(clip(le(press, 0, 1, 300, 11000), 80, 17000), 0.07), 0.1 + (c.ctrl2 * 0.2), 0);
        for (int i = 0; i < kB; ++i) sig[i] = filt.next(sig[i]);
        break;
      case Br::Fbfm:
        filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 2, 10), 80, 16000), 0.04), 0.12 + (c.ctrl1 * 0.25), 0);
        for (int i = 0; i < kB; ++i) sig[i] = std::tanh(filt.next(sig[i]));
        break;
      case Br::Bell:
      {
        // sig + (Ringz.ar(sig * hit, freq2 * 2.756, press.linlin(0.4, 3.5)) * 0.15)
        hitK.set(hit);
        ringz.block(clip(f2 * 2.756, 50, 17000), ll(press, 0, 1, 0.4, 3.5));
        for (int i = 0; i < kB; ++i) sig[i] = std::tanh(sig[i] + (ringz.next(sig[i] * hitK.at(i)) * 0.15));
        break;
      }
      default: break;
    }
    panOutAmp(c, sig, L, R);
    return alive();
  }
};

// ===========================================================================
// mi_rings: exciter = (noise * press.linlin(0, n)) + (WhiteNoise * hit * w),
// MiRings(exciter, Trig1.kr(gate, 0.003), pit, mod, drive, damp, ctrl1,
// model, 1, 0), Balance2
// ===========================================================================

enum class Ex { Pink, Brown, Sine, None };

struct RgSpec
{
  double hitDec, atk, k;
  Ex noise;
  double noiseAmt, whiteAmt, structLag, dampLo, dampHi, dampLag;
  int model;
  bool intern, peace;
  bool mono = false; // one voice: the aux (even) output stays silent
};

const RgSpec kRg[8] = {
    {0.03, 0.005, 0.85, Ex::Pink, 0.3, 0.7, 0.05, 0.5, 0.97, 0.08, 0, false, false, true},    // modal
    {0.04, 0.005, 0.85, Ex::Brown, 0.25, 0.6, 0.05, 0.6, 0.99, 0.1, 1, false, false},   // sympa
    {0.025, 0.003, 0.85, Ex::Pink, 0.35, 0.8, 0.05, 0.45, 0.96, 0.08, 2, false, false}, // string
    {0.06, 0.004, 0.8, Ex::Sine, 0.25, 0.5, 0.05, 0.5, 0.95, 0.08, 3, false, false},    // fm
    {0.05, 0.005, 0.8, Ex::Pink, 0.28, 0.6, 0.06, 0.55, 0.97, 0.1, 4, false, false},    // chord
    {0.04, 0.006, 0.75, Ex::Pink, 0.22, 0.55, 0.06, 0.6, 0.99, 0.12, 5, false, false},  // space
    {0.02, 0.002, 0.85, Ex::None, 0, 0, 0.05, 0.5, 0.98, 0.08, 0, true, false, true},         // intern
    {0.05, 0.008, 0.7, Ex::Pink, 0.2, 0.4, 0.06, 0.7, 1.0, 0.12, 0, false, true},       // peace
};

struct MiRg : MiBase
{
  RgSpec s;
  MiRings rings;
  Trig1K trig;
  LagK pressLag;
  Kr nK, hitK;
  PinkNoise pink;
  BrownNoise brown;
  WhiteNoise white;
  SinOscA sine;
  explicit MiRg(const RgSpec& sp) : s(sp) {}
  void start(const Ctl& c, uint32_t seed) override
  {
    miStart(c, seed);
    rings.start();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    miBlock(c, s.hitDec, s.k);
    const double press = pressLag.next(c.amp, 0.04);
    head(c, s.atk, 0.2, 1.0, 0.0);
    double ex[kB]{};
    if (s.noise != Ex::None)
    {
      nK.set(ll(press, 0, 1, 0, s.noiseAmt));
      hitK.set(hit);
      for (int i = 0; i < kB; ++i)
      {
        double n = 0.0;
        switch (s.noise)
        {
          case Ex::Pink: n = pink.next(rng); break;
          case Ex::Brown: n = brown.next(rng); break;
          default: n = sine.next(f2 * 0.5); break;
        }
        ex[i] = (n * nK.at(i)) + (white.next(rng) * hitK.at(i) * s.whiteAmt);
      }
    }
    MiRings::In in;
    in.pit = cpsmidi(f2);
    in.trig = trig.next(c.gate ? 1.0 : 0.0, 0.003);
    in.structure = lag(c.mod, s.structLag);
    in.bright = drive;
    in.damp = lag(ll(press, 0, 1, s.dampLo, s.dampHi), s.dampLag);
    in.pos = s.peace ? lag(c.ctrl2, 0.1) : lag(c.ctrl1, 0.1);
    in.model = s.peace ? int(std::round(ll(c.ctrl1, 0, 1, 0, 5))) : s.model;
    in.poly = 1;
    in.internExciter = s.intern;
    in.easterEgg = s.peace;
    in.audioIn = s.noise != Ex::None; // MiRings.ar(0, ...): a constant input
    double o[kB], a[kB];
    rings.block(in, ex, o, a);
    for (int i = 0; i < kB; ++i)
    {
      o[i] *= e(i);
      a[i] *= e(i);
    }
    if (s.mono) monoOut(c, o, a, L, R);
    else balanceOut(c, o, a, L, R);
    return alive();
  }
};

// ===========================================================================
// mi_elements: MiElements(0, 0, gate, pit, ...), Balance2
// ===========================================================================

enum class El { Bow, Blow, Strike, Mallet, Hybrid, String, Strings, Bell };

template <El K>
struct MiEl : MiBase
{
  MiElements el;
  LagK pressLag;
  void start(const Ctl& c, uint32_t seed) override
  {
    miStart(c, seed);
    el.start();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    static constexpr double kDec[8] = {0.25, 0.3, 0.05, 0.04, 0.2, 0.03, 0.06, 0.02};
    static constexpr double kAtk[8] = {0.01, 0.015, 0.001, 0.001, 0.01, 0.002, 0.004, 0.001};
    static constexpr double kK[8] = {0.7, 0.7, 0.8, 0.8, 0.7, 0.8, 0.75, 0.8};
    const int v = int(K);
    miBlock(c, kDec[v], kK[v]);
    const double press = pressLag.next(c.amp, 0.04);
    head(c, kAtk[v], 0.2, 1.0, 0.0);
    MiElements::In in;
    in.gate = c.gate ? 1.0 : 0.0;
    in.pit = cpsmidi(f2);
    in.strength = drive;
    auto P = [&](double lo, double hi) { return ll(press, 0, 1, lo, hi); };
    auto V = [&](double lo, double hi) { return ll(c.vel, 0, 1, lo, hi); };
    switch (K)
    {
      case El::Bow:
        in.contour = lag(P(0.15, 0.95), 0.08);
        in.bowLevel = P(0.05, 0.9);
        in.blowLevel = 0;
        in.strikeLevel = hit * 0.4;
        in.flow = 0.5;
        in.mallet = lag(c.ctrl2, 0.1);
        in.bowTimb = lag(c.mod, 0.05);
        in.blowTimb = 0.5;
        in.strikeTimb = lag(c.vel, 0.01);
        in.geom = lag(c.ctrl1, 0.1);
        in.bright = lag(c.mod, 0.05);
        in.damp = lag(P(0.5, 0.95), 0.1);
        in.pos = lag(c.ctrl2, 0.1);
        in.space = 0.25;
        in.model = 0;
        break;
      case El::Blow:
        in.contour = lag(P(0.2, 0.95), 0.08);
        in.bowLevel = 0;
        in.blowLevel = P(0.05, 0.95);
        in.strikeLevel = hit * 0.35;
        in.flow = lag(c.mod, 0.06);
        in.mallet = 0.4;
        in.bowTimb = 0.5;
        in.blowTimb = drive;
        in.strikeTimb = lag(c.vel, 0.01);
        in.geom = lag(c.ctrl1, 0.1);
        in.bright = P(0.25, 0.85);
        in.damp = lag(P(0.55, 0.95), 0.1);
        in.pos = lag(c.ctrl2, 0.1);
        in.space = 0.3;
        in.model = 0;
        break;
      case El::Strike:
        in.contour = lag(P(0.45, 0.9), 0.08);
        in.bowLevel = 0;
        in.blowLevel = P(0.02, 0.08);
        in.strikeLevel = lag(V(0.35, 0.98), 0.005);
        in.flow = 0.5;
        in.mallet = lag(c.ctrl1, 0.1);
        in.bowTimb = 0.5;
        in.blowTimb = 0.5;
        in.strikeTimb = lag(V(0.2, 0.95), 0.005);
        in.geom = lag(c.ctrl2, 0.1);
        in.bright = lag(ll(c.mod, 0, 1, 0.35, 0.85), 0.05);
        in.damp = lag(P(0.85, 0.97), 0.1);
        in.pos = 0.2;
        in.space = 0.2;
        in.model = 0;
        break;
      case El::Mallet:
        in.contour = 0.1;
        in.bowLevel = 0;
        in.blowLevel = 0;
        in.strikeLevel = lag(V(0.1, 0.75), 0.005);
        in.flow = 0.5;
        in.mallet = lag(c.mod, 0.06);
        in.bowTimb = 0.5;
        in.blowTimb = 0.5;
        in.strikeTimb = lag(V(0.15, 0.9), 0.005);
        in.geom = lag(c.ctrl1, 0.1);
        in.bright = P(0.3, 0.9);
        in.damp = lag(P(0.6, 0.99), 0.12);
        in.pos = lag(c.ctrl2, 0.1);
        in.space = 0.35;
        in.model = 0;
        break;
      case El::Hybrid:
      {
        const double blend = lag(c.mod, 0.06);
        in.contour = lag(P(0.15, 0.95), 0.08);
        in.bowLevel = (1 - blend) * P(0.05, 0.9);
        in.blowLevel = blend * P(0.05, 0.9);
        in.strikeLevel = hit * 0.5;
        in.flow = lag(c.ctrl2, 0.1);
        in.mallet = lag(c.ctrl2, 0.1);
        in.bowTimb = blend;
        in.blowTimb = 1 - blend;
        in.strikeTimb = lag(c.vel, 0.01);
        in.geom = lag(c.ctrl1, 0.1);
        in.bright = drive;
        in.damp = lag(P(0.5, 0.96), 0.1);
        in.pos = 0.25;
        in.space = 0.3;
        in.model = 0;
        break;
      }
      case El::String:
        in.contour = lag(P(0.1, 0.9), 0.08);
        in.bowLevel = P(0, 0.6);
        in.blowLevel = 0;
        in.strikeLevel = lag(V(0.1, 0.7), 0.005);
        in.flow = 0.5;
        in.mallet = lag(c.ctrl2, 0.1);
        in.bowTimb = lag(c.mod, 0.05);
        in.blowTimb = 0.5;
        in.strikeTimb = lag(V(0.2, 0.9), 0.005);
        in.geom = lag(c.ctrl1, 0.1);
        in.bright = lag(c.mod, 0.05);
        in.damp = lag(P(0.5, 0.98), 0.1);
        in.pos = 0.15;
        in.space = 0.25;
        in.model = 1;
        break;
      case El::Strings:
        in.contour = lag(P(0.2, 0.95), 0.1);
        in.bowLevel = P(0, 0.5);
        in.blowLevel = P(0, 0.3);
        in.strikeLevel = hit * 0.6;
        in.flow = lag(c.ctrl2, 0.1);
        in.mallet = 0.35;
        in.bowTimb = 0.4;
        in.blowTimb = 0.5;
        in.strikeTimb = lag(c.vel, 0.01);
        in.geom = lag(c.mod, 0.06);
        in.bright = lag(c.ctrl1, 0.1);
        in.damp = lag(P(0.65, 0.99), 0.12);
        in.pos = 0.3;
        in.space = 0.45;
        in.model = 2;
        break;
      case El::Bell:
        in.contour = 0.05;
        in.bowLevel = 0;
        in.blowLevel = 0;
        in.strikeLevel = lag(V(0.2, 0.9), 0.005);
        in.flow = 0.5;
        in.mallet = lag(c.ctrl1, 0.1);
        in.bowTimb = 0.5;
        in.blowTimb = 0.5;
        in.strikeTimb = lag(V(0.3, 1.0), 0.005);
        in.geom = lag(ll(c.mod, 0, 1, 0.7, 1.0), 0.06);
        in.bright = drive;
        in.damp = lag(P(0.75, 1.0), 0.15);
        in.pos = lag(c.ctrl2, 0.1);
        in.space = 0.5;
        in.model = 0;
        break;
    }
    double o[kB], a[kB];
    el.block(in, o, a);
    for (int i = 0; i < kB; ++i)
    {
      o[i] *= e(i);
      a[i] *= e(i);
    }
    balanceOut(c, o, a, L, R);
    return alive();
  }
};

// ===========================================================================
// mi_tides: MiTides(freq2, shape, slope, smooth, shift, trig, 0, mode, ramp,
// 9, 1); the control rate trigger is ignored by the UGen (Tides AR gets
// K2A.ar(gate))
// ===========================================================================

enum class Td { Freq, Amps, Phase, Fold, Harm, Ar, Ring, Drone };

template <Td K>
struct MiTd : MiBase
{
  MiTides ta, tb;
  LagK pressLag, cutLag, ringLag;
  BMoog filt;
  LeakDCA leak;
  Kr gateK;
  PanGains xf;
  void start(const Ctl& c, uint32_t seed) override
  {
    miStart(c, seed);
    ta.start();
    tb.start();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    static constexpr double kDec[8] = {0.25, 0.35, 0.3, 0.3, 0.4, 0.2, 0.25, 0.6};
    static constexpr double kSlow[8] = {0.05, 0.09, 0.07, 0.04, 0.15, 0.03, 0.04, 0.4};
    static constexpr double kD[8] = {0.2, 0.25, 0.2, 0.2, 0.3, 0.2, 0.2, 0.3};
    static constexpr double kK[8] = {0.55, 0.5, 0.5, 0.5, 0.5, 0.55, 0.55, 0.5};
    const int v = int(K);
    miBlock(c, kDec[v], kK[v]);
    const double press = pressLag.next(c.amp, 0.04);
    head(c, att(c, kSlow[v]), kD[v], 1.0, 0.0);
    MiTides::In in;
    in.freq = f2;
    in.shape = lag(c.mod, K == Td::Harm ? 0.06 : (K == Td::Drone ? 0.08 : 0.05));
    in.outputMode = 3;
    in.rampMode = 1;
    double gateBuf[kB];
    switch (K)
    {
      case Td::Freq:
        in.slope = press;
        in.smooth = ll(drive, 0, 1, 0.5, 0.95);
        in.shift = lag(c.ctrl1, 0.1);
        break;
      case Td::Amps:
        in.slope = drive;
        in.smooth = ll(press, 0, 1, 0.35, 0.85);
        in.shift = lag(c.ctrl1, 0.1);
        in.outputMode = 2;
        break;
      case Td::Phase:
        in.slope = press;
        in.smooth = ll(drive, 0, 1, 0.4, 0.9);
        in.shift = lag(c.ctrl1, 0.1);
        in.outputMode = 2;
        break;
      case Td::Fold:
        in.slope = press;
        in.smooth = ll(drive, 0, 1, 0.5, 1.0);
        in.shift = lag(c.ctrl1, 0.1);
        break;
      case Td::Harm:
        in.slope = drive;
        in.smooth = ll(press, 0, 1, 0.3, 0.8);
        in.shift = lag(c.ctrl1, 0.1);
        break;
      case Td::Ar:
        in.slope = press;
        in.smooth = ll(drive, 0, 1, 0.45, 0.9);
        in.shift = lag(c.ctrl1, 0.1);
        in.rampMode = 2;
        // K2A.ar(gate): the gate ramped across the block
        gateK.set(c.gate ? 1.0 : 0.0);
        for (int i = 0; i < kB; ++i) gateBuf[i] = gateK.at(i);
        in.trigAudio = true;
        in.trig = gateBuf;
        break;
      case Td::Ring:
        in.slope = 0.5;
        in.smooth = ll(drive, 0, 1, 0.4, 0.9);
        in.shift = lag(c.ctrl1, 0.1);
        break;
      case Td::Drone:
        in.slope = press;
        in.smooth = ll(drive, 0, 1, 0.35, 0.85);
        in.shift = 0.2;
        break;
    }
    double o0[kB], o1[kB], o2[kB], o3[kB];
    double* outs[4] = {o0, o1, o2, o3};
    ta.block(in, outs);
    double sig[kB];
    switch (K)
    {
      case Td::Freq:
        filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 1.5, 9), 60, 16000), 0.04), 0.12 + (c.ctrl2 * 0.25), 0);
        for (int i = 0; i < kB; ++i) sig[i] = std::tanh(filt.next(o0[i] * e(i)));
        panOutAmp(c, sig, L, R);
        break;
      case Td::Amps:
        filt.block(cutLag.next(clip(le(press, 0, 1, 300, 10000), 80, 16000), 0.06), 0.1 + (c.ctrl2 * 0.2), 0);
        for (int i = 0; i < kB; ++i)
          sig[i] = filt.next(leak.next(o0[i] + o1[i] + o2[i] + o3[i]) * 0.22 * e(i));
        panOutAmp(c, sig, L, R);
        break;
      case Td::Phase:
      {
        double l[kB], r[kB];
        for (int i = 0; i < kB; ++i)
        {
          l[i] = o0[i] * e(i);
          r[i] = o3[i] * e(i);
        }
        balanceOut(c, l, r, L, R);
        break;
      }
      case Td::Fold:
        for (int i = 0; i < kB; ++i) sig[i] = std::tanh(o0[i] * e(i));
        panOutAmp(c, sig, L, R);
        break;
      case Td::Harm:
        filt.block(cutLag.next(clip(le(press, 0, 1, 250, 9000), 80, 15000), 0.08), 0.1 + (c.ctrl2 * 0.2), 0);
        for (int i = 0; i < kB; ++i) sig[i] = filt.next(((o0[i] * 0.6) + (o2[i] * 0.4)) * e(i));
        panOutAmp(c, sig, L, R);
        break;
      case Td::Ar:
        filt.block(cutLag.next(clip(f2 * le(drive, 0.001, 1, 1.5, 8), 60, 16000), 0.04), 0.15 + (c.ctrl2 * 0.25), 0);
        for (int i = 0; i < kB; ++i)
          sig[i] = std::tanh(filt.next(leak.next(o0[i] + o1[i] + o2[i] + o3[i]) * 0.9 * e(i)));
        panOutAmp(c, sig, L, R);
        break;
      case Td::Ring:
        xf.block(ringLag.next(ll(press, 0, 1, -1, 1), 0.06), 1.0);
        for (int i = 0; i < kB; ++i)
          sig[i] = std::tanh((o0[i] * xf.left(i) + (o0[i] * o3[i]) * xf.right(i)) * e(i));
        panOutAmp(c, sig, L, R);
        break;
      case Td::Drone:
      {
        MiTides::In inB = in;
        inB.freq = f2 * ll(c.ctrl1, 0, 1, 1.0, 1.008);
        inB.shape = in.shape; // a second mod.lag(0.08), same value
        inB.slope = 1 - press;
        inB.shift = 0.8;
        double b0[kB], b1[kB], b2[kB], b3[kB];
        double* outsB[4] = {b0, b1, b2, b3};
        tb.block(inB, outsB);
        filt.block(cutLag.next(clip(le(press, 0, 1, 200, 8000), 60, 14000), 0.12), 0.1 + (c.ctrl2 * 0.2), 0);
        for (int i = 0; i < kB; ++i) sig[i] = filt.next(((o0[i] * 0.5) + (b0[i] * 0.5)) * e(i));
        panOutAmp(c, sig, L, R);
        break;
      }
    }
    return alive();
  }
};

// ===========================================================================
// mi_omi: MiOmi(0, gate, pit, ...), Balance2
// ===========================================================================

enum class Om { Keys, Bell, Bass, Brass, Growl, Pad, Pluck, Metal };

template <Om K>
struct MiOm : MiBase
{
  MiOmi omi;
  LagK pressLag;
  void start(const Ctl& c, uint32_t seed) override
  {
    miStart(c, seed);
    omi.start();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    static constexpr double kDec[8] = {0.2, 0.08, 0.15, 0.4, 0.3, 0.7, 0.1, 0.12};
    static constexpr double kK[8] = {0.7, 0.7, 0.8, 0.7, 0.6, 0.6, 0.75, 0.6};
    static constexpr double kAtk[8] = {0.002, 0.001, 0.001, 0.004, 0.003, 0.0, 0.001, 0.002};
    static constexpr double kD[8] = {0.2, 0.2, 0.15, 0.2, 0.2, 0.3, 0.15, 0.2};
    const int v = int(K);
    miBlock(c, kDec[v], kK[v]);
    const double press = pressLag.next(c.amp, K == Om::Pad ? 0.05 : 0.04);
    head(c, K == Om::Pad ? att(c, 0.3) : kAtk[v], kD[v], 1.0, 0.0);
    auto P = [&](double lo, double hi) { return ll(press, 0, 1, lo, hi); };
    auto V = [&](double lo, double hi) { return ll(c.vel, 0, 1, lo, hi); };
    auto C1 = [&](double lo, double hi) { return ll(c.ctrl1, 0, 1, lo, hi); };
    auto C2 = [&](double lo, double hi) { return ll(c.ctrl2, 0, 1, lo, hi); };
    auto D = [&](double lo, double hi) { return ll(drive, 0, 1, lo, hi); };
    MiOmi::In in;
    in.gate = c.gate ? 1.0 : 0.0;
    in.pit = cpsmidi(f2);
    in.filterMode = 0;
    in.strength = drive;
    switch (K)
    {
      case Om::Keys:
      {
        in.contour = lag(P(0.1, 0.8), 0.08);
        in.detune = lag(c.ctrl1, 0.1);
        in.level1 = 0.9;
        in.level2 = 0.5;
        in.ratio1 = 0.49;
        in.ratio2 = 0.51;
        const double m = lag(c.mod, 0.05);
        in.fm1 = m;
        in.fm2 = lag(c.mod, 0.05) * 0.6;
        (void)m;
        in.fb = 0.1;
        in.xfb = 0;
        in.cutoff = P(0.25, 0.95);
        in.reson = C2(0, 0.5);
        in.env = V(0.2, 0.9);
        in.rotate = 0.1;
        in.space = 0.3;
        break;
      }
      case Om::Bell:
        in.contour = lag(P(0.02, 0.5), 0.08);
        in.detune = C1(0.3, 0.8);
        in.level1 = 0.85;
        in.level2 = 0.7;
        in.ratio1 = 0.71;
        in.ratio2 = lag(ll(c.mod, 0, 1, 0.55, 0.95), 0.06);
        in.fm1 = V(0.2, 0.8);
        in.fm2 = V(0.1, 0.6);
        in.fb = 0.15;
        in.xfb = 0.05;
        in.cutoff = D(0.35, 1.0);
        in.reson = C2(0, 0.4);
        in.env = V(0.3, 0.95);
        in.rotate = 0.2;
        in.space = 0.5;
        break;
      case Om::Bass:
        in.contour = lag(P(0.05, 0.7), 0.06);
        in.detune = C1(0, 0.3);
        in.level1 = 1.0;
        in.level2 = 0.35;
        in.ratio1 = 0.25;
        in.ratio2 = 0.5;
        in.fm1 = lag(c.mod, 0.05);
        in.fm2 = lag(c.mod, 0.05) * 0.4;
        in.fb = C2(0, 0.4);
        in.xfb = 0;
        in.cutoff = P(0.1, 0.7);
        in.reson = 0.35;
        in.env = V(0.3, 1.0);
        in.rotate = 0;
        in.space = 0.1;
        break;
      case Om::Brass:
        in.contour = lag(P(0.3, 0.9), 0.08);
        in.detune = C1(0.1, 0.45);
        in.level1 = 0.9;
        in.level2 = 0.6;
        in.ratio1 = 0.5;
        in.ratio2 = lag(ll(c.mod, 0, 1, 0.45, 0.7), 0.06);
        in.fm1 = drive;
        in.fm2 = drive * 0.7;
        in.fb = 0.2;
        in.xfb = 0.1;
        in.cutoff = D(0.2, 0.9);
        in.reson = C2(0, 0.35);
        in.env = V(0.35, 1.0);
        in.rotate = 0.15;
        in.space = 0.35;
        break;
      case Om::Growl:
        in.contour = lag(P(0.2, 0.85), 0.08);
        in.detune = lag(c.ctrl2, 0.1);
        in.level1 = 0.85;
        in.level2 = 0.85;
        in.ratio1 = 0.47;
        in.ratio2 = 0.63;
        in.fm1 = drive * 0.8;
        in.fm2 = drive * 0.9;
        in.fb = lag(c.mod, 0.05);
        in.xfb = P(0, 0.8);
        in.cutoff = D(0.3, 0.95);
        in.reson = C1(0.15, 0.75);
        in.env = V(0.25, 0.9);
        in.rotate = 0.3;
        in.space = 0.4;
        break;
      case Om::Pad:
        in.contour = 0.9;
        in.detune = C2(0.2, 0.6);
        in.level1 = 0.7;
        in.level2 = 0.55;
        in.ratio1 = 0.5;
        in.ratio2 = 0.5;
        in.fm1 = lag(c.mod, 0.06) * 0.6;
        in.fm2 = lag(c.mod, 0.06) * 0.4;
        in.fb = 0.05;
        in.xfb = 0.05;
        in.cutoff = lag(P(0.2, 0.85), 0.1);
        in.reson = C1(0.05, 0.5);
        in.env = V(0.1, 0.6);
        in.rotate = 0.25;
        in.space = 0.7;
        break;
      case Om::Pluck:
        in.contour = lag(P(0.0, 0.6), 0.06);
        in.detune = C1(0.1, 0.4);
        in.level1 = 0.95;
        in.level2 = 0.45;
        in.ratio1 = 0.5;
        in.ratio2 = 0.74;
        in.fm1 = lag(c.mod, 0.05);
        in.fm2 = lag(c.mod, 0.05) * 0.5;
        in.fb = C2(0, 0.3);
        in.xfb = 0;
        in.cutoff = D(0.2, 0.9);
        in.reson = 0.3;
        in.env = V(0.4, 1.0);
        in.rotate = 0.1;
        in.space = 0.25;
        break;
      case Om::Metal:
        in.contour = lag(P(0.05, 0.65), 0.08);
        in.detune = C2(0.4, 0.9);
        in.level1 = 0.8;
        in.level2 = 0.8;
        in.ratio1 = 0.83;
        in.ratio2 = lag(ll(c.mod, 0, 1, 0.6, 1.0), 0.06);
        in.fm1 = V(0.3, 0.9);
        in.fm2 = V(0.2, 0.8);
        in.fb = lag(c.ctrl1, 0.1);
        in.xfb = 0.2;
        in.cutoff = P(0.3, 1.0);
        in.reson = 0.45;
        in.env = V(0.3, 0.95);
        in.rotate = 0.35;
        in.space = 0.6;
        break;
    }
    double o[kB], a[kB];
    omi.block(in, o, a);
    const bool sat = K == Om::Growl || K == Om::Metal;
    for (int i = 0; i < kB; ++i)
    {
      o[i] *= e(i);
      a[i] *= e(i);
      if (sat)
      {
        o[i] = std::tanh(o[i]);
        a[i] = std::tanh(a[i]);
      }
    }
    balanceOut(c, o, a, L, R);
    return alive();
  }
};

} // namespace

Synth* constructMi(int i, void* m)
{
  if (i < 8) return make<MiPl>(m, kPl[i]);
  switch (i)
  {
    case 8: return make<MiBr<Br::Sub>>(m);
    case 9: return make<MiBr<Br::Sync>>(m);
    case 10: return make<MiBr<Br::Swarm>>(m);
    case 11: return make<MiBr<Br::Harmo>>(m);
    case 12: return make<MiBr<Br::Fbfm>>(m);
    case 13: return make<MiBr<Br::Bowed>>(m);
    case 14: return make<MiBr<Br::Bell>>(m);
    case 15: return make<MiBr<Br::Wtbl>>(m);
    default: break;
  }
  if (i < 24) return make<MiRg>(m, kRg[i - 16]);
  switch (i)
  {
    case 24: return make<MiEl<El::Bow>>(m);
    case 25: return make<MiEl<El::Blow>>(m);
    case 26: return make<MiEl<El::Strike>>(m);
    case 27: return make<MiEl<El::Mallet>>(m);
    case 28: return make<MiEl<El::Hybrid>>(m);
    case 29: return make<MiEl<El::String>>(m);
    case 30: return make<MiEl<El::Strings>>(m);
    case 31: return make<MiEl<El::Bell>>(m);
    case 32: return make<MiTd<Td::Freq>>(m);
    case 33: return make<MiTd<Td::Amps>>(m);
    case 34: return make<MiTd<Td::Phase>>(m);
    case 35: return make<MiTd<Td::Fold>>(m);
    case 36: return make<MiTd<Td::Harm>>(m);
    case 37: return make<MiTd<Td::Ar>>(m);
    case 38: return make<MiTd<Td::Ring>>(m);
    case 39: return make<MiTd<Td::Drone>>(m);
    case 40: return make<MiOm<Om::Keys>>(m);
    case 41: return make<MiOm<Om::Bell>>(m);
    case 42: return make<MiOm<Om::Bass>>(m);
    case 43: return make<MiOm<Om::Brass>>(m);
    case 44: return make<MiOm<Om::Growl>>(m);
    case 45: return make<MiOm<Om::Pad>>(m);
    case 46: return make<MiOm<Om::Pluck>>(m);
    default: return make<MiOm<Om::Metal>>(m);
  }
}

} // namespace evry
