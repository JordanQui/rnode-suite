#include "Voice.h"

#include <algorithm>

namespace snr
{

namespace
{
// Plaits analog snare drum: mode ratios of its body
constexpr real kMiRatios[5] = {1.0, 2.0, 3.18, 4.16, 5.62};
// how well each membrane mode radiates (the (0,n) modes move air in phase)
constexpr real kRadiation[kMembraneModes] = {1.0, 0.55, 0.45, 0.8, 0.4, 0.5, 0.3, 0.35, 0.6, 0.25};
// resonant head: its three first modes and how much each moves the wires
constexpr real kResoRatios[3] = {1.0, 1.593, 2.295};
constexpr real kResoW[3] = {1.0, -0.6, 0.4};
// wooden shell and metal hoop (fixed by the drum's size: they follow the
// keys, not TUNE)
constexpr real kShellHz[2] = {520.0, 1210.0};
constexpr real kShellW[2] = {1.0, 0.6};
constexpr real kHoopHz = 1650.0;
constexpr real kHoopRatios[3] = {1.0, 2.76, 4.72};
constexpr real kHoopW[3] = {1.0, 0.7, 0.5};

// air column: share of the stick impulse reaching the resonant head
constexpr real kAir = 0.5;

// output levels, calibrated with snr_render (full hit, factory defaults
// around -6 dBFS, body and snares in balance)
constexpr real kBodyNorm[kNumHeadModels] = {0.55, 0.5, 0.5, 0.62, 0.42, 0.55};
constexpr real kWireNorm[kNumWireModels] = {1.0, 1.9, 1.4};
constexpr real kSnapNorm = 1.2;
constexpr real kCrackNorm = 0.5;
constexpr real kShellNorm = 0.45;
constexpr real kRimNorm = 0.3;
} // namespace

void Voice::prepare(uint32_t seed)
{
  rng.s = seed | 1u;
  setRate(48000.0);
}

void Voice::setRate(real sampleRate)
{
  sr = sampleRate;
  // white noise spreads over the whole (oversampled) band: keep the level of
  // what falls in the audio band independent of the engine rate
  noiseGain = 0.9 * std::sqrt(sr / 48000.0);
  reset();
}

void Voice::reset()
{
  for (auto& m : head) m.reset();
  for (auto& m : reso) m.reset();
  for (auto& m : shellM) m.reset();
  for (auto& m : hoop) m.reset();
  vco1.reset();
  vco2.reset();
  fmPhaseC = fmPhaseM = 0.0;
  noiseBp.reset();
  wireHp.reset();
  wireLp.reset();
  springHp.reset();
  springLp.reset();
  crackBp.reset();
  snapHp.reset();
  comb.reset();
  springLine.reset();
  penv = oscEnv1 = oscEnv2 = idxEnv = noiseEnv = snapEnv = rattle = resoEnv = crackEnv = 0.0;
  gateEnv = heldEnv = hitEnv = touchSm = 0.0;
  pulsePos = pulseLen = 1;
  chargeLeft = 0;
  pendingLeft = 0;
  hitAmp = 0.0;
  wireGainSm = -1.0;
  isIdle = true;
  livePartials = 0;
}

void Voice::hit(const real* p, real velocity, real flamSeconds)
{
  if (pendingLeft > 0) // a flam was waiting: it lands now
  {
    pendingLeft = 0;
    strike(p, pendingVel);
  }
  if (flamSeconds > 0.0)
  {
    // the grace note: a soft hit just before the stroke
    strike(p, velocity * 0.45);
    pendingLeft = std::max(1, int(flamSeconds * sr));
    pendingVel = velocity;
  }
  else
    strike(p, velocity);
}

void Voice::strike(const real* p, real velocity)
{
  const real v = clip(velocity, 0.0, 1.0);
  const real soft = 1.0 - v;
  // MDM1 velocity modulation: at full velocity the parameter sits at its
  // fader, softer hits move it by -depth (bipolar, +-100 % = the whole travel)
  auto velMod = [&](int id, int depthId) {
    const auto& d = paramDefs()[size_t(id)];
    return clip(p[id] - p[depthId] / 100.0 * soft * (d.max - d.min), d.min, d.max);
  };
  const real sens = clip(p[velLevel] / 100.0, 0.0, 1.0);
  hitAmp = (1.0 - sens) + sens * std::pow(v, 1.2);
  const real dAmt = clip(p[drift] / 100.0, 0.0, 1.0);
  const real rimAmt = clip(p[rim] / 10.0, 0.0, 1.0);
  // the stick: harder with velocity (MDM1 depth), a rimshot is a harder blow
  hard = clip(velMod(stick, velStick) / 10.0 + 0.15 * rimAmt + rng.next() * 0.05 * dAmt, 0.0, 1.0);
  bendSt = bendSemis(velMod(bend, velBend));
  snappyHit = faderGain(velMod(snappy, velSnappy));
  // strike radius: COLOR, pushed to the edge by a rimshot, never twice the same
  radius = clip(0.08 + 0.84 * clip(p[color] / 10.0, 0.0, 1.0) + 0.2 * rimAmt + rng.next() * 0.04 * dAmt,
                  0.02, 0.97);
  pitchJit = 1.0 + rng.next() * 0.004 * dAmt;
  decayJit = 1.0 + rng.next() * 0.06 * dAmt;
  pan = rng.next() * clip(p[spread] / 100.0, 0.0, 1.0);

  // contact: raised cosine force pulse of the stick, area = hit strength
  pulseLen = std::max(1, int(std::lround(stickWidth(hard * 10.0) * sr)));
  pulsePos = 0;
  pulseNorm = 2.0 / real(pulseLen);
  // envelopes of the oscillator / noise models charge during the contact
  chargeLeft = std::max(pulseLen, int(0.0004 * sr));
  chargeCoef = 1.0 - std::exp(-3.0 / real(chargeLeft));

  const int m = int(std::lround(p[snr::model])); // (the member 'model' shadows the id)
  if ((m == kHead909 || m == kHeadFm) && oscEnv1 < 0.02)
  {
    // quiet: the oscillators start from zero (same attack on every hit)
    vco1.reset();
    vco2.reset();
    fmPhaseC = fmPhaseM = 0.0;
  }
  penv = 1.0; // the head is stretched again
  idxEnv = 1.0;
  hitEnv = 1.0;
  isIdle = false;
}

// ===========================================================================

void Voice::updateCoefficients(const real* p, real kbdSemis)
{
  model = std::clamp(int(std::lround(p[snr::model])), 0, kNumHeadModels - 1);
  wireModel = std::clamp(int(std::lround(p[snr::wireModel])), 0, kNumWireModels - 1);
  const real blockDt = real(kSub) / sr;
  const real keyRatio = std::exp2(kbdSemis / 12.0);
  const real dAmt = clip(p[drift] / 100.0, 0.0, 1.0);
  // the circuits wander with the temperature, much less so the drums
  const bool circuit = model == kHead808 || model == kHead909 || model == kHeadFm || model == kHeadRing;
  const real therm = thermal.render(0.15 * blockDt, rng) * 0.006 * dAmt * (circuit ? 1.0 : 0.3);
  const real bendRatio = std::exp2(bendSt * penv / 12.0);
  f0 = tuneHz(p[tune]) * keyRatio * pitchJit * (1.0 + therm);
  f0Now = f0 * bendRatio;

  const real mu = clip(p[muffle] / 100.0, 0.0, 1.0);
  const real damp = 1.0 / (1.0 + 4.0 * mu); // muffling shortens everything,
  const real hiDamp = 1.5 * mu;            // the overtones even more
  const real t40 = decayTime40(p[decay]) * decayJit;
  const real tau = t40 / kLn100 * damp;
  const real c = clip(p[color] / 10.0, 0.0, 1.0), t = clip(p[tension] / 10.0, 0.0, 1.0);
  penvDec = std::exp(-1.0 / (bendTau(p[bendTime]) * sr));

  // --- batter head -----------------------------------------------------------
  switch (model)
  {
    case kHead808:
    {
      // two bridged-T resonators; the transistor bias moves with the swing:
      // the pitch rises with the amplitude and falls back as it decays
      const real ratio = 1.4 + 0.6 * t;
      const real nl0 = 1.0 + 0.07 * std::min(head[0].mag2(), real(2.0));
      const real nl1 = 1.0 + 0.05 * std::min(head[1].mag2(), real(2.0));
      headHz[0] = f0Now * nl0;
      headHz[1] = f0Now * ratio * nl1;
      head[0].set(headHz[0], tau, sr);
      head[1].set(headHz[1], tau * 0.55, sr);
      headW[0] = 1.0 - 0.7 * c;
      headW[1] = 0.3 + 0.7 * c;
      headCount = 2;
      break;
    }
    case kHeadMi:
    {
      const real stretch = 0.88 + 0.24 * t;
      const real g = 0.2 + 0.7 * c;
      real w = 1.0;
      for (int k = 0; k < 5; ++k)
      {
        const real r = 1.0 + (kMiRatios[k] - 1.0) * stretch;
        headHz[k] = f0Now * r;
        head[k].set(headHz[k], tau / (1.0 + 0.55 * real(k)) / std::pow(r, hiDamp), sr);
        headW[k] = k == 0 ? 1.0 : 0.9 * w;
        w *= g;
      }
      headCount = 5;
      break;
    }
    case kHeadModal:
    {
      // membrane modes (Bessel zeros), stretched by the stiffness of the head,
      // each split in two by its coupling with the resonant head (strongest
      // when both heads are tuned alike), weighted by the mode shape at the
      // strike radius (centre: only the (0,n) modes) and by how they radiate
      const real stiff = 0.004 * p[tension];
      const real rr = resoRatio(p[resoHead]);
      const real close = std::exp(-((rr - 1.0) / 0.15) * ((rr - 1.0) / 0.15));
      const real split = 0.003 + 0.03 * close;
      const real expo = 0.7 + 0.06 * p[tension] + hiDamp;
      for (int k = 0; k < kMembraneModes; ++k)
      {
        const real r = real(kMembrane[k].zero / kMembrane[0].zero);
        const real f = f0Now * r * (1.0 + stiff * r * r);
        const real tk = tau * 0.95 / std::pow(r, expo);
        const real w = real(besselJ(kMembrane[k].m, kMembrane[k].zero * double(radius))) * kRadiation[k];
        headHz[2 * k] = f * (1.0 - split);
        headHz[2 * k + 1] = f * (1.0 + split);
        head[2 * k].set(headHz[2 * k], tk, sr);
        head[2 * k + 1].set(headHz[2 * k + 1], tk, sr);
        headW[2 * k] = headW[2 * k + 1] = 0.5 * w;
      }
      headCount = kHeadModes;
      break;
    }
    case kHeadRing:
    {
      headHz[0] = f0Now;
      headHz[1] = f0Now * (1.0 + 0.8 * t);
      head[0].set(headHz[0], tau, sr);
      head[1].set(headHz[1], tau * 0.75, sr);
      headW[0] = headW[1] = 0.5;
      ringMix = c;
      headCount = 2;
      break;
    }
    case kHead909:
    {
      f1Hz = f0Now;
      f2Hz = f0Now * (1.3 + 0.6 * t);
      vco2Gain = 0.1 + 0.9 * c;
      oscDec1 = std::exp(-1.0 / (tau * sr));
      oscDec2 = std::exp(-1.0 / (0.6 * tau * sr));
      headCount = 0;
      break;
    }
    case kHeadFm:
    {
      f1Hz = f0Now;
      f2Hz = f0 * (1.0 + 4.0 * t); // the modulator does not bend
      fmIndex = 6.0 * c * std::sqrt(c);
      oscDec1 = std::exp(-1.0 / (tau * sr));
      idxDec = std::exp(-1.0 / ((0.003 + 0.1 * t40) * damp * sr));
      headCount = 0;
      break;
    }
    default: break;
  }

  // --- resonant head: rings with the air pushed by the stroke, driven by the
  // batter head (normalised so that its resonant gain stays bounded)
  {
    const real rr = resoRatio(p[resoHead]);
    const real t40r = wireModel == kWireWires ? wireTime40(p[wireDecay]) * decayJit : t40 * 0.8;
    const real tauR = t40r / kLn100 * std::sqrt(damp); // the muffling is on the batter head
    for (int k = 0; k < 3; ++k)
    {
      resoHz[k] = f0 * rr * kResoRatios[k];
      reso[k].set(resoHz[k], tauR / std::pow(kResoRatios[k], 0.8 + hiDamp), sr);
    }
    resoCouple = 2.5 * (1.0 - std::exp(-1.0 / (tauR * sr)));
    resoAudible = (model == kHeadModal || model == kHeadMi) ? 0.35 : 0.0;
  }

  // --- snares ---------------------------------------------------------------
  const real wt = clip(p[wireTension] / 10.0, 0.0, 1.0), wtone = clip(p[wireTone], 0.0, 10.0);
  const real tauW = wireTime40(p[wireDecay]) * decayJit / kLn100 * damp;
  noiseDec = std::exp(-1.0 / (tauW * sr));
  switch (wireModel)
  {
    case kWireNoise:
    {
      const real fc = std::min(800.0 * std::exp2(0.45 * wtone), 18000.0);
      const real q = 0.4 + 2.5 * wt;
      noiseBp.set(fc, q, sr);
      // a narrower band carries less noise power: keep the level
      noiseBpGain = std::sqrt(q / 1.65) * std::pow(4500.0 / fc, 0.25);
      break;
    }
    case kWireWires:
    {
      // tight wires need a bigger swing of the head to rattle, and slap back
      // sooner
      rattleInv = 1.0 / (0.01 + 0.28 * wt * wt);
      ratAtk = 1.0 - std::exp(-1.0 / (0.0002 * sr));
      ratRel = 1.0 - std::exp(-1.0 / ((0.004 + 0.016 * (1.0 - wt)) * sr));
      resoEnvRel = std::exp(-1.0 / (0.008 * sr)); // holds over a period of the head
      chop = 0.3 + 0.5 * wt;                     // tight wires slap more distinctly
      combDelay = clip(sr / (f0 * (2.0 + 5.0 * wt)), 2.0, 8000.0);
      combFb = 0.35 + 0.3 * wt;
      wireHp.set(300.0 * std::exp2(0.35 * wtone), 0.7, sr);
      // thin steel: nothing much above ~9-13 kHz, only breath
      wireLp.set(std::min(4000.0 * std::exp2(0.17 * wtone), 14000.0), 0.7, sr);
      break;
    }
    case kWireSpring:
    {
      for (int k = 0; k < 6; ++k) springBase[k] = clip(1.0 / (f0 * (1.0 + real(k) * 0.21)), 0.0001, 0.008) * sr;
      springDepth = (0.0006 + 0.0025 * wt) * sr;
      springRate = 20.0 * std::exp2(4.0 * wt) / sr;
      springHp.set(400.0 * std::exp2(0.4 * wtone), 0.7, sr);
      springLp.set(std::min(5000.0 * std::exp2(0.15 * wtone), 16000.0), 0.6, sr);
      break;
    }
    default: break;
  }

  // --- crack: the batter head modes above the tenth are too dense to tell
  // apart; they come out as a band of noise struck by the stick, brighter for
  // a hard stick, a tight head and a strike near the edge (acoustic heads)
  {
    const real amt = model == kHeadModal ? 1.0 : model == kHeadMi ? 0.5 : 0.0;
    crackBp.set(clip(f0 * (8.0 + 6.0 * t) * (0.8 + 0.6 * hard), 800.0, 12000.0), 0.9, sr);
    crackDec = std::exp(-1.0 / ((0.004 + 0.018 * (1.0 - mu)) * (0.7 + 0.6 * t) * sr));
    crackGain = amt * kCrackNorm * (0.3 + 0.7 * hard) * (0.4 + 0.6 * radius) * faderGain(p[body]);
  }

  // --- stick click, shell, hoop ----------------------------------------------
  snapHp.set(2000.0 + 6000.0 * hard, 0.7, sr);
  snapDec = std::exp(-1.0 / ((0.0008 + 0.003 * (1.0 - hard)) * sr));
  const real sh = clip(p[shell] / 100.0, 0.0, 1.0);
  const real tauS = (0.012 + 0.06 * sh) * damp;
  for (int k = 0; k < 2; ++k)
  {
    shellHz[k] = kShellHz[k] * keyRatio;
    shellM[k].set(shellHz[k], tauS / std::sqrt(real(k + 1)), sr);
  }
  shellCouple = 2.0 * (1.0 - std::exp(-1.0 / (tauS * sr)));
  for (int k = 0; k < 3; ++k) hoop[k].set(kHoopHz * kHoopRatios[k] * keyRatio, 0.035 / std::sqrt(kHoopRatios[k]), sr);

  // --- levels -----------------------------------------------------------------
  bodyGain = faderGain(p[body]) * kBodyNorm[model];
  wireTarget = snappyHit * kWireNorm[wireModel];
  snapGain = faderGain(p[snap]) * kSnapNorm;
  shellGain = sh * kShellNorm;
  rimGain = faderGain(p[rim]) * kRimNorm;
  const real dr = clip(p[drive] / 100.0, 0.0, 1.0);
  driveG = 1.0 + 5.0 * dr * std::sqrt(dr);
  driveMakeup = 1.0 / std::sqrt(driveG);

  // --- MDM1 gate VCA ------------------------------------------------------------
  gateRel = std::exp(-1.0 / (releaseSeconds(p[release]) / 5.0 * sr));
  gateAtk = 1.0 - std::exp(-1.0 / (0.00005 * sr));
  hitEnvDec = std::exp(-1.0 / (touchSeconds(p[touchTime]) / kLn100 * sr));
  touchUp = 1.0 - std::exp(-1.0 / (0.01 * sr));
  touchDown = 1.0 - std::exp(-1.0 / (0.06 * sr));
  touchOpen = std::max(0.0, p[touchDepth] / 100.0);
  touchChoke = std::max(0.0, -p[touchDepth] / 100.0);
}

// ===========================================================================

void Voice::render(const real* p, real kbdSemis, real* out, int n)
{
  for (int done = 0; done < n;)
  {
    int len = std::min(kSub, n - done);
    if (pendingLeft > 0) len = std::min(len, pendingLeft);
    if (isIdle && pendingLeft <= 0)
    {
      std::fill(out + done, out + done + len, 0.0);
      liveBody = liveWires = liveRattle = liveBend = 0.0;
      liveGate = 0.0;
      livePartials = 0;
    }
    else
      renderSub(p, kbdSemis, out + done, len);
    done += len;
    if (pendingLeft > 0)
    {
      pendingLeft -= len;
      if (pendingLeft <= 0)
      {
        pendingLeft = 0;
        strike(p, pendingVel); // the flam lands
      }
    }
  }
}

void Voice::renderSub(const real* p, real kbdSemis, real* out, int n)
{
  updateCoefficients(p, kbdSemis);
  if (wireGainSm < 0.0) wireGainSm = wireTarget;
  const real wgCoef = 1.0 - std::exp(-real(n) / (0.002 * sr));
  wireGainSm += wgCoef * (wireTarget - wireGainSm);

  real exc[kSub], nz[kSub], bodyBuf[kSub];

  // aftertouch choke: a hand pressed on the drum. It damps the heads, the
  // wires, the shell (energy is taken out: lifting the hand does not bring the
  // sound back, unlike a VCA)
  if (touchChoke > 0.0 && touchSm > 1e-4)
  {
    const real k = std::exp(-real(n) / sr * 90.0 * touchChoke * touchSm); // 11 ms at full pressure
    auto damp = [k](Mode& m) {
      m.re *= k;
      m.im *= k;
    };
    for (int j = 0; j < headCount; ++j) damp(head[j]);
    for (auto& m : reso) damp(m);
    for (auto& m : shellM) damp(m);
    for (auto& m : hoop) damp(m);
    oscEnv1 *= k;
    oscEnv2 *= k;
    noiseEnv *= k;
    crackEnv *= k;
    resoEnv *= k;
    rattle *= k;
  }

  // --- stick: contact force (raised cosine, area = hit strength), its
  // roughness, white noise ---------------------------------------------------
  bool charging[kSub];
  for (int i = 0; i < n; ++i)
  {
    nz[i] = rng.next() * noiseGain;
    real e = 0.0;
    if (pulsePos < pulseLen)
    {
      const real w = 0.5 - 0.5 * std::cos(kTwoPi * (real(pulsePos) + 0.5) / real(pulseLen));
      e = hitAmp * pulseNorm * w * (1.0 + 0.5 * hard * nz[i]); // a wood tip is rough
      ++pulsePos;
    }
    exc[i] = e;
    charging[i] = chargeLeft > 0;
    if (chargeLeft > 0) --chargeLeft;
  }

  // --- batter head ----------------------------------------------------------
  switch (model)
  {
    case kHead808:
    case kHeadMi:
    case kHeadModal:
      for (int i = 0; i < n; ++i)
      {
        real y = 0.0;
        for (int k = 0; k < headCount; ++k) y += headW[k] * head[k].process(exc[i]);
        bodyBuf[i] = y;
      }
      break;
    case kHeadRing:
      for (int i = 0; i < n; ++i)
      {
        const real lo = head[0].process(exc[i]);
        const real hi = head[1].process(exc[i]);
        // the carrier only lends its phase: a ring modulator whose output
        // follows the hit strength linearly (sum and difference tones)
        const real unit = hi / (std::sqrt(head[1].mag2()) + 1e-4);
        const real ring = lo * unit;
        bodyBuf[i] = (1.0 - ringMix) * 0.5 * (lo + hi) + ringMix * 1.3 * softSat(1.6 * ring) / 1.6;
      }
      break;
    case kHead909:
    {
      const real fn1 = f1Hz / sr, fn2 = f2Hz / sr;
      for (int i = 0; i < n; ++i)
      {
        if (charging[i])
        {
          oscEnv1 += chargeCoef * (hitAmp - oscEnv1);
          oscEnv2 += chargeCoef * (hitAmp - oscEnv2);
        }
        else
        {
          oscEnv1 *= oscDec1;
          oscEnv2 *= oscDec2;
        }
        // triangles rounded by the shaper (quasi sine, harder with COLOR)
        auto shape = [](real x) { return x * (1.5 - 0.5 * x * x); };
        const real a = shape(vco1.process(fn1)), b = shape(vco2.process(fn2));
        bodyBuf[i] = (oscEnv1 * a + vco2Gain * oscEnv2 * b) / (1.0 + 0.4 * vco2Gain);
      }
      break;
    }
    case kHeadFm:
    {
      const real dc = f1Hz / sr, dm = f2Hz / sr;
      for (int i = 0; i < n; ++i)
      {
        if (charging[i]) oscEnv1 += chargeCoef * (hitAmp - oscEnv1);
        else oscEnv1 *= oscDec1;
        idxEnv *= idxDec;
        fmPhaseC += dc;
        fmPhaseC -= std::floor(fmPhaseC);
        fmPhaseM += dm;
        fmPhaseM -= std::floor(fmPhaseM);
        const real mod = fmIndex * idxEnv * std::sin(kTwoPi * fmPhaseM);
        bodyBuf[i] = oscEnv1 * std::sin(kTwoPi * fmPhaseC + mod);
      }
      break;
    }
    default: std::fill(bodyBuf, bodyBuf + n, 0.0); break;
  }

  // --- resonant head, snares, click, shell, hoop, mix -----------------------
  const real rimOn = rimGain > 0.0 ? 1.0 : 0.0;
  real peak = 0.0, gainNow = 0.0;
  for (int i = 0; i < n; ++i)
  {
    const real drv = exc[i] * kAir + bodyBuf[i] * resoCouple;
    real b = 0.0;
    for (int k = 0; k < 3; ++k) b += kResoW[k] * reso[k].process(drv);

    // snares
    real w = 0.0;
    switch (wireModel)
    {
      case kWireNoise:
      {
        if (charging[i]) noiseEnv += chargeCoef * (hitAmp - noiseEnv);
        else noiseEnv *= noiseDec;
        noiseBp.process(nz[i]);
        w = noiseBp.bp * noiseBp.k * noiseBpGain * noiseEnv;
        break;
      }
      case kWireWires:
      {
        // the wires lie on the resonant head: they leave it and slap back
        // only while it swings further than their tension allows
        // swing of the head (peak, held over a period), soft knee threshold
        const real ab = std::abs(b);
        resoEnv = std::max(ab, resoEnv * resoEnvRel);
        // the wires follow the swing while it is clearly above their
        // threshold and drop out below it (sigmoid on the log of the ratio)
        const real r = resoEnv * rattleInv, r2 = r * r, r4 = r2 * r2;
        const real d = resoEnv * r4 / (1.0 + r4);
        // and the slaps, at each swing of the head
        const real slap = ab / (resoEnv + 1e-6);
        const real target = d * (1.0 - chop + chop * slap * slap);
        rattle += (target > rattle ? ratAtk : ratRel) * (target - rattle);
        const real src = nz[i] * (rattle + 0.04 * ab);
        const real y = src + combFb * comb.read(combDelay);
        comb.push(y);
        wireHp.process(src + 0.6 * (1.0 - combFb) * y);
        wireLp.process(wireHp.hp);
        w = wireLp.lp;
        break;
      }
      case kWireSpring:
      {
        if (charging[i]) noiseEnv += chargeCoef * (hitAmp - noiseEnv);
        else noiseEnv *= noiseDec;
        springLine.push(nz[i]);
        real sum = 0.0;
        for (int k = 0; k < 6; ++k)
          sum += springLine.read(springBase[k] + springDepth * springMod[k].render(springRate * (1.0 + 0.37 * real(k)), rng));
        springHp.process(sum * (1.0 / 6.0) * 2.0);
        springLp.process(springHp.hp);
        w = springLp.lp * noiseEnv;
        break;
      }
      default: break;
    }

    // contact click of the stick on the head, and the thud of the pulse
    if (charging[i]) snapEnv += chargeCoef * (1.0 - snapEnv);
    else snapEnv *= snapDec;
    snapHp.process(nz[i]);
    const real s = snapHp.hp * snapEnv * hitAmp * (0.4 + 0.6 * hard) + exc[i] / pulseNorm * 0.25;
    real crack = 0.0;
    if (crackGain > 0.0)
    {
      if (charging[i]) crackEnv += chargeCoef * (hitAmp - crackEnv);
      else crackEnv *= crackDec;
      crackBp.process(nz[i]);
      crack = crackBp.bp * crackBp.k * crackEnv * crackGain;
    }

    // shell (wood) and hoop (metal, rimshots)
    const real shIn = exc[i] * 0.5 + bodyBuf[i] * shellCouple;
    const real shOut = kShellW[0] * shellM[0].process(shIn) + kShellW[1] * shellM[1].process(shIn);
    real rimOut = 0.0;
    if (rimOn > 0.0)
      for (int k = 0; k < 3; ++k) rimOut += kHoopW[k] * hoop[k].process(exc[i]);

    const real x = (bodyBuf[i] + b * resoAudible) * bodyGain + crack + w * wireGainSm + s * snapGain
                    + shOut * shellGain + rimOut * rimGain;
    // the summing / output transistor stage
    const real y = softSat(driveG * x) * driveMakeup;

    // MDM1 gate VCA: gate (release on note off in Gate mode), aftertouch.
    //  touch > 0: the hit lasts TOUCH HIT, then the pressure holds the level
    //  touch < 0: the pressure chokes the drum (damping, above)
    touchSm += (touch > touchSm ? touchUp : touchDown) * (touch - touchSm);
    if (gate || gateMin > 0) gateEnv += gateAtk * (1.0 - gateEnv);
    else gateEnv *= gateRel;
    if (gateMin > 0) --gateMin;
    hitEnv *= hitEnvDec;
    const real played = std::max(gateEnv * hitEnv, touchSm * gateEnv);
    gainNow = gateEnv * (1.0 - touchOpen) + played * touchOpen;
    out[i] = y * gainNow;
    peak = std::max(peak, std::abs(out[i]));
    penv *= penvDec;
  }

  // --- live values ----------------------------------------------------------------
  {
    int np = 0;
    auto add = [&](real hz, real amp) {
      if (np < kMaxPartials)
      {
        livePartialHz[np] = hz;
        livePartialAmp[np] = amp;
        ++np;
      }
    };
    if (model == kHead909)
    {
      add(f1Hz, oscEnv1 * bodyGain);
      add(f2Hz, oscEnv2 * vco2Gain * bodyGain);
    }
    else if (model == kHeadFm)
    {
      const double ix = double(fmIndex * idxEnv);
      add(f1Hz, real(std::abs(besselJ(0, ix))) * oscEnv1 * bodyGain);
      add(f1Hz + f2Hz, real(std::abs(besselJ(1, ix))) * oscEnv1 * bodyGain);
      add(std::abs(f1Hz - f2Hz), real(std::abs(besselJ(1, ix))) * oscEnv1 * bodyGain);
      add(f1Hz + 2.0 * f2Hz, real(std::abs(besselJ(2, ix))) * oscEnv1 * bodyGain);
    }
    else if (model == kHeadModal)
      // each split pair shown as one mode
      for (int k = 0; k + 1 < headCount; k += 2)
        add(0.5 * (headHz[k] + headHz[k + 1]),
            (std::sqrt(head[k].mag2()) + std::sqrt(head[k + 1].mag2())) * std::abs(headW[k]) * bodyGain);
    else
      for (int k = 0; k < headCount; ++k) add(headHz[k], std::sqrt(head[k].mag2()) * std::abs(headW[k]) * bodyGain);
    livePartialsBatter = np;
    // the resonant head, when it is heard or drives the wires
    if (resoAudible > 0.0 || wireModel == kWireWires)
      for (int k = 0; k < 3; ++k) add(resoHz[k], std::sqrt(reso[k].mag2()) * std::abs(kResoW[k]) * 0.5);
    livePartials = np;
  }
  liveBody = model == kHead909 || model == kHeadFm ? oscEnv1 : std::sqrt(head[0].mag2());
  liveWires = wireModel == kWireWires ? std::min(1.0, rattle * 4.0) : noiseEnv;
  liveRattle = rattle;
  liveGate = gainNow;
  liveBend = bendSt * penv;
  livePitchHz = f0Now;

  // --- back to idle once everything has died out (or the gate closed) -----------
  real energy = oscEnv1 * oscEnv1 + oscEnv2 * oscEnv2 + noiseEnv * noiseEnv + rattle * rattle + snapEnv * snapEnv
                 + crackEnv * crackEnv;
  for (int k = 0; k < headCount; ++k) energy += head[k].mag2();
  for (auto& m : reso) energy += m.mag2();
  for (auto& m : shellM) energy += m.mag2();
  for (auto& m : hoop) energy += m.mag2();
  const bool closed = !gate && gateMin <= 0 && gateEnv < 1e-6;
  if (pulsePos >= pulseLen && pendingLeft <= 0 && peak < 1e-6 && (energy < 1e-11 || closed))
  {
    const bool g = gate;
    const real t = touch;
    reset();
    gate = g;
    touch = t;
  }
}

} // namespace snr
