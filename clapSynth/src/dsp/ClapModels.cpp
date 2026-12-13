#include "ClapModels.h"

#include "MiModels.h"

namespace clp
{

namespace
{

// one-shot envelope (Env.perc & co) with its spec
struct OneShot
{
  ScEnv e;
  EnvSpec s;
  void start(const EnvSpec& spec, double sr)
  {
    s = spec;
    e.start(s, sr);
  }
  double next() { return e.next(s, true); }
  double next(const VoiceCore& c) { return c.preroll ? e.value() : next(); }
  bool done() const { return e.done(); }
};

// Env([l0, l1, l2, l3], [t0, t1, t2], [c0, c1, c2])
EnvSpec env3(double l0, double l1, double l2, double l3, double t0, double t1, double t2, double c2)
{
  EnvSpec e;
  e.n = 3;
  e.lv[0] = l0; e.lv[1] = l1; e.lv[2] = l2; e.lv[3] = l3;
  e.t[0] = t0; e.t[1] = t1; e.t[2] = t2;
  e.c[2] = c2;
  return e;
}

// a decay from 1 to 0 with the SC curve -4, x = 0..1 (editor)
double fall(double x, double curve = -4.)
{
  if (x < 0. || x >= 1.) return 0.;
  return 1. - (1. - std::exp(curve * x)) / (1. - std::exp(curve));
}

// the engines lean on their tanh (x2.5 and more): the exact one, as in SC
double tanh1(double x) { return std::tanh(x); }

// ---------------------------------------------------------------------------
// ~clapBursts: up to 8 AD envelopes without attack (the hands) and the tail,
// which starts with the last hand
struct Bursts
{
  static constexpr int N = 8;
  OneShot hand[N], tailEnv;
  double gain[N]{}, e[N]{};
  double span = 0., tail = 0.;
  int count = 0;

  static int countOf(double bursts) { return std::clamp(int(std::lround(bursts)), 1, N); }
  // position of hand k in the train (0..1 of the span)
  static double place(int k, int cnt, double curve)
  {
    const double p = clampd(double(k) / double(std::max(cnt - 1, 1)), 0., 1.);
    return std::pow(p, std::exp2(clampd(curve, -1., 1.) * 2.));
  }

  void strike(VoiceCore& c, double bursts, double spread, double curve, double jitter, double burstDec, double decay)
  {
    count = countOf(bursts);
    const double sp = spread * c.time[0];
    span = sp * double(count - 1);
    for (int k = 0; k < count; ++k)
    {
      const double off = k > 0 ? 0.5 * c.rng.bi() * jitter * sp : 0.;
      const double t = clampd(place(k, count, curve) * span + off, 0., 1.);
      const double dec = std::max(burstDec * c.time[1] * linlin(c.rng.uni(), 0.7, 1.3), 0.00001);
      hand[k].start(env3(0., 0., 1., 0., t, 0., dec, -4.), c.r.sr);
      gain[k] = linlin(c.rng.uni(), 0.6, 1.);
      c.body.strike(t, gain[k], c.r, c.time[1]);
    }
    tailEnv.start(env3(0., 0., 1., 0., span, 0., std::max(decay * c.time[2], 0.001), -4.), c.r.sr);
  }
  // all the envelopes one sample further; returns the sum of the hands
  double next()
  {
    double s = 0.;
    for (int k = 0; k < count; ++k) s += e[k] = hand[k].next() * gain[k];
    tail = tailEnv.next();
    return s;
  }
  bool live(int k) const { return !hand[k].done(); }

  static double contour(double t, double bursts, double spread, double curve, double burstDec, double decay,
                        double tailLevel)
  {
    const int n = countOf(bursts);
    const double sp = spread * double(n - 1);
    double y = 0.;
    for (int k = 0; k < n; ++k) y = std::max(y, fall((t - place(k, n, curve) * sp) / std::max(burstDec, 0.0002)));
    return std::max(y, tailLevel * fall((t - sp) / std::max(decay, 0.001)));
  }
  static double length(double bursts, double spread, double burstDec, double decay)
  {
    return spread * double(countOf(bursts) - 1) + std::max(burstDec, decay);
  }
};

// what the burst engines share: slots 0 Decay, 1 Hands, 2 Spread, the VCA
template <int BurstDecUs, int TailPct, int LifeMs = 2000>
struct BurstEngine
{
  static constexpr double kBurstDec = double(BurstDecUs) * 1e-6;
  Bursts b;
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0., 1., p.s[0], -4.); }
  double life(const HitParams& p) const { return double(LifeMs) * 0.001 + p.s[0] + p.s[2] * 8.; }
  double contour(const HitParams& p, double t) const
  {
    return Bursts::contour(t, p.s[1], p.s[2], 0., kBurstDec, p.s[0], double(TailPct) * 0.01);
  }
  double contourLength(const HitParams& p) const { return Bursts::length(p.s[1], p.s[2], kBurstDec, p.s[0]); }
  void strikeBursts(VoiceCore& c, const HitParams& p)
  {
    b.strike(c, p.s[1], p.s[2], 0., 0.3, kBurstDec, p.s[0]);
  }
};

// --- 0: Burst Clap ---------------------------------------------------------------
// 0 Decay, 1 Hands, 2 Spread, 3 Curve, 4 Jitter, 5 Burst Decay, 6 Tone, 7 Color, 8 Width
struct BurstClap
{
  Bursts b;
  ScBpf bp[Bursts::N], tailBp;
  ScHpf hp;
  double rnd[Bursts::N]{}, gain = 1.;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0., 1., p.s[0], -4.); }
  double life(const HitParams& p) const { return 2. + p.s[0] + p.s[2] * 8.; }
  double contour(const HitParams& p, double t) const
  {
    return Bursts::contour(t, p.s[1], p.s[2], p.s[3], p.s[5], p.s[0], 0.6);
  }
  double contourLength(const HitParams& p) const { return Bursts::length(p.s[1], p.s[2], p.s[5], p.s[0]); }
  void strike(VoiceCore& c, const HitParams& p)
  {
    b.strike(c, p.s[1], p.s[2], p.s[3], p.s[4], p.s[5], p.s[0]);
    for (auto& v : rnd) v = c.rng.bi();
    for (auto& f : bp) f.clear();
    tailBp.clear();
    hp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double center = linexp(p.s[6], 500., 7000.) * p.ratio, rq = linexp(p.s[8], 0.15, 1.5);
    for (int k = 0; k < b.count; ++k)
      if (b.live(k)) bp[k].set(clampd(center * std::exp2(rnd[k] * p.s[7] * 1.5) * c.cut[k], 100., 16000.), rq, c.r);
    tailBp.set(clampd(center * 0.85, 100., 16000.), rq * 1.3, c.r);
    hp.set(250., c.r);
    gain = 2.5 / std::sqrt(rq);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), n = c.white();
    b.next();
    double s = 0.;
    // the filters of the hands to come already run on the noise, like in SC
    for (int k = 0; k < b.count; ++k)
      if (b.live(k)) s += bp[k].process(n) * b.e[k];
    s += tailBp.process(n) * b.tail * 0.6;
    return tanh1((hp.process(s) * gain + c.body.next()) * env * p.amp * 2.5);
  }
};

// --- 1: Rimshot --------------------------------------------------------------------
// 0 Decay, 1 Tone, 2 Drive, 3 Bend, 4 Metal, 5 Body, 6 Snap, 7 Stick
struct Rimshot
{
  static constexpr bool kPreroll = true;
  static constexpr double kMetal[4] = {2.37, 3.41, 4.93, 6.17};
  static constexpr double kHead[2] = {1.0, 1.593};
  OneShot bendEnv, exEnv, hiEnv, loEnv, wireEnv, clickEnv;
  SinOsc hi, lo;
  ScHpf exHp, hp, clickHp;
  ScRingz crack, metal[4], head[2];
  ScBpf wireBp;
  LeakDc leak;
  double gain = 1., makeup = 1.;
  void prepare(const Rate& r) { leak.prepare(r); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0., 1., std::max(p.s[0], 0.00001), -6.); }
  double life(const HitParams& p) const { return 2. + p.s[0]; }
  double contour(const HitParams& p, double t) const { return fall(t / std::max(p.s[0] * 0.8, 0.0005), -6.); }
  double contourLength(const HitParams& p) const { return p.s[0] * 0.8; }
  void strike(VoiceCore& c, const HitParams& p)
  {
    const double d = p.s[0], width = linexp(p.s[7], 0.003, 0.00015), sr = c.r.sr;
    bendEnv.start(EnvSpec::perc(0., 0.015, 1., -8.), sr);
    exEnv.start(EnvSpec::perc(0., width, 1., -8.), sr);
    hiEnv.start(EnvSpec::perc(0., clampd(d * 0.5, 0.00001, 1.), 1., -7.), sr);
    loEnv.start(EnvSpec::perc(0., clampd(d * 0.8, 0.00001, 1.5), 1., -6.), sr);
    wireEnv.start(EnvSpec::perc(0., clampd(d * 1.2, 0.00001, 1.), 1., -5.), sr);
    clickEnv.start(EnvSpec::perc(0., width * 2., 1., -8.), sr);
    hi.reset();
    lo.reset();
    exHp.clear();
    hp.clear();
    clickHp.clear();
    crack.clear();
    for (auto& m : metal) m.clear();
    for (auto& h : head) h.clear();
    wireBp.clear();
    leak.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double d = p.s[0], f = p.hz;
    exHp.set(linexp(p.s[7], 1500., 9000.), c.r);
    crack.set(clampd(f * c.tune[2], 200., 16000.), clampd(d * 0.2, 0.00001, 0.5), c.r);
    for (int i = 0; i < 4; ++i)
      metal[i].set(clampd(f * kMetal[i] * c.tune[3 + i], 200., 18000.),
                   clampd(d * linexp(p.s[4], 0.3, 3.) / double(i + 1), 0.00001, 2.), c.r);
    for (int i = 0; i < 2; ++i)
      head[i].set(clampd(f * 0.17 * kHead[i] * c.tune[7], 50., 3000.), clampd(d * 1.5 / kHead[i], 0.00001, 2.), c.r);
    wireBp.set(clampd(f * 3. * c.cut[0], 2000., 9000.), 1.2, c.r);
    hp.set(linexp(p.s[1], 60., 1500.), c.r);
    clickHp.set(linexp(p.s[1], 2500., 9000.), c.r);
    gain = linexp(p.s[2], 1., 12.);
    makeup = 1. - 0.5 * (gain - 1.) / 11.;
  }
  static double osc(SinOsc& o, double hz, const VoiceCore& c) { return c.preroll ? o.value() : o.next(hz, c.r.inv); }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), be = bendEnv.next(c) * p.s[3];
    const double ex = c.impulse() + exHp.process(c.white()) * exEnv.next(c) * 0.8;
    const double hiF = clampd(p.hz * c.tune[0] * (1. + be * 0.6), 200., 16000.);
    const double loF = clampd(p.hz * c.tune[1] * 0.38 * (1. + be * 0.4), 80., 8000.);
    double s = osc(hi, hiF, c) * hiEnv.next(c) + osc(lo, loF, c) * loEnv.next(c) * 0.8;
    s += crack.process(ex) * 0.25;
    double m = 0.;
    for (auto& z : metal) m += z.process(ex);
    s += m * p.s[4] * 0.06;
    s += (head[0].process(ex) + head[1].process(ex)) * p.s[5] * 0.12;
    s += wireBp.process(c.white()) * wireEnv.next(c) * p.s[6] * 0.7;
    s = hp.process(tanh1(s * gain) * makeup);
    const double click = clickHp.process(c.white()) * clickEnv.next(c) * p.s[7] * 0.5;
    if (c.preroll) leak.preroll(s + click);
    return c.preroll ? 0. : tanh1(leak.process(s + click) * env * p.amp * 1.2);
  }
};

// --- 2: Henon ------------------------------------------------------------------------
// 0 Decay, 1 A, 2 B, 3 Tone
struct HenonPerc
{
  static constexpr double kRatios[5] = {1.0, 1.483, 2.0, 2.756, 3.173};
  ScHenon src;
  ScRingz rz[5];
  ScHpf hp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.001, 1., p.s[0], -8.); }
  double life(const HitParams& p) const { return 2. + p.s[0]; }
  void strike(VoiceCore&, const HitParams&)
  {
    src.reset();
    for (auto& z : rz) z.clear();
    hp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    for (int i = 0; i < 5; ++i)
      rz[i].set(clampd(p.hz * kRatios[i] * c.tune[i], 200., 18000.), p.s[0] * linlin(p.s[3], 0.1, 0.6), c.r);
    hp.set(p.hz * 0.8, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    // a and b in 32-bit float, as scsynth sends them: the orbit is chaotic, at
    // the same settings it has to be the same one
    const double x = src.next(double(float(linlin(p.s[1], 1.2, 1.55))), double(float(linlin(p.s[2], 0.2, 0.4))), c.r);
    double s = 0.;
    for (auto& z : rz) s += z.process(x);
    return hp.process(s * 0.2) * env * p.amp * 4.;
  }
};

// --- 3: Logistic ---------------------------------------------------------------------
// 0 Decay, 1 Chaos, 2 FM Depth, 3 Pitch Amount, 4 Pitch Decay, 5 Tone, 6 Drive
struct LogisticPerc
{
  ScLogistic lg;
  SinOsc osc;
  OneShot pitchEnv;
  ScHpf hp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.001, 1., p.s[0], -6.); }
  double life(const HitParams& p) const { return 2. + p.s[0]; }
  void strike(VoiceCore& c, const HitParams& p)
  {
    lg.reset(linlin(p.s[1], 3.5, 4.), 0.5);
    osc.reset();
    pitchEnv.start(EnvSpec::perc(0., p.s[4], 1., -8.), c.r.sr);
    hp.clear();
  }
  void block(VoiceCore& c, const HitParams& p) { hp.set(clampd(p.hz * linlin(p.s[5], 0.3, 2.), 50., 8000.), c.r); }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), f = p.hz * c.tune[0];
    const double chaos = (lg.next(linlin(p.s[1], 3.5, 4.), f * 2., c.r) - 0.5) * 2.;
    const double fm = f * (1. + pitchEnv.next() * p.s[3]) + chaos * f * p.s[2];
    const double s = hp.process(osc.next(clampd(fm, 20., 20000.), c.r.inv));
    return tanh1(s * p.s[6]) * env * p.amp;
  }
};

// --- 4: Plaits Modal -------------------------------------------------------------------
// 0 Harmonics, 1 Timbre, 2 Morph, 3 Decay
struct PlaitsModalModel
{
  PlaitsModal mi;
  Resampler48 rs;
  static double rel(const HitParams& p) { return linlin(p.s[3], 0.15, 3.); }
  void prepare(const Rate& r) { rs.prepare(r.sr); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.001, 1., rel(p), -6.); }
  double life(const HitParams& p) const { return 2. + rel(p); }
  void set(VoiceCore& c, const HitParams& p)
  {
    mi.set(p.midi + 12. * std::log2(c.tune[0]), p.s[0], p.s[1], p.s[2], clampd(p.amp, 0., 1.));
  }
  void strike(VoiceCore& c, const HitParams& p)
  {
    mi.strike();
    rs.reset();
    set(c, p);
  }
  void block(VoiceCore& c, const HitParams& p) { set(c, p); }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    return rs.next([this] { return mi.next48(); }) * env * p.amp;
  }
};

// XFade2.ar(dry, wet, mix * 2 - 1)
struct Mix2
{
  double dry = 1., wet = 0.;
  void set(double mix)
  {
    const double a = clampd(mix, 0., 1.) * 0.5 * kPi;
    dry = std::cos(a);
    wet = std::sin(a);
  }
};

// --- 5: Delay Clap -----------------------------------------------------------------------
// 0 Decay, 1 Hands, 2 Spread, 3 Time, 4 Rate, 5 Depth, 6 Shape, 7 Feedback, 8 Tone, 9 Mix
struct DelayClap : BurstEngine<7000, 50, 2500>
{
  static constexpr double kRatios[4] = {1.0, 1.37, 1.83, 2.41};
  ScBpf bp;
  ScHpf hp;
  ScDelay comb[4];
  ClapLfo lfo[4];
  LeakDc leak;
  Mix2 mix;
  double fbk = 0.;
  void allocate(double maxRate)
  {
    for (auto& d : comb) d.allocate(0.09, maxRate);
  }
  void prepare(const Rate& r)
  {
    for (auto& d : comb) d.prepare(r);
    leak.prepare(r);
  }
  void strike(VoiceCore& c, const HitParams& p)
  {
    strikeBursts(c, p);
    bp.clear();
    hp.clear();
    leak.clear();
    for (int k = 0; k < 4; ++k)
    {
      comb[k].clear();
      lfo[k].reset(double(k) * 0.25);
    }
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    bp.set(linexp(p.s[8], 500., 7000.) * p.ratio * c.cut[0], 0.9, c.r);
    hp.set(250., c.r);
    for (auto& l : lfo) l.setShape(p.s[6]);
    fbk = kLog001 / linexp(p.s[7], 0.005, 1.5);
    mix.set(p.s[9]);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), hands = b.next();
    const double in = hp.process(bp.process(c.white()) * (hands + b.tail * 0.5)) * 3.;
    double wet = 0.;
    for (int k = 0; k < 4; ++k)
    {
      const double m = lfo[k].next(p.s[4] * c.time[3] * (1. + double(k) * 0.13), c.r, c.rng);
      const double dt = clampd(p.s[3] * kRatios[k] * c.tune[k] * (1. + m * p.s[5] * 0.9), 0.00005, 0.09);
      wet += comb[k].comb(in, dt, std::exp(fbk * dt));
    }
    const double s = in * mix.dry + leak.process(wet * 0.3) * mix.wet;
    return tanh1((s + c.body.next()) * env * p.amp * 2.5);
  }
};

// --- 6: LFO Clap -------------------------------------------------------------------------
// 0 Decay, 1 Rate, 2 Ratio, 3 Length, 4 Skew, 5 Sharp, 6 Tone, 7 Swirl, 8 Res
struct LfoClap
{
  OneShot glide, win, tailEnv;
  ScGlide<ScBpf> bp;
  ScBpf tailBp;
  ScHpf hp;
  double phase = 0., center = 1000., rq = 1., gain = 1., expo = 1., logRatio = 0.;
  double peaks = 0.; // bursts that reached their top
  void prepare(const Rate& r) { bp.prepare(r); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0., 1., p.s[0], -4.); }
  double life(const HitParams& p) const { return 2. + p.s[0] + p.s[3]; }
  static double shape(double frac, double skew, double expo)
  {
    const double a = std::min(frac / std::max(skew, 0.0001), (1. - frac) / std::max(1. - skew, 0.0001));
    return std::pow(clampd(a, 0., 1.), expo);
  }
  double contour(const HitParams& p, double t) const
  {
    const double len = p.s[3], tail = 0.6 * fall((t - len) / p.s[0]);
    if (t >= len) return tail;
    // the phase is the integral of rate * ratio^(t / len)
    const double lr = std::log(p.s[2]);
    const double ph = p.s[1] * (std::abs(lr) < 1e-6 ? t : len / lr * (std::exp(lr * t / len) - 1.));
    return shape(ph - std::floor(ph), p.s[4], linexp(p.s[5], 0.5, 8.));
  }
  double contourLength(const HitParams& p) const { return p.s[3] + p.s[0]; }
  void strike(VoiceCore& c, const HitParams& p)
  {
    const double len = p.s[3];
    EnvSpec g;
    g.n = 1;
    g.lv[0] = 0.; g.lv[1] = 1.;
    g.t[0] = std::max(len, 0.001);
    glide.start(g, c.r.sr);
    EnvSpec w;
    w.n = 2;
    w.lv[0] = w.lv[1] = 1.; w.lv[2] = 0.;
    w.t[0] = len; w.t[1] = 0.002;
    win.start(w, c.r.sr);
    tailEnv.start(env3(0., 0., 1., 0., len, 0., std::max(p.s[0] * c.time[2], 0.001), -4.), c.r.sr);
    phase = peaks = 0.;
    bp.clear();
    tailBp.clear();
    hp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    center = linexp(p.s[6], 500., 6000.) * p.ratio * c.cut[0];
    rq = linexp(p.s[8], 1.2, 0.08);
    gain = 2.5 / std::sqrt(rq);
    expo = linexp(p.s[5], 0.5, 8.);
    logRatio = std::log(p.s[2]);
    tailBp.set(center, rq, c.r);
    hp.set(250., c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), n = c.white();
    const double w = win.next(), g = glide.next();
    double s = 0.;
    if (!win.done())
    {
      const double hz = p.s[1] * c.time[0] * std::exp(logRatio * g);
      phase += hz * c.r.inv;
      // the sines are struck at the top of every burst of the LFO
      if (const double top = std::floor(phase - p.s[4]) + 1.; top > peaks)
      {
        peaks = top;
        if (g < 1.) c.body.strike(0., 1., c.r, c.time[1], 4. / hz);
      }
      const double ad = shape(phase - std::floor(phase), p.s[4], expo);
      s = bp.process(n, [&](ScBpf& f) {
        f.set(clampd(center * std::exp2(ad * p.s[7] * 2. - p.s[7]), 100., 16000.), rq, c.r);
      }) * ad * w;
    }
    s += tailBp.process(n) * tailEnv.next() * 0.6;
    return tanh1((hp.process(s) * gain + c.body.next()) * env * p.amp * 2.5);
  }
};

// --- 7: Ring Clap -------------------------------------------------------------------------
// 0 Decay, 1 Hands, 2 Spread, 3 Ring, 4 Band, 5 Scatter, 6 Shape, 7 Drop
struct RingClap : BurstEngine<7000, 70>
{
  // SelectX of SinOsc, LFTri, LFPulse
  struct Osc
  {
    double phase = 0.;
    Pulse sq;
    void reset()
    {
      phase = 0.;
      sq.reset();
    }
    double next(double hz, int s, double g0, double g1, double inv)
    {
      const double q = s == 1 ? sq.next(hz, 0.5, inv) * 2. - 1. : 0.;
      const double y = s == 0 ? g0 * SineTable::get().at(phase) + g1 * triAt(phase) : g0 * triAt(phase) + g1 * q;
      phase += hz * inv;
      phase -= std::floor(phase);
      return y;
    }
  };
  Osc osc[Bursts::N], tailOsc;
  OneShot dropEnv;
  ScLpf lp[2];
  ScHpf nhp, hp;
  double rnd[Bursts::N]{}, f[Bursts::N]{}, bandGain = 1., g0 = 1., g1 = 0.;
  int shape0 = 0;
  void prepare(const Rate&) {}
  void strike(VoiceCore& c, const HitParams& p)
  {
    strikeBursts(c, p);
    for (auto& v : rnd) v = c.rng.bi();
    for (auto& o : osc) o.reset();
    tailOsc.reset();
    EnvSpec d;
    d.n = 2;
    d.lv[0] = d.lv[1] = 0.; d.lv[2] = 1.;
    d.t[0] = b.span; d.t[1] = std::max(p.s[0], 0.001);
    d.c[1] = -2.;
    dropEnv.start(d, c.r.sr);
    for (auto& l : lp) l.clear();
    nhp.clear();
    hp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double fb = linexp(p.s[4], 60., 3000.);
    for (auto& l : lp) l.set(fb, c.r);
    bandGain = linexp(p.s[4], 12., 2.);
    nhp.set(1500., c.r);
    hp.set(120., c.r);
    for (int k = 0; k < b.count; ++k) f[k] = clampd(p.hz * c.tune[k] * std::exp2(rnd[k] * p.s[5]), 20., 12000.);
    const double w = clampd(p.s[6], 0., 1.) * 2.;
    shape0 = w >= 1. ? 1 : 0;
    const double a = (w - double(shape0)) * 0.5 * kPi;
    g0 = std::cos(a);
    g1 = std::sin(a);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), n = c.white(), ring = p.s[3];
    const double low = lp[1].process(lp[0].process(n)) * bandGain * ring;
    const double raw = nhp.process(n) * 0.4 * (1. - ring);
    b.next();
    double s = 0.;
    for (int k = 0; k < b.count; ++k)
      if (b.live(k)) s += (raw + low * osc[k].next(f[k], shape0, g0, g1, c.r.inv)) * b.e[k];
    const double tf = clampd(p.hz * c.tune[0] * std::exp2(dropEnv.next() * p.s[7] * -2.), 20., 12000.);
    s += (raw + low * tailOsc.next(tf, shape0, g0, g1, c.r.inv)) * b.tail * 0.7;
    return tanh1((hp.process(s) * 2.5 + c.body.next()) * env * p.amp * 2.5);
  }
};

// --- 8: Grain Clap ------------------------------------------------------------------------
// 0 Decay, 1 Hands, 2 Spread, 3 Density, 4 Grain, 5 Pitch, 6 Range, 7 Air
struct GrainClap : BurstEngine<8000, 60>
{
  ScGlide<ScRingz> rz[3];
  double f[3]{}, lo = 1000., hi = 4000., gain = 1.;
  ScBpf airBp;
  ScHpf hp;
  void prepare(const Rate& r)
  {
    for (auto& z : rz) z.prepare(r);
  }
  static double expRand(double a, double z, Rng& rng) { return a * std::pow(z / a, rng.uni()); }
  void range(const HitParams& p)
  {
    const double pitch = p.s[5] * p.ratio;
    lo = pitch * std::exp2(p.s[6] * -1.5);
    hi = pitch * std::exp2(p.s[6] * 1.5);
  }
  void strike(VoiceCore& c, const HitParams& p)
  {
    strikeBursts(c, p);
    range(p);
    for (int i = 0; i < 3; ++i)
    {
      rz[i].clear();
      f[i] = expRand(lo, hi, c.rng);
    }
    airBp.clear();
    hp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    range(p);
    gain = 1.5 / std::sqrt(std::max(p.s[3] * p.s[4], 0.05));
    airBp.set(clampd(p.s[5] * p.ratio * 1.5 * c.cut[0], 200., 14000.), 1., c.r);
    hp.set(200., c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), hands = b.next(), ex = hands + b.tail * 0.6;
    const double th = p.s[3] / 3. * c.r.inv;
    double g = 0.;
    for (int i = 0; i < 3; ++i)
    {
      // Dust: an impulse of random height, which also draws the next pitch
      const double z = c.rng.uni();
      double t = 0.;
      if (z < th)
      {
        t = z / th * c.r.ref;
        f[i] = expRand(lo, hi, c.rng);
      }
      g += rz[i].process(t * ex, [&](ScRingz& q) { q.set(clampd(f[i] * c.tune[i], 60., 16000.), p.s[4], c.r); });
    }
    const double air = airBp.process(c.white()) * ex * p.s[7] * 2.;
    return tanh1((hp.process(g * gain + air) + c.body.next()) * env * p.amp * 2.5);
  }
};

// --- 9: Spring Clap -----------------------------------------------------------------------
// 0 Decay, 1 Hands, 2 Spread, 3 Dispersion, 4 Ring, 5 Wobble, 6 Rate, 7 Shape, 8 Tone, 9 Mix
struct SpringClap : BurstEngine<6000, 50, 2500>
{
  static constexpr int N = 12;
  static constexpr double kRatios[N] = {1.0, 0.87, 0.76, 0.66, 0.58, 0.5, 0.44, 0.38, 0.33, 0.29, 0.25, 0.22};
  ScBpf bp;
  ScHpf hp;
  ScDelay ap[N];
  ClapLfo lfo;
  LeakDc leak;
  Mix2 mix;
  double life(const HitParams& p) const { return 2.5 + p.s[0] + p.s[4] + p.s[2] * 8.; }
  void allocate(double maxRate)
  {
    // 10 ms x (1 + 0.8 x 1.41), the furthest the LFO can push them
    for (int i = 0; i < N; ++i) ap[i].allocate(0.0214 * kRatios[i] * 1.05, maxRate);
  }
  void prepare(const Rate& r)
  {
    for (auto& d : ap) d.prepare(r);
    leak.prepare(r);
  }
  void strike(VoiceCore& c, const HitParams& p)
  {
    strikeBursts(c, p);
    bp.clear();
    hp.clear();
    leak.clear();
    for (auto& d : ap) d.clear();
    lfo.reset(0.);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    bp.set(linexp(p.s[8], 500., 7000.) * p.ratio * c.cut[0], 1., c.r);
    hp.set(250., c.r);
    lfo.setShape(p.s[7]);
    mix.set(p.s[9]);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), hands = b.next();
    const double in = hp.process(bp.process(c.white()) * (hands + b.tail * 0.5)) * 3.;
    const double m = p.s[3] * (1. + lfo.next(p.s[6] * c.time[3], c.r, c.rng) * p.s[5] * 0.8);
    const double k = kLog001 / p.s[4];
    double wet = in;
    for (int i = 0; i < N; ++i)
    {
      const double dt = clampd(m * kRatios[i] * c.tune[i & 7], 0.00002, 0.05);
      wet = ap[i].allpass(wet, dt, std::exp(k * dt));
    }
    const double s = in * mix.dry + leak.process(wet) * mix.wet;
    return tanh1((s + c.body.next()) * env * p.amp * 2.5);
  }
};

// --- 10: Braids Bell ----------------------------------------------------------------------
// 0 Decay (timbre), 1 Inharmonicity (color), 2 Release, 3 Decimation, 4 Bits, 5 Waveshaper
struct BraidsBellModel
{
  BraidsBell mi;
  Resampler48 rs;
  void prepare(const Rate& r) { rs.prepare(r.sr); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0., 1., p.s[2], -6.); }
  double life(const HitParams& p) const { return 8. + p.s[2]; }
  void set(VoiceCore& c, const HitParams& p)
  {
    mi.set(p.midi + 12. * std::log2(c.tune[0]), p.s[0], p.s[1], int(std::lround(p.s[3])), int(std::lround(p.s[4])),
           p.s[5]);
  }
  void strike(VoiceCore& c, const HitParams& p)
  {
    mi.strike();
    rs.reset();
    set(c, p);
  }
  void block(VoiceCore& c, const HitParams& p) { set(c, p); }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    return rs.next([this] { return mi.next48(); }) * env * p.amp * 1.5;
  }
};

// --- 11: Modo Rim -------------------------------------------------------------------------
// 0 Decay, 1 Cross, 2 Rim, 3 Body, 4 Wires, 5 Stick
struct ModoRim
{
  static constexpr bool kPreroll = true;
  static constexpr double kHoop[3] = {1.0, 2.76, 4.72};
  static constexpr double kHead[3] = {1.0, 1.593, 2.295};
  OneShot exEnv, wireEnv;
  ScHpf exHp, wireHp;
  ScLpf wireLp;
  ScRingz hoop[3], head[3], wood;
  double woodGain = 1.;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0., 1., p.s[0], -5.); }
  double life(const HitParams& p) const { return 4. + p.s[0]; }
  double contour(const HitParams& p, double t) const { return fall(t / std::max(p.s[0], 0.0005), -6.); }
  double contourLength(const HitParams& p) const { return p.s[0]; }
  void strike(VoiceCore& c, const HitParams& p)
  {
    exEnv.start(EnvSpec::perc(0., linexp(p.s[5], 0.004, 0.0002), 1., -8.), c.r.sr);
    wireEnv.start(EnvSpec::perc(0., clampd(p.s[0] * 0.6, 0.002, 0.5), 1., -6.), c.r.sr);
    exHp.clear();
    wireHp.clear();
    wireLp.clear();
    for (auto& z : hoop) z.clear();
    for (auto& z : head) z.clear();
    wood.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double d = p.s[0], hf = linexp(p.s[2], 800., 3000.);
    exHp.set(linexp(p.s[5], 1200., 9000.), c.r);
    for (int i = 0; i < 3; ++i)
    {
      hoop[i].set(clampd(hf * kHoop[i] * c.tune[i], 200., 18000.), clampd(d * 0.5 / kHoop[i], 0.002, 1.), c.r);
      head[i].set(clampd(p.hz * kHead[i] * c.tune[3 + i], 40., 16000.),
                  clampd(d * linlin(p.s[1], 0.25, 1.1) / kHead[i], 0.003, 1.5), c.r);
    }
    wireHp.set(clampd(p.hz * 4., 300., 9000.), c.r);
    wireLp.set(8500., c.r);
    wood.set(linexp(p.s[2], 380., 1200.) * c.tune[6], 0.012, c.r);
    woodGain = linlin(1. - p.s[1], 0.3, 1.) * 0.25;
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), e = exEnv.next(c);
    const double ex = c.impulse() + e + exHp.process(c.white()) * e * 0.6;
    double h = 0., m = 0.;
    for (auto& z : hoop) h += z.process(ex);
    for (auto& z : head) m += z.process(ex);
    const double wires = wireLp.process(wireHp.process(c.white())) * wireEnv.next(c) * p.s[4] * p.s[1] * 0.5;
    const double s = h * 0.12 + m * p.s[3] * 0.16 + wood.process(ex) * woodGain + wires;
    return tanh1(s * env * 3.5 * p.amp * 1.2);
  }
};

// --- 12: Vox Clap -------------------------------------------------------------------------
// 0 Decay, 1 Hands, 2 Spread, 3 Vowel, 4 Move, 5 Size, 6 Res, 7 Wobble, 8 Rate
struct VoxClap : BurstEngine<8000, 70>
{
  static constexpr double kFormants[3][5] = {
    {800, 350, 270, 450, 325}, {1150, 2000, 2140, 800, 700}, {2900, 2800, 2950, 2830, 2530}};
  static constexpr double kAmps[3] = {1.0, 0.7, 0.45};
  ScBpf bp[Bursts::N][3];
  ScGlide<ScBpf> tailBp[3];
  ScHpf hp;
  ClapLfo lfo;
  double size = 1., rq = 1., gain = 1.;
  // formant j at the vowel v (0..1 = A E I O U)
  double formant(int j, double v) const
  {
    const double x = clampd(v, 0., 1.) * 4.;
    const int i = std::min(int(x), 3);
    return clampd((kFormants[j][i] + (x - double(i)) * (kFormants[j][i + 1] - kFormants[j][i])) * size, 80., 16000.);
  }
  static double fold01(double x)
  {
    x = std::fmod(std::abs(x), 2.);
    return x > 1. ? 2. - x : x;
  }
  void prepare(const Rate& r)
  {
    for (auto& f : tailBp) f.prepare(r);
  }
  void strike(VoiceCore& c, const HitParams& p)
  {
    strikeBursts(c, p);
    for (auto& h : bp)
      for (auto& f : h) f.clear();
    for (auto& f : tailBp) f.clear();
    hp.clear();
    lfo.reset(0.);
    lfo.setShape(0.);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    size = std::exp2(clampd(p.s[5], -1., 1.)) * p.ratio;
    rq = linexp(p.s[6], 0.6, 0.06);
    gain = 1.8 / std::sqrt(rq);
    for (int k = 0; k < b.count; ++k)
      if (b.live(k))
        for (int j = 0; j < 3; ++j)
          bp[k][j].set(formant(j, p.s[3] + p.s[4] * double(k) / 7.) * c.cut[k], rq, c.r);
    hp.set(150., c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), n = c.white();
    b.next();
    double s = 0.;
    for (int k = 0; k < b.count; ++k)
      if (b.live(k))
      {
        double v = 0.;
        for (int j = 0; j < 3; ++j) v += bp[k][j].process(n) * kAmps[j];
        s += v * b.e[k];
      }
    const double vowel = p.s[3] + p.s[4] + lfo.next(p.s[8] * c.time[3], c.r, c.rng) * p.s[7] * 0.3;
    double t = 0.;
    for (int j = 0; j < 3; ++j)
      t += tailBp[j].process(n, [&](ScBpf& f) { f.set(formant(j, fold01(vowel)) * c.cut[j], rq, c.r); }) * kAmps[j];
    s += t * b.tail * 0.7;
    return tanh1((hp.process(s) * gain + c.body.next()) * env * p.amp * 2.5);
  }
};

// --- 13: Crush Clap -----------------------------------------------------------------------
// 0 Decay, 1 Hands, 2 Spread, 3 Sample Rate, 4 Bits, 5 Depth, 6 Rate, 7 Shape, 8 Tone
struct CrushClap : BurstEngine<7000, 60>
{
  ScBpf bp;
  ClapLfo lfo;
  LeakDc leak;
  double clock = 1., held = 0., steps = 64.;
  void prepare(const Rate& r) { leak.prepare(r); }
  void strike(VoiceCore& c, const HitParams& p)
  {
    strikeBursts(c, p);
    bp.clear();
    leak.clear();
    lfo.reset(0.);
    clock = 1.; // Impulse.ar fires at once
    held = 0.;
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    bp.set(linexp(p.s[8], 500., 7000.) * p.ratio * c.cut[0], 0.9, c.r);
    lfo.setShape(p.s[7]);
    steps = std::exp2(clampd(p.s[4], 1., 16.));
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p), hands = b.next();
    // the sines of the hands are resampled and quantised with the noise
    const double x = bp.process(c.white()) * (hands + b.tail * 0.6) * 3. + c.body.next();
    const double m = lfo.next(p.s[6] * c.time[3], c.r, c.rng);
    // the MDM1 clips the rate at half of 48 kHz
    const double sr = clampd(p.s[3] * std::exp2(m * p.s[5] * 3.), 100., 24000.);
    if (clock >= 1.)
    {
      clock -= 1.;
      held = std::floor(x * steps + 0.5) / steps;
    }
    clock += sr * c.r.inv;
    return tanh1(leak.process(held) * env * p.amp * 2.5);
  }
};

// ---------------------------------------------------------------------------
// The wrapper: VCA envelope from the engine settings, render loop

template <class T>
class Model final : public ModelBase
{
public:
  void allocate(double maxRate) override
  {
    if constexpr (requires { m.allocate(maxRate); }) m.allocate(maxRate);
  }
  void prepare(const Rate& r) override { m.prepare(r); }
  void strike(VoiceCore& c, const HitParams& p) override
  {
    c.gateSpec = m.env(p);
    c.gate.start(c.gateSpec, p.touchTime, c.r.sr);
    c.impulseLeft = std::max(1, int(std::lround(2. * c.r.ref)));
    c.body.reset(p.body);
    m.strike(c, p);
    fresh = true;
  }
  void render(VoiceCore& c, const HitParams& p, double* out, int n) override
  {
    c.gateSpec = m.env(p); // live settings, read by the envelope at each segment
    c.body.block(p.body, c.tune, c.r);
    m.block(c, p);
    if constexpr (requires { T::kPreroll; })
      if (fresh)
      {
        c.preroll = true;
        for (int i = std::max(1, int(std::lround(c.r.ref))); i > 0; --i) m.tick(c, p);
        c.preroll = false;
      }
    fresh = false;
    for (int i = 0; i < n; ++i) out[i] = m.tick(c, p);
  }
  double life(const HitParams& p) const override { return m.life(p); }
  EnvSpec envelope(const HitParams& p) const override { return m.env(p); }
  double contour(const HitParams& p, double t) const override
  {
    if constexpr (requires { m.contour(p, t); }) return m.contour(p, t);
    else return 1.;
  }
  double contourLength(const HitParams& p) const override
  {
    if constexpr (requires { m.contourLength(p); }) return m.contourLength(p);
    else return 0.;
  }

private:
  T m;
  bool fresh = false; // just struck: pre-roll to do
};

} // namespace

std::unique_ptr<ModelBase> makeModel(int e)
{
  switch (e)
  {
    case kBurst: return std::make_unique<Model<BurstClap>>();
    case kRimshot: return std::make_unique<Model<Rimshot>>();
    case kHenon: return std::make_unique<Model<HenonPerc>>();
    case kLogistic: return std::make_unique<Model<LogisticPerc>>();
    case kPlaitsModal: return std::make_unique<Model<PlaitsModalModel>>();
    case kDelay: return std::make_unique<Model<DelayClap>>();
    case kLfo: return std::make_unique<Model<LfoClap>>();
    case kRing: return std::make_unique<Model<RingClap>>();
    case kGrain: return std::make_unique<Model<GrainClap>>();
    case kSpring: return std::make_unique<Model<SpringClap>>();
    case kBraidsBell: return std::make_unique<Model<BraidsBellModel>>();
    case kModoRim: return std::make_unique<Model<ModoRim>>();
    case kVox: return std::make_unique<Model<VoxClap>>();
    default: return std::make_unique<Model<CrushClap>>();
  }
}

} // namespace clp
