#include "Voice.h"

namespace hht
{

Voice::Voice()
{
  for (int e = 0; e < kNumEngines; ++e) models[size_t(e)] = makeModel(e);
}

void Voice::setRate(const Rate& r, double outRate, bool hd)
{
  normalRate = r;
  outputRate = outRate;
  core.r = r;
  legacyFilter = !hd;
  core.filter.sc = legacyFilter;
  for (auto& m : models) m->prepare(r);
  resample = std::abs(r.sr - outRate) > 0.5;
  up.prepare(outRate);
  dist.setRate(outRate);
  rightDist.setRate(outRate);
  fadeStep = 1. / (0.004 * outRate); // 4 ms fade when a hit ends while still sounding
  on = false;
}

// slot values of this hit: MDM1 ~drumModulatedParams. Velocity and wheel move
// the fader position (vel 127 = the fader, softer = -depth), then the value
// follows the travel law of the slot.
void Voice::compute(const SharedParams& sp)
{
  if (sp.engine != eng) frozen = true; // engine changed under a ringing hit: keep its settings
  const auto& e = engineSpec(eng);
  if (!frozen)
  {
    // the models keep the MDM1 slot layout: the hidden Sustain slot sits at
    // susAt with its fixed value, the slots after it move up one
    for (int s = 0; s < kNumSlots; ++s)
    {
      const SlotSpec* spec = slotSpec(eng, s);
      if (spec == nullptr) continue;
      const double amt = sp.vel[s] * (velocity - 1.) + sp.wheel[s] * sp.wheelValue;
      const int m = e.susAt >= 0 && s >= e.susAt && s < kNumEngineSlots ? s + 1 : s;
      hp.s[m] = spec->value(clampd(sp.pos[s] + amt, 0., 1.));
    }
    if (e.susAt >= 0) hp.s[e.susAt] = e.susValue;
  }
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
  hp.velocity = velocity;
  hp.gate = gate;
  hp.choked = choked && !gate;
  hp.touch = pressure;
  hp.touchDepth = sp.touchDepth;
  hp.touchTime = sp.touchTime;
}

void Voice::start(const SharedParams& sp, int n, double vel, double a, double pan, const double* tol, const double* duty,
                  double analog, double pr, long long stamp, uint64_t seed)
{
  eng = std::clamp(sp.engine, 0, kNumEngines - 1);
  stereo = eng == kAdditiveRide;
  core.r = normalRate;
  core.filter.sc = !stereo && legacyFilter;
  if (stereo) core.r.set(48000.); // spectral analysis clock, also in HD mode
  resample = std::abs(core.r.sr - outputRate) > 0.5;
  key = n;
  velocity = clampd(vel, 0., 1.);
  amp = a;
  pressure = pr;
  gate = true;
  released = choked = false;
  minGate = 0.002 * core.r.sr;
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
  rightDist.reset();
  up.reset();
  ePos = kBlock;
  cur = &sp;
  compute(sp);
  auto& m = *models[size_t(eng)];
  m.strike(core, hp);
  lifeLeft = m.life(hp) * core.r.sr;
  holdLeft = engineSpec(eng).maxHold * core.r.sr;
}

bool Voice::restrike(const SharedParams& sp, int n, double vel, double a, double pr, long long stamp, bool choke)
{
  if (!on || sp.engine != eng) return false;
  const int k0 = key;
  const double v0 = velocity, a0 = amp, p0 = pressure;
  const bool g0 = gate, r0 = released;
  key = n;
  velocity = clampd(vel, 0., 1.);
  amp = a;
  pressure = pr;
  gate = true;
  released = choked = false;
  frozen = false;
  cur = &sp;
  compute(sp);
  if (!models[size_t(eng)]->restrike(core, hp, choke))
  {
    key = k0;
    velocity = v0;
    amp = a0;
    pressure = p0;
    gate = g0;
    released = r0;
    compute(sp);
    return false;
  }
  started = stamp;
  minGate = 0.002 * core.r.sr;
  fading = false;
  fade = 1.;
  lifeLeft = models[size_t(eng)]->life(hp) * core.r.sr;
  holdLeft = engineSpec(eng).maxHold * core.r.sr;
  return true;
}

// one block of the engine at its own rate
void Voice::renderBlock()
{
  ePos = 0;
  if (fading && fade <= 0.)
  {
    std::fill(std::begin(ebuf), std::end(ebuf), 0.);
    if (stereo) std::fill_n(rightBuffer, kBlock, 0.);
    return;
  }
  // MDM1 fallback: a key held longer than the engine's hold time releases
  if (gate)
  {
    if (released && minGate <= 0.0) gate = false;
    minGate -= kBlock;
    holdLeft -= kBlock;
    if (holdLeft <= 0.0) gate = false;
  }
  compute(*cur);
  if (stereo) models[size_t(eng)]->renderStereo(core, hp, ebuf, rightBuffer, kBlock);
  else models[size_t(eng)]->render(core, hp, ebuf, kBlock);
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
    auto processChannel = [&](double x, DistortionGate& effect) {
      x *= kTrim;
      if (!std::isfinite(x)) x = 0.;
      if (acAmount > 0.)
      {
        x = acVca.process(x) * acGain;
        if (sp.distortion > 0.) x = ac::softKnee(x, acAmount);
      }
      pk = std::max(pk, std::abs(x));
      return effect.process(x, sp.distortion);
    };
    double left, right;
    if (stereo)
    {
      auto pullPair = [this] {
        if (ePos >= kBlock) renderBlock();
        const int i = ePos++;
        return std::complex<double>(ebuf[i], rightBuffer[i]);
      };
      const auto pair = resample ? up.nextStereo(pullPair) : pullPair();
      left = processChannel(pair.real(), dist);
      right = processChannel(pair.imag(), rightDist);
    }
    else
    {
      const double x = resample ? up.next([this] { return pull(); }) : pull();
      left = right = processChannel(x, dist);
    }
    if (fading)
    {
      left *= std::max(fade, 0.);
      right *= std::max(fade, 0.);
      fade -= fadeStep;
      if (fade <= 0.)
      {
        on = false;
        break;
      }
    }
    L[i] += left * gainL;
    R[i] += right * gainR;
  }
  liveDistIn = std::max(pk, liveDistIn * 0.9);
}

} // namespace hht
