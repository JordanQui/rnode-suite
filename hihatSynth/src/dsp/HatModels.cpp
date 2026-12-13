#include "HatModels.h"

#include <vector>

#include "MiModels.h"

namespace hht
{

// ===========================================================================
// Hat filter
// ===========================================================================

void HatFilter::strike(const HitParams& p, const Rate& r)
{
  spec = EnvSpec::perc(0., std::max(p.s[kSlotFdec], 0.00001), 1., -4.);
  env.start(spec, r.sr);
  hp.clear();
  lp.clear();
  scHp.clear();
  scLp.clear();
  scHp.lf = scLp.lf = -1.;
  lastH = lastL = lastRq = -1.0;
  // the MDM1 clips the cutoffs at 0.45 x 48 kHz: same at any engine rate
  maxF = std::min(r.nyq, 21600.0);
}

double HatFilter::process(double x, const HitParams& p, const Rate& r)
{
  spec.t[1] = std::max(p.s[kSlotFdec], 0.00001);
  const double e = env.next(spec, true);
  const double amt = p.s[kSlotFenv];
  const double shift = (amt != 0. && e > 1e-6) ? std::exp2(e * clampd(amt, -1., 1.) * 6.) : 1.;
  const double fh = std::clamp(p.s[kSlotHpf] * shift, 20.0, maxF);
  const double fl = std::clamp(p.s[kSlotLpf] * shift, 20.0, maxF);
  const double rq = std::clamp(1.0 / (1.0 + clampd(p.s[kSlotRes], 0., 1.) * 20.0), 0.01, 1.0);
  liveH = fh;
  liveL = fl;
  if (sc)
  {
    scHp.set(fh, rq, r);
    scLp.set(fl, rq, r);
    return scLp.process(scHp.process(x));
  }
  if (fh != lastH || rq != lastRq) hp.set(fh, rq, r.sr);
  if (fl != lastL || rq != lastRq) lp.set(fl, rq, r.sr);
  lastH = fh;
  lastL = fl;
  lastRq = rq;
  double h, dummy;
  hp.tick(x, h);
  return lp.tick(h, dummy);
}

// ===========================================================================
// Engines
// ===========================================================================

namespace
{
const double k808[8] = {1.0, 1.304, 1.466, 1.787, 1.932, 2.536, 3.291, 4.117};
const double k707[6] = {1.0, 1.342, 1.532, 1.765, 2.012, 2.489};
const double k909[8] = {1.0, 1.347, 1.534, 1.856, 2.165, 2.674, 3.412, 4.283};
const double kSh4d[6] = {1.0, 1.25, 1.5, 1.875, 2.0, 2.5};

inline double clip2(double x, double a) { return clampd(x, -a, a); }

// a bank of LFPulse with the analog tolerances of the hit
template <int N>
struct PulseBank
{
  Pulse osc[N];
  void reset()
  {
    for (auto& o : osc) o.reset();
  }
  double sum(double f, const double* ratios, const VoiceCore& c, double glide = 1.)
  {
    double s = 0.;
    for (int i = 0; i < N; ++i) s += osc[i].next(f * ratios[i] * c.tol[i] * glide, c.duty[i], c.r.inv);
    return s;
  }
};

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
};

// per-mode strike variation (ANALOG): a cymbal never rings twice the same
template <int N>
void jitter(double (&j)[N], VoiceCore& c)
{
  for (auto& v : j) v = 1. + c.rng.bi() * 0.003 * c.analog;
}

// --- 0 / 6: MI HiHat, 808 HH -------------------------------------------------
// 6 squares at the 808 / Plaits ratios, noise, bandpass 150 Hz .. 8 kHz, highpass
template <int Curve>
struct SquareHat
{
  PulseBank<6> bank;
  ScBpf bp;
  ScHpf hp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[0], p.s[1], p.s[2], p.s[3], 1., double(Curve)); }
  double life(const HitParams& p) const { return 2. + p.s[0] + p.s[1] + p.s[3]; }
  void strike(VoiceCore&, const HitParams&)
  {
    bank.reset();
    bp.clear();
    hp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    bp.set(linexp(p.s[4], 150., 8000.), 0.7, c.r);
    hp.set(p.hz * 1.5, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    double s = bank.sum(p.hz, k808, c) * (1. / 6.) + c.white() * p.s[5];
    s = hp.process(bp.process(s));
    return c.hatFilter(s * env * p.amp * 6., p);
  }
};

// --- 1: Noise HH ----------------------------------------------------------------
struct NoiseHat
{
  ScHpf hp;
  ScLpf lp;
  Pulse body;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[0], p.s[1], p.s[2], p.s[3], 1., -8.); }
  double life(const HitParams& p) const { return 2. + p.s[0] + p.s[1] + p.s[3]; }
  void strike(VoiceCore&, const HitParams&)
  {
    hp.clear();
    lp.clear();
    body.reset();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double tone = p.s[4];
    hp.set(clampd(p.hz, 1000., 16000.) * (1. - tone * 0.7), c.r);
    lp.set(clampd(p.hz * (1. + tone * 2.), 2000., 20000.), c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double s = lp.process(hp.process(c.white()));
    const double b = body.next(p.hz * 0.5 * c.tol[0], c.duty[0], c.r.inv) * p.s[5] * 0.5;
    return c.hatFilter((s + b) * env * p.amp * 3., p);
  }
};

// A three-channel hat. Keep the sources running when muted so changing a
// mixer level never changes the random sequence of another channel.
struct DustHat
{
  PulseBank<6> metal;
  ScBpf metalBand, modBand;
  static constexpr int delaySize = 2048;
  std::array<double, delaySize> delay{};
  int write = 0, available = 0;
  double probability = 0., modGain = 1., delayCentre = 1., delayDepth = 0.;

  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(0.0004, p.s[7], 0., p.s[8], 1., -5.); }
  double life(const HitParams& p) const { return 1. + p.s[7] + p.s[8]; }

  void strike(VoiceCore&, const HitParams&)
  {
    metal.reset();
    metalBand.clear();
    modBand.clear();
    write = available = 0;
  }

  void block(VoiceCore& c, const HitParams& p)
  {
    metalBand.set(std::min(5.5*p.hz, c.r.nyq), 0.9, c.r);
    probability = std::min(p.s[3]*c.r.inv, 1.);
    modBand.set(std::min(p.s[5], c.r.nyq), linexp(p.s[6], 0.035, 1.8), c.r);
    // Keep the RMS modulation depth comparable while sweeping its bandwidth.
    modGain = std::sqrt(3./modBand.a0);
    delayCentre = std::min(0.00055*c.r.sr, (delaySize-2)*0.5);
    delayDepth = std::max(0., delayCentre-1.)*p.s[4];
  }

  double tick(VoiceCore& c, const HitParams& p)
  {
    const double metallic = metalBand.process(metal.sum(p.hz, k808, c))*0.85;
    const double draw = c.rng.uni();
    const double dust = draw < probability ? draw/probability*c.r.ref : 0.;
    const double white = c.white();
    const double mod = fastTanh(modBand.process(c.rng.bi())*modGain);
    const double lag = delayCentre + delayDepth*mod;
    const int whole = int(lag);
    const double frac = lag-whole;
    delay[size_t(write)] = white;
    const double a = whole <= available ? delay[size_t((write-whole) & (delaySize-1))] : 0.;
    const double b = whole < available ? delay[size_t((write-whole-1) & (delaySize-1))] : 0.;
    write = (write+1) & (delaySize-1);
    available = std::min(available+1, delaySize-1);
    const double wet = a + frac*(b-a);
    const double mix = 0.72*p.s[4];
    const double eroded = white + mix*(wet-white);
    const double signal = p.s[0]*metallic + p.s[1]*dust*2. + p.s[2]*eroded;
    return c.hatFilter(signal*c.vca(p)*p.amp*1.6, p);
  }
};

// --- 2: Plaits HH ------------------------------------------------------------------
struct PlaitsHatModel
{
  PlaitsHat mi;
  Resampler48 rs;
  void prepare(const Rate& r) { rs.prepare(r.sr); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[3], p.s[4], p.s[5], p.s[6], 1., -6.); }
  double life(const HitParams& p) const { return 2. + p.s[3] + p.s[4] + p.s[6]; }
  void strike(VoiceCore&, const HitParams& p)
  {
    mi.strike();
    rs.reset();
    mi.set(p.midi, p.s[0], p.s[1], p.s[2], clampd(p.amp, 0., 1.));
  }
  void block(VoiceCore&, const HitParams& p) { mi.set(p.midi, p.s[0], p.s[1], p.s[2], clampd(p.amp, 0., 1.)); }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double x = rs.next([this] { return mi.next48(); });
    return c.hatFilter(x * env * p.amp, p);
  }
};

// --- 3: Lorenz -------------------------------------------------------------------------
struct LorenzHat
{
  LorenzL lor;
  OneShot pitchEnv;
  ScBpf bp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.001, 1., p.s[0], -8.); }
  double life(const HitParams& p) const { return 2. + p.s[0]; }
  void strike(VoiceCore& c, const HitParams& p)
  {
    lor.reset(0.1, 0.0, 0.05);
    pitchEnv.start(EnvSpec::perc(0., p.s[4], 1., -6.), c.r.sr);
    bp.clear();
  }
  void block(VoiceCore&, const HitParams&) {}
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double pe = pitchEnv.next();
    const double x = lor.next(48000.0 / c.r.sr, linlin(p.s[1], 8., 18.),
                             linlin(p.s[2], 22., 36.), 2.667, 0.05);
    bp.set(clampd(p.hz * (1. + pe * p.s[3]), 100., 18000.), linlin(p.s[5], 0.5, 2.5), c.r);
    double y = c.hatFilter(bp.process(x), p);
    y = fastTanh(y * p.s[6] * 0.05);
    return y * env * p.amp * 6.;
  }
};

// --- 4: 606 HH -------------------------------------------------------------------------
struct Hat606
{
  ScHpf hp;
  ScBpf bp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[0], p.s[1], p.s[2], p.s[3], 1., -10.); }
  double life(const HitParams& p) const { return 2. + p.s[0] + p.s[1] + p.s[3]; }
  void strike(VoiceCore&, const HitParams&)
  {
    hp.clear();
    bp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    hp.set(clampd(p.hz, 1000., 18000.), c.r);
    bp.set(clampd(p.hz * linlin(p.s[4], 0.6, 2.5), 500., 20000.), 1.3, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double s = bp.process(hp.process(c.white()));
    return c.hatFilter(s * env * p.amp * 3., p);
  }
};

// --- 5: 707 HH -------------------------------------------------------------------------
struct Hat707
{
  PulseBank<6> bank;
  ScHpf nhp, hp;
  ScBpf bp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[0], p.s[1], p.s[2], p.s[3], 1., -7.); }
  double life(const HitParams& p) const { return 2. + p.s[0] + p.s[1] + p.s[3]; }
  void strike(VoiceCore&, const HitParams&)
  {
    bank.reset();
    nhp.clear();
    hp.clear();
    bp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    nhp.set(p.hz * 2., c.r);
    hp.set(p.hz * 1.4, c.r);
    bp.set(linexp(p.s[4], p.hz * 2., p.hz * 8.), 0.9, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double osc = bank.sum(p.hz, k707, c) * (1. / 6.);
    const double n = nhp.process(c.white()) * p.s[5];
    const double s = bp.process(hp.process(osc + n));
    return c.hatFilter(s * env * p.amp * 5., p);
  }
};

// --- 7: 909 HH -------------------------------------------------------------------------
struct Hat909
{
  PulseBank<6> bank;
  ScHpf nhp, hp;
  ScBpf bp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[0], p.s[1], p.s[2], p.s[3], 1., -7.); }
  double life(const HitParams& p) const { return 2. + p.s[0] + p.s[1] + p.s[3]; }
  void strike(VoiceCore&, const HitParams&)
  {
    bank.reset();
    nhp.clear();
    hp.clear();
    bp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    nhp.set(p.hz * 2., c.r);
    hp.set(p.hz * 1.2, c.r);
    bp.set(linexp(p.s[4], p.hz, p.hz * 6.), 0.8, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double osc = bank.sum(p.hz, k909, c) * (1. / 6.);
    const double n = nhp.process(c.white()) * p.s[5];
    const double s = bp.process(hp.process(osc + n));
    return c.hatFilter(s * env * p.amp * 6., p);
  }
};

// --- 8: Phys HH ------------------------------------------------------------------------
struct PhysHat
{
  static constexpr int N = 10;
  static constexpr double kRatios[N] = {1.0, 2.52, 3.72, 5.41, 7.16, 9.24, 11.89, 14.63, 17.45, 20.87};
  ScRingz rz[N];
  double amps[N]{}, jit[N]{};
  OneShot ex1, ex2;
  ScHpf whp;
  ScBpf wbp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[0], p.s[1], p.s[2], p.s[3], 1., -7.); }
  double life(const HitParams& p) const { return 2. + p.s[0] + p.s[1] + p.s[3]; }
  void strike(VoiceCore& c, const HitParams&)
  {
    for (auto& r : rz) r.clear();
    whp.clear();
    wbp.clear();
    ex1.start(EnvSpec::perc(0.0002, 0.003, 1., -8.), c.r.sr);
    ex2.start(EnvSpec::perc(0.0001, 0.002, 1., -4.), c.r.sr);
    jitter(jit, c);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double weight = p.s[4], bow = p.s[5];
    const double baseDecay = linlin(weight, 0.8, 1.3) * p.s[1];
    const double tuneAdj = p.hz * linlin(weight, 1.15, 0.88);
    const double expo = linlin(weight, 0.6, 1.);
    for (int i = 0; i < N; ++i)
    {
      const double r = kRatios[i];
      rz[i].set(clampd(tuneAdj * r * jit[i], 100., 20000.), clampd(baseDecay / std::pow(r, expo), 0.003, 6.), c.r);
      amps[i] = (i % 2) == 0 ? linlin(bow, 0.9, 0.35) : linlin(bow, 0.25, 0.95);
    }
    whp.set(tuneAdj * 2.5, c.r);
    wbp.set(tuneAdj * linexp(bow, 4., 15.), 0.6, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double e = ex1.next() + c.white() * ex2.next() * 0.3;
    double body = 0.;
    for (int i = 0; i < N; ++i) body += rz[i].process(e) * amps[i];
    const double wash = wbp.process(whp.process(c.white())) * p.s[6] * 0.2;
    const double s = (body * 0.12 + wash) * env * p.amp * 5.;
    return clip2(c.hatFilter(s, p), 0.9);
  }
};

// --- 9: SH4d HH -------------------------------------------------------------------------
struct Sh4dHat
{
  Saw saw[6];
  ScHpf nhp, hp;
  ScBpf bp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[0], p.s[1], p.s[2], p.s[3], 1., -8.); }
  double life(const HitParams& p) const { return 2. + p.s[0] + p.s[1] + p.s[3]; }
  void strike(VoiceCore&, const HitParams&)
  {
    for (auto& s : saw) s.reset();
    nhp.clear();
    hp.clear();
    bp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    nhp.set(p.hz * 1.8, c.r);
    hp.set(p.hz * 1.2, c.r);
    bp.set(linexp(p.s[4], p.hz * 2., p.hz * 8.), 0.85, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    double osc = 0.;
    for (int i = 0; i < 6; ++i) osc += saw[i].next(p.hz * kSh4d[i] * c.tol[i], c.r.inv);
    const double metal = p.s[5];
    osc *= metal * (1. / 6.);
    const double n = nhp.process(c.white()) * (1. - metal);
    const double s = bp.process(hp.process(osc + n));
    return c.hatFilter(s * env * p.amp * 5., p);
  }
};

// --- 10: MD EFM HH ----------------------------------------------------------------------
struct EfmHat
{
  SinOsc mod, car;
  ScHpf nhp, hp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[0], p.s[1], p.s[2], p.s[3], 1., -8.); }
  double life(const HitParams& p) const { return 2. + p.s[0] + p.s[1] + p.s[3]; }
  void strike(VoiceCore&, const HitParams&)
  {
    mod.reset();
    car.reset();
    nhp.clear();
    hp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double fc = clampd(p.hz, 200., 1000.);
    nhp.set(fc, c.r);
    hp.set(fc * 1.5, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double fc = clampd(p.hz, 200., 1000.) * c.tol[0];
    const double noise = p.s[6];
    const double m = mod.next(fc * p.s[4] * c.tol[1], c.r.inv) * p.s[5] * fc;
    const double fm = car.next(fc + m, c.r.inv) * (1. - noise);
    const double n = nhp.process(c.white()) * noise;
    const double s = hp.process(fm + n);
    return c.hatFilter(s * env * p.amp * 4., p);
  }
};

// --- 11: MD EFM CY ----------------------------------------------------------------------
struct EfmCymbal
{
  SinOsc m[3], k[3];
  ScHpf hp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.001, 1., p.s[0], -6.); }
  double life(const HitParams& p) const { return 2. + p.s[0]; }
  void strike(VoiceCore&, const HitParams&)
  {
    for (auto& o : m) o.reset();
    for (auto& o : k) o.reset();
    hp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 20., 800.);
    hp.set(f * linlin(p.s[3], 0.8, 3.), c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double f = clampd(p.hz, 20., 800.) * c.tol[0];
    const double ratio = p.s[1], amt = p.s[2], inv = c.r.inv;
    const double m1 = m[0].next(f * ratio * c.tol[1], inv) * amt * f;
    const double m2 = m[1].next(f * ratio * 1.387 * c.tol[2], inv) * amt * 0.7 * f;
    const double m3 = m[2].next(f * ratio * 1.731 * c.tol[3], inv) * amt * 0.5 * f;
    const double s = k[0].next(f + m1, inv) * 0.5 + k[1].next(f * 1.59 + m2, inv) * 0.35
                    + k[2].next(f * 2.24 + m3, inv) * 0.25;
    return c.hatFilter(hp.process(s) * env * p.amp * 3., p);
  }
};

// --- 12: MD GND -------------------------------------------------------------------------
struct GndHat
{
  ScRlpf r1, r2;
  ScHpf hp;
  Pink pink;
  void prepare(const Rate& r) { pink.prepare(r.sr); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.001, 1., p.s[0], -6.); }
  double life(const HitParams& p) const { return 2. + p.s[0]; }
  void strike(VoiceCore&, const HitParams&)
  {
    r1.clear();
    r2.clear();
    hp.clear();
    pink.reset();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 80., 12000.);
    r1.set(f, linlin(p.s[1], 0.04, 0.5), c.r);
    r2.set(clampd(p.hz * 2.31, 80., 18000.), linlin(p.s[1], 0.06, 0.75), c.r);
    hp.set(f * linlin(p.s[2], 0.1, 0.8), c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    // XFade2 (equal power) white .. pink
    const double a = (clampd(p.s[3], 0., 1.)) * 0.5 * kPi;
    const double src = c.white() * std::cos(a) + pink.next(c.white()) * std::sin(a);
    double s = r1.process(src * 0.05) + r2.process(src * 0.03) * 0.6;
    s = fastTanh(hp.process(s));
    return c.hatFilter(s * env * p.amp * 4., p);
  }
};

// --- 13: Ride Acoustic ------------------------------------------------------------------
struct RideAcoustic
{
  static constexpr int N = 12;
  static constexpr double kRatios[N] = {1.0, 1.732, 2.406, 3.193, 4.089, 5.211,
                                       6.478, 7.933, 9.512, 11.36, 13.71, 16.02};
  ScRingz rz[N];
  double amps[N]{}, jit[N]{};
  OneShot ex, stickEnv;
  ScBpf stickBp, wbp;
  ScHpf whp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.002, 1., p.s[0], -5.); }
  double life(const HitParams& p) const { return 16. + p.s[0]; }
  void strike(VoiceCore& c, const HitParams&)
  {
    for (auto& r : rz) r.clear();
    stickBp.clear();
    wbp.clear();
    whp.clear();
    ex.start(EnvSpec::perc(0.0001, 0.0015, 1., -4.), c.r.sr);
    stickEnv.start(EnvSpec::perc(0.0002, 0.035, 1., -6.), c.r.sr);
    jitter(jit, c);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 120., 3000.);
    const double bell = p.s[2], bow = p.s[4];
    const double expo = linlin(bell, 0.75, 0.45);
    for (int i = 0; i < N; ++i)
    {
      const double t = double(i) / double(N - 1), r = kRatios[i];
      amps[i] = (1. - t * linlin(bell, 0.35, 0.95)) * (1. + t * linlin(bow, 0., 1.2));
      rz[i].set(clampd(f * r * jit[i], 80., 19000.), clampd(p.s[0] / std::pow(r, expo), 0.01, 20.), c.r);
    }
    stickBp.set(clampd(f * 6.5, 500., 14000.), 0.35, c.r);
    whp.set(clampd(f * 3., 300., 14000.), c.r);
    wbp.set(clampd(f * linexp(bow, 5., 14.), 400., 17000.), 0.5, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double e = c.impulse() + c.white() * ex.next() * 0.5;
    double body = 0.;
    for (int i = 0; i < N; ++i) body += rz[i].process(e) * amps[i];
    const double stick = stickBp.process(c.white()) * stickEnv.next() * p.s[1] * 2.5;
    const double wash = wbp.process(whp.process(c.white())) * p.s[3] * 0.25;
    const double s = ((body * 0.06 + wash) * env + stick) * p.amp * 3.;
    return clip2(c.hatFilter(s, p), 0.95);
  }
};

// --- 14: 808 Ride -----------------------------------------------------------------------
struct Ride808
{
  PulseBank<6> bank;
  ScHpf whp, hp;
  ScBpf bp, sbp;
  OneShot stickEnv;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.002, 1., p.s[0], -6.); }
  double life(const HitParams& p) const { return 16. + p.s[0]; }
  void strike(VoiceCore& c, const HitParams&)
  {
    bank.reset();
    whp.clear();
    hp.clear();
    bp.clear();
    sbp.clear();
    stickEnv.start(EnvSpec::perc(0.0002, 0.03, 1., -6.), c.r.sr);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 150., 2000.);
    whp.set(clampd(f * 3., 300., 15000.), c.r);
    bp.set(clampd(linexp(p.s[1], f * 2., f * 9.), 200., 17000.), 0.5, c.r);
    hp.set(clampd(f * 1.4, 100., 16000.), c.r);
    sbp.set(clampd(f * 7., 600., 14000.), 0.4, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double f = clampd(p.hz, 150., 2000.);
    const double osc = bank.sum(f, k808, c) * (1. / 6.);
    const double w = whp.process(c.white()) * p.s[3];
    const double s = hp.process(bp.process(osc + w));
    const double stick = sbp.process(c.white()) * stickEnv.next() * p.s[2] * 2.;
    return c.hatFilter((s * env * 5. + stick) * p.amp, p);
  }
};

// --- 15: 909 Ride -----------------------------------------------------------------------
struct Ride909
{
  PulseBank<6> bank;
  ScHpf nhp, hp;
  ScBpf bbp, tbp, sbp;
  OneShot stickEnv;
  ScEnv topEnv;
  EnvSpec topSpec;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.002, 1., p.s[0], -6.); }
  double life(const HitParams& p) const { return 16. + p.s[0]; }
  void strike(VoiceCore& c, const HitParams& p)
  {
    bank.reset();
    nhp.clear();
    hp.clear();
    bbp.clear();
    tbp.clear();
    sbp.clear();
    stickEnv.start(EnvSpec::perc(0.0002, 0.025, 1., -6.), c.r.sr);
    topSpec = EnvSpec::asr(0.002, 1., p.s[0] * 0.7, -7.);
    topEnv.start(topSpec, c.r.sr);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 150., 2000.);
    nhp.set(clampd(f * 2., 200., 15000.), c.r);
    bbp.set(clampd(linexp(p.s[1], f * 2., f * 7.), 200., 17000.), 0.6, c.r);
    tbp.set(clampd(f * 14., 2000., 18000.), 0.7, c.r);
    sbp.set(clampd(f * 8., 700., 15000.), 0.35, c.r);
    hp.set(clampd(f * 1.3, 100., 16000.), c.r);
    topSpec.t[1] = p.s[0] * 0.7;
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double f = clampd(p.hz, 150., 2000.);
    const double osc = bank.sum(f, k909, c) * (1. / 6.);
    const double n = nhp.process(c.white());
    const double body = bbp.process(osc + n * 0.4);
    const double top = tbp.process(n) * p.s[3] * topEnv.next(topSpec, p.gate);
    const double stick = sbp.process(c.white()) * stickEnv.next() * p.s[2] * 2.2;
    double s = (body * env + top) * 2.5;
    s = hp.process(s) + stick;
    return c.hatFilter(clip2(s * p.amp, 0.95), p);
  }
};

// --- 16: 707 Ride -----------------------------------------------------------------------
struct Ride707
{
  Saw saw[6];
  ScHpf nhp, hp;
  ScBpf bp, sbp;
  OneShot stickEnv;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.002, 1., p.s[0], -7.); }
  double life(const HitParams& p) const { return 16. + p.s[0]; }
  void strike(VoiceCore& c, const HitParams&)
  {
    for (auto& s : saw) s.reset();
    nhp.clear();
    hp.clear();
    bp.clear();
    sbp.clear();
    stickEnv.start(EnvSpec::perc(0.0002, 0.02, 1., -7.), c.r.sr);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 150., 2000.);
    nhp.set(clampd(f * 2.5, 300., 15000.), c.r);
    bp.set(clampd(linexp(p.s[1], f * 2.5, f * 8.), 200., 17000.), 0.7, c.r);
    hp.set(clampd(f * 1.5, 100., 16000.), c.r);
    sbp.set(clampd(f * 6., 600., 14000.), 0.4, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double f = clampd(p.hz, 150., 2000.);
    double osc = 0.;
    for (int i = 0; i < 6; ++i) osc += saw[i].next(f * k707[i] * c.tol[i], c.r.inv);
    const double grit = p.s[3];
    const double n = nhp.process(c.white()) * grit;
    double s = hp.process(bp.process(osc * (1. / 6.) + n));
    const double q = linexp(grit, 0.0005, 0.02); // soft quantisation: the 12 bit grain
    s = std::floor(s / q + 0.5) * q;
    const double stick = sbp.process(c.white()) * stickEnv.next() * p.s[2] * 2.;
    return c.hatFilter((s * env * 5. + stick) * p.amp, p);
  }
};

// --- 17: FM Ride ------------------------------------------------------------------------
struct RideFm
{
  SinOsc m[3], k[3];
  ScHpf hp;
  ScBpf sbp;
  OneShot fmEnv, stickEnv;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.002, 1., p.s[0], -6.); }
  double life(const HitParams& p) const { return 16. + p.s[0]; }
  void strike(VoiceCore& c, const HitParams& p)
  {
    for (auto& o : m) o.reset();
    for (auto& o : k) o.reset();
    hp.clear();
    sbp.clear();
    fmEnv.start(EnvSpec::perc(0.0005, p.s[0] * 0.25, 1., -5.), c.r.sr);
    stickEnv.start(EnvSpec::perc(0.0002, 0.025, 1., -6.), c.r.sr);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 100., 2000.);
    hp.set(clampd(f * linlin(p.s[4], 0.8, 3.), 60., 16000.), c.r);
    sbp.set(clampd(f * 7., 600., 14000.), 0.4, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double f = clampd(p.hz, 100., 2000.) * c.tol[0];
    const double fe = std::max(fmEnv.next(), 0.25);
    const double ratio = p.s[1], amt = p.s[2] * fe, inv = c.r.inv;
    const double m1 = m[0].next(f * ratio * c.tol[1], inv) * amt * f;
    const double m2 = m[1].next(f * ratio * 1.387 * c.tol[2], inv) * amt * 0.7 * f;
    const double m3 = m[2].next(f * ratio * 1.731 * c.tol[3], inv) * amt * 0.5 * f;
    const double s = k[0].next(clampd(f + m1, 20., 19000.), inv) * 0.5
                    + k[1].next(clampd(f * 1.59 + m2, 20., 19000.), inv) * 0.35
                    + k[2].next(clampd(f * 2.24 + m3, 20., 19000.), inv) * 0.25;
    const double stick = sbp.process(c.white()) * stickEnv.next() * p.s[3] * 2.;
    return c.hatFilter((hp.process(s) * env * 2. + stick) * p.amp, p);
  }
};

// --- 18: Plaits Ride --------------------------------------------------------------------
struct RidePlaits
{
  PlaitsModal mi;
  Resampler48 rs;
  static double rel(const HitParams& p) { return linlin(p.s[3], 0.2, 6.); }
  void prepare(const Rate& r) { rs.prepare(r.sr); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.002, 1., rel(p), -6.); }
  double life(const HitParams& p) const { return 16. + rel(p); }
  void strike(VoiceCore&, const HitParams& p)
  {
    mi.strike();
    rs.reset();
    mi.set(p.midi, p.s[0], p.s[1], p.s[2], clampd(p.amp, 0., 1.));
  }
  void block(VoiceCore&, const HitParams& p) { mi.set(p.midi, p.s[0], p.s[1], p.s[2], clampd(p.amp, 0., 1.)); }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double x = rs.next([this] { return mi.next48(); });
    return c.hatFilter(x * env * p.amp * 3., p);
  }
};

// --- 19: Braids CY ----------------------------------------------------------------------
struct BraidsCy
{
  BraidsCymbal mi;
  Resampler48 rs;
  void prepare(const Rate& r) { rs.prepare(r.sr); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[2], p.s[3], p.s[4], p.s[5], 1., -8.); }
  double life(const HitParams& p) const { return 16. + p.s[2] + p.s[3] + p.s[5]; }
  void set(const HitParams& p)
  {
    mi.set(p.midi, p.s[0], p.s[1], int(std::lround(p.s[6])), int(std::lround(p.s[7])), p.s[8]);
  }
  void strike(VoiceCore&, const HitParams& p)
  {
    mi.strike();
    rs.reset();
    set(p);
  }
  void block(VoiceCore&, const HitParams& p) { set(p); }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double x = rs.next([this] { return mi.next48(); });
    return clip2(c.hatFilter(x * env * p.amp * 3., p), 0.95);
  }
};

// --- 20: Crash Acoustic -----------------------------------------------------------------
struct CrashAcoustic
{
  static constexpr int N = 16;
  static constexpr double kRatios[N] = {1.0, 1.414, 1.861, 2.373, 2.906, 3.491, 4.117, 4.812,
                                       5.598, 6.451, 7.402, 8.457, 9.634, 10.94, 12.39, 14.01};
  ScRingz rz[N];
  double jit[N]{};
  OneShot ex;
  ScHpf whp;
  ScBpf wbp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::swell(clampd(p.s[1], 0.001, 8.), p.s[0], 4., -4.); }
  double life(const HitParams& p) const { return 16. + p.s[0] + p.s[1]; }
  void strike(VoiceCore& c, const HitParams&)
  {
    for (auto& r : rz) r.clear();
    whp.clear();
    wbp.clear();
    ex.start(EnvSpec::perc(0.0001, 0.004, 1., -4.), c.r.sr);
    jitter(jit, c);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 80., 2000.);
    const double size = p.s[2];
    const double spread = linlin(size, 0.75, 1.35);
    const double dk = p.s[0] * linlin(size, 0.6, 1.25);
    for (int i = 0; i < N; ++i)
      rz[i].set(clampd(f * kRatios[i] * spread * jit[i], 60., 19000.),
                clampd(dk / std::pow(kRatios[i], 0.55), 0.02, 24.), c.r);
    whp.set(clampd(f * 2.5, 200., 14000.), c.r);
    wbp.set(clampd(f * linexp(p.s[4], 4., 16.), 300., 17000.), 0.4, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double e = c.impulse() + c.white() * ex.next() * 0.8;
    double body = 0.;
    for (int i = 0; i < N; ++i) body += rz[i].process(e) * (1. / (1. + double(i) * 0.12));
    const double wash = wbp.process(whp.process(c.white())) * p.s[3] * 0.35;
    return clip2(c.hatFilter((body * 0.05 + wash) * env * p.amp * 3., p), 0.95);
  }
};

// --- 21: 808 Crash ----------------------------------------------------------------------
struct Crash808
{
  PulseBank<8> bank;
  ScHpf whp, hp;
  ScBpf bp;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::swell(clampd(p.s[1], 0.001, 8.), p.s[0], 4., -4.); }
  double life(const HitParams& p) const { return 16. + p.s[0] + p.s[1]; }
  void strike(VoiceCore&, const HitParams&)
  {
    bank.reset();
    whp.clear();
    hp.clear();
    bp.clear();
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 100., 2000.);
    whp.set(clampd(f * 2.5, 200., 15000.), c.r);
    bp.set(clampd(linexp(p.s[2], f * 2., f * 12.), 200., 17000.), 0.4, c.r);
    hp.set(clampd(f * 1.2, 80., 16000.), c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double f = clampd(p.hz, 100., 2000.);
    const double osc = bank.sum(f, k808, c) * (1. / 8.);
    const double w = whp.process(c.white()) * p.s[3];
    const double s = hp.process(bp.process(osc + w));
    return c.hatFilter(s * env * p.amp * 5., p);
  }
};

// --- 22: 909 Crash ----------------------------------------------------------------------
struct Crash909
{
  PulseBank<8> bank;
  ScHpf nhp, hp;
  ScBpf bbp, tbp;
  ScEnv topEnv;
  EnvSpec topSpec;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::swell(clampd(p.s[1], 0.001, 8.), p.s[0], 4., -4.); }
  double life(const HitParams& p) const { return 16. + p.s[0] * 1.35 + p.s[1]; }
  void strike(VoiceCore& c, const HitParams& p)
  {
    bank.reset();
    nhp.clear();
    hp.clear();
    bbp.clear();
    tbp.clear();
    topSpec = EnvSpec::swell(clampd(p.s[1], 0.001, 8.), p.s[0] * 1.35, 4., -3.);
    topEnv.start(topSpec, c.r.sr);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 100., 2000.);
    nhp.set(clampd(f * 2., 200., 15000.), c.r);
    bbp.set(clampd(linexp(p.s[2], f * 2., f * 9.), 200., 17000.), 0.5, c.r);
    tbp.set(clampd(f * 16., 2000., 18000.), 0.6, c.r);
    hp.set(clampd(f * 1.1, 80., 16000.), c.r);
    topSpec.t[0] = clampd(p.s[1], 0.001, 8.);
    topSpec.t[1] = p.s[0] * 1.35;
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double f = clampd(p.hz, 100., 2000.);
    const double osc = bank.sum(f, k909, c) * (1. / 8.);
    const double n = nhp.process(c.white());
    const double body = bbp.process(osc + n * 0.5);
    const double top = tbp.process(n) * p.s[3];
    const double s = hp.process((body * env + top * topEnv.next(topSpec, p.gate)) * p.amp * 2.5);
    return clip2(c.hatFilter(s, p), 0.95);
  }
};

// --- 23: FM Crash -----------------------------------------------------------------------
struct CrashFm
{
  static constexpr int N = 5;
  static constexpr double kPartials[N] = {1.0, 1.59, 2.24, 3.07, 4.13};
  SinOsc m[N], k[N];
  ScHpf hp;
  OneShot fmEnv;
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::swell(clampd(p.s[1], 0.001, 8.), p.s[0], 4., -4.); }
  double life(const HitParams& p) const { return 16. + p.s[0] + p.s[1]; }
  void strike(VoiceCore& c, const HitParams& p)
  {
    for (auto& o : m) o.reset();
    for (auto& o : k) o.reset();
    hp.clear();
    fmEnv.start(EnvSpec::perc(0.001, p.s[0] * 0.3, 1., -4.), c.r.sr);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 60., 1500.);
    hp.set(clampd(f * linlin(p.s[4], 0.8, 3.5), 60., 16000.), c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double f = clampd(p.hz, 60., 1500.);
    const double fe = std::max(fmEnv.next(), 0.3);
    const double amt = p.s[3] * fe * f, inv = c.r.inv;
    double s = 0.;
    for (int i = 0; i < N; ++i)
    {
      const double mod = m[i].next(f * p.s[2] * (1. + double(i) * 0.31) * c.tol[i], inv) * amt;
      s += k[i].next(clampd(f * kPartials[i] * c.tol[(i + 5) & 7] + mod, 20., 19000.), inv) / (1. + double(i) * 0.7);
    }
    return clip2(c.hatFilter(hp.process(s) * env * p.amp * 1.2, p), 0.95);
  }
};

// --- 24: Rise Crash ---------------------------------------------------------------------
struct CrashRise
{
  static constexpr double kRatios[8] = {1.0, 1.414, 1.861, 2.373, 3.049, 3.868, 4.917, 6.283};
  PulseBank<8> bank;
  ScBpf bp;
  ScHpf hp;
  ScEnv riseEnv;
  EnvSpec riseSpec;
  double rise = 0.;
  static double riseT(const HitParams& p) { return clampd(p.s[0], 0.05, 16.); }
  void prepare(const Rate&) {}
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.01, 1., p.s[1], -4.); }
  double life(const HitParams& p) const { return 16. + p.s[1] + riseT(p); }
  void strike(VoiceCore& c, const HitParams& p)
  {
    bank.reset();
    bp.clear();
    hp.clear();
    riseSpec = EnvSpec{};
    riseSpec.n = 1;
    riseSpec.lv[0] = 0.;
    riseSpec.lv[1] = 1.;
    riseSpec.t[0] = riseT(p);
    riseSpec.sine[0] = true;
    riseEnv.start(riseSpec, c.r.sr);
    rise = 0.;
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 80., 3000.), sweep = p.s[2];
    bp.set(clampd(f * (1. + rise * sweep), 100., 17000.), linlin(p.s[4], 1.2, 0.35), c.r);
    hp.set(clampd(f * 0.8 * (1. + rise * sweep * 0.5), 60., 16000.), c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    rise = riseEnv.next(riseSpec, true);
    const double f = clampd(p.hz, 80., 3000.), sweep = p.s[2], metal = p.s[3];
    double osc = 0.;
    const double g = 1. + rise * sweep * 0.12;
    for (int i = 0; i < 8; ++i)
      osc += bank.osc[i].next(clampd(f * kRatios[i] * g * c.tol[i], 20., 19000.), c.duty[i], c.r.inv);
    osc *= metal * (1. / 8.);
    const double n = c.white() * (1. - metal);
    const double s = hp.process(bp.process(osc + n));
    return clip2(c.hatFilter(s * env * linlin(rise, 0.12, 1.) * p.amp * 4., p), 0.95);
  }
};

// --- 25: Modo HH ------------------------------------------------------------------------
struct ModoHat
{
  static constexpr int N = 9;
  static constexpr double kModes[N] = {1.0, 2.52, 3.72, 5.41, 7.16, 9.24, 11.89, 14.63, 17.45};
  ScRingz ra[N], rb[N];
  double amps[N]{}, jit[N]{};
  OneShot ex1, ex2, chickEnv;
  ScBpf chickBp, wbp;
  ScHpf whp, hp;
  LeakDc leak;
  void prepare(const Rate& r) { leak.prepare(r); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::adsr(p.s[0], p.s[1], p.s[2], p.s[3], 1., -7.); }
  double life(const HitParams& p) const { return 4. + p.s[0] + p.s[1] + p.s[3]; }
  void strike(VoiceCore& c, const HitParams&)
  {
    for (auto& r : ra) r.clear();
    for (auto& r : rb) r.clear();
    chickBp.clear();
    wbp.clear();
    whp.clear();
    hp.clear();
    leak.clear();
    ex1.start(EnvSpec::perc(0., 0.0008, 1., -8.), c.r.sr);
    ex2.start(EnvSpec::perc(0., 0.002, 1., -8.), c.r.sr);
    chickEnv.start(EnvSpec::perc(0., 0.006, 1., -8.), c.r.sr);
    jitter(jit, c);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = p.hz, open = p.s[4], bow = p.s[6];
    const double damp = linexp(open, 0.06, 1.);
    const double split = linlin(p.s[5], 0.045, 0.004);
    for (int i = 0; i < N; ++i)
    {
      const double t = double(i) / double(N - 1), r = kModes[i];
      amps[i] = (1. - t * 0.55) * (1. + t * linlin(bow, 0., 1.4));
      const double fi = clampd(f * r * jit[i], 120., 19000.);
      const double d = clampd(damp * 0.9 / std::pow(r, 0.65), 0.002, 6.);
      ra[i].set(clampd(fi * (1. - split), 120., 19000.), d, c.r);
      rb[i].set(clampd(fi * (1. + split), 120., 19000.), d, c.r);
    }
    chickBp.set(clampd(f * 8., 600., 14000.), 0.6, c.r);
    whp.set(clampd(f * 3., 300., 15000.), c.r);
    wbp.set(clampd(f * linexp(bow, 5., 14.), 400., 17000.), 0.5, c.r);
    hp.set(clampd(f * 0.6, 60., 12000.), c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double open = p.s[4];
    const double e = ex1.next() + c.white() * ex2.next() * 0.6;
    double plates = 0.;
    for (int i = 0; i < N; ++i) plates += (ra[i].process(e) + rb[i].process(e)) * amps[i];
    const double chick = chickBp.process(c.white()) * chickEnv.next() * (1. - open) * 0.7;
    const double wash = wbp.process(whp.process(c.white())) * open * 0.25;
    double s = leak.process((plates * 0.05 + wash + chick) * env) * p.amp * 11.;
    s = hp.process(s);
    return clip2(c.hatFilter(s, p), 0.95);
  }
};

// --- 26: Modo Ride ----------------------------------------------------------------------
struct ModoRide
{
  static constexpr int N = 12;
  static constexpr double kModes[N] = {1.0, 1.732, 2.406, 3.193, 4.089, 5.211,
                                      6.478, 7.933, 9.512, 11.36, 13.71, 16.02};
  static constexpr double kBell[3] = {1.0, 1.48, 2.11};
  ScRingz ra[N], rb[N], rbell[3];
  double amps[N]{}, jit[N]{};
  OneShot ex, stickEnv;
  ScHpf exHp, whp;
  ScBpf stickBp, wbp;
  LeakDc leak;
  void prepare(const Rate& r) { leak.prepare(r); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::asr(0.002, 1., p.s[0], -5.); }
  double life(const HitParams& p) const { return 16. + p.s[0]; }
  void strike(VoiceCore& c, const HitParams&)
  {
    for (auto& r : ra) r.clear();
    for (auto& r : rb) r.clear();
    for (auto& r : rbell) r.clear();
    exHp.clear();
    whp.clear();
    stickBp.clear();
    wbp.clear();
    leak.clear();
    ex.start(EnvSpec::perc(0., 0.0015, 1., -8.), c.r.sr);
    stickEnv.start(EnvSpec::perc(0., 0.03, 1., -6.), c.r.sr);
    jitter(jit, c);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 120., 3000.);
    const double decay = p.s[0], bell = p.s[2], bow = p.s[3], size = p.s[5];
    const double spread = linlin(size, 1.25, 0.8), split = linlin(size, 0.004, 0.02);
    const double expo = linlin(bell, 0.75, 0.45), dk = decay * linlin(size, 0.75, 1.3);
    for (int i = 0; i < N; ++i)
    {
      const double t = double(i) / double(N - 1), r = kModes[i];
      amps[i] = (1. - t * linlin(bell, 0.3, 0.9)) * (1. + t * linlin(bow, 0., 1.2));
      const double d = clampd(dk / std::pow(r, expo), 0.01, 20.);
      const double fm = clampd(f * r * spread * jit[i], 80., 19000.);
      ra[i].set(clampd(fm * (1. - split), 80., 19000.), d, c.r);
      rb[i].set(clampd(fm * (1. + split), 80., 19000.), d, c.r);
    }
    for (int i = 0; i < 3; ++i)
      rbell[i].set(clampd(f * 0.72 * kBell[i] * spread, 80., 12000.), clampd(decay * 1.4 / kBell[i], 0.02, 24.),
                   c.r);
    exHp.set(clampd(f * 1.5, 150., 8000.), c.r);
    stickBp.set(clampd(f * 6.5, 500., 14000.), 0.35, c.r);
    whp.set(clampd(f * 3., 300., 14000.), c.r);
    wbp.set(clampd(f * linexp(bow, 5., 14.), 400., 17000.), 0.5, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double e = c.impulse() + exHp.process(c.white()) * ex.next() * 0.5;
    double body = 0.;
    for (int i = 0; i < N; ++i) body += (ra[i].process(e) + rb[i].process(e)) * amps[i];
    double bellSig = 0.;
    for (auto& r : rbell) bellSig += r.process(e);
    const double stick = stickBp.process(c.white()) * stickEnv.next() * p.s[1] * 2.5;
    const double wash = wbp.process(whp.process(c.white())) * p.s[4] * 0.25;
    const double s = leak.process((body * 0.0275 + bellSig * p.s[2] * 0.06 + wash) * env + stick * env);
    return clip2(c.hatFilter(s * p.amp * 4., p), 0.95);
  }
};

// --- 27: Modo Crash ---------------------------------------------------------------------
struct ModoCrash
{
  static constexpr int N = 16;
  static constexpr double kModes[N] = {1.0, 1.414, 1.861, 2.373, 2.906, 3.491, 4.117, 4.812,
                                      5.598, 6.451, 7.402, 8.457, 9.634, 10.94, 12.39, 14.01};
  ScRingz ra[N], rb[N];
  double amps[N]{}, jit[N]{};
  OneShot ex;
  ScHpf exHp, whp;
  ScBpf wbp;
  LeakDc leak;
  void prepare(const Rate& r) { leak.prepare(r); }
  EnvSpec env(const HitParams& p) const { return EnvSpec::swell(clampd(p.s[1], 0.0005, 8.), p.s[0], 4., -4.); }
  double life(const HitParams& p) const { return 16. + p.s[0] + p.s[1]; }
  void strike(VoiceCore& c, const HitParams&)
  {
    for (auto& r : ra) r.clear();
    for (auto& r : rb) r.clear();
    exHp.clear();
    whp.clear();
    wbp.clear();
    leak.clear();
    ex.start(EnvSpec::perc(0., 0.004, 1., -6.), c.r.sr);
    jitter(jit, c);
  }
  void block(VoiceCore& c, const HitParams& p)
  {
    const double f = clampd(p.hz, 80., 2000.);
    const double size = p.s[2], bow = p.s[3];
    const double spread = linlin(size, 1.3, 0.78), split = linlin(size, 0.006, 0.028);
    const double dk = p.s[0] * linlin(size, 0.6, 1.3);
    for (int i = 0; i < N; ++i)
    {
      const double r = kModes[i];
      const double d = clampd(dk / std::pow(r, 0.55), 0.02, 24.);
      const double fm = clampd(f * r * spread * jit[i], 60., 19000.);
      amps[i] = (1. / (1. + double(i) * 0.12)) * (1. + (double(i) / double(N - 1)) * linlin(bow, 0., 1.1));
      ra[i].set(clampd(fm * (1. - split), 60., 19000.), d, c.r);
      rb[i].set(clampd(fm * (1. + split), 60., 19000.), d, c.r);
    }
    exHp.set(clampd(f * 1.5, 120., 8000.), c.r);
    whp.set(clampd(f * 2.5, 200., 14000.), c.r);
    wbp.set(clampd(f * linexp(p.s[5], 4., 16.), 300., 17000.), 0.4, c.r);
  }
  double tick(VoiceCore& c, const HitParams& p)
  {
    const double env = c.vca(p);
    const double e = c.impulse() + exHp.process(c.white()) * ex.next() * 0.8;
    double body = 0.;
    for (int i = 0; i < N; ++i) body += (ra[i].process(e) + rb[i].process(e)) * amps[i];
    const double wash = wbp.process(whp.process(c.white())) * p.s[4] * 0.35;
    const double s = leak.process((body * 0.0225 + wash) * env) * p.amp * 4.;
    return clip2(c.hatFilter(s, p), 0.95);
  }
};

// ---------------------------------------------------------------------------
// Crucible: the curved plate synthesizer of WMD (docs.wmdevices.com/crucible).
// No samples, no envelope, no VCA: an exciter (the stick) striking a model
// built from delay lines and digital filters. Here:
//  - the plate: 16 delay lines at inharmonic lengths (curved plate with a
//    centre hole, models 1 / 2; a disc without hole, model 3), mixed by an
//    orthogonal (Hadamard) matrix, each with a dispersion allpass (bending
//    stiffness), a nonlinear coupling of the low and high lines (DEFORM: the
//    thinner the plate, the more the energy of a loud hit cascades up into
//    the crash wash; a rotation, it only moves energy), a loss filter (TONE: frequency dependent damping) and
//    a loss gain (DECAY: frequency independent damping constant). SIZE scales
//    the damping per unit of time and the spectrum of the decay.
//  - the stick: a contact force pulse whose length is the tip (nylon .. wood),
//    shortened by the velocity; past 3/4 of EXCITE the stick flattens: larger
//    impact area, more of the plate excited, louder.
//  - where it strikes: EDGE (high modes) .. MID .. BELL (low modes and the dome).
//  - model 2: amplitude dependent "ghost transients" (crack edges colliding).
//  - one plate: a new hit excites the plate already ringing. CHOKE is damping
//    (a new hit in Choke mode, the key going up with HAND, the pressure with a
//    negative AT depth), never a VCA.
struct Crucible
{
  static constexpr int N = 16;
  static constexpr double kAnn[N] = {1.0,  1.371, 1.812, 2.241, 2.703, 3.134, 3.621, 4.052,
                                     4.573, 5.011, 5.532, 6.023, 6.581, 7.113, 7.692, 8.271};
  static constexpr double kDisc[N] = {0.617, 0.913, 1.238, 1.562, 1.951, 2.312, 2.741, 3.173,
                                      3.662, 4.121, 4.671, 5.193, 5.781, 6.362, 7.024, 7.713};
  static constexpr double kSgnIn[N] = {1, -1, 1, 1, -1, 1, -1, -1, 1, -1, -1, 1, 1, -1, 1, -1};
  static constexpr double kSgnOut[N] = {1, 1, -1, 1, -1, -1, 1, -1, -1, 1, 1, 1, -1, -1, 1, -1};

  std::vector<float> buf[N];
  int mask = 0, wr = 0;
  double len[N]{}, lenTo[N]{}, lenStep[N]{};
  double gain[N]{}, tone[N]{};
  double d1x[N]{}, d1y[N]{}, lp[N]{};
  double tx[N]{}, ty[N]{}; // Thiran allpass interpolators (lossless fractional delay)
  double wIn[N]{};
  double dispA = -0.55, nlAmt = 0., nlGain = 8.;
  int model = 1;
  // stick
  double exT = 0., exDur = 0.0002, exAmp = 0., area = 0., exDelay = 0.;
  bool exOn = false;
  // dome (bell) and hole
  ScRingz dome[3];
  double domeAmt = 0.;
  double holeC = 0., holeX = 0., holeY = 0.;
  LeakDc leak;
  // damping and life
  double damp = 0., dampTo = 0., chokeLeft = 0., chokeT = 0.06;
  double level = 0.;
  int quiet = 0;
  bool alive = true;
  int crackLine = 0;

  void prepare(const Rate& r)
  {
    leak.prepare(r);
    // the longest line: 40 Hz, model 3 low ratio, the biggest size
    const double longest = r.sr / 40. / 0.617 * 1.5 + 8.;
    int n = 1;
    while (n < int(longest)) n <<= 1;
    for (auto& b : buf) b.assign(size_t(n), 0.f);
    mask = n - 1;
  }
  EnvSpec env(const HitParams&) const { return EnvSpec::asr(0.00001, 1., 0.01, 0.); }
  double t60(const HitParams& p) const
  {
    const bool m3 = int(std::lround(p.s[5])) == 3;
    const double sizeK = m3 ? linexp(p.s[0], 0.3, 3.5) : linexp(p.s[0], 0.5, 2.);
    return (m3 ? linexp(p.s[1], 0.04, 40.) : linexp(p.s[1], 0.05, 20.)) * sizeK;
  }
  double life(const HitParams& p) const { return 2. + 1.6 * t60(p); }

  void clearPlate()
  {
    for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f);
    for (int i = 0; i < N; ++i) d1x[i] = d1y[i] = lp[i] = tx[i] = ty[i] = 0.;
    for (auto& d : dome) d.clear();
    holeX = holeY = 0.;
    leak.clear();
    level = 0.;
  }
  void hit(VoiceCore& c, const HitParams& p, bool choke)
  {
    // the stick: tip material and angle from EXCITE, velocity from the key
    const double vel = clampd(p.amp / 0.8, 0., 1.25);
    const double ex = p.s[3];
    const double tip = clampd(ex / 0.75, 0., 1.);
    area = clampd((ex - 0.7) / 0.3, 0., 1.);
    exDur = linexp(tip, 0.00005, 0.0007) * (1.25 - 0.5 * std::min(vel, 1.)) * (1. + area * 1.5);
    exAmp = vel * std::sqrt(0.0002 / exDur) * (1. + area);
    exT = 0.;
    exOn = true;
    // where: edge (high modes) .. mid .. bell (low modes + dome)
    const double pos = clampd(p.s[6], 0., 1.);
    const bool hole = model != 3;
    double norm = 0.;
    for (int i = 0; i < N; ++i)
    {
      const double k = double(i) / double(N - 1);
      const double edge = 0.25 + 0.75 * k, mid = 0.85 + 0.15 * std::sin(double(i) * 2.3), bell = 1. - 0.85 * k;
      double w = pos < 0.5 ? linlin(pos * 2., edge, mid) : linlin((pos - 0.5) * 2., mid, bell);
      if (hole && i < 2) w *= 0.35; // the hole: no axisymmetric breathing mode
      w = w * (1. - area) + area;   // flat stick: the whole plate
      wIn[i] = w * kSgnIn[i];
      norm += w * w;
    }
    norm = 1. / std::sqrt(std::max(norm, 1e-9));
    for (auto& w : wIn) w *= norm;
    domeAmt = clampd((pos - 0.55) / 0.45, 0., 1.);
    for (auto& d : dome) d.clear();
    // choke: the plate is damped first (4 ms), then struck
    chokeT = clampd(p.s[8], 0.005, 2.);
    exDelay = 0.;
    if (choke)
    {
      chokeLeft = 0.004 * c.r.sr;
      exDelay = chokeLeft;
    }
    alive = true;
    quiet = 0;
  }
  void strike(VoiceCore& c, const HitParams& p)
  {
    model = std::clamp(int(std::lround(p.s[5])), 1, 3);
    clearPlate();
    wr = 0;
    damp = dampTo = 0.;
    chokeLeft = 0.;
    first = true;
    block(c, p);
    hit(c, p, false);
  }
  bool restrike(VoiceCore& c, const HitParams& p, bool choke)
  {
    hit(c, p, choke);
    return true;
  }
  bool first = true;

  void block(VoiceCore& c, const HitParams& p)
  {
    model = std::clamp(int(std::lround(p.s[5])), 1, 3);
    const bool m3 = model == 3;
    const double hz = clampd(p.hz, 40., 4000.);
    const double sizeK = m3 ? linexp(p.s[0], 0.3, 3.5) : linexp(p.s[0], 0.5, 2.);
    const double T = t60(p);
    const double b0 = clampd(linexp(p.s[2], 0.08, 0.00005) * std::sqrt(sizeK), 0., 0.7);
    // damping rate (1 / T60) added by the choke, the hand (key up) and the pressure
    const double hand = clampd(p.s[7], 0., 1.);
    const double press = clampd(p.touch, 0., 1.) * std::max(-p.touchDepth, 0.);
    double d = 0.;
    if (!p.gate) d = std::max(d, hand); // the key up is the CHOKE gate (HAND)
    d = std::max(d, press);
    dampTo = d;
    damp += (dampTo - damp) * 0.2;
    // a choke hit kills the plate in 4 ms, the hand / pressure damp it to -60 dB in CHOKE s
    const double dampRate = (chokeLeft > 0. ? 1. / 0.004 : 0.) + damp / chokeT;
    const double L0 = c.r.sr / hz * std::pow(sizeK, 0.25);
    const double* r = m3 ? kDisc : kAnn;
    const double spread = 1.;
    for (int i = 0; i < N; ++i)
    {
      const double L = clampd(L0 / std::pow(r[i], spread), 4., double(mask - 4));
      lenTo[i] = L;
      if (first) len[i] = L;
      lenStep[i] = (lenTo[i] - len[i]) / 16.;
      gain[i] = std::exp(kLog001 * L / c.r.sr * (1. / T + dampRate));
      tone[i] = clampd(b0 * L / L0, 0., 0.85);
    }
    first = false;
    dispA = m3 ? -0.35 : -0.55;
    nlAmt = clampd(p.s[4] * (m3 ? 0.75 : 0.55), 0., 0.75);
    holeC = m3 ? 0. : std::exp(-kTwoPi * hz * 0.6 / c.r.sr);
    static constexpr double kDome[3] = {1.52, 2.61, 3.93};
    for (int k = 0; k < 3; ++k) dome[k].set(clampd(hz * kDome[k], 40., 0.45 * c.r.sr), T * 0.8 / (1. + dampRate * T), c.r);
  }

  static void hadamard(double* x)
  {
    for (int h = 1; h < N; h <<= 1)
      for (int i = 0; i < N; i += h << 1)
        for (int j = i; j < i + h; ++j)
        {
          const double a = x[j], b = x[j + h];
          x[j] = a + b;
          x[j + h] = a - b;
        }
    for (int i = 0; i < N; ++i) x[i] *= 0.25;
  }
  // delay L (>= 1.5): integer part M, then a first order Thiran allpass for
  // the fraction d in [0.5, 1.5): exact phase delay at low frequencies, no
  // loss at any frequency (a lossy interpolator would darken every pass)
  double read(int i, double L)
  {
    const int M = int(std::floor(L - 0.5));
    const double d = L - double(M);
    const double eta = (1. - d) / (1. + d);
    const auto& b = buf[i];
    const double x0 = b[size_t((wr - M) & mask)];
    const double y = eta * x0 + tx[i] - eta * ty[i];
    tx[i] = x0;
    ty[i] = y;
    return y;
  }

  double tick(VoiceCore& c, const HitParams& p)
  {
    // the stick force
    double force = 0.;
    if (exDelay > 0.)
      exDelay -= 1.;
    else if (exOn)
    {
      const double ph = exT / exDur;
      if (ph >= 1.)
        exOn = false;
      else
      {
        const double sn = std::sin(kPi * ph);
        force = exAmp * sn * sn;
        if (area > 0.) force += area * exAmp * 0.25 * c.white() * sn; // the flat stick slaps
      }
      exT += c.r.inv;
    }
    if (chokeLeft > 0.) chokeLeft -= 1.;

    double v[N], u[N];
    double out = 0.;
    for (int i = 0; i < N; ++i)
    {
      len[i] += lenStep[i];
      const double x = read(i, len[i]);
      v[i] = x;
      out += kSgnOut[i] * x;
      // bending stiffness: dispersion allpass
      double y = dispA * x + d1x[i] - dispA * d1y[i];
      d1x[i] = x;
      d1y[i] = y;
      const double z = y;
      // TONE: frequency dependent loss, DECAY / SIZE / choke: loss gain
      lp[i] = (1. - tone[i]) * z + tone[i] * lp[i];
      u[i] = lp[i] * gain[i];
    }
    hadamard(u);
    // DEFORM: a thinner plate couples its modes nonlinearly. Each low line
    // turns with a high one by an angle that follows the product of the two:
    // the sum and difference frequencies appear (the energy climbs into the
    // crash wash), a rotation keeps the energy, nothing is added.
    if (nlAmt > 0.)
      for (int i = 0; i < N / 2; ++i)
      {
        const int j = N - 1 - i;
        const double th = nlAmt * std::tanh(nlGain * u[i] * u[j]);
        const double cs = std::cos(th), sn = std::sin(th);
        const double a = u[i], b = u[j];
        u[i] = cs * a - sn * b;
        u[j] = sn * a + cs * b;
      }
    // model 2: ghost transients, a crack whose edges collide when loud
    double ghost = 0.;
    if (model == 2)
    {
      // two lines meet at the crack: their states are rotated (energy kept),
      // the sudden change is the transient. Only when loud.
      crackLine = (crackLine + 7) & (N - 1);
      const int o = (crackLine + 5) & (N - 1);
      const double a = std::abs(v[crackLine]);
      if (a > 0.015 && c.rng.uni() < (a - 0.015) * 4.)
      {
        const double th = 0.35 + 0.5 * c.rng.uni(), cs = std::cos(th), sn = std::sin(th);
        const double ua = u[crackLine], ub = u[o];
        u[crackLine] = cs * ua - sn * ub;
        u[o] = sn * ua + cs * ub;
        ghost = u[crackLine] - ua;
      }
    }
    for (int i = 0; i < N; ++i)
      buf[i][size_t(wr & mask)] = float(u[i] + force * wIn[i]);
    wr = (wr + 1) & 0x3fffffff;

    double s = out * 0.25 + ghost * 0.2;
    if (domeAmt > 0.)
    {
      const double dm = (dome[0].process(force) + dome[1].process(force) * 0.7 + dome[2].process(force) * 0.45);
      s += dm * domeAmt * 0.06;
    }
    if (holeC > 0.)
    {
      // the hole: one-pole highpass at 0.6 x the pitch
      const double y = s - holeX + holeC * holeY;
      holeX = s;
      holeY = y;
      s = y;
    }
    s = leak.process(s) * 6.;
    // no VCA: the plate rings until it is silent (the gate only ends the voice)
    level = std::max(std::abs(s), level * 0.9995);
    if (!exOn && exDelay <= 0. && level < 1e-6)
      ++quiet;
    else
      quiet = 0;
    if (quiet > int(0.05 * c.r.sr)) alive = false;
    const double e = c.gate.next(c.gateSpec, alive, 0., 0.);
    c.env = alive ? 1. : e;
    return clip2(c.hatFilter(s * e, p), 0.95);
  }
};

// ---------------------------------------------------------------------------
// The wrapper: VCA envelope from the engine settings, filter strike, render loop

template <class T>
class Model final : public ModelBase
{
public:
  void prepare(const Rate& r) override { m.prepare(r); }
  void strike(VoiceCore& c, const HitParams& p) override
  {
    c.gateSpec = m.env(p);
    c.gate.start(c.gateSpec, p.touchTime, c.r.sr);
    c.filter.strike(p, c.r);
    c.impulseLeft = std::max(1, int(std::lround(2. * c.r.ref)));
    m.strike(c, p);
  }
  void render(VoiceCore& c, const HitParams& p, double* out, int n) override
  {
    c.gateSpec = m.env(p); // live settings, read by the envelope at each segment
    m.block(c, p);
    for (int i = 0; i < n; ++i) out[i] = m.tick(c, p);
  }
  bool restrike(VoiceCore& c, const HitParams& p, bool choke) override
  {
    if constexpr (requires { m.restrike(c, p, choke); })
    {
      c.gateSpec = m.env(p);
      c.gate.start(c.gateSpec, p.touchTime, c.r.sr);
      c.filter.strike(p, c.r);
      return m.restrike(c, p, choke);
    }
    else
      return false;
  }
  double life(const HitParams& p) const override { return m.life(p); }
  EnvSpec envelope(const HitParams& p) const override { return m.env(p); }

private:
  T m;
};

} // namespace

std::unique_ptr<ModelBase> makeModel(int e)
{
  switch (e)
  {
    case kDustHat: return std::make_unique<Model<DustHat>>();
    case kAdditiveRide: return makeAdditiveRide();
    case 0: return std::make_unique<Model<SquareHat<-6>>>();
    case 1: return std::make_unique<Model<NoiseHat>>();
    case 2: return std::make_unique<Model<PlaitsHatModel>>();
    case 3: return std::make_unique<Model<LorenzHat>>();
    case 4: return std::make_unique<Model<Hat606>>();
    case 5: return std::make_unique<Model<Hat707>>();
    case 6: return std::make_unique<Model<SquareHat<-7>>>();
    case 7: return std::make_unique<Model<Hat909>>();
    case 8: return std::make_unique<Model<PhysHat>>();
    case 9: return std::make_unique<Model<Sh4dHat>>();
    case 10: return std::make_unique<Model<EfmHat>>();
    case 11: return std::make_unique<Model<EfmCymbal>>();
    case 12: return std::make_unique<Model<GndHat>>();
    case 13: return std::make_unique<Model<RideAcoustic>>();
    case 14: return std::make_unique<Model<Ride808>>();
    case 15: return std::make_unique<Model<Ride909>>();
    case 16: return std::make_unique<Model<Ride707>>();
    case 17: return std::make_unique<Model<RideFm>>();
    case 18: return std::make_unique<Model<RidePlaits>>();
    case 19: return std::make_unique<Model<BraidsCy>>();
    case 20: return std::make_unique<Model<CrashAcoustic>>();
    case 21: return std::make_unique<Model<Crash808>>();
    case 22: return std::make_unique<Model<Crash909>>();
    case 23: return std::make_unique<Model<CrashFm>>();
    case 24: return std::make_unique<Model<CrashRise>>();
    case 25: return std::make_unique<Model<ModoHat>>();
    case 26: return std::make_unique<Model<ModoRide>>();
    case 27: return std::make_unique<Model<ModoCrash>>();
    default: return std::make_unique<Model<Crucible>>();
  }
}

} // namespace hht
