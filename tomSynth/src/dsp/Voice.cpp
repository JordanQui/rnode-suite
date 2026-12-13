#include "Voice.h"

#include <cmath>

namespace tom
{

void Voice::setRate(const Ctx& c)
{
  ctx = c;
  dist.setRate(c.sr);
  isActive = false;
}

void Voice::computeValues(const VoiceControl& vc)
{
  // a tail of another engine keeps its values: the slots now belong to the
  // newly selected engine (in the MDM1 a playing Synth keeps its arguments)
  if (vc.engine != eng)
  {
    valuesFrozen = true;
    return;
  }
  if (valuesFrozen) return;
  const auto& spec = engineSpec(eng);
  for (size_t k = 0; k < spec.params.size() && k < v.size(); ++k)
  {
    // ~modApply: velocity (127 = fader position) + wheel, in fader travel
    const Real amt = vc.velDepth[k] * (vel - 1.) + vc.wheelDepth[k] * vc.wheel;
    v[k] = slotValue(spec.params[k], vc.slots[k] + amt);
    // analog character: each voice's RCs (+-4 %) and frequencies (+-2 %)
    // sit slightly apart, like the envelopes / cutoffs of evoPlugin's voices
    if (vc.analog > 0.)
    {
      const Unit u = spec.params[k].unit;
      if (u == uSec) v[k] *= 1. + 0.04 * vc.analog * tol.slot[k];
      else if (u == uHz) v[k] *= 1. + 0.02 * vc.analog * tol.slot[k];
    }
  }
}

void Voice::setTolerances(uint32_t seed)
{
  tol.init(seed);
  jitter = ac::VcoJitter{};
  jitter.seed = seed * 747796405u + 2891336453u;
}

Real Voice::semisFor(const VoiceControl& vc) const
{
  const auto& spec = engineSpec(eng);
  const Real tuned = vc.tuning != nullptr ? vc.tuning[std::clamp(key, 0, 127)] : Real(key);
  return vc.keyTrack * (tuned - Real(spec.refNote)) + vc.pitchOffset + drift;
}

Real Voice::pitchFor(const VoiceControl& vc) const
{
  const auto& spec = engineSpec(eng);
  // no pitchKey (Membr Tom): the key reaches the engine through semis only
  const Real semis = spec.keyPitch ? semisFor(vc) : 0.;
  if (spec.midiPitch) return clampf(spec.pitchRef + semis, 0., 127.);
  return clampf(spec.pitchRef * std::exp2(semis / 12.), 1., 20000.);
}

void Voice::start(int engine, int note, Real velocity, Real ampGain, Real spreadPos, Real t, uint32_t seed,
                  const VoiceControl& vc)
{
  eng = std::clamp(engine, 0, int(kNumEngines) - 1);
  key = note;
  vel = clampf(velocity, 0., 1.);
  amp = ampGain;
  touch = t;
  touchLag.y = t;
  rng.seed(seed);
  valuesFrozen = false;
  computeValues(vc);
  env.reset();
  held.reset();
  hitEnv.reset();
  dist.reset();
  startTom(eng, kit, ctx, rng);
  const auto& spec = engineSpec(eng);
  release = gateRelease(eng, v.data());
  lifeLeft = int((spec.life + release) * ctx.sr);
  gateLeft = int(kMaxHold * ctx.sr);
  strikeLeft = int(0.005 * ctx.sr);
  // ~drumOut: a mono hit through Pan2(sig, pos) * sqrt 2 (at the centre each
  // side gets the hit as is); a stereo one as Pan2(L, 2 pos - 1) +
  // Pan2(R, 2 pos + 1), without the sqrt 2
  const Real pos = clampf(spreadPos, -1., 1.);
  auto pan2 = [](Real p, Real& gl, Real& gr) {
    const Real a = (clampf(p, -1., 1.) + 1.) * kPi * 0.25;
    gl = std::cos(a);
    gr = std::sin(a);
  };
  if (spec.stereo)
  {
    pan2(pos * 2. - 1., panLL, panLR);
    pan2(pos * 2. + 1., panRL, panRR);
  }
  else
  {
    pan2(pos, panLL, panLR);
    panLL *= 1.41421356237;
    panLR *= 1.41421356237;
    panRL = panRR = 0.;
  }
  gate = true;
  fadeLeft = 0;
  isActive = true;
  lastEnv = 1.;
}

void Voice::steal()
{
  if (!isActive || fadeLeft > 0) return;
  fadeLen = std::max(1, int(0.003 * ctx.sr));
  fadeLeft = fadeLen;
}

void Voice::render(const VoiceControl& vc, Real* L, Real* R, int n)
{
  if (!isActive) return;
  computeValues(vc);
  const Real rel = gateRelease(eng, v.data());
  const auto& spec = engineSpec(eng);

  // ~drumGateEnv
  Real envBuf[kMaxBlock];
  const Real depth = clampf(vc.touchDepth, -1., 1.);
  const Real open = std::max(depth, 0.), choke = std::max(-depth, 0.);
  for (int i = 0; i < n; ++i)
  {
    if (gate && --gateLeft <= 0) gate = false; // maxHold
    if (!gate)
    {
      env.release();
      held.release();
    }
    const Real e = env.next(spec.gateAttack, rel, spec.gateCurve, ctx.dt);
    const Real tl = touchLag.next(clampf(touch, 0., 1.), 0.01, 0.06, ctx.sr);
    const Real h = hitEnv.next(0., std::max(vc.touchTime, 0.00001), -4., ctx.dt);
    const Real hl = tl * held.next(0., rel, -4., ctx.dt);
    const Real played = std::max(e * h, hl);
    envBuf[i] = e * (1. - open) + played * open - e * choke * tl;
  }
  lastEnv = std::abs(envBuf[n - 1]);

  // analog character: each voice tuned a few cents apart (+-2.5 cents at
  // nominal) and the continuous jitter of the core
  const Real an = vc.analog;
  drift = an > 0. ? an * (0.025 * tol.tune[0] + jitter.process(Real(n) * ctx.dt)) : 0.;
  vca.setVca(an, tol.bias[0]);
  const Real vcaGain = tol.gainFactor(an);
  // the A/D in front of the Evolver's distortion (only there when it is on)
  const bool adc = an > 0. && vc.dist > 0.;

  // Elements strikes on the rising edge of the gate, seen by its 0.5 ms blocks:
  // it stays up for 5 ms even when the note is already over
  HitInput in{v.data(), pitchFor(vc), semisFor(vc), amp, envBuf, gate || strikeLeft > 0};
  strikeLeft = std::max(strikeLeft - n, 0);
  Real bufL[kMaxBlock], bufR[kMaxBlock];
  renderTom(eng, kit, ctx, rng, in, bufL, bufR, n);

  distIn = 0.;
  for (int i = 0; i < n; ++i)
  {
    Real l = bufL[i], r = bufR[i];
    if (an > 0.)
    {
      l = vca.process(l) * vcaGain;
      if (spec.stereo) r = vca.process(r) * vcaGain;
      if (adc)
      {
        l = ac::softKnee(l, an);
        if (spec.stereo) r = ac::softKnee(r, an);
      }
    }
    if (spec.stereo)
    {
      distIn = std::max(distIn, std::max(std::abs(l), std::abs(r)));
      dist.processStereo(l, r, vc.dist);
    }
    else
    {
      distIn = std::max(distIn, std::abs(l));
      l = dist.process(l, vc.dist);
      r = 0.;
    }
    // Line.kr end (short fade instead of the hard cut) and voice stealing
    if (fadeLeft > 0)
    {
      const Real g = Real(fadeLeft) / Real(fadeLen);
      l *= g;
      r *= g;
      if (--fadeLeft == 0)
      {
        isActive = false;
        L[i] += l * panLL + r * panRL;
        R[i] += l * panLR + r * panRR;
        return;
      }
    }
    else if (--lifeLeft <= 0 || env.done())
    {
      fadeLen = std::max(1, int(0.002 * ctx.sr));
      fadeLeft = fadeLen;
    }
    L[i] += l * panLL + r * panRL;
    R[i] += l * panLR + r * panRR;
  }
}

} // namespace tom
