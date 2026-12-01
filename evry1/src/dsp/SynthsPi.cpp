// The "Pi" synths of the studio (studio/modules/synths/mpe_piano_synths.scd):
// constant amplitude, velocity = timbre of the strike, pressure = a secondary
// colour, CC1 wheel = morph to a second character. Two envelopes multiplied
// like a piano action:
//   ~piString = EnvGen.kr(Env([0, 1], [att]))            the string, held
//   ~piDamp   = EnvGen.kr(Env.asr(0.001, 1, t, -3.5), gate, doneAction: 2)
// and the helpers ~piHammer (filtered noise burst), ~piTone (cutoff in
// multiples of the note, by velocity), ~piTilt (brightness envelope),
// ~piDecay (string decay by register). rls is not used by these SynthDefs.
#include "MiUgens.h"
#include "SynthBase.h"

namespace evry
{
namespace
{
using namespace sb;

struct Lags
{
  LagK l[24];
  int n = 0;
  void begin() { n = 0; }
  double operator()(double x, double t) { return l[std::min(n++, 23)].next(x, t); }
};

// EnvGen.kr(Env([0, 1], [att])): 0 on the first block, then a linear rise
struct StrEnv
{
  int pos = 0, count = 1;
  bool first = true;
  double next(double att)
  {
    if (first)
    {
      first = false;
      count = std::max(1, int(att * kKR));
      return 0.0;
    }
    if (pos < count) ++pos;
    return double(pos) / double(count);
  }
};

// ~piHammer: LPF.ar(WhiteNoise.ar, v.linexp(800, 12000)) *
// EnvGen.ar(Env.perc(0.0003, v.linexp(0.014, 0.0015), 1, -6), gate)
struct Hammer
{
  WhiteNoise wn;
  Sos2 lpf;
  PercEnv env;
  void start() { env.start(kSR); }
  void block(double v, Taus& r, double* out)
  {
    const double dur = le(v, 0.01, 1, 0.014, 0.0015);
    lpf.lpf(le(v, 0.01, 1, 800, 12000));
    for (int i = 0; i < kB; ++i) out[i] = lpf.nextLpf(wn.next(r)) * env.next(0.0003, dur, -6.0);
  }
};

inline double piTone(double vel, double f, double lo, double hi)
{
  return clip(f * le(vel, 0.01, 1, lo, hi), 150, 17000);
}
inline double piDecay(double f, double k)
{
  // freq.clip(20, 12000).explin(27.5, 4186, 11, 1.1) (clipped)
  const double x = clip(clip(f, 20, 12000), 27.5, 4186);
  const double y = 11.0 + (1.1 - 11.0) * std::log(x / 27.5) / std::log(4186.0 / 27.5);
  return clip(y * k, 0.35, 18);
}
// fold into [lo, hi] (SC .fold)
inline double foldr(double x, double lo, double hi)
{
  const double r = hi - lo, r2 = r * 2.0;
  double t = std::fmod(x - lo, r2);
  if (t < 0) t += r2;
  return lo + (t > r ? r2 - t : t);
}

struct PiBase : Base
{
  StrEnv str;
  PercEnv tiltEnv;
  Hammer hammer;
  Lags lag;
  LagK wLag;
  Kr sd, w;     // str * dmp, the wheel (lagged)
  double v = 0; // vel.lag(0.005): the velocity of the note
  void piStart(const Ctl& c, uint32_t seed)
  {
    base(c, seed);
    tiltEnv.start(kKR);
    hammer.start();
  }
  void start(const Ctl& c, uint32_t seed) override { piStart(c, seed); }
  // per block: the wheel, freq2, the string and the damper
  void piHead(const Ctl& c, double wl, double strAtt, double dampT)
  {
    lag.begin();
    if (!c.gate) env.release();
    f2.set(c.freq * midiratio(c.bend));
    const double s = str.next(strAtt);
    const double d = env.next(0.001, 0.0, 1.0, dampT * c.timeScale, -3.5);
    envK.set(d);
    sd.set(s * d);
    w.set(wLag.next(c.wheel, wl));
    v = c.vel;
  }
  double tilt(double dec) { return tiltEnv.next(0.001, dec, -4.0) * ll(v, 0, 1, 0.25, 1); }
  // Pan2.ar(sig.tanh, Rand(-1, 1) * pan, level)
  void panTanh(const Ctl& c, const double* sig, double level, double* L, double* R, bool sat = true)
  {
    pg.block(randPos * c.pan, level);
    for (int i = 0; i < kB; ++i)
    {
      const double x = sat ? std::tanh(sig[i]) : sig[i];
      L[i] = x * pg.left(i);
      R[i] = x * pg.right(i);
    }
  }
  void balance(const Ctl& c, const double* l, const double* r, double level, double* L, double* R)
  {
    pg.block(randPos * c.pan, level);
    for (int i = 0; i < kB; ++i)
    {
      L[i] = l[i] * pg.left(i);
      R[i] = r[i] * pg.right(i);
    }
  }
};

// SelectX of two inputs with a control rate `which`: equal power XFade2
struct Sel2
{
  PanGains g;
  void block(double which) { g.block(fold2(which * 2.0 - 1.0, 1.0), 1.0); }
  double mix(double a, double b, int i) const { return a * g.left(i) + b * g.right(i); }
};

// ===========================================================================
// classics
// ===========================================================================

struct PiSquare : PiBase
{
  SinOscK pwmLfo;
  Pulse p1, plo, phi;
  Sel2 lowSel;
  Kr modK, hamK;
  BMoog filt;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    pwmLfo.phase = rng.rand(0, kTwoPiD);
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.004, 0.14);
    const double t = tilt(0.6);
    const double pw = ll(v, 0, 1, 0.5, 0.16);
    const double pwm = pwmLfo.next(le(w, 0, 1, 0.3, 6.5)) * w * 0.3;
    const double cut = clip(piTone(v, f2, 2.5, 11) * ll(t, 0, 1, 0.35, 1) * lag(ll(c.amp, 0, 1, 1, 1.6), 0.08)
                                * ll(w, 0, 1, 1, 0.7),
                            120, 16000);
    lowSel.block(w);
    plo.block(f2 * 0.5, 0.5);
    phi.block(f2 * 1.5, 0.3);
    p1.block(f2, clip(pw + pwm, 0.05, 0.95));
    modK.set(ll(c.mod, 0, 1, 0.1, 0.45));
    hamK.set(0.35 * (1 - (w * 0.6)));
    filt.block(cut, clip(0.14 + (c.mod * 0.2) + (w * 0.45), 0, 0.92), 0);
    double h[kB], sig[kB];
    hammer.block(v, rng, h);
    for (int i = 0; i < kB; ++i)
    {
      const double low = lowSel.mix(plo.next(), phi.next() * 0.7, i);
      double s = p1.next() * 0.6 + (low * modK.at(i));
      s = s + (h[i] * hamK.at(i));
      sig[i] = filt.next(s) * sd.at(i);
    }
    panTanh(c, sig, 0.41, L, R);
    return alive();
  }
};

struct PiString : PiBase
{
  Saw s1, s2, s3, s4a, s4b;
  Sel2 sel4, glassSel;
  SinOscK lfo;
  BMoog filt;
  BpfA bpf;
  DelayC<8192> dl, dr;
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.1, 0.022, 0.3);
    const double det = ll(lag(c.mod, 0.1), 0, 1, 0.0008, 0.011);
    const double t = tilt(1.2);
    const double lv = lfo.next(ll(w, 0, 1, 0.31, 0.12));
    const double cut = clip(piTone(v, f2, 2.0, 9) * ll(t, 0, 1, 0.45, 1) * lag(ll(c.amp, 0, 1, 1, 1.5), 0.1), 150, 14000);
    s1.block(f2 * (1 - det));
    s2.block(f2);
    s3.block(f2 * (1 + det));
    s4a.block(f2 * (1 + (det * 2.1)));
    s4b.block(f2 * 2 * (1 - det));
    sel4.block(w);
    filt.block(cut, 0.12, 0);
    bpf.block(clip(cut * 0.8, 200, 9000), 0.6);
    glassSel.block(w * 0.75);
    const double depth = lv * ll(w, 0, 1, 0.004, 0.011);
    dl.block(0.018 + depth, 0.05);
    dr.block(0.018 - depth, 0.05);
    for (int i = 0; i < kB; ++i)
    {
      double s = (s1.next() + s2.next() + s3.next() + sel4.mix(s4a.next(), s4b.next(), i)) * 0.25;
      s = filt.next(s);
      const double glass = bpf.next(s) * 1.8;
      s = glassSel.mix(s, glass, i) * sd.at(i);
      L[i] = ((s * 0.5) + (dl.next(s) * 0.5)) * 0.298;
      R[i] = ((s * 0.5) + (dr.next(s) * 0.5)) * 0.298;
    }
    return alive();
  }
};

struct PiBass : PiBase
{
  SinOscA sub;
  Saw sw1, sw2;
  Kr subG, sawG, wK;
  BMoog filt;
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.003, 0.09);
    const double t = tilt(0.3);
    const double cut =
        clip(((f2 * 2) + (t * ll(v, 0, 1, 400, 5200) * ll(w, 0, 1, 1, 1.8))) * lag(ll(c.amp, 0, 1, 1, 1.4), 0.06), 40,
             9000);
    subG.set(0.55 * ll(w, 0, 1, 1, 0.35));
    sawG.set(ll(c.mod, 0, 1, 0.25, 0.7) * ll(w, 0, 1, 1, 0.75));
    wK.set(w);
    sw1.block(f2);
    sw2.block(f2 * (1 + (w * 0.009)));
    filt.block(cut, clip(0.18 + (c.mod * 0.2) + (w * 0.5), 0, 0.9), 0);
    double h[kB], sig[kB];
    hammer.block(v, rng, h);
    for (int i = 0; i < kB; ++i)
    {
      const double saw = sw1.next() + (sw2.next() * wK.at(i));
      double s = (saw * sawG.at(i)) + (sub.next(f2 * 0.5) * subG.at(i));
      s = s + (h[i] * 0.2);
      sig[i] = filt.next(s) * sd.at(i);
    }
    panTanh(c, sig, 0.374, L, R);
    return alive();
  }
};

struct PiBrass : PiBase
{
  PercEnv fenv;
  Saw a, b, d;
  Pulse p;
  Kr gb, gd;
  BMoog filt;
  BpfA bpf;
  Sel2 wahSel;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    fenv.start(kKR);
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.012, 0.12);
    const double fe = fenv.next(0.012, ll(c.mod, 0, 1, 0.16, 1.1), -3.0);
    const double cut = clip((400 + (fe * le(v, 0.01, 1, 900, 8500))) * lag(ll(c.amp, 0, 1, 1, 1.35), 0.06), 80, 16000);
    a.block(f2);
    b.block(f2 * ll(w, 0, 1, 1.005, 1.016));
    d.block(f2 * ll(w, 0, 1, 1, 0.987));
    p.block(f2, ll(w, 0, 1, 0.42, 0.14));
    gb.set(ll(w, 0, 1, 0.22, 0.4));
    gd.set(w * 0.3);
    filt.block(cut, clip(0.22 + (w * 0.35), 0, 0.85), 0);
    bpf.block(clip(cut * 0.6, 250, 5000), 0.35);
    wahSel.block(w * 0.55);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double s = (a.next() * 0.5) + (b.next() * gb.at(i)) + (d.next() * gd.at(i)) + (p.next() * 0.3);
      s = filt.next(s);
      const double wah = bpf.next(s) * 2.2;
      sig[i] = wahSel.mix(s, wah, i) * sd.at(i);
    }
    panTanh(c, sig, 0.324, L, R);
    return alive();
  }
};

struct PiFm : PiBase
{
  PercEnv idxEnv, tineEnv;
  SinOscA mo, car, car2, tine;
  Kr index, carG, car2G, tineG;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    idxEnv.start(kKR);
    tineEnv.start(kKR);
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.002, 0.11);
    const double ratio = ll(lag(c.mod, 0.06), 0, 1, 1.0, 3.51) + (w * 0.414);
    const double ie = idxEnv.next(0.001, 0.42, -4.5);
    index.set(le(v, 0.01, 1, 0.35, 6.5) * ((ie * ll(w, 0, 1, 0.8, 0.45)) + ll(w, 0, 1, 0.2, 0.7))
              * lag(ll(c.amp, 0, 1, 1, 1.4), 0.08));
    carG.set(ll(w, 0, 1, 1, 0.7));
    car2G.set(w * 0.3);
    tineG.set((ll(c.ctrl1, 0, 1, 0, 0.18) + (w * 0.15)) * tineEnv.next(0.001, 0.12, -6.0));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double f = f2.at(i);
      const double modSig = mo.next(f2 * ratio) * index.at(i) * f;
      double s = car.next(f + modSig) * carG.at(i) + (car2.next((f * 1.5) + (modSig * 0.5)) * car2G.at(i));
      s = s + (tine.next(f2 * 4.02) * tineG.at(i));
      sig[i] = s * sd.at(i);
    }
    panTanh(c, sig, 0.529, L, R, false);
    return alive();
  }
};

struct PiGrain : PiBase
{
  ImpulseA imp;
  DustA dust;
  Sel2 trigSel;
  TRandA trCar, trPan;
  GrainFM grains;
  Sos2 lpL, lpR;
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.1, 0.006, 0.2);
    const double t = tilt(0.9);
    const double dens = le(v, 0.01, 1, 28, 190) * ll(w, 0, 1, 1, 0.3);
    const double grainDur = le(v, 0.01, 1, 0.09, 0.016) * ll(w, 0, 1, 1, 5);
    const double spread = ll(lag(c.mod, 0.08), 0, 1, 0.0, 0.55) + (t * v * 0.35) + (w * 0.4);
    const double modf = f2 * (ll(c.ctrl1, 0, 1, 1, 3.02) + (w * 0.73));
    const double index = le(v, 0.01, 1, 0.2, 4) * ((t * (1 - (w * 0.6))) + (w * 0.6));
    trigSel.block(w);
    const double cut = clip(piTone(v, f2, 3, 13) * lag(ll(c.amp, 0, 1, 1, 1.5), 0.1), 200, 16000);
    lpL.lpf(cut);
    lpR.lpf(cut);
    double h[kB];
    hammer.block(v, rng, h);
    for (int i = 0; i < kB; ++i)
    {
      const double trig = trigSel.mix(imp.next(dens), dust.next(dens, rng), i);
      const double car = f2.at(i) * (1 + (trCar.next(-1, 1, trig, rng) * spread * 0.06));
      const double pn = trPan.next(-1, 1, trig, rng) * c.pan;
      double gl, gr;
      grains.next(trig, grainDur, car, modf, index, pn, gl, gr);
      const double hh = h[i] * 0.25;
      L[i] = lpL.nextLpf((gl * 0.5) + hh) * sd.at(i) * 0.907;
      R[i] = lpR.nextLpf((gr * 0.5) + hh) * sd.at(i) * 0.907;
    }
    return alive();
  }
};

struct PiGrand : PiBase
{
  RingzA strings[7], body[4];
  Kr bodyG, b4;
  Sos2 lpf;
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.1, 0.002, 0.13);
    const double inharm = ll(lag(c.mod, 0.1), 0, 1, 0.0002, 0.0018) + (w * w * 0.012);
    for (int k = 0; k < 7; ++k)
    {
      const double n = k + 1;
      const double f = f2 * n * std::sqrt(1 + (inharm * n * n)) * (1 + (w * 0.0045 * ((k % 2) ? 1.0 : -1.0)));
      const double dec = clip(piDecay(f2, 1.1) / std::pow(n, 0.55) / (1 + (w * n * 0.6)), 0.08, 16);
      strings[k].block(clip(f, 25, 18500), dec);
    }
    static constexpr double kBf[4] = {118, 243, 419, 1370}, kBd[4] = {0.35, 0.22, 0.15, 0.08};
    for (int k = 0; k < 4; ++k) body[k].block(kBf[k], kBd[k]);
    bodyG.set(ll(c.ctrl1, 0, 1, 0.02, 0.12) + (w * 0.1));
    b4.set(w);
    lpf.lpf(clip(piTone(v, f2, 4, 16) * lag(ll(c.amp, 0, 1, 1, 1.4), 0.1), 300, 17500));
    double h[kB], sig[kB];
    hammer.block(v, rng, h);
    for (int i = 0; i < kB; ++i)
    {
      double st = 0.0;
      for (int k = 0; k < 7; ++k) st += strings[k].next(h[i]) / std::pow(double(k + 1), 0.85);
      st *= 0.16;
      const double bd = (body[0].next(h[i]) + body[1].next(h[i]) + body[2].next(h[i]) + body[3].next(h[i]) * b4.at(i))
                        * bodyG.at(i);
      sig[i] = lpf.nextLpf((st + bd) * sd.at(i));
    }
    panTanh(c, sig, 1.829, L, R);
    return alive();
  }
};

// ===========================================================================
// the house families
// ===========================================================================

struct PiKaivo : PiBase
{
  SinOscA sine;
  Saw saw, saw5;
  Sel2 sel;
  Kr w5, loG, hiG;
  BMoog lo, hiF;
  Friction fr;
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.004, 0.15);
    const double t = tilt(0.7);
    sel.block(clip(v, 0, 1));
    saw.block(f2);
    saw5.block(f2 * 1.5);
    w5.set(w * 0.3);
    lo.block(clip(piTone(v, f2, 2, 10) * ll(t, 0, 1, 0.4, 1), 120, 15000), clip(0.3 + (w * 0.45), 0, 0.85), 0);
    hiF.block(le(c.mod, 0, 1, 5e3, 17e3) * ll(w, 0, 1, 1, 0.35), 0.33, 3);
    fr.block(lag(ll(v, 0, 1, 0.001, 0.028) + (w * 0.04), 0.05), lag(le(v, 0.01, 1, 4.5, 0.35) * ll(w, 0, 1, 1, 3), 0.05));
    loG.set(ll(w, 0, 1, 1, 0.7));
    hiG.set(clip(lag(c.mod * c.mod, 0.15) + (w * 0.6), 0, 1) * ((t * (1 - w)) + (w * 0.8)));
    double h[kB], sig[kB];
    hammer.block(v, rng, h);
    for (int i = 0; i < kB; ++i)
    {
      double s = sel.mix(sine.next(f2), saw.next(), i) + (saw5.next() * w5.at(i));
      s = s + (h[i] * 0.3);
      const double a = lo.next(s) * loG.at(i);
      const double b = fr.next(hiF.next(s)) * hiG.at(i);
      sig[i] = ((a * 0.5) + (b * 0.5)) * sd.at(i);
    }
    panTanh(c, sig, 0.544, L, R);
    return alive();
  }
};

struct PiFbSine : PiBase
{
  FBSineC fb[2];
  LagK fLag[2];
  Sos2 lp[2];
  PanGains p0, p1;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    fb[0].ctor();
    fb[1].ctor();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.1, 0.003, 0.13);
    const double t = tilt(0.35);
    const double fbAmt = ((le(v, 0.01, 1, 0.05, 1.9) * ((t * 0.75) + 0.25)) + (w * 0.9)) * lag(ll(c.amp, 0, 1, 1, 1.5), 0.08);
    const double rate = le(w, 0, 1, 8, 2);
    const double im = ll(w, 0, 1, 1, 2.6), a = ll(w, 0, 1, 1, 1.25);
    fb[0].block(fLag[0].next(f2 * rate, 0.4), im, fbAmt, a, 0.18);
    fb[1].block(fLag[1].next(f2 * rate * ll(w, 0, 1, 1.0025, 1.012), 0.4), im, fbAmt, a, 0.18);
    const double cut = clip(piTone(v, f2, 3, 12) * ll(c.mod, 0, 1, 0.7, 1.8), 200, 16000);
    lp[0].lpf(cut);
    lp[1].lpf(cut);
    // Splay.ar([a, b], 1, 0.732, center): Pan2 at center -1 / center +1,
    // level 0.732 / sqrt(2)
    const double centre = randPos * c.pan;
    p0.block(-1 + centre, 1.0);
    p1.block(1 + centre, 1.0);
    const double level = 0.732 / std::sqrt(2.0);
    for (int i = 0; i < kB; ++i)
    {
      const double x = lp[0].nextLpf(fb[0].next() * 0.4) * sd.at(i);
      const double y = lp[1].nextLpf(fb[1].next() * 0.4) * sd.at(i);
      L[i] = (x * p0.left(i) + y * p1.left(i)) * level;
      R[i] = (x * p0.right(i) + y * p1.right(i)) * level;
    }
    return alive();
  }
};

struct PiOregon : PiBase
{
  Oregonator ore;
  ImpulseK imp;
  Saw saw;
  Pulse pulse;
  Sel2 waveSel, filtSel;
  BMoog lpf, bpf;
  Kr depthK;
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.004, 0.14);
    const double t = tilt(0.45);
    ore.block(imp.next(f2), lag(ll(c.mod, 0, 1, 0.1, 0.8), 0.08), lag(ll(c.ctrl1, 0, 1, 0.2, 1.6) + (w * 1.2), 0.1),
              0.025, 0.2, lag(ll(c.ctrl2, 0, 1, 0.1, 1.5), 0.1), -0.5, 0.5);
    depthK.set(ll(v, 0, 1, 0.05, 1.6) * ((t * (1 - w)) + (w * 0.9)));
    double y[kB];
    for (int i = 0; i < kB; ++i) y[i] = ore.next();
    // Saw / Pulse read their frequency on the first sample of the block
    const double fm0 = f2.at(0) + (y[0] * f2.at(0) * depthK.at(0));
    saw.block(fm0);
    pulse.block(fm0, 0.18);
    waveSel.block(w);
    const double cut = clip(piTone(v, f2, 2, 9) * lag(ll(c.amp, 0, 1, 1, 1.4), 0.08), 80, 14000);
    const double res = clip(0.18 + (c.mod * 0.3) + (w * 0.3), 0, 0.9);
    lpf.block(cut, res, 0);
    bpf.block(cut, res, 2);
    filtSel.block(w * 0.8);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double s = waveSel.mix(saw.next(), pulse.next() * 0.8, i);
      sig[i] = filtSel.mix(lpf.next(s), bpf.next(s) * 1.6, i) * sd.at(i);
    }
    panTanh(c, sig, 0.4, L, R);
    return alive();
  }
};

struct PiBessel : PiBase
{
  RingzA r1[6], r2[6];
  Kr g1, g2;
  Sos2 lpf;
  bool block(const Ctl& c, double* L, double* R) override
  {
    static constexpr double kR[6] = {1.0, 1.304, 1.466, 1.787, 1.932, 2.536};
    piHead(c, 0.1, 0.002, 0.22);
    const double tiltAmt = ll(v, 0, 1, 0.25, 1.0);
    double a[6];
    for (int k = 0; k < 6; ++k)
    {
      const double r = std::pow(kR[k], 1 + (w * 0.4));
      a[k] = (1 / std::pow(kR[k], 0.6)) * (1 - ((1 - tiltAmt) * k / 6.0));
      const double dec = clip(ll(c.mod, 0, 1, 1.2, 8) / std::pow(kR[k], 0.45 - (w * 0.9)), 0.05, 14);
      const double f = clip(f2 * r, 50, 18000);
      r1[k].block(f, dec);
      r2[k].block(clip(f * (1 + (0.0035 * (k + 1))), 50, 18000), dec);
    }
    g1.set(1 - (w * 0.4));
    g2.set(w * 0.4);
    lpf.lpf(clip(piTone(v, f2, 4, 15) * lag(ll(c.amp, 0, 1, 1, 1.4), 0.1), 300, 17000));
    double h[kB], sig[kB];
    hammer.block(v, rng, h);
    for (int i = 0; i < kB; ++i)
    {
      double m = 0.0;
      for (int k = 0; k < 6; ++k) m += ((r1[k].next(h[i]) * g1.at(i)) + (r2[k].next(h[i]) * g2.at(i))) * a[k];
      sig[i] = lpf.nextLpf(m * 0.16) * sd.at(i);
    }
    panTanh(c, sig, 0.614, L, R);
    return alive();
  }
};

struct PiHenon : PiBase
{
  HenonL chaos;
  BMoog filt;
  RingzA t1, t2, t3;
  Kr sigG, tunG, g2, g3;
  bool started = false;
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.003, 0.12);
    const double t = tilt(0.4);
    const double aP = 1.15 + (ll(v, 0, 1, 0.02, 0.62) * ((t * 0.7) + 0.3)) + (w * 0.15);
    const double bP = lag(ll(c.mod, 0, 1, 0.1, 0.5), 0.1);
    if (!started)
    {
      chaos.ctor(aP, bP);
      started = true;
    }
    chaos.block(kSR, aP, bP);
    filt.block(clip(piTone(v, f2, 2.5, 9) * lag(ll(c.amp, 0, 1, 1, 1.3), 0.08), 60, 14000), 0.5 + (c.mod * 0.3), 0);
    t1.block(clip(f2, 25, 18000), ll(w, 0, 1, 0.6, 2.2));
    t2.block(clip(f2 * 2, 25, 18000), ll(w, 0, 1, 0.3, 1.4));
    t3.block(clip(f2 * 3, 25, 18000), ll(w, 0, 1, 0.2, 0.9));
    g2.set(w * 0.6);
    g3.set(w * 0.35);
    sigG.set(ll(w, 0, 1, 1, 0.25));
    tunG.set(ll(w, 0, 1, 0.4, 0.55));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double x = chaos.next();
      const double s = filt.next(x);
      const double tuned = t1.next(x * 0.2) + (t2.next(x * 0.2) * g2.at(i)) + (t3.next(x * 0.2) * g3.at(i));
      sig[i] = ((s * sigG.at(i)) + (tuned * tunG.at(i))) * sd.at(i);
    }
    panTanh(c, sig, 0.325, L, R);
    return alive();
  }
};

struct PiJuno : PiBase
{
  SinOscK lfo, pwmLfo;
  Saw s1, s2;
  Pulse p2, p3a, p3b;
  Sel2 sel2, sel3;
  BMoog filt;
  DelayC<8192> dl, dr;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    pwmLfo.phase = rng.rand(0, kTwoPiD);
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.004, 0.16);
    const double t = tilt(0.7);
    const double lv = lfo.next(ll(w, 0, 1, 0.513, 0.863));
    const double pwm = 0.5 + (pwmLfo.next(0.7) * 0.38);
    const double cut =
        clip(((ll(c.mod, 0, 1, 350, 3500)) + (t * le(v, 0.01, 1, 500, 7500))) * lag(ll(c.amp, 0, 1, 1, 1.4), 0.08), 80,
             16000);
    s1.block(f2);
    s2.block(f2 * 1.004);
    p2.block(f2 * 1.002, pwm);
    p3a.block(f2 * 0.5, 0.5);
    p3b.block(f2, pwm);
    sel2.block(w);
    sel3.block(w);
    filt.block(cut, clip(0.18 + (c.ctrl1 * 0.2) + (w * 0.3), 0, 0.85), 0);
    const double depth = lv * ll(w, 0, 1, 0.003, 0.0065);
    dl.block(0.016 + depth, 0.05);
    dr.block(0.016 - depth, 0.05);
    for (int i = 0; i < kB; ++i)
    {
      double s = (s1.next() * 0.5) + (sel2.mix(s2.next(), p2.next(), i) * 0.25)
                 + sel3.mix(p3a.next() * 0.25, p3b.next() * 0.15, i);
      s = filt.next(s) * sd.at(i);
      L[i] = ((s * 0.5) + (dl.next(s) * 0.5)) * 0.37;
      R[i] = ((s * 0.5) + (dr.next(s) * 0.5)) * 0.37;
    }
    return alive();
  }
};

struct PiSh4d : PiBase
{
  Saw s[7], sub[7];
  Sel2 sel;
  BMoog filt;
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.006, 0.18);
    const double t = tilt(0.8);
    const double det = ll(lag(c.mod, 0.08), 0, 1, 0.001, 0.008) + (ll(v, 0, 1, 0.0005, 0.006) * t) + (w * 0.011);
    for (int k = 0; k < 7; ++k)
    {
      s[k].block(f2 * (1 + (det * (k - 3))));
      if (k % 2) sub[k].block(f2 * 0.5 * (1 + (det * (k - 3))));
    }
    sel.block(w);
    filt.block(clip(piTone(v, f2, 2.5, 11) * lag(ll(c.amp, 0, 1, 1, 1.4), 0.08) * ll(w, 0, 1, 1, 0.55), 100, 16000),
               clip(0.14 + (w * 0.4), 0, 0.8), 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      double m = 0.0;
      for (int k = 0; k < 7; ++k)
      {
        const double x = s[k].next();
        m += (k % 2) ? sel.mix(x, sub[k].next(), i) : x;
      }
      sig[i] = filt.next(m / 7.0) * sd.at(i);
    }
    panTanh(c, sig, 0.611, L, R);
    return alive();
  }
};

struct PiMini : PiBase
{
  LFNoise1K drift;
  Saw v1s, v2s;
  Pulse v1p;
  SyncSaw v2sync;
  Sel2 sel1, sel2;
  Sos2 rlpf;
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.004, 0.14);
    const double det = ll(lag(c.mod, 0.08), 0, 1, 0.998, 1.014);
    const double t = tilt(0.5);
    const double dr = drift.next(0.4, rng) * 0.002;
    const double cut =
        clip(((300 + (t * le(v, 0.01, 1, 400, 8000))) + (w * 1800)) * lag(ll(c.amp, 0, 1, 1, 1.45), 0.07), 60, 15000);
    v1s.block(f2 * (1 + dr));
    v1p.block(f2 * (1 + dr), 0.35);
    v2s.block(f2 * det);
    sel1.block(w);
    sel2.block(w);
    const double syncF = f2 * det * ll(w, 0, 1, 1, 3.3);
    rlpf.rlpf(cut, clip(0.32 - (v * 0.16 * ll(c.ctrl1, 0, 1, 0, 1)) - (w * 0.14), 0.06, 1));
    double sig[kB];
    for (int i = 0; i < kB; ++i)
    {
      const double a = sel1.mix(v1s.next(), v1p.next(), i);
      const double b = sel2.mix(v2s.next(), v2sync.next(f2, syncF), i);
      sig[i] = rlpf.nextRlpf((a + b) * 0.5) * sd.at(i);
    }
    panTanh(c, sig, 0.376, L, R);
    return alive();
  }
};

struct PiKlank : PiBase
{
  Trig1K trig1, trig2;
  WhiteNoise wn;
  Pluck<8192> pk, symp;
  Sel2 foldSel;
  RingzA ringz;
  Kr sympG, ringG;
  Sos2 lpf;
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.002, 0.12);
    const double t1 = trig1.next(c.gate ? 1.0 : 0.0, 0.002), t2 = trig2.next(c.gate ? 1.0 : 0.0, 0.002);
    pk.block(1 / clip(f2, 20, 20000), 0.05, ll(c.mod, 0, 1, 0.8, 10) * ll(w, 0, 1, 1, 1.8),
             clip(ll(v, 0, 1, 0.45, 0.02) + (w * 0.25), 0, 0.9));
    symp.block(1 / clip(f2 * 1.0045, 20, 20000), 0.05, ll(c.mod, 0, 1, 1.5, 12), 0.35);
    sympG.set(w * 0.6);
    foldSel.block(w * 0.6);
    ringz.block(clip(f2 * 2.01, 40, 18000), 0.3);
    ringG.set(ll(c.ctrl1, 0, 1, 0, 0.25));
    lpf.lpf(clip(piTone(v, f2, 3.5, 14) * lag(ll(c.amp, 0, 1, 1, 1.4), 0.1), 250, 17000));
    double h[kB], sig[kB];
    hammer.block(v, rng, h);
    for (int i = 0; i < kB; ++i)
    {
      const double ex = h[i] * 1.8;
      double s = pk.next(ex + (wn.next(rng) * 0.03), t1);
      s = s + (symp.next(ex * 0.5, t2) * sympG.at(i));
      s = foldSel.mix(s, fold2(s * 3, 0.5) * 1.4, i);
      s = s + (ringz.next(ex) * ringG.at(i));
      sig[i] = lpf.nextLpf(s) * sd.at(i);
    }
    panTanh(c, sig, 1.27, L, R);
    return alive();
  }
};

// ===========================================================================
// Mutable Instruments
// ===========================================================================

struct PiMiPlaits : PiBase
{
  MiPlaits pl;
  Trig1K trig;
  Sos2 lpL, lpR;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    pl.start();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.06, 0.003, 0.14);
    MiPlaits::In in;
    in.pitch = cpsmidi(f2);
    in.engine = 0;
    in.harm = clip(ll(v, 0, 1, 0.15, 0.9) + (w * 0.35), 0, 1);
    in.timbre = lag(c.mod, 0.05);
    in.morph = ll(w, 0, 1, 0.7, 0.05);
    in.trigger = trig.next(c.gate ? 1.0 : 0.0, 0.003);
    in.level = 0.7;
    in.levelPatched = false; // a constant: the LPG stays open at 0.7
    in.decay = clip(ll(c.ctrl1, 0, 1, 0.25, 0.85) + (w * 0.2), 0, 1);
    in.lpgColour = clip(ll(v, 0, 1, 0.1, 0.95) + (w * 0.3), 0, 1);
    const double cut = clip(piTone(v, f2, 3, 13) * lag(ll(c.amp, 0, 1, 1, 1.4), 0.1), 200, 17000);
    lpL.lpf(cut);
    lpR.lpf(cut);
    double o[kB], a[kB];
    pl.block(in, o, a);
    for (int i = 0; i < kB; ++i)
    {
      o[i] = lpL.nextLpf(o[i]) * sd.at(i);
      a[i] = lpR.nextLpf(a[i]) * sd.at(i);
    }
    balance(c, o, a, 0.508, L, R);
    return alive();
  }
};

struct PiMiBraids : PiBase
{
  MiBraids br;
  Trig1K trig;
  Kr inG;
  BMoog filt;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    br.start(1, braids);
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.06, 0.003, 0.14);
    const double t = tilt(0.55);
    MiBraids::In in;
    in.pitch = cpsmidi(f2);
    in.timbre = clip(ll(v, 0, 1, 0.15, 0.85) + (w * 0.4), 0, 1);
    in.color = foldr(lag(c.mod, 0.05) + (w * 0.35), 0, 1);
    in.model = 6;
    in.trig = trig.next(c.gate ? 1.0 : 0.0, 0.003);
    inG.set(ll(w, 0, 1, 1, 1.5));
    filt.block(clip(piTone(v, f2, 2, 10) * ll(t, 0, 1, 0.4, 1) * lag(ll(c.amp, 0, 1, 1, 1.4), 0.08) * ll(w, 0, 1, 1, 0.45),
                    80, 16000),
               clip(0.15 + (c.ctrl1 * 0.25) + (w * 0.4), 0, 0.85), 0);
    double sig[kB];
    br.block(in, sig);
    for (int i = 0; i < kB; ++i) sig[i] = filt.next(sig[i] * inG.at(i)) * sd.at(i);
    panTanh(c, sig, 0.393, L, R);
    return alive();
  }
};

struct PiMiRings : PiBase
{
  MiRings rings;
  Trig1K trig;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    rings.start();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.06, 0.002, 0.16);
    double h[kB];
    hammer.block(v, rng, h);
    for (double& x : h) x *= 1.5;
    MiRings::In in;
    in.pit = cpsmidi(f2);
    in.trig = trig.next(c.gate ? 1.0 : 0.0, 0.003);
    in.structure = clip(lag(c.mod, 0.05) + (w * 0.45), 0, 1);
    in.bright = clip(ll(v, 0, 1, 0.15, 0.9) + (w * 0.2), 0, 1);
    in.damp = ll(w, 0, 1, 0.92, 0.985);
    in.pos = (lag(c.ctrl1, 0.1) * (1 - w)) + (w * 0.5);
    in.model = 0;
    in.poly = 1;
    double o[kB], a[kB], sig[kB];
    rings.block(in, h, o, a);
    for (int i = 0; i < kB; ++i) sig[i] = (o[i] + a[i]) * sd.at(i); // sig.sum
    panTanh(c, sig, 0.948, L, R, false);
    return alive();
  }
};

struct PiMiElem : PiBase
{
  MiElements el;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    el.start();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.08, 0.002, 0.16);
    MiElements::In in;
    in.gate = c.gate ? 1.0 : 0.0;
    in.pit = cpsmidi(f2);
    in.strength = 1.0;
    in.contour = 0.3;
    in.bowLevel = 0;
    in.blowLevel = w * 0.55;
    in.strikeLevel = ll(w, 0, 1, 1.0, 0.7);
    in.flow = ll(w, 0, 1, 0.5, 0.3);
    in.mallet = ll(v, 0, 1, 0.05, 0.75);
    in.bowTimb = 0.5;
    in.blowTimb = ll(w, 0, 1, 0.5, 0.75);
    in.strikeTimb = ll(v, 0, 1, 0.1, 0.9);
    in.geom = clip(lag(c.ctrl1, 0.1) + (w * 0.35), 0, 1);
    in.bright = ll(v, 0, 1, 0.2, 0.85) * lag(ll(c.amp, 0, 1, 1, 1.15), 0.1);
    in.damp = ll(w, 0, 1, 0.9, 0.97);
    in.pos = lag(c.ctrl2, 0.1);
    in.space = ll(w, 0, 1, 0.25, 0.8);
    in.model = 2;
    double o[kB], a[kB];
    el.block(in, o, a);
    for (int i = 0; i < kB; ++i)
    {
      o[i] *= sd.at(i);
      a[i] *= sd.at(i);
    }
    balance(c, o, a, 0.985, L, R);
    return alive();
  }
};

struct PiMiOmi : PiBase
{
  MiOmi omi;
  Trig1K trig;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    omi.start();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.06, 0.002, 0.13);
    const double t = tilt(0.5);
    const double idx = (t * (1 - (w * 0.5)) * 0.6) + 0.4 + (w * 0.3);
    MiOmi::In in;
    in.gate = trig.next(c.gate ? 1.0 : 0.0, 0.004); // a short trigger, not the held gate
    in.pit = cpsmidi(f2);
    in.contour = 0.12;
    in.detune = lag(c.ctrl1, 0.1);
    in.level1 = 0.9;
    in.level2 = ll(w, 0, 1, 0.5, 0.8);
    in.ratio1 = 0.49;
    in.ratio2 = ll(lag(c.mod, 0.06), 0, 1, 0.51, 0.78);
    in.fm1 = clip(ll(v, 0, 1, 0.1, 0.9) * idx, 0, 1);
    in.fm2 = clip(ll(v, 0, 1, 0.05, 0.6) * idx, 0, 1);
    in.fb = ll(w, 0, 1, 0.1, 0.55);
    in.xfb = w * 0.35;
    in.filterMode = 0;
    in.cutoff = clip(ll(v, 0, 1, 0.3, 0.95) * lag(ll(c.amp, 0, 1, 1, 1.1), 0.1) * ll(w, 0, 1, 1, 0.75), 0, 1);
    in.reson = clip(ll(c.ctrl2, 0, 1, 0, 0.5) + (w * 0.3), 0, 0.85);
    in.strength = 0.75;
    in.env = 0.35;
    in.rotate = 0.1;
    in.space = 0.3;
    double o[kB], a[kB];
    omi.block(in, o, a);
    for (int i = 0; i < kB; ++i)
    {
      o[i] *= sd.at(i);
      a[i] *= sd.at(i);
    }
    balance(c, o, a, 1.501, L, R);
    return alive();
  }
};

struct PiMiTides : PiBase
{
  MiTides td;
  Sel2 sel;
  BMoog filt;
  void start(const Ctl& c, uint32_t seed) override
  {
    piStart(c, seed);
    td.start();
  }
  bool block(const Ctl& c, double* L, double* R) override
  {
    piHead(c, 0.06, 0.003, 0.14);
    const double t = tilt(0.5);
    MiTides::In in;
    in.freq = f2;
    in.shape = lag(c.mod, 0.05);
    in.slope = (lag(c.ctrl1, 0.1) * (1 - (w * 0.8))) + (w * 0.08);
    in.smooth = clip(0.5 + (ll(v, 0, 1, 0.02, 0.48) * ((((t * (1 - w)) * 0.7) + 0.3) + (w * 0.45))), 0, 1);
    in.shift = lag(c.ctrl2, 0.1);
    in.outputMode = 3;
    in.rampMode = 1;
    double o0[kB], o1[kB], o2[kB], o3[kB];
    double* outs[4] = {o0, o1, o2, o3};
    td.block(in, outs);
    sel.block(w * 0.5);
    filt.block(clip(piTone(v, f2, 2, 10) * lag(ll(c.amp, 0, 1, 1, 1.4), 0.08), 60, 16000), clip(0.14 + (w * 0.25), 0, 0.6), 0);
    double sig[kB];
    for (int i = 0; i < kB; ++i) sig[i] = filt.next(sel.mix(o0[i], o1[i], i)) * sd.at(i);
    panTanh(c, sig, 0.318, L, R);
    return alive();
  }
};

} // namespace

Synth* constructPi(int i, void* m)
{
  switch (i)
  {
    case 0: return make<PiSquare>(m);
    case 1: return make<PiString>(m);
    case 2: return make<PiBass>(m);
    case 3: return make<PiBrass>(m);
    case 4: return make<PiFm>(m);
    case 5: return make<PiGrain>(m);
    case 6: return make<PiGrand>(m);
    case 7: return make<PiKaivo>(m);
    case 8: return make<PiFbSine>(m);
    case 9: return make<PiOregon>(m);
    case 10: return make<PiBessel>(m);
    case 11: return make<PiHenon>(m);
    case 12: return make<PiJuno>(m);
    case 13: return make<PiSh4d>(m);
    case 14: return make<PiMini>(m);
    case 15: return make<PiKlank>(m);
    case 16: return make<PiMiPlaits>(m);
    case 17: return make<PiMiBraids>(m);
    case 18: return make<PiMiRings>(m);
    case 19: return make<PiMiElem>(m);
    case 20: return make<PiMiOmi>(m);
    default: return make<PiMiTides>(m);
  }
}

} // namespace evry
