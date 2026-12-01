#include "Voice.h"

#include <cmath>

namespace kck
{

void Voice::setRate(const Ctx& c)
{
  ctx = c;
  dist.setRate(c.sr);
  isActive = false;
}

void Voice::setTolerances(uint32_t seed)
{
  tol.draw(seed);
  jitter = VcoJitter{};
  jitter.seed = seed * 747796405u + 2891336453u;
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
    const real amt = vc.velDepth[k] * (vel - 1.) + vc.wheelDepth[k] * vc.wheel;
    v[k] = slotValueReal(spec.params[k], real(vc.slots[k]) + amt);
    // analog character: each voice's RCs (+-4 %) and frequencies (+-2 %)
    // sit slightly apart, like the envelopes / cutoffs of evoPlugin's voices
    if (vc.analog > 0)
    {
      const Unit u = spec.params[k].unit;
      if (u == uSec) v[k] *= 1 + real(0.04) * vc.analog * tol.slot[k];
      else if (u == uHz) v[k] *= 1 + real(0.02) * vc.analog * tol.slot[k];
    }
  }
}

real Voice::pitchFor(const VoiceControl& vc) const
{
  const auto& spec = engineSpec(eng);
  const real tuned = vc.tuning != nullptr ? vc.tuning[std::clamp(key, 0, 127)] : real(key);
  const real semis = vc.keyTrack * (tuned - real(kRefNote)) + vc.pitchOffset + drift;
  if (spec.midiPitch) return clampr(spec.pitchRef + semis, 0., 127.);
  return clampr(spec.pitchRef * std::exp2(semis / 12.), 1., 20000.);
}

void Voice::start(int engine, int note, real velocity, real ampGain, real spreadPos, real t, uint32_t seed,
                  const VoiceControl& vc)
{
  eng = std::clamp(engine, 0, int(kNumEngines) - 1);
  key = note;
  vel = clampr(velocity, 0., 1.);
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
  startKick(eng, kit, ctx, rng);
  const auto& spec = engineSpec(eng);
  release = gateRelease(eng, v.data());
  lifeLeft = int((spec.life + release) * ctx.sr);
  gateLeft = int(kMaxHold * ctx.sr);
  // Pan2(sig, pos) * sqrt 2: at the centre each side gets the hit as is
  const real a = (clampr(spreadPos, -1., 1.) + 1.) * kPi * 0.25;
  panL = std::cos(a) * 1.41421356;
  panR = std::sin(a) * 1.41421356;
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

void Voice::render(const VoiceControl& vc, real* L, real* R, int n)
{
  if (!isActive) return;
  computeValues(vc);
  const real rel = gateRelease(eng, v.data());
  const auto& spec = engineSpec(eng);

  // ~drumGateEnv
  real envBuf[kMaxBlock];
  const real depth = clampr(vc.touchDepth, -1., 1.);
  const real open = std::max(depth, real(0.)), choke = std::max(-depth, real(0.));
  for (int i = 0; i < n; ++i)
  {
    if (gate && --gateLeft <= 0) gate = false; // maxHold
    if (!gate)
    {
      env.release();
      held.release();
    }
    const real e = env.next(rel, spec.gateCurve, ctx.dt);
    const real tl = touchLag.next(clampr(touch, 0., 1.), 0.01, 0.06, ctx.sr);
    const real h = hitEnv.next(0., std::max(vc.touchTime, real(0.00001)), -4., ctx.dt);
    const real hl = tl * held.next(rel, -4., ctx.dt);
    const real played = std::max(e * h, hl);
    envBuf[i] = e * (1. - open) + played * open - e * choke * tl;
  }
  lastEnv = std::abs(envBuf[n - 1]);

  // analog character: each voice tuned a few cents apart (+-2.5 cents at
  // nominal) and the continuous jitter of the core
  const real an = vc.analog;
  drift = an > 0 ? an * (real(0.025) * tol.tune + jitter.process(real(n) * ctx.dt)) : 0;
  vca.set(an, tol.vcaBias);
  const real vcaGain = 1 + real(0.03) * an * tol.vcaGain;
  // the A/D in front of the Evolver's distortion (only there when it is on)
  const bool adc = an > 0 && vc.dist > 0;

  HitInput in{v.data(), pitchFor(vc), amp, envBuf};
  real buf[kMaxBlock];
  renderKick(eng, kit, ctx, rng, in, buf, n);

  distIn = 0.;
  for (int i = 0; i < n; ++i)
  {
    real x = buf[i];
    if (an > 0)
    {
      x = vca.process(x) * vcaGain;
      if (adc) x = adcFront(x);
    }
    distIn = std::max(distIn, std::abs(x));
    real s = dist.process(x, vc.dist);
    // Line.kr end (short fade instead of the hard cut) and voice stealing
    if (fadeLeft > 0)
    {
      s *= real(fadeLeft) / real(fadeLen);
      if (--fadeLeft == 0)
      {
        isActive = false;
        for (int j = i + 1; j < n; ++j) buf[j] = 0.;
        L[i] += s * panL;
        R[i] += s * panR;
        return;
      }
    }
    else if (--lifeLeft <= 0 || env.done())
    {
      fadeLen = std::max(1, int(0.002 * ctx.sr));
      fadeLeft = fadeLen;
    }
    L[i] += s * panL;
    R[i] += s * panR;
  }
}

} // namespace kck
