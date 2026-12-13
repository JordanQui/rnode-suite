#include "Voice.h"

#include <algorithm>
#include <cmath>

namespace e340
{

static inline double clampd(double x, double a, double b) { return x < a ? a : (x > b ? b : x); }
static inline double sq(double x) { return x * x; }
static inline double signedSq(double x) { return x * std::abs(x); }

void Voice::init(int index)
{
  Rng r;
  r.seed(340u + uint32_t(index) * 101u);
  tolTune = r.bi();
  tolScale = r.bi();
  tolCell = r.bi();
  tolGain = r.bi();
  warm.setTolerance(double(r.bi()), double(r.bi()));
  cloud.seed(17u + uint32_t(index) * 1009u);
  rng.seed(5u + uint32_t(index) * 7919u);
  orbit.strike(rng.bi());
  lorenz.strike(rng.bi());
}

void Voice::setRate(double hostSr, int os)
{
  sr = hostSr * double(os);
  bessel.setRate(sr, double(tolScale));
  warm.setRate(sr);
  gate.setRate(sr);
  reset();
}

void Voice::reset()
{
  on = held = key = sustained = dying = false;
  note = -1;
  env1.reset();
  env2.reset();
  bessel.reset();
  warm.reset();
  gate.reset();
  body.reset();
  shifter.reset();
  folder.reset();
  stEnv = stSlow = stS1 = stS2 = 0.f;
  dcX = dcM = lpFb = dcFb = cloudMono = loopOut = loopPeak = heard = bodyEnergy = 0.f;
  crHold = (f2)0.f;
  snap = true;
  cloud.snap();
}

void Voice::noteOn(const BlockContext& c, double pitch, float velocity, bool restart, bool glideFrom, double fromPitch)
{
  const double* p = c.p;
  tuned = pitch;
  pitchTarget = pitch;
  if (!on || !glideFrom) pitchNow = glideFrom ? fromPitch : pitch;
  if (!on)
  {
    // a voice that sleeps starts clean; a stolen one goes on from where it is
    bessel.reset();
    warm.reset();
    gate.reset();
    body.reset();
    shifter.reset();
    folder.reset();
    env1.reset();
    env2.reset();
    lpFb = dcFb = cloudMono = loopOut = dcX = dcM = 0.f;
    stSlow = stEnv = 0.f;
    snap = true;
    cloud.snap();
    sTouch = std::max(touch, c.globalTouch);
    sSlide = std::max(slide, c.globalSlide);
    sWheel = std::max(wheel, c.globalWheel);
    sBend = bend;
  }
  on = true;
  held = true;
  offPending = false;
  sinceOn = 0.;
  dying = false;
  dieGain = 1.f;
  rel = 1.f;
  if (!restart) return;
  vel = velocity;
  random = rng.bi();
  env1.on();
  env2.on();
  const int ph = int(std::lround(p[phaseMode]));
  if (ph > 0) cloud.setPhases(ph == 2);
  if (ph > 0) mPh = 0.;
  orbit.strike(rng.bi());
  stEnv = 1.f;
  stSlow = 1.f;
  stX = 0.31f + 0.05f * rng.uni();
  stHold = 0.f;
  stPh = 1.f;
}

// The gate lasts at least 2 ms: a pad sends note on and note off at the same
// instant, which released the envelopes before they had risen (a silent hit).
void Voice::noteOff()
{
  if (on && held && sinceOn < 0.002)
  {
    offPending = true;
    return;
  }
  offPending = false;
  held = false;
  env1.off();
  env2.off();
}

void Voice::kill()
{
  offPending = false;
  held = false;
  dying = true;
}

double Voice::order() const
{
  double s = 0., c = 0.;
  for (int i = 0; i < shownCount; ++i)
  {
    const double a = 2. * kPi * cloud.phase(i);
    s += std::sin(a);
    c += std::cos(a);
  }
  return std::sqrt(s * s + c * c) / double(shownCount);
}

// ---------------------------------------------------------------------------
void Voice::modOscBlock(const BlockContext& c, double hz, double rate)
{
  mWaveNow = int(std::lround(c.p[mWave]));
  const float t = float(clampd(hz / rate, 0., 0.45));
  if (snap) mInc = t;
  dMInc = (t - mInc) / float(c.n * c.os);
}

E340_INLINE float Voice::modOsc(float mul)
{
  const float inc = clampd(mInc * mul, -0.45f, 0.45f);
  mInc += dMInc;
  mPh += double(inc);
  bool wrapped = false;
  if (mPh >= 1.) { mPh -= 1.; wrapped = true; }
  else if (mPh < 0.) { mPh += 1.; wrapped = true; }
  const float t = float(mPh), d = std::max(std::abs(inc), 1e-7f);
  auto blep = [d](float x) { // 2-point residual of a unit jump at x = 0
    if (x < d) { x /= d; return x + x - x * x - 1.f; }
    if (x > 1.f - d) { x = (x - 1.f) / d; return x * x + x + x + 1.f; }
    return 0.f;
  };
  switch (mWaveNow)
  {
    case kModTri: return 1.f - 4.f * std::abs(t - 0.5f);
    case kModSaw: return 2.f * t - 1.f - blep(t);
    case kModSquare:
    {
      float t2 = t + 0.5f;
      if (t2 >= 1.f) t2 -= 1.f;
      return 0.8f * ((t < 0.5f ? 1.f : -1.f) + blep(t) - blep(t2));
    }
    case kModLorenz: lorenz.advance(std::abs(inc), 28.f); return lorenz.outX();
    case kModNoise:
      if (wrapped) mHeld = rng.bi();
      return mHeld;
    default: return sinCycle((f2)(t - 0.5f)).x * -1.f;
  }
}

// ---------------------------------------------------------------------------
void Voice::render(const BlockContext& c, d2* bus)
{
  const double* p = c.p;
  const int m = c.n * c.os;
  const float k = 1.f / float(m);
  const double dt = double(c.n) / c.hostSr;
  auto pi = [p](int id) { return int(std::lround(p[id])); };
  sinceOn += dt;
  if (offPending && sinceOn >= 0.002) noteOff();

  // --- controllers, 5 ms; a released note keeps its last expression ---------
  const float sm = float(1. - std::exp(-dt / 0.005));
  sBend += double(sm) * (double(bend) * p[mpeBendRange] - sBend);
  if (held || sustained)
  {
    sTouch += sm * (std::max(touch, c.globalTouch) - sTouch);
    sSlide += sm * (std::max(slide, c.globalSlide) - sSlide);
    sWheel += sm * (std::max(wheel, c.globalWheel) - sWheel);
  }

  // --- envelope 2 and the orbit, per block -----------------------------------
  env2.set(p[e2a], p[e2d], p[e2s] / 100., p[e2r], pi(e2c) == 1, c.hostSr);
  for (int i = 0; i < c.n; ++i) env2.tick();
  const float rho = Orbit::rhoOf(p[oRegime] / 100.);
  orbit.advance(float(p[oRate] * dt), rho);

  source[kSrcLfo1] = c.lfo[0];
  source[kSrcLfo2] = c.lfo[1];
  for (int i = 0; i < 2; ++i)
    if (c.lfoSh[i])
    {
      if (c.shCount[i] != lastSh[i]) { lastSh[i] = c.shCount[i]; shValue[i] = rng.bi(); }
      source[size_t(i)] = shValue[i];
    }
  source[kSrcEnv2] = env2.v;
  source[kSrcOrbitX] = orbit.outX();
  source[kSrcOrbitZ] = orbit.outZ(rho);
  source[kSrcVel] = vel;
  source[kSrcKey] = float((tuned - 60.) / 36.);
  source[kSrcRandom] = random;
  source[kSrcTouch] = sTouch;
  source[kSrcSlide] = sSlide;
  source[kSrcWheel] = sWheel;
  source[kSrcBreath] = c.breath;
  source[kSrcFoot] = c.foot;

  // --- matrix -------------------------------------------------------------------
  double mod[kNumDests]{};
  double vca = 1., hold = 0.;
  for (int i = 0; i < c.numCells; ++i)
  {
    const auto& cell = c.cells[i];
    const float v = source[size_t(cell.src)];
    if ((cell.src == kSrcBreath || cell.src == kSrcFoot) && v < 0.f) continue; // a pedal that never sent anything
    if (cell.dst == kDstVca) // + opens, - closes
    {
      const double u = sourceIsBipolar(cell.src) ? clampd(0.5 + 0.5 * double(v), 0., 1.) : double(v), a = double(cell.amt);
      vca *= a >= 0. ? 1. - a + a * u : 1. + a * u;
    }
    else if (cell.dst == kDstHold) hold = std::max(hold, std::abs(double(cell.amt)) * std::max(0., double(v)));
    else if (cell.dst == kDstPitch || cell.dst == kDstMod) mod[cell.dst] += signedSq(double(cell.amt)) * double(v);
    else mod[cell.dst] += double(cell.amt) * double(v);
  }

  // --- strike: the slow half moves pitch and chaos ----------------------------------
  const double stTau = p[stDecay];
  const float slow = stSlow;
  stSlow *= float(std::exp(-dt / (2.5 * stTau)));
  if (stSlow < 1e-5f) stSlow = 0.f;

  // --- pitch: the analog CV path drifts a little, the eight NCOs never do (one crystal) ---
  const double gl = glideSeconds(p[glide]);
  pitchNow += (gl > 0.0005 ? 1. - std::exp(-dt * 4. / gl) : 1.) * (pitchTarget - pitchNow);
  drift += dt * 0.15 * -drift + 0.02 * std::sqrt(dt) * double(rng.bi());
  jitter += (1. - std::exp(-dt * 150.)) * (double(rng.bi()) - jitter);
  const double cvError = 0.02 * double(tolTune) + 0.0006 * double(tolScale) * (pitchNow - 60.) + drift + 0.004 * jitter;
  const double semis = pitchNow + p[coarse] + p[fine] + sBend + c.bendSemis + 24. * mod[kDstPitch] + cvError
                       + p[stDrop] * double(slow);
  const double hz = 440. * std::exp2((clampd(semis, -60., 150.) - 69.) / 12.);
  shownHz = hz;

  // --- cloud --------------------------------------------------------------------------
  Cloud::Target t;
  t.inc = hz / sr;
  t.spread01 = clampd(p[spread] / 10. + mod[kDstSpread], 0., 1.);
  t.chaos01 = clampd(p[chaos] / 10. + mod[kDstChaos] + p[stChaos] / 100. * double(slow), 0., 1.);
  t.bw01 = clampd(p[chaosBw] / 10. + mod[kDstChaosBw], 0., 1.);
  t.bwSmooth = pi(bwLaw) == 1;
  t.law = pi(law);
  t.count = 2 << pi(density);
  shownCount = t.count;
  t.ring = pi(chaosSrc) == 1;
  t.force01 = p[force] / 100.;
  t.corr = p[corr] / 100.;
  t.lock = clampd(p[lock] / 100. + mod[kDstLock], -1., 1.);
  t.width = p[width] / 100.;
  t.splitOutputs = pi(outputRoute) == 1;
  t.saw = p[sawLevel] / 100.;
  t.sine = p[sineLevel] / 100.;
  cloud.block(t, sr, m);

  // --- second oscillator -----------------------------------------------------------------
  const double mp = (pi(mKey) == 1 ? hz : 130.8127827) * p[mRatio] * std::exp2(p[mFine] / 1200. + 4. * mod[kDstMod]);
  modOscBlock(c, mp, sr);
  const bool syncOn = pi(syncMode) == 1;

  rFm.to(5. * p[fmAmt] / 10., k, snap); // +-5 V into 1 V / octave
  rPm.to(2.5 * sq(clampd(p[pm] / 100. + mod[kDstPm], 0., 1.)), k, snap);
  rLin.to(8. * sq(clampd(p[fmLin] / 100. + mod[kDstFmLin], 0., 1.)), k, snap);
  rRing.to(clampd(p[ring] / 100. + mod[kDstRing], 0., 1.), k, snap);
  rXm.to(6. * sq(p[xmod] / 100.), k, snap);
  rMod.to(p[modLevel] / 100., k, snap);
  const double fbk = clampd(p[fb] / 100. + mod[kDstFb], -1., 1.);
  rFb.to(1.1 * signedSq(fbk), k, snap);
  const bool needMod = syncOn || rFm.v > 0.f || rFm.d != 0.f || rPm.v > 0.f || rPm.d != 0.f || rLin.v > 0.f || rLin.d != 0.f
                       || rRing.v > 0.f || rRing.d != 0.f || rMod.v > 0.f || rMod.d != 0.f;
  const bool expFm = rFm.v > 0.f || rFm.d != 0.f;
  const bool fbOn = std::abs(rFb.v) > 1e-7f || rFb.d != 0.f;

  // --- spectrum ------------------------------------------------------------------------------
  const double f01 = clampd(p[fold] / 100. + mod[kDstFold], 0., 1.);
  rFold.to(1.2 + 14. * f01 * f01, k, snap); // radians per unit: up to five folds
  rFoldW.to(std::min(1., f01 * 12.), k, snap);
  rBias.to(p[symm] / 100. * 0.5 * kPi, k, snap);
  const bool fold_ = rFoldW.v > 0.f || rFoldW.d != 0.f;
  if (fold_ && !foldOn) folder.reset();
  foldOn = fold_;
  rShift.to(p[shiftMix] / 100., k, snap);
  const bool sh = rShift.v > 0.f || rShift.d != 0.f;
  if (sh && !shiftOn) shifter.reset();
  shiftOn = sh;
  if (shiftOn) shifter.set(shiftHz(clampd(p[shift] + 100. * mod[kDstShift], -100., 100.)), sr);
  const double cr = p[crush] / 100.;
  const bool crushOn = !t.splitOutputs && cr > 0.002;
  const float crInc = float(std::min(1., 48000. * std::pow(0.02, cr) / sr)), bits = float(std::exp2(15. - 11. * cr)), invBits = 1.f / bits;

  // --- gate ------------------------------------------------------------------------------------
  env1.set(p[e1a], p[e1d], p[e1s] / 100., p[e1r], pi(e1c) == 1, sr);
  const int mode = pi(gMode);
  gate.setVactrol(p[gVac] / 100., double(tolCell));
  const double open = clampd(p[gOpen] / 100. + mod[kDstGate] + 0.0012 * (pitchNow - 60.), 0., 1.);
  rOpen.to(60. * std::exp2(8.25 * open), k, snap);
  const double va = p[velAmp] / 100.;
  rAmp.to(vca * (1. - va + va * sq(double(vel))) * (1. + 0.03 * double(tolGain)), k, snap);
  rHold.to(hold, k, snap);
  const float drv = float(std::pow(10., p[drive] / 20.)), undo = std::pow(drv, -0.75f);
  const float relK = float(1. - std::exp(-5. / (p[e1r] * sr)));

  // --- body ---------------------------------------------------------------------------------------
  const double b01 = clampd(p[bMix] / 100. + mod[kDstBody], 0., 1.);
  rDry.to(std::cos(0.5 * kPi * b01), k, snap);
  rWet.to(std::sin(0.5 * kPi * b01), k, snap);
  const bool bd = rWet.v > 0.0005f || rWet.d != 0.f;
  if (bd && !bodyOn) { body.reset(); bodyTick = 0; }
  bodyOn = bd;
  if (bodyOn && (bodyTick++ & 1) == 0)
  {
    double f[8];
    const double base = 440. * std::exp2((clampd(pitchNow + p[coarse] + p[fine] + sBend + c.bendSemis + 24. * mod[kDstPitch] + p[bTune], -60., 150.) - 69.) / 12.) / sr;
    const int shape = pi(bShape);
    for (int i = 0; i < 8; ++i)
      f[i] = base * (shape == kBodyCloud ? spreadRatio(t.law, i, t.spread01) : Body::ratio(shape, i));
    body.set(f, p[bDecay], p[bDamp] / 100., sr, p[width] / 100., m);
  }

  // --- strike ---------------------------------------------------------------------------------------
  const float stLvl = float(sq(p[stLevel] / 100.) * 3.2 * (1. - va + va * double(vel)));
  const bool strikeOn = stLvl > 0.f && stEnv > 1e-5f;
  const int stType = pi(stMode);
  const float stK = float(std::exp(-1. / (stTau * sr)));
  const float stG = tanWarp(float(std::min(p[stTone], 0.42 * sr)), float(kPi / sr)), stA = 1.f / (1.f + stG * (stG + 1.1f));
  const float stRate = float(std::min(1., p[stTone] * 1.7 / sr));
  // white noise and the fall of a grain: the same sound at every rate (96 kHz = 1)
  const float stWhite = float(std::sqrt(sr / 96000.)), stFall = float(std::pow(0.9, 96000. / sr));

  const float fbLp = float(1. - std::exp(-2. * kPi * p[fbTone] / sr)), fbDc = float(1. - std::exp(-2. * kPi * 12. / sr));
  const float level = 1.7f;
  const float dieK = float(std::exp(-1. / (0.0015 * sr)));
  float peak = 0.f, loopPk = 0.f;

  for (int i = 0; i < m; ++i)
  {
    // --- what plays into the phases -------------------------------------------
    float mo = 0.f, mul = 1.f, phm = 0.f, syncAt = -1.f;
    if (needMod)
    {
      const float x = rXm.next();
      // both linear FM inputs are AC coupled: with DC, the two oscillators can
      // hold each other at 0 Hz for ever
      dcX += fbDc * (cloudMono - dcX);
      mo = modOsc(1.f + x * (cloudMono - dcX));
      if (syncOn && mo > 0.05f && mLast <= 0.05f) syncAt = clampd((mo - 0.05f) / std::max(mo - mLast, 1e-6f), 0.f, 1.f); // +0.25 V
      mLast = mo;
      if (expFm) mul = exp2Fast(rFm.next() * mo);
      dcM += fbDc * (mo - dcM);
      mul += rLin.next() * (mo - dcM);
      phm = rPm.next() * mo;
    }
    if (fbOn) phm += rFb.next() * loopOut;

    f2 x = cloud.tick(mul, phm, syncAt);
    x *= level;
    cloudMono = 0.5f * (x.x + x.y);

    // --- converters of the module --------------------------------------------------
    if (crushOn)
    {
      crPh += crInc;
      if (crPh >= 1.f)
      {
        crPh -= 1.f;
        crHold = __builtin_elementwise_roundeven(x * bits) * invBits;
      }
      x = crHold;
    }
    x = bessel.process(x);
    if (t.splitOutputs)
    {
      float envelope = env1.tick();
      if (!held) rel -= relK * rel;
      envelope = std::max(envelope, rHold.next() * rel);
      x *= envelope * rAmp.next() / level;
      if (dying) { dieGain *= dieK; x *= dieGain; }
      stEnv = bodyEnergy = loopOut = 0.f;
      peak = std::max(peak, std::max(std::abs(x.x), std::abs(x.y)));
      bus[i] += (d2){double(x.x), double(x.y)};
      continue;
    }

    // --- spectrum ---------------------------------------------------------------------
    if (needMod)
    {
      x += mo * rMod.next() * 0.7f;
      const float r = rRing.next();
      x = x * (1.f - r) + x * (r * mo * 1.4f);
    }
    if (shiftOn)
    {
      const float w = rShift.next();
      x += w * (shifter.process(x) - x);
    }
    if (foldOn)
    {
      const float g = rFold.next(), b = rBias.next(), w = rFoldW.next();
      x += w * (0.62f * folder.process(x, g, b) - x);
    }

    // --- op-amp, capacitor, low pass gate ------------------------------------------------
    x = warm.process(x, drv, undo);
    float e = env1.tick();
    if (!held) rel -= relK * rel;
    const float h = rHold.next() * rel;
    e = std::max(e, h);
    x = gate.process(x, e, rOpen.next(), mode) * rAmp.next();

    // --- strike ------------------------------------------------------------------------------
    if (strikeOn)
    {
      float s;
      switch (stType)
      {
        case kStrNoise: s = rng.bi() * stWhite * stEnv; break;
        case kStrCrackle: // logistic map, held: grains that never repeat
          stPh += stRate;
          if (stPh >= 1.f) { stPh -= 1.f; stX = 3.93f * stX * (1.f - stX); stHold = 2.f * stX - 1.f; }
          s = stHold * std::abs(stHold) * stEnv * 1.3f;
          break;
        case kStrScatter: // a handful of grains, fewer and fewer
          stHold *= stFall;
          if (rng.uni() < stRate * 0.12f * stEnv) stHold = rng.bi() * 3.f;
          s = stHold * std::sqrt(stEnv);
          break;
        default: s = stEnv * 1.2f; break;
      }
      stEnv *= stK;
      const float v3 = s - stS2, v1 = stA * (stS1 + stG * v3), v2 = stS2 + stG * v1;
      stS1 = 2.f * v1 - stS1;
      stS2 = 2.f * v2 - stS2;
      x += (stLvl * (stType == kStrClick ? 1.8f : 1.1f)) * v1; // band pass: the click leaves no DC behind
    }

    // --- body ------------------------------------------------------------------------------------
    if (bodyOn)
    {
      const f2 b = body.process(0.5f * (x.x + x.y));
      x = x * rDry.next() + b * rWet.next();
    }

    // --- back to the phases -----------------------------------------------------------------------
    if (fbOn)
    {
      const float mono = 0.5f * (x.x + x.y);
      dcFb += fbDc * (mono - dcFb);
      lpFb += fbLp * (mono - dcFb - lpFb);
      loopOut = tanhP((f2)(2.2f * lpFb)).x;
      loopPk = std::max(loopPk, std::abs(loopOut));
    }
    if (dying)
    {
      dieGain *= dieK;
      x *= dieGain;
    }
    peak = std::max(peak, std::max(std::abs(x.x), std::abs(x.y)));
    bus[i] += (d2){double(x.x), double(x.y)};
  }
  // ramps that were not walked land where they should
  for (Ramp* r : {&rPm, &rFm, &rLin, &rRing, &rXm, &rFb, &rFold, &rFoldW, &rBias, &rOpen, &rAmp, &rHold, &rMod, &rDry, &rWet, &rShift})
    r->v = std::abs(r->v) < 1e-9f ? 0.f : r->v;
  if (!needMod) { for (Ramp* r : {&rPm, &rFm, &rLin, &rRing, &rXm, &rMod}) r->v = 0.f; }
  if (needMod && !expFm) rFm.v = 0.f;
  if (!fbOn) { rFb.v = 0.f; loopOut = 0.f; }
  if (!foldOn) rFoldW.v = 0.f;
  if (!shiftOn) rShift.v = 0.f;
  if (!bodyOn) { rWet.v = 0.f; rDry.v = 1.f; }
  snap = false;

  bodyEnergy = bodyOn && !t.splitOutputs ? body.measure() : 0.f;
  loopPeak = std::max(loopPk, loopPeak * 0.97f);
  heard = std::max(peak, heard * 0.9f);
  if (!std::isfinite(peak)) // never seen; the note is lost, not the session
  {
    reset();
    return;
  }
  if (dying ? dieGain < 1e-3f : (env1.stage == Envelope::kIdle && (t.splitOutputs || gate.level() < 1e-4f) && rel < 1e-3f && heard < 3e-5f))
  {
    on = held = dying = false;
    note = -1;
    env1.reset();
    env2.reset();
  }
}

} // namespace e340
