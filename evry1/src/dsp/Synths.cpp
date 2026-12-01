#include "Synths.h"

#include <algorithm>
#include <cmath>
#include <new>

#include "MiUgens.h"
#include "SynthBase.h"

namespace evry
{

namespace
{
using namespace sb;

// ===========================================================================
// FAMILLE kaivoY001
// ===========================================================================

// kaivoY001 / Kaivo Wvlt: SelectX(amp^2, [sine, saw]) -> BMoog low + BMoog
// into Friction
template <bool WAVELET>
struct Kaivo : Base
{
  SinOscA sine;
  Saw saw;
  XFadeK xf;
  LagK whichLag, cutLag, frLag, massLag, mixLag, wvLag;
  Kr cutAmp, mixK;
  SinFirst lfo;
  BMoog lo, hi;
  Friction fr;
  WaveletDaub wv;
  void start(const Ctl& c, uint32_t seed) override
  {
    base(c, seed);
    if (WAVELET) wv.ctor(512);
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.1, 0.3, 1.0, 0.0);
    xf.block(fold2(whichLag.next(c.amp * c.amp, 0.1) * 2.0 - 1.0, 1.0));
    saw.block(f2);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
      sig[i] = xf.mix(sine.next(f2), saw.next(), i) * e(i);
    double wvWhich = 0.0;
    if (WAVELET)
    {
      wvWhich = wvLag.next(le(c.mod, 0, 1, 1, 512), 0.12);
      for (int i = 0; i < kB; ++i) sig[i] = wv.next(sig[i], wvWhich);
    }
    cutAmp.set(cutLag.next(le(c.amp, 0, 1, 0.15, 1), 0.1));
    const double lfoV = range(lfo.next(le(c.mod, 0, 1, 1, 4)), WAVELET ? 900 : 1000, WAVELET ? 1500 : 1333);
    lo.block(lfoV * cutAmp.at(0), 0.33, 0);
    hi.block(le(c.mod, 0, 1, WAVELET ? 4e3 : 5e3, WAVELET ? 16e3 : 18e3), 0.33, 3);
    fr.block(frLag.next(ll(c.mod, 0, 1, 0.001, 0.03), 0.1), massLag.next(le(c.amp, 0, 1, WAVELET ? 0.3 : 0.2, WAVELET ? 5 : 5.25), 0.1));
    mixK.set(mixLag.next(c.mod * c.mod, 0.2));
    for (int i = 0; i < kB; ++i)
    {
      const double a = lo.next(sig[i]);
      const double b = fr.next(hi.next(sig[i]));
      sig[i] = std::tanh(a * 0.5 + b * mixK.at(i) * 0.5);
    }
    panOut(c, sig, 0.9, L, R);
    return alive();
  }
};

struct KaivoSub : Base
{
  SinOscA sine;
  Saw saw;
  XFadeK xf;
  LagK whichLag, cutLag, frLag, massLag, mixLag;
  BMoog lo, hi;
  Friction fr;
  Kr mixK;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.15, 0.3, 1.0, 0.0);
    xf.block(fold2(whichLag.next(c.mod, 0.06) * 2.0 - 1.0, 1.0));
    saw.block(f2);
    double sig[kB];
    for (int i = 0; i < kB; ++i) sig[i] = xf.mix(sine.next(f2 * 0.5), saw.next(), i) * e(i);
    lo.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 0.4, 6), 60, 14000), 0.05), 0.15 + (c.mod * 0.35), 0);
    hi.block(le(c.mod, 0, 1, 2e3, 16e3), 0.3, 3);
    fr.block(frLag.next(ll(c.amp, 0, 1, 0.0002, 0.025), 0.1), massLag.next(le(c.mod, 0, 1, 4, 0.3), 0.1));
    mixK.set(mixLag.next(c.amp * c.amp, 0.2));
    for (int i = 0; i < kB; ++i)
    {
      const double a = lo.next(sig[i]);
      const double b = fr.next(hi.next(sig[i]));
      sig[i] = std::tanh(a * 0.5 + b * mixK.at(i) * 0.5);
    }
    panOut(c, sig, 0.85, L, R);
    return alive();
  }
};

struct KaivoFm : Base
{
  SinOscA mo, car;
  SinFirst lfo;
  LagK cutLag, frLag, massLag, mixLag;
  Kr idx, cutAmp, mixK;
  BMoog lo, hi;
  Friction fr;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.08, 0.3, 1.0, 0.0);
    idx.set(ll(c.amp, 0, 1, 0, 1.5));
    const double mf = f2 * ll(c.mod, 0, 1, 1, 4);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double modSig = mo.next(mf) * idx.at(i) * f2.at(i);
      sig[i] = car.next(f2.at(i) + modSig) * e(i);
    }
    cutAmp.set(cutLag.next(le(c.amp, 0, 1, 0.15, 1), 0.1));
    lo.block(range(lfo.next(le(c.mod, 0, 1, 0.5, 3)), 700, 2000) * cutAmp.at(0), 0.33, 0);
    hi.block(le(c.amp, 0, 1, 1e3, 12e3), 0.33, 3);
    fr.block(frLag.next(ll(c.mod, 0, 1, 0.001, 0.025), 0.1), massLag.next(le(c.amp, 0, 1, 0.5, 4), 0.1));
    mixK.set(mixLag.next(c.amp, 0.2));
    for (int i = 0; i < kB; ++i)
    {
      const double a = lo.next(sig[i]);
      const double b = fr.next(hi.next(sig[i]));
      sig[i] = std::tanh(a * 0.5 + b * mixK.at(i) * 0.5);
    }
    panOut(c, sig, 0.9, L, R);
    return alive();
  }
};

struct KaivoDualFm : Base
{
  SinOscA m1, c1, m2, c2;
  XFadeK xf;
  LagK whichLag, cutLag;
  Kr i1, i2;
  BMoog filt;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.06, 0.3, 1.0, 0.0);
    i1.set(ll(c.mod, 0, 1, 0, 1.2));
    i2.set(ll(c.mod, 0, 1, 0, 0.8));
    xf.block(fold2(whichLag.next(c.amp * c.amp, 0.08) * 2.0 - 1.0, 1.0));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double f = f2.at(i);
      const double car1 = c1.next(f + m1.next(f2 * 2) * i1.at(i) * f);
      const double car2 = c2.next(f * 0.5 + m2.next(f2 * 3) * i2.at(i) * f);
      sig[i] = xf.mix(car1, car2, i) * e(i);
    }
    filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 2, 8), 200, 16000), 0.05), 0.2 + (c.mod * 0.3), 0);
    for (int i = 0; i < kB; ++i) sig[i] = std::tanh(filt.next(sig[i]));
    panOut(c, sig, 0.85, L, R);
    return alive();
  }
};

// ===========================================================================
// FAMILLE fbsine: FBSineC pairs (stereo arrays), Pan2 of each channel
// ===========================================================================

struct FbBase : Base
{
  LineK panLine;
  PanGains pgL, pgR;
  Kr gainK; // env * amp.lag(rls) * k, ramped
  void fbStart(const Ctl& c, uint32_t seed, bool moving)
  {
    base(c, seed);
    const double a = rng.rand(-1.0, 1.0), b = rng.rand(-1.0, 1.0);
    panLine.start(a, b, 5.0);
    if (!moving) panLine.start(randPos, randPos, 5.0);
  }
  // Out.ar(out, Pan2.ar([l, r], pos)): the nested array expands into two Out,
  // Out(out, [l gL, r gL]) and Out(out, [l gR, r gR]): bus 0 = l (gL + gR),
  // bus 1 = r (gL + gR). The stereo pair stays, the position only scales it.
  void outStereoPan(double pos, const double* l, const double* r, double* L, double* R)
  {
    pgL.block(pos, 1.0);
    for (int i = 0; i < kB; ++i)
    {
      const double g = pgL.left(i) + pgL.right(i);
      L[i] = l[i] * g;
      R[i] = r[i] * g;
    }
  }
};

struct FbSine : FbBase
{
  FBSineC fb[2];
  LagK fLag[2];
  SinFirst wob;
  void start(const Ctl& c, uint32_t seed) override
  {
    fbStart(c, seed, true);
    fb[0].ctor();
    fb[1].ctor();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.0, 0.3, 1.0, 0.0);
    const double fbAmt = ll(c.amp, 0, 1, 0.01, 0.5) + ll(c.mod, 0, 1, 0, 3) + range(wob.next(1 + c.amp), 0, 0.1);
    fb[0].block(fLag[0].next(f2 * 16 - 350, 1), 1, fbAmt, 1, 0.2);
    fb[1].block(fLag[1].next(f2 * 16 - 340, 1), 1, fbAmt, 1, 0.2);
    level.set(outLag.next(c.amp, c.rls));
    double l[kB], r[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double g = e(i) * level.at(i) * 0.35;
      l[i] = fb[0].next() * g;
      r[i] = fb[1].next() * g;
    }
    outStereoPan(panLine.next() * c.pan, l, r, L, R);
    return alive();
  }
};

struct FbSineMoog : FbBase
{
  FBSineC fb[2];
  LagK fLag[2], cutLag;
  SinFirst wob;
  SinOscK lfo;
  BMoog filt[2];
  void start(const Ctl& c, uint32_t seed) override
  {
    fbStart(c, seed, true);
    fb[0].ctor();
    fb[1].ctor();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.05, 0.3, 1.0, 0.0);
    const double fbAmt = 0.25 + ll(c.mod, 0, 1, 0, 1.5) + range(wob.next(0.5 + c.amp), 0, 0.05);
    fb[0].block(fLag[0].next(f2 * 6, 0.4), 1, fbAmt, 1, 0.12);
    fb[1].block(fLag[1].next(f2 * 6.01, 0.4), 1, fbAmt, 1, 0.12);
    const double cut = cutLag.next(clip(range(lfo.next(0.2 + (c.amp * 2)), f2 * 7, f2 * 14), 80, 16000), 0.04);
    for (auto& f : filt) f.block(cut, 0.2 + (c.mod * 0.35), 0);
    level.set(outLag.next(c.amp, c.rls));
    double l[kB], r[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double g = e(i) * level.at(i) * 0.4;
      l[i] = std::tanh(filt[0].next(fb[0].next()) * g);
      r[i] = std::tanh(filt[1].next(fb[1].next()) * g);
    }
    outStereoPan(panLine.next() * c.pan, l, r, L, R);
    return alive();
  }
};

struct FbSineSelect : FbBase
{
  FBSineC tonal[2], chaotic[2];
  LagK tLag[2], cLag[2], whichLag;
  SinFirst wobT, wobC;
  XFadeK xf;
  void start(const Ctl& c, uint32_t seed) override
  {
    fbStart(c, seed, true);
    for (int k = 0; k < 2; ++k)
    {
      tonal[k].ctor();
      chaotic[k].ctor();
    }
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.03, 0.3, 1.0, 0.0);
    const double tfb = 0.04 + range(wobT.next(0.8), 0, 0.02);
    tonal[0].block(tLag[0].next(f2, 0.5), 1, tfb, 1, 0.02);
    tonal[1].block(tLag[1].next(f2 * 1.003, 0.5), 1, tfb, 1, 0.02);
    const double cfb = ll(c.mod, 0, 1, 0.05, 0.5) + range(wobC.next(1 + c.amp), 0, 0.1);
    chaotic[0].block(cLag[0].next(f2 * 16 - 350, 1), 1, cfb, 1, 0.2);
    chaotic[1].block(cLag[1].next(f2 * 16 - 340, 1), 1, cfb, 1, 0.2);
    xf.block(fold2(whichLag.next(c.amp, 0.1) * 2.0 - 1.0, 1.0));
    level.set(outLag.next(c.amp, c.rls));
    double l[kB], r[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double g = e(i) * level.at(i) * 0.35;
      l[i] = xf.mix(tonal[0].next(), chaotic[0].next(), i) * g;
      r[i] = xf.mix(tonal[1].next(), chaotic[1].next(), i) * g;
    }
    outStereoPan(panLine.next() * c.pan, l, r, L, R);
    return alive();
  }
};

struct FbSineWvlt : FbBase
{
  FBSineC fb[2];
  LagK fLag[2], wvLag, cutLag;
  SinFirst wob;
  WaveletDaub wv[2];
  BMoog filt[2];
  void start(const Ctl& c, uint32_t seed) override
  {
    fbStart(c, seed, false);
    fb[0].ctor();
    fb[1].ctor();
    wv[0].ctor(512);
    wv[1].ctor(512);
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.04, 0.3, 1.0, 0.0);
    const double fbAmt = ll(c.amp, 0, 1, 0.02, 1.2) + range(wob.next(0.7), 0, 0.05);
    fb[0].block(fLag[0].next(f2 * 4, 0.6), 1, fbAmt, 1, 0.15);
    fb[1].block(fLag[1].next(f2 * 4.007, 0.6), 1, fbAmt, 1, 0.15);
    const double which = wvLag.next(le(c.mod, 0, 1, 1, 256), 0.1);
    const double cut = cutLag.next(clip(f2 * (3 + le(c.amp, 0, 1, 1, 5)), 80, 16000), 0.06);
    for (auto& f : filt) f.block(cut, 0.25 + (c.mod * 0.35), 0);
    level.set(outLag.next(c.amp, c.rls));
    double l[kB], r[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double g = e(i) * level.at(i) * 0.4;
      l[i] = std::tanh(filt[0].next(wv[0].next(fb[0].next(), which)) * g);
      r[i] = std::tanh(filt[1].next(wv[1].next(fb[1].next(), which)) * g);
    }
    outStereoPan(randPos * c.pan, l, r, L, R);
    return alive();
  }
};

// ===========================================================================
// FAMILLE oregonator
// ===========================================================================

enum class OregonKind { Plain, Moog, Ring, Friction };

template <OregonKind K>
struct Oregon : Base
{
  Oregonator ore;
  ImpulseK imp;
  LagK l1, l2, l3, cutLag;
  Kr depth;
  SinOscA sine, sine2;
  Saw saw;
  BMoog filt;
  Friction fr;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    const double a = K == OregonKind::Moog || K == OregonKind::Ring ? 0.001 : 0.01;
    const double d = K == OregonKind::Plain ? 0.3 : 0.4;
    head(c, a, d, 1.0, 0.0);
    const double trig = imp.next(f2);
    switch (K)
    {
      case OregonKind::Plain:
        ore.block(trig, 0.5, l1.next(ll(c.ctrl1, 0, 1, 0.2, 1.8), 0.1), 0.025, 0.2,
                  l2.next(ll(c.ctrl2, 0, 1, 0.1, 1.5), 0.1), -0.5, 0.5);
        depth.set(l3.next(ll(c.amp, 0, 1, 0, 2), 0.08));
        break;
      case OregonKind::Moog:
        ore.block(trig, l1.next(ll(c.mod, 0, 1, 0.1, 0.8), 0.08), l2.next(ll(c.amp, 0, 1, 0.15, 1.5), 0.1), 0.025,
                  0.2, 0.3, -0.5, 0.5);
        depth.set(l3.next(ll(c.mod, 0, 1, 0, 1), 0.05));
        break;
      case OregonKind::Ring:
        ore.block(trig, 0.5, l1.next(ll(c.ctrl1, 0, 1, 0.1, 1.8), 0.1), 0.025, 0.2,
                  l2.next(ll(c.ctrl2, 0, 1, 0.1, 1.5), 0.1), -0.5, 0.5);
        depth.set(l3.next(ll(c.amp, 0, 1, 0, 1), 0.05));
        break;
      case OregonKind::Friction:
        ore.block(trig, l1.next(ll(c.mod, 0, 1, 0.1, 0.7), 0.08), 0.6, 0.025, 0.2,
                  l2.next(ll(c.ctrl1, 0, 1, 0.1, 1.5), 0.1), -0.5, 0.5);
        break;
    }
    double y[kB];
    for (int i = 0; i < kB; ++i) y[i] = ore.next();
    double sig[kB];
    if (K == OregonKind::Plain)
    {
      for (int i = 0; i < kB; ++i) sig[i] = sine.next(f2.at(i) + (y[i] * f2.at(i) * depth.at(i)));
      filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 2, 8), 60, 14000), 0.05), 0.2 + (c.mod * 0.3), 0);
      for (int i = 0; i < kB; ++i) sig[i] = std::tanh(filt.next(sig[i]) * e(i));
      panOut(c, sig, 0.3, L, R);
    }
    else if (K == OregonKind::Moog)
    {
      // Saw reads its frequency once per block (first sample)
      saw.block(f2.at(0) + (y[0] * f2.at(0) * depth.at(0)));
      for (int i = 0; i < kB; ++i) sig[i] = saw.next();
      filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 1.5, 8), 60, 14000), 0.06), 0.15 + (c.mod * 0.5), 0);
      for (int i = 0; i < kB; ++i) sig[i] = std::tanh(filt.next(sig[i]) * e(i));
      panOut(c, sig, 0.4, L, R);
    }
    else if (K == OregonKind::Ring)
    {
      const double rf = f2 * le(c.mod, 0, 1, 1, 4);
      for (int i = 0; i < kB; ++i)
      {
        const double dry = sine.next(f2);
        const double wet = dry * sine2.next(rf);
        double gl, gr;
        PanGains::gains(clip(y[i], -1, 1) * depth.at(i), 1.0, gl, gr);
        sig[i] = std::tanh((dry * gl + wet * gr) * e(i));
      }
      panOut(c, sig, 0.35, L, R);
    }
    else
    {
      saw.block(f2.at(0) + (y[0] * f2.at(0) * 0.5));
      fr.block(l3.next(ll(c.amp, 0, 1, 0.0002, 0.02), 0.08), cutLagMass.next(le(c.mod, 0, 1, 5, 0.3), 0.1));
      filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 2, 6), 80, 12000), 0.05), 0.3, 0);
      for (int i = 0; i < kB; ++i) sig[i] = std::tanh(filt.next(fr.next(saw.next())) * e(i));
      panOut(c, sig, 0.4, L, R);
    }
    return alive();
  }
  LagK cutLagMass;
};

// ===========================================================================
// FAMILLE plaits: MiPlaits(pitch, engine, harm, timbre, morph, Trig1.kr(gate,
// 0.001), amp.lag, 0, 0, 0, decay, lpg). The three macro inputs take amp,
// mod or ctrl1 depending on the patch.
// ===========================================================================

enum Src { kAmp, kMod, kCtrl1 };

struct PlaitsSpec
{
  int engine;
  Src harm, timbre, morph;
  double atk, dec, lpg;
  bool tanhOut, friction;
  double rls, ampLag, modLag; // lag times of the amp / mod inputs
};

struct Plaits : Base
{
  PlaitsSpec s{};
  MiPlaits pl;
  LagK lh, lt, lm, lLevel;
  Trig1K trig;
  LagK frLag, massLag;
  Friction fr;
  explicit Plaits(const PlaitsSpec& sp) : s(sp) {}
  void start(const Ctl& c, uint32_t seed) override
  {
    base(c, seed);
    pl.start();
  }
  double srcVal(Src k, const Ctl& c, LagK& lag)
  {
    switch (k)
    {
      case kAmp: return lag.next(c.amp, s.ampLag);
      case kMod: return lag.next(c.mod, s.modLag);
      default: return lag.next(c.ctrl1, 0.1);
    }
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, s.atk, s.engine == 8 ? 0.3 : 0.2, 1.0, 0.0);
    MiPlaits::In in;
    in.pitch = cpsmidi(f2);
    in.engine = s.engine;
    in.harm = srcVal(s.harm, c, lh);
    in.timbre = srcVal(s.timbre, c, lt);
    in.morph = srcVal(s.morph, c, lm);
    in.trigger = trig.next(c.gate ? 1.0 : 0.0, 0.001);
    in.level = lLevel.next(c.amp, s.ampLag);
    in.decay = s.dec;
    in.lpgColour = s.lpg;
    double o[kB], a[kB], sig[kB];
    pl.block(in, o, a);
    if (s.friction)
    {
      fr.block(frLag.next(ll(c.mod, 0, 1, 0.001, 0.025), 0.08), massLag.next(le(c.amp, 0, 1, 3, 0.3), 0.1));
      for (int i = 0; i < kB; ++i) sig[i] = std::tanh(fr.next(o[i] * e(i)));
    }
    else
      for (int i = 0; i < kB; ++i) sig[i] = s.tanhOut ? std::tanh(o[i] * e(i)) : o[i] * e(i);
    panOut(c, sig, 0.9, L, R);
    return alive();
  }
};

// ===========================================================================
// FAMILLE rings: MiRings(exciter, Trig1.kr(gate, 0.001), pit, mod, amp,
// damp, ctrl1, model, 1, 0)
// ===========================================================================

enum class RingsKind { Bow, Sym, String, Fm, Kaivo, Oregon };

template <RingsKind K>
struct Rings : Base
{
  MiRings rings;
  Trig1K trig, burst;
  LagK exLag, sLag, bLag, dLag, pLag;
  Kr exK, burstK;
  BrownNoise brown;
  PinkNoise pink;
  WhiteNoise white;
  SinOscA sine;
  FBSineC fbs;
  LeakDCA leak;
  Oregonator ore;
  ImpulseK imp;
  LagK oreLag;
  void start(const Ctl& c, uint32_t seed) override
  {
    base(c, seed);
    rings.start();
    fbs.ctor();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    double atk = 0.1;
    switch (K)
    {
      case RingsKind::Bow: atk = 0.1; break;
      case RingsKind::Sym: atk = 0.12; break;
      case RingsKind::String: atk = 0.01; break;
      case RingsKind::Fm: atk = 0.05; break;
      case RingsKind::Kaivo: atk = 0.08; break;
      case RingsKind::Oregon: atk = 0.05; break;
    }
    head(c, atk, 0.3, 1.0, 0.0);
    double ex[kB];
    switch (K)
    {
      case RingsKind::Bow:
        exK.set(exLag.next(ll(c.amp, 0, 1, 0, 0.2), 0.05));
        for (int i = 0; i < kB; ++i) ex[i] = brown.next(rng) * exK.at(i) * e(i);
        break;
      case RingsKind::Sym:
        exK.set(exLag.next(ll(c.amp, 0, 1, 0, 0.15), 0.05));
        for (int i = 0; i < kB; ++i) ex[i] = (pink.next(rng) + (sine.next(f2) * 0.3)) * exK.at(i) * e(i);
        break;
      case RingsKind::String:
        burstK.set(burst.next(c.gate ? 1.0 : 0.0, 0.01));
        exK.set(exLag.next(ll(c.amp, 0, 1, 0, 0.25), 0.03));
        for (int i = 0; i < kB; ++i)
          ex[i] = (burstK.at(i) * white.next(rng) + (brown.next(rng) * 0.1)) * exK.at(i) * e(i);
        break;
      case RingsKind::Fm:
        exK.set(exLag.next(ll(c.amp, 0, 1, 0, 0.2), 0.05));
        for (int i = 0; i < kB; ++i) ex[i] = sine.next(f2 * 0.5) * exK.at(i) * e(i);
        break;
      case RingsKind::Kaivo:
        fbs.block(clip(f2 * 32, 200, 16000), 1, ll(c.amp, 0, 1, 0.05, 0.6), 1, 0.25);
        exK.set(exLag.next(ll(c.amp, 0, 1, 0, 0.35), 0.05));
        for (int i = 0; i < kB; ++i) ex[i] = leak.next(fbs.next()) * exK.at(i) * e(i);
        break;
      case RingsKind::Oregon:
        ore.block(imp.next(f2), 0.5, oreLag.next(ll(c.amp, 0, 1, 0.2, 1.5), 0.1), 0.025, 0.2, 0.3, -0.5, 0.5);
        exK.set(exLag.next(ll(c.amp, 0, 1, 0, 0.2), 0.05));
        for (int i = 0; i < kB; ++i) ex[i] = ore.next() * exK.at(i) * e(i);
        break;
    }
    MiRings::In in;
    in.pit = cpsmidi(f2);
    in.structure = sLag.next(c.mod, 0.05);
    const double br = bLag.next(c.amp, 0.05);
    in.bright = br;
    switch (K)
    {
      case RingsKind::Bow: in.damp = clip(1 - dLag.next(c.amp, 0.05), 0.01, 1); break;
      case RingsKind::String: in.damp = clip((1 - dLag.next(c.amp, 0.05)) * 0.8, 0.01, 1); break;
      case RingsKind::Sym: in.damp = 0.5; break;
      case RingsKind::Oregon: in.damp = 0.45; break;
      default: in.damp = 0.4; break;
    }
    in.pos = pLag.next(c.ctrl1, 0.1);
    in.model = K == RingsKind::Sym ? 1 : K == RingsKind::String ? 2 : K == RingsKind::Fm ? 3 : 0;
    in.poly = 1;
    in.internExciter = false;
    in.trig = trig.next(c.gate ? 1.0 : 0.0, 0.001);
    double o[kB], a[kB], sig[kB];
    rings.block(in, ex, o, a);
    for (int i = 0; i < kB; ++i)
    {
      const double v = o[i] * e(i);
      sig[i] = K == RingsKind::Sym ? v : std::tanh(v);
    }
    panOut(c, sig, 0.9, L, R);
    return alive();
  }
};

// ===========================================================================
// FAMILLE analogique
// ===========================================================================

struct PulseMoog : Base
{
  VarSaw v1, v2;
  LagK wLag, cutLag;
  BMoog filt;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.08, 0.3, 1.0, 0.0);
    const double w = wLag.next(c.ctrl1, 0.1);
    filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 1.5, 10), 60, 16000), 0.04), ll(c.mod, 0, 1, 0.1, 0.9), 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double s = v1.next(f2, w) + (v2.next(f2 * 1.007, w) * 0.4);
      sig[i] = std::tanh(filt.next(s * e(i)));
    }
    panOut(c, sig, 0.5, L, R);
    return alive();
  }
};

struct DualSaw : Base
{
  Saw saws[4];
  LagK cutLag, frLag, massLag;
  BMoog filt;
  Friction fr;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.1, 0.3, 1.0, 0.0);
    const double detune = le(c.mod, 0, 1, 0.001, 0.04);
    for (int k = 0; k < 4; ++k) saws[k].block(f2 * (1 + ((k - 1.5) * detune)));
    filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 1.2, 8), 60, 16000), 0.05), 0.2 + (c.ctrl1 * 0.5), 0);
    fr.block(frLag.next(ll(c.amp, 0, 1, 0.0001, 0.01), 0.1), massLag.next(le(c.mod, 0, 1, 3, 0.5), 0.1));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double s = 0.0;
      for (auto& sw : saws) s += sw.next() * 0.25;
      sig[i] = std::tanh(fr.next(filt.next(s * e(i))));
    }
    panOut(c, sig, 0.4, L, R);
    return alive();
  }
};

struct KlankBow : Base
{
  Klank<8> klank;
  BrownNoise brown;
  LagK exLag;
  Kr exK;
  void start(const Ctl& c, uint32_t seed) override
  {
    base(c, seed);
    // the specs of Klank are read by its constructor only
    const double f = c.freq * midiratio(c.bend);
    double fr[8], am[8], rg[8];
    for (int k = 0; k < 8; ++k)
    {
      fr[k] = f * (k + 1);
      am[k] = 1.0 / std::sqrt(double(k + 1));
      rg[k] = ll(c.mod, 0, 1, 0.5, 4) / (k + 1);
    }
    klank.set(fr, am, rg);
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.15, 0.3, 1.0, 0.0);
    exK.set(exLag.next(ll(c.amp, 0, 1, 0, 0.2), 0.05));
    double sig[kB];
    for (int i = 0; i < kB; ++i) sig[i] = std::tanh(klank.next(brown.next(rng) * exK.at(i) * e(i)));
    panOut(c, sig, 0.7, L, R);
    return alive();
  }
};

struct PhaseMoog : Base
{
  SinOscA pm, car;
  Kr depth;
  LagK cutLag, frLag, massLag;
  BMoog filt;
  Friction fr;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.06, 0.3, 1.0, 0.0);
    depth.set(ll(c.amp, 0, 1, 0, kTwoPiD));
    const double mf = f2 * ll(c.mod, 0, 1, 1, 6);
    filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 2, 8), 100, 16000), 0.05), ll(c.ctrl1, 0, 1, 0.1, 0.8), 0);
    fr.block(frLag.next(ll(c.mod, 0, 1, 0.0001, 0.015), 0.1), massLag.next(le(c.amp, 0, 1, 2, 0.4), 0.1));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double ph = pm.next(mf) * depth.at(i);
      sig[i] = std::tanh(fr.next(filt.next(car.next(f2, ph) * e(i))));
    }
    panOut(c, sig, 0.5, L, R);
    return alive();
  }
};

struct CombFriction : Base
{
  SinOscA sine;
  Saw saw;
  BrownNoise brown;
  Comb<16384, false> comb;
  Kr sawAmt;
  LagK frLag, massLag;
  Friction fr;
  double maxDelay = 0.1;
  void start(const Ctl& c, uint32_t seed) override
  {
    base(c, seed);
    maxDelay = 2.0 / (c.freq * midiratio(c.bend)); // CombL allocates dt * 2 at the start
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.1, 0.3, 1.0, 0.0);
    const double dt = 1.0 / f2;
    saw.block(f2);
    sawAmt.set(ll(c.mod, 0, 1, 0, 0.5));
    comb.block(dt, maxDelay, le(c.mod, 0, 1, 0.5, 4));
    fr.block(frLag.next(ll(c.amp, 0, 1, 0.0002, 0.02), 0.08), massLag.next(le(c.mod, 0, 1, 4, 0.4), 0.1));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double s = (sine.next(f2) + (saw.next() * sawAmt.at(i))) * e(i);
      const double cb = comb.next(s + (brown.next(rng) * 0.02));
      sig[i] = std::tanh(fr.next(cb + s));
    }
    panOut(c, sig, 0.4, L, R);
    return alive();
  }
};

struct Henon : Base
{
  HenonL chaos;
  LagK aLag, bLag, cutLag;
  BMoog f1, f3;
  bool started = false;
  void start(const Ctl& c, uint32_t seed) override
  {
    base(c, seed);
    started = false;
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.12, 0.3, 1.0, 0.0);
    const double a = aLag.next(ll(c.amp, 0, 1, 1.2, 1.8), 0.1);
    const double b = bLag.next(ll(c.mod, 0, 1, 0.1, 0.5), 0.1);
    if (!started)
    {
      chaos.ctor(a, b);
      started = true;
    }
    chaos.block(kSR, a, b);
    f1.block(cutLag.next(clip(f2 * (3 + ll(c.amp, 0, 1, 0, 4)), 60, 14000), 0.06), 0.5 + (c.mod * 0.3), 0);
    f3.block(f2 * 2, 0.2, 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double x = chaos.next();
      const double s = f1.next(x) + (f3.next(x) * 0.3);
      sig[i] = std::tanh(s * e(i));
    }
    panOut(c, sig, 0.5, L, R);
    return alive();
  }
};

// ===========================================================================
// FAMILLE bessel
// ===========================================================================

constexpr double kHihat[6] = {1.0, 1.304, 1.466, 1.787, 1.932, 2.536};
constexpr double kMembrane[6] = {1.0, 1.5934, 2.1355, 2.2954, 2.6531, 2.9173};
constexpr double kPlate[6] = {1.0, 1.73, 2.328, 3.91, 4.11, 6.30};

struct BesselPad : Base
{
  SinOscA s[12];
  LagK detLag, cutLag;
  Sos2 lpf;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.35, 0.1, 1.0, 0.0);
    const double detune = ll(detLag.next(c.mod, 0.08), 0, 1, 0.0002, 0.012);
    lpf.lpf(cutLag.next(clip(f2 * le(c.amp, 0, 1, 2, 10), 200, 15000), 0.1));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double p = 0.0;
      for (int k = 0; k < 6; ++k)
      {
        const double r = kHihat[k], a = 1.0 / std::pow(r, 0.65);
        p += (s[2 * k].next(f2 * r * (1 - detune)) + s[2 * k + 1].next(f2 * r * (1 + detune))) * a * 0.5;
      }
      sig[i] = lpf.nextLpf(p * 0.2 * e(i));
    }
    panOut(c, sig, 0.65, L, R);
    return alive();
  }
};

struct BesselShimmer : Base
{
  SinOscA mo, s[6];
  LagK cutLag, frLag, massLag;
  Kr depth;
  BMoog filt;
  Friction fr;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.22, 0.12, 1.0, 0.0);
    depth.set(ll(c.mod, 0, 1, 0, 0.04));
    filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 2, 12), 300, 16000), 0.06), 0.1 + (c.mod * 0.3), 0);
    fr.block(frLag.next(ll(c.amp, 0, 1, 0.0001, 0.012), 0.1), massLag.next(ll(c.mod, 0, 1, 3.0, 0.3), 0.1));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double modSig = mo.next(f2 * 2.536) * depth.at(i) * f2.at(i);
      double p = 0.0;
      for (int k = 0; k < 6; ++k)
      {
        const double r = kHihat[k];
        p += s[k].next(f2.at(i) * r + (modSig * r)) * (1.0 / std::pow(r, 0.6));
      }
      sig[i] = fr.next(filt.next(p * (1.0 / 6.0) * e(i)));
    }
    panOut(c, sig, 0.7, L, R);
    return alive();
  }
};

struct BesselKlank : Base
{
  RingzA rz[6];
  BrownNoise brown;
  LagK exLag;
  Kr exK;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.18, 0.1, 1.0, 0.0);
    exK.set(exLag.next(ll(c.amp, 0, 1, 0, 0.12), 0.04));
    const double exMul = 1 + (c.ctrl1 * 2);
    for (int k = 0; k < 6; ++k)
    {
      const double r = kHihat[k];
      rz[k].block(clip(f2 * r, 50, 18000), clip(ll(c.mod, 0, 1, 1.5, 9) / std::pow(r, 0.45), 0.05, 14));
    }
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double x = brown.next(rng) * exK.at(i) * exMul;
      double s = 0.0;
      for (int k = 0; k < 6; ++k) s += rz[k].next(x) * (1.0 / std::pow(kHihat[k], 0.6));
      sig[i] = s * (1.0 / 6.0) * e(i);
    }
    panOut(c, sig, 0.8, L, R);
    return alive();
  }
};

// Bessel Feedback / Plate: 6 CombC tuned on the ratios, Householder matrix
// in a LocalIn / LocalOut loop (one block of delay, like the server)
struct BesselFeedback : Base
{
  const double* ratios;
  explicit BesselFeedback(const double* r) : ratios(r) {}
  Comb<8192, true> comb[6];
  Sos2 lpf[6];
  BrownNoise brown;
  PinkNoise pink;
  LagK fbLag, dampLag, exLag, wheelLag;
  Kr exK, gainK[6];
  LeakDCA leak;
  double fbIn[6][kB]{};
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.2, 0.1, 1.0, 0.0);
    const double fb = ll(fbLag.next(c.mod, 0.08), 0, 1, 0.2, 0.99);
    const double damp = dampLag.next(clip(f2 * le(c.amp, 0, 1, 3, 14), 400, 16000), 0.1);
    exK.set(exLag.next(ll(c.amp, 0, 1, 0, 0.1), 0.04));
    const double exMul = 1 + (c.ctrl1 * 2);
    const double wl = le(wheelLag.next(c.wheel, 0.1), 0, 1, 1, 10);
    for (int k = 0; k < 6; ++k)
    {
      const double r = ratios[k];
      const double dt = 1.0 / clip(f2 * r, 30, 12000);
      const double dec = clip(wl / std::sqrt(r), 0.05, 10);
      gainK[k].set(1 - std::pow(0.001, dt / dec));
      comb[k].block(dt, 0.05, dec);
      lpf[k].lpf(damp);
    }
    double out[6][kB];
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double x = ((brown.next(rng) * 0.6) + (pink.next(rng) * 0.4)) * exK.at(i) * exMul;
      double sum = 0.0;
      for (int k = 0; k < 6; ++k) sum += fbIn[k][i];
      double mix = 0.0;
      for (int k = 0; k < 6; ++k)
      {
        const double mixed = fbIn[k][i] - (sum * (2.0 / 6.0));
        const double line = lpf[k].nextLpf(comb[k].next(x + (mixed * fb)));
        out[k][i] = std::tanh(line * gainK[k].at(i));
        mix += line * (1.0 / std::pow(ratios[k], 0.6));
      }
      sig[i] = std::tanh(leak.next(mix * (1.0 / 6.0) * e(i)));
    }
    for (int k = 0; k < 6; ++k) std::copy(out[k], out[k] + kB, fbIn[k]);
    panOut(c, sig, 0.7, L, R);
    return alive();
  }
};

// the bessel oscillators: wheel morphs the hihat ratios to the membrane ones
struct BesselOscBase : Base
{
  LagK wheelLag;
  double ratios[6]{};
  void morph(const Ctl& c)
  {
    const double w = wheelLag.next(c.wheel, 0.1);
    for (int k = 0; k < 6; ++k) ratios[k] = kHihat[k] + ((kMembrane[k] - kHihat[k]) * w);
  }
};

struct BesselSquare : BesselOscBase
{
  Pulse p[6];
  LagK wLag, cutLag;
  BMoog filt;
  LeakDCA leak;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.05, 0.2, 1.0, 0.0);
    morph(c);
    const double width = ll(wLag.next(c.mod, 0.08), 0, 1, 0.5, 0.08);
    for (int k = 0; k < 6; ++k) p[k].block(f2 * ratios[k], width);
    filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 1.5, 10), 80, 16000), 0.06), 0.25, 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double s = 0.0;
      for (int k = 0; k < 6; ++k) s += p[k].next() / std::sqrt(double(k + 1));
      sig[i] = std::tanh(leak.next(filt.next(s * (1.0 / 6.0) * e(i))));
    }
    panOut(c, sig, 0.45, L, R);
    return alive();
  }
};

struct BesselSaw : BesselOscBase
{
  Saw s[12];
  LagK dLag, cutLag;
  BMoog filt;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.15, 0.2, 1.0, 0.0);
    morph(c);
    const double detune = ll(dLag.next(c.mod, 0.08), 0, 1, 0.001, 0.02);
    for (int k = 0; k < 6; ++k)
    {
      s[2 * k].block(f2 * ratios[k] * (1 - detune));
      s[2 * k + 1].block(f2 * ratios[k] * (1 + detune));
    }
    filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 1.2, 8), 80, 16000), 0.06), 0.2, 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double m = 0.0;
      for (int k = 0; k < 6; ++k)
        m += (s[2 * k].next() + s[2 * k + 1].next()) * 0.5 / std::pow(ratios[k], 0.7);
      sig[i] = std::tanh(filt.next(m * (1.0 / 6.0) * e(i)));
    }
    panOut(c, sig, 0.5, L, R);
    return alive();
  }
};

struct BesselFm : BesselOscBase
{
  SinOscA m[6], car;
  LagK iLag, aLag, cutLag;
  Kr index;
  Sos2 lpf;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.04, 0.3, 1.0, 0.0);
    morph(c);
    index.set(ll(iLag.next(c.mod, 0.08), 0, 1, 0, 4) * aLag.next(ll(c.amp, 0, 1, 0.5, 1), 0.1));
    lpf.lpf(cutLag.next(clip(f2 * le(c.amp, 0, 1, 3, 16), 200, 18000), 0.06));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double ms = 0.0;
      for (int k = 0; k < 6; ++k) ms += m[k].next(f2 * ratios[k]) / ratios[k];
      ms *= (1.0 / 3.0);
      sig[i] = lpf.nextLpf(car.next(f2.at(i) + (ms * index.at(i) * f2.at(i))) * e(i));
    }
    panOut(c, sig, 0.55, L, R);
    return alive();
  }
};

struct BesselRing : BesselOscBase
{
  Pulse p[6];
  LagK mLag, cutLag;
  XFadeK xf;
  BMoog filt;
  LeakDCA leak;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.05, 0.2, 1.0, 0.0);
    morph(c);
    for (int k = 0; k < 6; ++k) p[k].block(f2 * ratios[k], 0.5);
    xf.block(ll(mLag.next(c.mod, 0.08), 0, 1, -1, 1));
    filt.block(cutLag.next(clip(f2 * le(c.amp, 0, 1, 1.5, 10), 80, 16000), 0.06), 0.3, 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double sq[6], dry = 0.0;
      for (int k = 0; k < 6; ++k)
      {
        sq[k] = p[k].next();
        dry += sq[k];
      }
      dry *= (1.0 / 6.0);
      const double ring = (sq[0] * sq[3] + sq[1] * sq[4] + sq[2] * sq[5]) * (1.0 / 3.0);
      sig[i] = std::tanh(leak.next(filt.next(xf.mix(dry, ring, i) * e(i))));
    }
    panOut(c, sig, 0.4, L, R);
    return alive();
  }
};

// ===========================================================================
// FAMILLE juno
// ===========================================================================

struct JunoChorus
{
  DelayC<8192> dl, dr;
  void block(double base, double depth, double lfo)
  {
    dl.block(base + (lfo * depth), 0.05);
    dr.block(base - (lfo * depth), 0.05);
  }
  // choL = (filt * 0.5 + DelayC) * 0.5 (left to right)
  void next(double x, double& l, double& r)
  {
    l = (x * 0.5 + dl.next(x)) * 0.5;
    r = (x * 0.5 + dr.next(x)) * 0.5;
  }
};

enum class JunoKind { Pad, Pwm, Brass, Bass, Pluck, Strings };

template <JunoKind K>
struct Juno : Base
{
  Saw s1, s2, s3, s4;
  Pulse p1, p2;
  SinOscK lfo, pwLfo;
  LagK cutLag, detLag;
  BMoog filt;
  JunoChorus ch;
  PercEnv fenv;
  Kr mixK;
  void start(const Ctl& c, uint32_t seed) override
  {
    base(c, seed);
    fenv.start(K == JunoKind::Pluck ? kSR : kKR);
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    switch (K)
    {
      case JunoKind::Pad: head(c, 0.08, 0.2, 1.0, 0.0); break;
      case JunoKind::Pwm: head(c, 0.3, 0.2, 1.0, 0.0); break;
      case JunoKind::Brass: head(c, 0.01, 0.2, 0.75, 0.0); break;
      case JunoKind::Bass: head(c, 0.005, 0.15, 1.0, 0.0); break;
      case JunoKind::Pluck: head(c, 0.003, ll(c.mod, 0, 1, 0.12, 1.8), 0.0, 0.05, false); break;
      case JunoKind::Strings: head(c, 0.55, 0.2, 1.0, 0.0); break;
    }
    double sig[kB];
    if (K == JunoKind::Pad)
    {
      const double lv = lfo.next(0.513);
      s1.block(f2);
      s2.block(f2 * 1.004);
      p1.block(f2 * 0.5, 0.5);
      filt.block(cutLag.next(clip(ll(c.mod, 0, 1, 300, 8000) * le(c.amp, 0, 1, 0.2, 1), 80, 16000), 0.06), 0.18, 0);
      ch.block(0.016, 0.003, lv);
      level.set(outLag.next(c.amp, c.rls) * 0.38);
      for (int i = 0; i < kB; ++i)
      {
        const double s = (((s1.next() * 0.5 + s2.next()) * 0.25) + p1.next()) * 0.25;
        double l, r;
        ch.next(filt.next(s * e(i)), l, r);
        L[i] = l * level.at(i);
        R[i] = r * level.at(i);
      }
      return alive();
    }
    if (K == JunoKind::Pwm)
    {
      const double lv = lfo.next(0.513);
      const double pw = 0.5 + (pwLfo.next(ll(c.mod, 0, 1, 0.3, 4.0)) * ll(c.mod, 0, 1, 0, 0.4));
      p1.block(f2, clip(pw, 0.05, 0.95));
      p2.block(f2 * 0.5, 0.5);
      filt.block(cutLag.next(clip(le(c.amp, 0, 1, 200, 5000), 80, 12000), 0.08), 0.15, 0);
      ch.block(0.016, 0.003, lv);
      level.set(outLag.next(c.amp, c.rls) * 0.4);
      for (int i = 0; i < kB; ++i)
      {
        const double s = ((p1.next() * 0.5) + p2.next()) * 0.25;
        double l, r;
        ch.next(filt.next(s * e(i)), l, r);
        L[i] = l * level.at(i);
        R[i] = r * level.at(i);
      }
      return alive();
    }
    if (K == JunoKind::Brass)
    {
      const double fe = fenv.next(0.005, ll(c.mod, 0, 1, 0.12, 0.9));
      s1.block(f2);
      s2.block(f2 * 1.005);
      p1.block(f2, 0.5);
      filt.block(cutLag.next(clip((300 + fe) * ll(c.amp, 0, 1, 0, 7000), 80, 16000), 0.01), 0.22, 0);
      for (int i = 0; i < kB; ++i)
      {
        const double s = ((((s1.next() * 0.5) + s2.next()) * 0.2) + p1.next()) * 0.3;
        sig[i] = filt.next(s * e(i));
      }
      panOut(c, sig, 0.42, L, R);
      return alive();
    }
    if (K == JunoKind::Bass)
    {
      s1.block(f2);
      p1.block(f2 * 0.5, 0.5);
      mixK.set(ll(c.mod, 0, 1, 0.15, 0.55));
      filt.block(cutLag.next(clip(le(c.amp, 0, 1, 60, 3500), 30, 8000), 0.04), 0.18 + (c.mod * 0.18), 0);
      for (int i = 0; i < kB; ++i)
      {
        const double s = ((s1.next() * 0.45) + p1.next()) * mixK.at(i);
        sig[i] = filt.next(s * e(i));
      }
      panOut(c, sig, 0.55, L, R);
      return alive();
    }
    if (K == JunoKind::Pluck)
    {
      s1.block(f2);
      p1.block(f2, 0.5);
      // EnvGen.ar: the filter reads its cutoff on the first sample
      double fe[kB];
      const double fdec = ll(c.mod, 0, 1, 0.1, 1.5);
      for (int i = 0; i < kB; ++i) fe[i] = fenv.next(0.001, fdec, -4.0);
      filt.block(clip(f2 * le(c.amp, 0, 1, 1.5, 6) * ((1 + fe[0]) * 2), 40, 16000), 0.15, 0);
      for (int i = 0; i < kB; ++i)
      {
        const double s = ((s1.next() * 0.5) + p1.next()) * 0.3;
        sig[i] = filt.next(s * e(i));
      }
      panOut(c, sig, 0.45, L, R);
      return alive();
    }
    // Strings
    const double lv = lfo.next(0.31);
    const double det = ll(detLag.next(c.mod, 0.1), 0, 1, 0.0008, 0.012);
    s1.block(f2 * (1 - det));
    s2.block(f2);
    s3.block(f2 * (1 + det));
    s4.block(f2 * (1 + det) * 2.1); // (1 + det * 2.1): left to right in SC
    filt.block(cutLag.next(clip(le(c.amp, 0, 1, 400, 6000), 80, 14000), 0.12), 0.12, 0);
    ch.block(0.018, 0.004, lv);
    level.set(outLag.next(c.amp, c.rls) * 0.38);
    for (int i = 0; i < kB; ++i)
    {
      const double s = (s1.next() + s2.next() + s3.next() + s4.next()) * 0.25;
      double l, r;
      ch.next(filt.next(s * e(i)), l, r);
      L[i] = l * level.at(i);
      R[i] = r * level.at(i);
    }
    return alive();
  }
};

// ===========================================================================
// FAMILLE sh4d
// ===========================================================================

struct Sh4dSuperSaw : Base
{
  Saw s[7];
  LagK dLag, cutLag;
  BMoog filt;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.05, 0.2, 1.0, 0.0);
    const double det = ll(dLag.next(c.mod, 0.05), 0, 1, 0.0001, 0.04);
    for (int k = 0; k < 7; ++k) s[k].block(f2 * (1 + ((k - 3) * det)));
    filt.block(cutLag.next(clip(le(c.amp, 0, 1, 200, 12000), 80, 18000), 0.05), 0.12 + (c.ctrl1 * 0.15), 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double m = 0.0;
      for (auto& sw : s) m += sw.next();
      sig[i] = filt.next(m * (1.0 / 7.0) * e(i));
    }
    panOut(c, sig, 0.5, L, R);
    return alive();
  }
};

struct Sh4dCrossFm : Base
{
  SinOscA o1, o2;
  LagK cutLag;
  Kr beta;
  BMoog filt;
  double fb[2][kB]{};
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.05, 0.2, 1.0, 0.0);
    beta.set(ll(c.mod, 0, 1, 0, 4));
    const double r = std::round(ll(c.ctrl1, 0, 1, 1, 6));
    filt.block(cutLag.next(clip(le(c.amp, 0, 1, 300, 12000), 80, 18000), 0.05), 0.1, 0);
    double sig[kB], n1[kB], n2[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double f = f2.at(i), bt = beta.at(i);
      const double a = clip(fb[0][i], -1, 1), b = clip(fb[1][i], -1, 1);
      const double x1 = o1.next(f + (a * bt * f));
      const double x2 = o2.next(f * r + (b * bt * f * r));
      n1[i] = x2; // LocalOut([osc2, osc1])
      n2[i] = x1;
      sig[i] = filt.next((x1 + x2) * 0.5 * e(i));
    }
    std::copy(n1, n1 + kB, fb[0]);
    std::copy(n2, n2 + kB, fb[1]);
    panOut(c, sig, 0.55, L, R);
    return alive();
  }
};

struct Sh4dRing : Base
{
  Saw saw;
  SinOscA sine, ring;
  LagK cutLag;
  BMoog filt;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.02, 0.2, 1.0, 0.0);
    saw.block(f2);
    const double mf = f2 * ll(c.mod, 0, 1, 0.5, 8);
    filt.block(cutLag.next(clip(le(c.amp, 0, 1, 300, 10000), 80, 18000), 0.05), 0.15 + (c.ctrl1 * 0.2), 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double car = ((saw.next() * 0.5) + sine.next(f2)) * 0.5;
      sig[i] = filt.next(car * ring.next(mf) * e(i));
    }
    panOut(c, sig, 0.5, L, R);
    return alive();
  }
};

struct Sh4dNoise : Base
{
  WhiteNoise white;
  BrownNoise brown;
  XFadeK xf;
  LagK cutLag;
  Sos2 rlpf;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.08, 0.2, 1.0, 0.0);
    xf.block(ll(c.mod, 0, 1, -1, 1));
    rlpf.rlpf(cutLag.next(clip(f2 * le(c.amp, 0, 1, 0.5, 4), 40, 16000), 0.05), ll(c.ctrl1, 0, 1, 0.06, 0.5));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double src = xf.mix(white.next(rng), brown.next(rng), i) * 0.1;
      sig[i] = rlpf.nextRlpf(src) * e(i);
    }
    panOut(c, sig, 0.5, L, R);
    return alive();
  }
};

struct Sh4dWave : Base
{
  SinOscA sine;
  LFTri tri;
  Saw saw;
  Pulse pul;
  LagK wLag, cutLag;
  PanGains xf;
  BMoog filt;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.06, 0.2, 1.0, 0.0);
    SelectXIdx sx;
    sx.set(wLag.next(c.mod, 0.08) * 3, 4);
    xf.block(sx.pan, 1.0);
    saw.block(f2);
    pul.block(f2, 0.5);
    filt.block(cutLag.next(clip(le(c.amp, 0, 1, 300, 12000), 80, 16000), 0.06), 0.12 + (c.ctrl1 * 0.18), 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double v[4] = {sine.next(f2), tri.next(f2), saw.next(), pul.next()};
      const double s = (v[sx.a] * xf.left(i) + v[sx.b] * xf.right(i)) * 0.8;
      sig[i] = filt.next(s * e(i));
    }
    panOut(c, sig, 0.5, L, R);
    return alive();
  }
};

struct Sh4dPulse : Base
{
  Blip blip;
  LagK cutLag;
  BMoog filt;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.03, 0.2, 1.0, 0.0);
    const int numH = std::max(1, int(std::round(ll(c.mod, 0, 1, 1, 64))));
    blip.block(f2, numH);
    filt.block(cutLag.next(clip(le(c.amp, 0, 1, 300, 16000), 80, 18000), 0.05), 0.1 + (c.ctrl1 * 0.15), 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i) sig[i] = filt.next(blip.next() * 0.7 * e(i));
    panOut(c, sig, 0.45, L, R);
    return alive();
  }
};

struct Sh4dResonator : Base
{
  WhiteNoise white;
  Trig1K trig;
  Pluck<8192> pluck;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.001, ll(c.mod, 0, 1, 0.3, 8), 0.0, 0.0);
    const double t = trig.next(c.gate ? 1.0 : 0.0, 0.001);
    pluck.block(1.0 / clip(f2, 20, 20000), 0.05, ll(c.mod, 0, 1, 0.5, 12), ll(c.ctrl1, 0, 1, 0.0, 0.5));
    double sig[kB];
    for (int i = 0; i < kB; ++i) sig[i] = pluck.next(white.next(rng) * 0.5, t) * e(i);
    panOut(c, sig, 0.6, L, R);
    return alive();
  }
};

// ===========================================================================
// FAMILLE mini
// ===========================================================================

struct MiniPoly : Base
{
  Saw v1, v2;
  LagK cutLag;
  Sos2 rlpf;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.04, 0.2, 1.0, 0.0);
    const double det = ll(c.ctrl1, 0, 1, 0.998, 1.012);
    v1.block(f2);
    v2.block(f2 * det);
    rlpf.rlpf(cutLag.next(clip(le(c.mod, 0.001, 1, 200, 8000) * le(c.amp, 0, 1, 0.15, 1), 40, 16000), 0.05), 0.3);
    double sig[kB];
    for (int i = 0; i < kB; ++i) sig[i] = rlpf.nextRlpf((v1.next() + v2.next()) * 0.5 * e(i));
    panOut(c, sig, 0.6, L, R);
    return alive();
  }
};

struct MiniSync : Base
{
  SyncSaw ss;
  LagK rLag, cutLag;
  Sos2 rlpf;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.03, 0.15, 1.0, 0.0);
    const double ratio = ll(rLag.next(c.mod, 0.04), 0, 1, 1.0, 6.0);
    rlpf.rlpf(cutLag.next(clip(le(c.amp, 0, 1, 300, 12000), 80, 16000), 0.05), 0.25 + (c.ctrl1 * 0.35));
    double sig[kB];
    for (int i = 0; i < kB; ++i) sig[i] = rlpf.nextRlpf(ss.next(f2, f2 * ratio) * 0.7 * e(i));
    panOut(c, sig, 0.55, L, R);
    return alive();
  }
};

struct MiniTri : Base
{
  LFTri t1, t2;
  SinOscA sub;
  LagK cutLag;
  Sos2 rlpf;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.08, 0.25, 1.0, 0.0);
    const double subAmt = ll(c.ctrl1, 0, 1, 0, 0.3);
    rlpf.rlpf(cutLag.next(clip(le(c.mod, 0.001, 1, 300, 10000) * le(c.amp, 0, 1, 0.2, 1), 80, 14000), 0.06), 0.25);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double s = t1.next(f2) * 0.45 + t2.next(f2 * 2) * 0.25 + sub.next(f2 * 0.5) * subAmt;
      sig[i] = rlpf.nextRlpf(s * e(i));
    }
    panOut(c, sig, 0.65, L, R);
    return alive();
  }
};

struct MiniChord : Base
{
  Saw s[4];
  LagK mLag, cutLag;
  Sos2 rlpf;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.06, 0.2, 1.0, 0.0);
    // SelectX.kr(mod * 2, [maj, min, sus4 thirds]): an equal power XFade2
    // of the ratios (not a mean)
    const double thirds[3] = {std::pow(2.0, 4.0 / 12.0), std::pow(2.0, 3.0 / 12.0), std::pow(2.0, 5.0 / 12.0)};
    SelectXIdx sx;
    sx.set(mLag.next(c.mod, 0.1) * 2, 3);
    double gl, gr;
    PanGains::gains(sx.pan, 1.0, gl, gr);
    const double third = thirds[sx.a] * gl + thirds[sx.b] * gr;
    const double det = ll(c.ctrl1, 0, 1, 0.0, 0.006);
    const double voices[4] = {1.0, third, std::pow(2.0, 7.0 / 12.0), 2.0};
    for (int k = 0; k < 4; ++k) s[k].block(f2 * voices[k] * (1 + (det * (k - 1.5))));
    rlpf.rlpf(cutLag.next(clip(le(c.amp, 0, 1, 300, 8000), 80, 14000), 0.05), 0.3);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double m = 0.0;
      for (auto& sw : s) m += sw.next();
      sig[i] = rlpf.nextRlpf(m * 0.25 * e(i));
    }
    panOut(c, sig, 0.5, L, R);
    return alive();
  }
};

struct MiniDrift : Base
{
  Saw s[4];
  LFNoise1K n[4];
  LagK dLag, cutLag;
  Sos2 rlpf;
  void start(const Ctl& c, uint32_t seed) override { base(c, seed); }
  bool block(const Ctl& c, double* L, double* R) override
  {
    head(c, 0.07, 0.2, 1.0, 0.0);
    const double drift = ll(dLag.next(c.mod, 0.2), 0, 1, 0.0002, 0.008);
    for (int k = 0; k < 4; ++k)
    {
      const double d = n[k].next(0.5 + (k * 0.13), rng) * drift;
      s[k].block(f2 * (1 + d + ((k - 1.5) * drift * 0.5)));
    }
    rlpf.rlpf(cutLag.next(clip(le(c.amp, 0, 1, 250, 9000), 80, 15000), 0.06), 0.2 + (c.ctrl1 * 0.4));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double m = 0.0;
      for (auto& sw : s) m += sw.next();
      sig[i] = rlpf.nextRlpf(m * 0.25 * e(i));
    }
    panOut(c, sig, 0.55, L, R);
    return alive();
  }
};

// ===========================================================================
// Catalogue
// ===========================================================================

const PlaitsSpec kPlaits[9] = {
    // engine, harm, timbre, morph, atk, decay, lpg, tanh, friction, rls, ampLag, modLag
    {0, kCtrl1, kMod, kAmp, 0.05, 0.8, 0.7, true, false, 3, 0.05, 0.05},    // classic
    {2, kMod, kAmp, kCtrl1, 0.04, 0.8, 0.6, true, false, 3, 0.05, 0.05},    // fm
    {3, kCtrl1, kAmp, kMod, 0.06, 0.85, 0.65, false, false, 3, 0.05, 0.05}, // formant
    {4, kAmp, kMod, kCtrl1, 0.08, 0.9, 0.75, false, false, 3, 0.05, 0.05},  // harm
    {5, kCtrl1, kMod, kAmp, 0.07, 0.85, 0.7, true, false, 3, 0.05, 0.05},   // wave
    {6, kAmp, kMod, kCtrl1, 0.1, 0.9, 0.8, false, false, 3, 0.05, 0.05},    // chord
    {7, kCtrl1, kAmp, kMod, 0.05, 0.85, 0.6, false, false, 3, 0.05, 0.05},  // speech
    {8, kAmp, kMod, kCtrl1, 0.15, 0.95, 0.5, false, false, 4, 0.08, 0.06},  // grain
    {0, kCtrl1, kMod, kAmp, 0.08, 0.85, 0.75, true, true, 3, 0.05, 0.05},   // friction
};

const SynthSpec kSpecs[] = {
    // kaivoY001
    {"kaivoY001", "Kaivo", "roli_kaivoY001", 3, 0, 0, false, false, false, "sine > saw with pressure, Moog + friction"},
    {"Kaivo Sub", "Kaivo", "roli_kaivo_sub", 3, 0, 0, false, false, false, "sub sine > saw with the slide"},
    {"Kaivo FM", "Kaivo", "roli_kaivo_fm", 3, 0, 0, false, false, false, "FM index = pressure, ratio = slide"},
    {"Kaivo Wvlt", "Kaivo", "roli_kaivo_wvlt", 3, 0, 0, false, false, false, "wavelet thinning with the slide"},
    {"Kaivo 2xFM", "Kaivo", "roli_kaivo_dualfm", 3, 0, 0, false, false, false, "two FM pairs, pressure selects"},
    // fbsine
    {"FB Sine", "FB Sine", "roli_fbsine", 3, 0, 0, false, false, false, "chaotic feedback sine pair"},
    {"FB Moog", "FB Sine", "roli_fbsine_moog", 3, 0, 0, false, false, false, "feedback sine at 6x, Moog sweep"},
    {"FB Select", "FB Sine", "roli_fbsine_select", 3, 0, 0, false, false, false, "tonal > chaotic with pressure"},
    {"FB Wvlt", "FB Sine", "roli_fbsine_wvlt", 3, 0, 0, false, false, false, "feedback sine + wavelets"},
    // oregonator
    {"Oregonator", "Oregon", "roli_oregon", 2, 0.5, 0.3, true, true, false, "Oregonator FM of a sine"},
    {"Oregon Moog", "Oregon", "roli_oregon_moog", 2, 0.5, 0.5, false, false, false, "Oregonator FM of a saw, Moog"},
    {"Oregon Ring", "Oregon", "roli_oregon_ring", 2, 0.4, 0.3, true, true, false, "dry / ring crossfade by the map"},
    {"Oregon Fric", "Oregon", "roli_oregon_friction", 2, 0.5, 0.3, true, false, false, "Oregonator saw into friction"},
    // plaits
    {"Plaits Clas", "Plaits", "roli_plaits_classic", 3, 0.5, 0.5, true, false, false, "VA engine"},
    {"Plaits FM", "Plaits", "roli_plaits_fm", 3, 0.5, 0.5, true, false, false, "2-op FM engine"},
    {"Plaits Form", "Plaits", "roli_plaits_formant", 3, 0.5, 0.5, true, false, false, "formant engine"},
    {"Plaits Harm", "Plaits", "roli_plaits_harm", 3, 0.5, 0.5, true, false, false, "additive engine"},
    {"Plaits Wave", "Plaits", "roli_plaits_wave", 3, 0.5, 0.5, true, false, false, "wavetable engine"},
    {"Plaits Chord", "Plaits", "roli_plaits_chord", 3, 0.5, 0.5, true, false, false, "chord engine"},
    {"Plaits Spch", "Plaits", "roli_plaits_speech", 3, 0.5, 0.5, true, false, false, "speech engine"},
    {"Plaits Grain", "Plaits", "roli_plaits_grain", 4, 0.5, 0.5, true, false, false, "granular formant engine"},
    {"Plaits Fric", "Plaits", "roli_plaits_friction", 3, 0.5, 0.5, true, false, false, "VA into friction"},
    // rings
    {"Rings Bow", "Rings", "roli_rings_bow", 3, 0.5, 0.5, true, false, false, "brown noise bowing a modal body"},
    {"Rings Sym", "Rings", "roli_rings_sym", 4, 0.5, 0.5, true, false, false, "sympathetic strings"},
    {"Rings String", "Rings", "roli_rings_string", 3, 0.5, 0.5, true, false, false, "struck string"},
    {"Rings FM", "Rings", "roli_rings_fm", 3, 0.5, 0.5, true, false, false, "FM voice resonator"},
    {"Rings Kaivo", "Rings", "roli_rings_kaivo", 3, 0.5, 0.5, true, false, false, "feedback sine exciter"},
    {"Rings Oregon", "Rings", "roli_rings_oregon", 3, 0.5, 0.5, true, false, false, "Oregonator exciter"},
    // analog
    {"Pulse Moog", "Analog", "roli_pulse_moog", 3, 0.5, 0.5, true, false, false, "two VarSaws, Moog"},
    {"Dual Saw", "Analog", "roli_dual_saw", 3, 0.5, 0.5, true, false, false, "4 detuned saws, Moog, friction"},
    {"Klank Bow", "Analog", "roli_klank_bow", 4, 0.5, 0.5, false, false, false, "bowed harmonic resonators"},
    {"Phase Moog", "Analog", "roli_phase_moog", 3, 0.5, 0.5, true, false, false, "phase modulation, Moog"},
    {"Comb Fric", "Analog", "roli_comb_friction", 4, 0.5, 0.5, false, false, false, "comb + friction"},
    // chaos
    {"Henon", "Chaos", "roli_henon", 3, 0.5, 0.5, false, false, false, "Henon map through two Moogs"},
    // bessel
    {"Bessel Pad", "Bessel", "roli_bessel_pad", 5, 0.5, 0.5, false, false, false, "metallic sine pad"},
    {"Bessel Shim", "Bessel", "roli_bessel_shimmer", 5, 0.5, 0.5, false, false, false, "FM shimmer of the ratios"},
    {"Bessel Klank", "Bessel", "roli_bessel_klank", 6, 0.5, 0.5, true, false, false, "resonators on the ratios"},
    {"Bessel Fdbk", "Bessel", "roli_bessel_feedback", 6, 0.5, 0.5, true, false, true, "comb network, wheel = decay"},
    {"Bessel Plate", "Bessel", "roli_bessel_fb_plate", 6, 0.5, 0.5, true, false, true, "plate modes, wheel = decay"},
    {"Bessel Square", "Bessel", "roli_bessel_square", 4, 0.5, 0.5, false, false, true, "808 squares, wheel morphs"},
    {"Bessel Saw", "Bessel", "roli_bessel_saw", 4, 0.5, 0.5, false, false, true, "saw pairs, wheel morphs"},
    {"Bessel FM", "Bessel", "roli_bessel_fm", 4, 0.5, 0.5, false, false, true, "Bessel FM, wheel morphs"},
    {"Bessel Ring", "Bessel", "roli_bessel_ring", 4, 0.5, 0.5, false, false, true, "808 metal ring, wheel morphs"},
    // juno
    {"Juno Pad", "Juno", "roli_juno_pad", 3, 0.5, 0.5, false, false, false, "saws + sub, BBD chorus"},
    {"Juno PWM", "Juno", "roli_juno_pwm", 4, 0.5, 0.5, false, false, false, "PWM pad, chorus"},
    {"Juno Brass", "Juno", "roli_juno_brass", 2, 0.5, 0.5, false, false, false, "brass stab"},
    {"Juno Bass", "Juno", "roli_juno_bass", 2, 0.5, 0.5, false, false, false, "sub bass"},
    {"Juno Pluck", "Juno", "roli_juno_pluck", 1, 0.5, 0.5, false, false, false, "pluck, slide = decay"},
    {"Juno Strings", "Juno", "roli_juno_strings", 5, 0.5, 0.5, false, false, false, "string ensemble"},
    // sh4d
    {"SH4d SuperSaw", "SH4d", "roli_sh4d_supersaw", 3, 0.5, 0.5, true, false, false, "7 saws"},
    {"SH4d CrossFM", "SH4d", "roli_sh4d_crossfm", 3, 0.5, 0.5, true, false, false, "cross FM, ctrl1 = ratio"},
    {"SH4d Ring", "SH4d", "roli_sh4d_ring", 3, 0.5, 0.5, true, false, false, "ring modulation"},
    {"SH4d Noise", "SH4d", "roli_sh4d_noise", 3, 0.5, 0.5, true, false, false, "resonant noise, ctrl1 = Q"},
    {"SH4d Wave", "SH4d", "roli_sh4d_wave", 3, 0.5, 0.5, true, false, false, "sine > tri > saw > pulse"},
    {"SH4d Pulse", "SH4d", "roli_sh4d_pulse", 3, 0.5, 0.5, true, false, false, "Blip pulse train"},
    {"SH4d Resonator", "SH4d", "roli_sh4d_resonator", 4, 0.5, 0.5, true, false, false, "Karplus-Strong pluck"},
    // mini
    {"Mini Poly", "Mini", "roli_mini_poly", 3, 0.5, 0.5, true, false, false, "2 saws, 2-pole"},
    {"Mini Sync", "Mini", "roli_mini_sync", 2, 0.5, 0.5, true, false, false, "hard sync sweep"},
    {"Mini Tri", "Mini", "roli_mini_tri", 4, 0.5, 0.5, true, false, false, "triangles + sub"},
    {"Mini Chord", "Mini", "roli_mini_chord", 3, 0.5, 0.5, true, false, false, "4 voice chord"},
    {"Mini Drift", "Mini", "roli_mini_drift", 4, 0.5, 0.5, true, false, false, "drifting unison"},
    // ---- Mutable Instruments: strike (vel) + press (aftertouch) ----
    {"MI Plaits VA", "MI Plaits", "roli_mi_plaits_va", 3, 0.5, 0.5, true, true, false, "virtual analog, strike + press"},
    {"MI Plaits WS", "MI Plaits", "roli_mi_plaits_ws", 3, 0.5, 0.5, true, true, false, "waveshaper, press folds"},
    {"MI Plaits FM", "MI Plaits", "roli_mi_plaits_fm", 3, 0.5, 0.5, true, true, false, "2-op FM, index follows the strike"},
    {"MI Plaits Wtbl", "MI Plaits", "roli_mi_plaits_wt", 3, 0.5, 0.5, true, true, false, "wavetables, ctrl1 = bank"},
    {"MI Plaits Spch", "MI Plaits", "roli_mi_plaits_speech", 3, 0.5, 0.5, true, true, false, "speech, ctrl1 = word"},
    {"MI Plaits Part", "MI Plaits", "roli_mi_plaits_particle", 3, 0.5, 0.5, true, true, false, "particle noise"},
    {"MI Plaits Strg", "MI Plaits", "roli_mi_plaits_string", 4, 0.5, 0.5, true, false, false, "inharmonic string"},
    {"MI Plaits Modl", "MI Plaits", "roli_mi_plaits_modal", 5, 0.5, 0.5, true, false, false, "modal resonator"},
    {"MI Braids Sub", "MI Braids", "roli_mi_braids_sub", 3, 0.5, 0.5, true, true, false, "saw + sub, Moog"},
    {"MI Braids Sync", "MI Braids", "roli_mi_braids_sync", 2, 0.5, 0.5, true, false, false, "saw sync, press = ratio"},
    {"MI Braids Swrm", "MI Braids", "roli_mi_braids_swarm", 4, 0.5, 0.5, true, true, false, "saw swarm"},
    {"MI Braids Harm", "MI Braids", "roli_mi_braids_harmo", 4, 0.5, 0.5, false, false, false, "additive harmonics"},
    {"MI Braids FBFM", "MI Braids", "roli_mi_braids_fbfm", 3, 0.5, 0.5, true, false, false, "feedback FM"},
    {"MI Braids Bow", "MI Braids", "roli_mi_braids_bowed", 3, 0.5, 0.5, false, false, false, "bowed string model"},
    {"MI Braids Bell", "MI Braids", "roli_mi_braids_bell", 5, 0.5, 0.5, false, false, false, "struck bell"},
    {"MI Braids Wtbl", "MI Braids", "roli_mi_braids_wtbl", 3, 0.5, 0.5, true, true, false, "wavetables, decimation / bits"},
    {"MI Rings Modal", "MI Rings", "roli_mi_rings_modal", 4, 0.5, 0.5, true, false, false, "modal, noise bow + strike"},
    {"MI Rings Sympa", "MI Rings", "roli_mi_rings_sympa", 5, 0.5, 0.5, true, false, false, "sympathetic strings"},
    {"MI Rings Strg", "MI Rings", "roli_mi_rings_string", 4, 0.5, 0.5, true, false, false, "inharmonic string"},
    {"MI Rings FM", "MI Rings", "roli_mi_rings_fm", 3, 0.5, 0.5, true, false, false, "2-op FM voice"},
    {"MI Rings Chord", "MI Rings", "roli_mi_rings_chord", 4, 0.5, 0.5, true, false, false, "western chords"},
    {"MI Rings Space", "MI Rings", "roli_mi_rings_space", 6, 0.5, 0.5, true, false, false, "string + reverb"},
    {"MI Rings Intrn", "MI Rings", "roli_mi_rings_intern", 4, 0.5, 0.5, true, false, false, "internal exciter"},
    {"MI Rings Peace", "MI Rings", "roli_mi_rings_peace", 5, 0.5, 0.5, true, true, false, "Disastrous Peace, ctrl1 = FX"},
    {"MI Elem Bow", "MI Elements", "roli_mi_elem_bow", 3, 0.5, 0.5, true, true, false, "bow, press = bow pressure"},
    {"MI Elem Blow", "MI Elements", "roli_mi_elem_blow", 3, 0.5, 0.5, true, true, false, "blow, press = air flow"},
    {"MI Elem Strike", "MI Elements", "roli_mi_elem_strike", 5, 0.5, 0.5, true, true, false, "strike, all from velocity"},
    {"MI Elem Mallet", "MI Elements", "roli_mi_elem_mallet", 6, 0.5, 0.5, true, true, false, "soft mallet"},
    {"MI Elem Hybrid", "MI Elements", "roli_mi_elem_hybrid", 4, 0.5, 0.5, true, true, false, "bow / blow by the slide"},
    {"MI Elem String", "MI Elements", "roli_mi_elem_string", 5, 0.5, 0.5, true, true, false, "string model"},
    {"MI Elem Strgs", "MI Elements", "roli_mi_elem_strings", 6, 0.5, 0.5, true, true, false, "sympathetic strings"},
    {"MI Elem Bell", "MI Elements", "roli_mi_elem_bell", 8, 0.5, 0.5, true, true, false, "bell geometry"},
    {"MI Tides Freq", "MI Tides", "roli_mi_tides_freq", 3, 0.5, 0.5, true, true, false, "frequencies mode"},
    {"MI Tides Amps", "MI Tides", "roli_mi_tides_amps", 4, 0.5, 0.5, true, true, false, "amplitudes mode, 4 outputs mixed"},
    {"MI Tides Phase", "MI Tides", "roli_mi_tides_phase", 4, 0.5, 0.5, true, false, false, "phases mode, stereo"},
    {"MI Tides Fold", "MI Tides", "roli_mi_tides_fold", 3, 0.5, 0.5, true, false, false, "wavefolder by the strike"},
    {"MI Tides Harm", "MI Tides", "roli_mi_tides_harm", 5, 0.5, 0.5, true, true, false, "octave-fifth stack"},
    {"MI Tides AR", "MI Tides", "roli_mi_tides_ar", 3, 0.5, 0.5, true, true, false, "AR mode, gate driven"},
    {"MI Tides Ring", "MI Tides", "roli_mi_tides_ring", 3, 0.5, 0.5, true, false, false, "ring of two outputs"},
    {"MI Tides Drone", "MI Tides", "roli_mi_tides_drone", 7, 0.5, 0.5, true, true, false, "two detuned Tides"},
    {"MI Omi Keys", "MI Omi", "roli_mi_omi_keys", 3, 0.5, 0.5, true, true, false, "FM keys"},
    {"MI Omi Bell", "MI Omi", "roli_mi_omi_bell", 6, 0.5, 0.5, true, true, false, "FM bell"},
    {"MI Omi Bass", "MI Omi", "roli_mi_omi_bass", 2, 0.5, 0.5, true, true, false, "FM bass"},
    {"MI Omi Brass", "MI Omi", "roli_mi_omi_brass", 3, 0.5, 0.5, true, true, false, "FM brass"},
    {"MI Omi Growl", "MI Omi", "roli_mi_omi_growl", 3, 0.5, 0.5, true, true, false, "cross feedback growl"},
    {"MI Omi Pad", "MI Omi", "roli_mi_omi_pad", 6, 0.5, 0.5, true, true, false, "FM pad"},
    {"MI Omi Pluck", "MI Omi", "roli_mi_omi_pluck", 2, 0.5, 0.5, true, true, false, "FM pluck"},
    {"MI Omi Metal", "MI Omi", "roli_mi_omi_metal", 5, 0.5, 0.5, true, true, false, "metallic FM"},
    // ---- Pi: constant level, velocity = timbre, wheel = morph ----
    {"Pi Square", "Pi Classic", "roli_pi_square", 3, 0.5, 0.5, false, false, true, "pulse, wheel = clavinet PWM"},
    {"Pi String", "Pi Classic", "roli_pi_string", 4, 0.5, 0.5, false, false, true, "string keyboard, wheel = glass"},
    {"Pi Bass", "Pi Classic", "roli_pi_bass", 2, 0.5, 0.5, false, false, true, "bass, wheel = reese / acid"},
    {"Pi Brass", "Pi Classic", "roli_pi_brass", 2, 0.5, 0.5, false, false, true, "brass stab, wheel = synth brass"},
    {"Pi FM", "Pi Classic", "roli_pi_fm", 3, 0.5, 0.5, true, false, true, "FM e-piano, wheel = DX metal"},
    {"Pi Grain", "Pi Classic", "roli_pi_grain", 4, 0.5, 0.5, true, false, true, "grain FM, wheel = cloud"},
    {"Pi Grand", "Pi Classic", "roli_pi_grand", 4, 0.5, 0.5, true, false, true, "acoustic piano, wheel = prepared"},
    {"Pi Kaivo", "Pi House", "roli_pi_kaivo", 3, 0.5, 0.5, false, false, true, "Moog + friction, wheel = bow"},
    {"Pi FBSine", "Pi House", "roli_pi_fbsine", 3, 0.5, 0.5, false, false, true, "feedback chaos, wheel = drone"},
    {"Pi Oregon", "Pi House", "roli_pi_oregon", 3, 0.5, 0.5, true, true, true, "Oregonator FM, wheel = unstable"},
    {"Pi Bessel", "Pi House", "roli_pi_bessel", 5, 0.5, 0.5, false, false, true, "bell partials, wheel = gong"},
    {"Pi Henon", "Pi House", "roli_pi_henon", 3, 0.5, 0.5, false, false, true, "filtered chaos, wheel = tuned noise"},
    {"Pi Juno", "Pi House", "roli_pi_juno", 3, 0.5, 0.5, true, false, true, "Juno keys, wheel = PWM + chorus II"},
    {"Pi SH4d", "Pi House", "roli_pi_sh4d", 3, 0.5, 0.5, false, false, true, "supersaw, wheel = hoover"},
    {"Pi Mini", "Pi House", "roli_pi_mini", 3, 0.5, 0.5, true, false, true, "2 VCO, wheel = sync lead"},
    {"Pi Klank", "Pi House", "roli_pi_klank", 4, 0.5, 0.5, true, false, true, "plucked string, wheel = koto / sitar"},
    {"Pi MI Plaits", "Pi Mutable", "roli_pi_mi_plaits", 3, 0.5, 0.5, true, false, true, "Plaits VA, wheel = hollow"},
    {"Pi MI Braids", "Pi Mutable", "roli_pi_mi_braids", 3, 0.5, 0.5, true, false, true, "Braids saw + sub, wheel = growl"},
    {"Pi MI Rings", "Pi Mutable", "roli_pi_mi_rings", 4, 0.5, 0.5, true, false, true, "Rings struck, wheel = glass bell"},
    {"Pi MI Elem", "Pi Mutable", "roli_pi_mi_elem", 5, 0.5, 0.5, true, true, true, "Elements strike, wheel = blown bowl"},
    {"Pi MI Omi", "Pi Mutable", "roli_pi_mi_omi", 3, 0.5, 0.5, true, true, true, "Omi FM keys, wheel = feedback FM"},
    {"Pi MI Tides", "Pi Mutable", "roli_pi_mi_tides", 3, 0.5, 0.5, true, true, true, "Tides folder, wheel = held fold"},
};

constexpr int kNum = int(sizeof(kSpecs) / sizeof(kSpecs[0]));
static_assert(kNum == 131, "the 61 + 48 + 22 synths of the studio");

Synth* construct(int index, void* m)
{
  switch (index)
  {
    case 0: return make<Kaivo<false>>(m);
    case 1: return make<KaivoSub>(m);
    case 2: return make<KaivoFm>(m);
    case 3: return make<Kaivo<true>>(m);
    case 4: return make<KaivoDualFm>(m);
    case 5: return make<FbSine>(m);
    case 6: return make<FbSineMoog>(m);
    case 7: return make<FbSineSelect>(m);
    case 8: return make<FbSineWvlt>(m);
    case 9: return make<Oregon<OregonKind::Plain>>(m);
    case 10: return make<Oregon<OregonKind::Moog>>(m);
    case 11: return make<Oregon<OregonKind::Ring>>(m);
    case 12: return make<Oregon<OregonKind::Friction>>(m);
    case 13: case 14: case 15: case 16: case 17: case 18: case 19: case 20: case 21:
      return make<Plaits>(m, kPlaits[index - 13]);
    case 22: return make<Rings<RingsKind::Bow>>(m);
    case 23: return make<Rings<RingsKind::Sym>>(m);
    case 24: return make<Rings<RingsKind::String>>(m);
    case 25: return make<Rings<RingsKind::Fm>>(m);
    case 26: return make<Rings<RingsKind::Kaivo>>(m);
    case 27: return make<Rings<RingsKind::Oregon>>(m);
    case 28: return make<PulseMoog>(m);
    case 29: return make<DualSaw>(m);
    case 30: return make<KlankBow>(m);
    case 31: return make<PhaseMoog>(m);
    case 32: return make<CombFriction>(m);
    case 33: return make<Henon>(m);
    case 34: return make<BesselPad>(m);
    case 35: return make<BesselShimmer>(m);
    case 36: return make<BesselKlank>(m);
    case 37: return make<BesselFeedback>(m, kHihat);
    case 38: return make<BesselFeedback>(m, kPlate);
    case 39: return make<BesselSquare>(m);
    case 40: return make<BesselSaw>(m);
    case 41: return make<BesselFm>(m);
    case 42: return make<BesselRing>(m);
    case 43: return make<Juno<JunoKind::Pad>>(m);
    case 44: return make<Juno<JunoKind::Pwm>>(m);
    case 45: return make<Juno<JunoKind::Brass>>(m);
    case 46: return make<Juno<JunoKind::Bass>>(m);
    case 47: return make<Juno<JunoKind::Pluck>>(m);
    case 48: return make<Juno<JunoKind::Strings>>(m);
    case 49: return make<Sh4dSuperSaw>(m);
    case 50: return make<Sh4dCrossFm>(m);
    case 51: return make<Sh4dRing>(m);
    case 52: return make<Sh4dNoise>(m);
    case 53: return make<Sh4dWave>(m);
    case 54: return make<Sh4dPulse>(m);
    case 55: return make<Sh4dResonator>(m);
    case 56: return make<MiniPoly>(m);
    case 57: return make<MiniSync>(m);
    case 58: return make<MiniTri>(m);
    case 59: return make<MiniChord>(m);
    case 60: return make<MiniDrift>(m);
    default:
      if (index < 61 + 48) return constructMi(index - 61, m);
      return constructPi(index - 61 - 48, m);
  }
}
} // namespace

int numSynths() { return kNum; }
const SynthSpec& synthSpec(int index) { return kSpecs[std::clamp(index, 0, kNum - 1)]; }

struct SynthSlot::Storage
{
  alignas(64) unsigned char mem[sb::kArena];
};

SynthSlot::SynthSlot() : storage(new Storage), braids(new BraidsResampler) {}
SynthSlot::~SynthSlot() { destroy(); }

void SynthSlot::destroy()
{
  if (current != nullptr) current->~Synth();
  current = nullptr;
}

Synth* SynthSlot::create(int index)
{
  destroy();
  current = construct(std::clamp(index, 0, kNum - 1), storage->mem);
  current->braids = braids.get();
  return current;
}

} // namespace evry
