#include "Voice.h"

namespace hht
{

Voice::Voice()
{
  for (int e = 0; e < kNumEngines; ++e) models[size_t(e)] = makeModel(e);
}

void Voice::setRate(const Rate& r, double outRate, bool hd)
{
  core.r = r;
  core.filter.sc = !hd;
  for (auto& m : models) m->prepare(r);
  resample = std::abs(r.sr - outRate) > 0.5;
  up.prepare(outRate);
  dist.setRate(outRate);
  fadeStep = 1. / (0.004 * outRate); // 4 ms fade when a hit ends while still sounding
  on = false;
}

// slot values of this hit: MDM1 ~drumModulatedParams. Velocity and wheel move
// the fader position (vel 127 = the fader, softer = -depth), then the value
// follows the travel law of the slot.
void Voice::compute(const SharedParams& sp)
{
  if (sp.engine != eng) frozen = true; // engine changed under a ringing hit: keep its settings
  if (!frozen)
    for (int s = 0; s < kNumSlots; ++s)
    {
      const SlotSpec* spec = slotSpec(eng, s);
      if (spec == nullptr) continue;
      const double amt = sp.vel[s] * (velocity - 1.) + sp.wheel[s] * sp.wheelValue;
      hp.s[s] = spec->value(clampd(sp.pos[s] + amt, 0., 1.));
    }
  const auto& e = engineSpec(eng);
  const double keyPitch = sp.tuningTable ? sp.tuningTable[std::clamp(key, 0, 127)] : double(key);
  const double semis = sp.keyTrack * (keyPitch - double(kRefNote)) + sp.tune + sp.bend;
  if (e.pitchUnit == kPitchMidi)
  {
    hp.midi = clampd(e.pitchRef + semis, 0., 127.);
    hp.hz = 440. * std::exp2((hp.midi - 69.) / 12.);
  }
  else
  {
    hp.hz = clampd(e.pitchRef * std::exp2(semis / 12.), 1., 20000.);
    hp.midi = 69. + 12. * std::log2(hp.hz / 440.);
  }
  hp.amp = amp;
  hp.gate = gate;
  hp.touch = pressure;
  hp.touchDepth = sp.touchDepth;
  hp.touchTime = sp.touchTime;
}

void Voice::start(const SharedParams& sp, int n, double vel, double a, double pan, const double* tol, const double* duty,
                  double analog, double pr, long long stamp, uint64_t seed)
{
  eng = std::clamp(sp.engine, 0, kNumEngines - 1);
  key = n;
  velocity = clampd(vel, 0., 1.);
  amp = a;
  pressure = pr;
  gate = true;
  frozen = false;
  on = true;
  started = stamp;
  fading = false;
  fade = 1.;
  core.rng.seed(seed);
  for (int i = 0; i < 8; ++i)
  {
    core.tol[i] = tol[i];
    core.duty[i] = duty[i];
  }
  core.analog = analog;
  {
    // fixed per hit: the VCA's offset and gain tolerance (from the hit seed)
    const double an = 2. * analog;
    const double b = double(int32_t(uint32_t(seed >> 17))) * 4.656612873077393e-10;
    const double gtol = double(int32_t(uint32_t(seed >> 29))) * 4.656612873077393e-10;
    acVca.setVca(an, b);
    acGain = 1. + 0.03 * an * gtol;
    acAmount = an;
  }
  // Pan2 * sqrt(2): in the centre, each side gets the mono level
  const double ang = (clampd(pan, -1., 1.) + 1.) * 0.25 * kPi;
  gainL = std::cos(ang) * 1.41421356;
  gainR = std::sin(ang) * 1.41421356;
  dist.reset();
  up.reset();
  ePos = kBlock;
  cur = &sp;
  compute(sp);
  auto& m = *models[size_t(eng)];
  m.strike(core, hp);
  lifeLeft = m.life(hp) * core.r.sr;
  holdLeft = engineSpec(eng).maxHold * core.r.sr;
}

// one block of the engine at its own rate
void Voice::renderBlock()
{
  ePos = 0;
  if (fading && fade <= 0.)
  {
    std::fill(std::begin(ebuf), std::end(ebuf), 0.);
    return;
  }
  // MDM1 fallback: a key held longer than the engine's hold time releases
  if (gate)
  {
    holdLeft -= kBlock;
    if (holdLeft <= 0.0) gate = false;
  }
  compute(*cur);
  models[size_t(eng)]->render(core, hp, ebuf, kBlock);
  lifeLeft -= kBlock;
  // the end: the VCA envelope is over (doneAction 2), or the Line.kr safety
  if (!fading && (core.gate.done() || lifeLeft <= 0.0)) fading = true;
}

void Voice::render(const SharedParams& sp, double* L, double* R, int n)
{
  if (!on) return;
  cur = &sp;
  double pk = 0.;
  for (int i = 0; i < n; ++i)
  {
    double x = (resample ? up.next([this] { return pull(); }) : pull()) * kTrim;
    if (!std::isfinite(x)) x = 0.;
    if (acAmount > 0.)
    {
      x = acVca.process(x) * acGain;
      if (sp.distortion > 0.) x = ac::softKnee(x, acAmount);
    }
    pk = std::max(pk, std::abs(x));
    x = dist.process(x, sp.distortion);
    if (fading)
    {
      x *= std::max(fade, 0.);
      fade -= fadeStep;
      if (fade <= 0.)
      {
        on = false;
        break;
      }
    }
    L[i] += x * gainL;
    R[i] += x * gainR;
  }
  liveDistIn = std::max(pk, liveDistIn * 0.9);
}

} // namespace hht
