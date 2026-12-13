#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace clp
{

// the analog character is not a setting: always the suite's 100 (amount 2)
static constexpr double kAnalog = 2.;

// output amplifier: transparent below -2 dBFS, then a soft knee that never
// lets the plug-in go over 0 dBFS (same stage as evoPlugin / pearlSynth)
static inline double outputStage(double x)
{
  const double a = std::abs(x);
  if (a <= 0.8) return x;
  const double y = 0.8 + 0.2 * softSat((a - 0.8) / 0.2);
  return x < 0. ? -y : y;
}

Engine::Engine()
{
  loadDefaults();
  for (int n = 0; n < 128; ++n) tuningTable[size_t(n)] = double(n);
  rng.seed(0x48A7C1u);
  // the board: every oscillator, filter and RC a little off
  for (auto& v : boardTune) v = rng.bi();
  for (auto& v : boardCut) v = rng.bi();
  for (auto& v : boardTime) v = rng.bi();
}

void Engine::loadDefaults()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
}

void Engine::loadEngineDefaults(int e)
{
  e = std::clamp(e, 0, kNumEngines - 1);
  p[engine] = double(e);
  for (int s = 0; s < kNumSlots; ++s)
  {
    const SlotSpec* spec = slotSpec(e, s);
    p[size_t(slotParam(s))] = spec ? spec->pos(spec->def) : 0.;
    p[size_t(velParam(s))] = 0.;
    p[size_t(wheelParam(s))] = 0.;
  }
}

void Engine::prepare(double sampleRate)
{
  hostSr = sampleRate;
  live.sampleRate.store(hostSr);
  decLongL.design(47, 9.0);
  decShortL.design(11, 8.0);
  decLongR.design(47, 9.0);
  decShortR.design(11, 8.0);
  strip.allocate(hostSr * double(kMaxOversampling));
  for (auto& v : voices) v.allocate(std::max(48000., hostSr * double(kMaxOversampling)));
  osIndex = -1;
  applyOversampling(pi(oversampling));
}

void Engine::applyOversampling(int index)
{
  osIndex = std::clamp(index, 0, 2);
  osFactor = rnode::oversamplingFactor(double(hostSr), osIndex);
  rateMode = std::clamp(pi(modelRate), 0, 1);
  outRate.set(hostSr * double(osFactor));
  const bool hd = rateMode == kRateHd;
  rate.set(hd ? outRate.sr : 48000.);
  for (auto& v : voices) v.setRate(rate, outRate.sr);
  decLongL.reset();
  decShortL.reset();
  decLongR.reset();
  decShortR.reset();
  dcL.clear();
  dcR.clear();
  dcCoeffs = {1. - kTwoPi * 8. / outRate.sr};
  lineAmp.setRate(outRate.sr);
  lineAmp.reset();
  strip.setRate(outRate.sr);
  levelCoef = 1. - std::exp(-1. / (0.006 * outRate.sr));
  levelInit = false;
  reset();
}

void Engine::reset()
{
  for (auto& v : voices) v.stop();
  std::fill(std::begin(held), std::end(held), false);
  live.note.store(-1);
}

// ===========================================================================
// Keyboard
// ===========================================================================

void Engine::updateShared()
{
  shared.engine = std::clamp(pi(engine), 0, kNumEngines - 1);
  for (int s = 0; s < kNumSlots; ++s)
  {
    shared.pos[s] = p[size_t(slotParam(s))];
    shared.vel[s] = p[size_t(velParam(s))];
    shared.wheel[s] = p[size_t(wheelParam(s))];
  }
  shared.wheelValue = wheel;
  shared.tune = p[tune];
  shared.keyTrack = clampd(p[keyTrack] / 100., 0., 1.);
  shared.bend = bend * p[bendRange];
  shared.touchDepth = clampd(p[atDepth] / 100., -1., 1.);
  shared.touchTime = clampd(p[atTime], 0.001, 2.);
  shared.distortion = clampd(std::round(p[distortion]), 0., 99.);
  auto& b = shared.body;
  b.hz = p[bodyPitch];
  b.harm[0] = std::clamp(pi(bodyHarm1), 1, Body::kMaxHarm);
  b.harm[1] = std::clamp(pi(bodyHarm2), 1, Body::kMaxHarm);
  b.level[0] = clampd(p[bodyLevel1] / 100., 0., 1.);
  b.level[1] = clampd(p[bodyLevel2] / 100., 0., 1.);
  b.length = clampd(p[bodyLength], 0.001, 0.06);
  b.bend = clampd(p[bodyBend] / 100., -1., 1.);
  b.climb = std::clamp(pi(bodyClimb), -4, 4);
  b.fm = clampd(p[bodyFm] / 100., 0., 1.);
  shared.tuningTable = tuningTable.data();
}

Strip::Settings Engine::stripSettings() const
{
  Strip::Settings st;
  for (int b = 0; b < 4; ++b)
  {
    st.eq.freq[b] = p[size_t(eqFreqParam(b))];
    st.eq.gain[b] = p[size_t(eqGainParam(b))];
    st.eq.q[b] = p[size_t(eqQParam(b))];
  }
  st.haas.mix = clampd(p[haasMix] / 100., 0., 1.);
  st.haas.delay = p[haasDelay];
  st.haas.freq = p[haasFreq];
  st.pan = clampd(p[pan] / 100., -1., 1.);
  return st;
}

void Engine::strike(int n, double velocity)
{
  updateShared();
  const bool choke = pi(voiceMode) == kVoiceChoke;
  // MDM1: a new hit closes the gate of the previous one (it goes to its
  // release)
  for (auto& v : voices)
    if (v.gated() && (choke || v.note() == n)) v.release();

  // a free voice, else the oldest released one, else the oldest
  Voice* target = nullptr;
  for (auto& v : voices)
    if (!v.active())
    {
      target = &v;
      break;
    }
  if (target == nullptr)
  {
    long long best = 0;
    for (int pass = 0; pass < 2 && target == nullptr; ++pass)
      for (auto& v : voices)
        if ((pass == 1 || !v.gated()) && (target == nullptr || v.age() < best))
        {
          target = &v;
          best = v.age();
        }
  }

  // component tolerances (fixed for the board), per-hit jitter (supply and
  // thermal noise), slow drift; evoPlugin's scales at Analog Character 100
  HitTolerance tol;
  if (!ideal)
  {
    tol.analog = kAnalog;
    for (int i = 0; i < 8; ++i)
    {
      tol.tune[i] = 1. + 0.006 * boardTune[i] + 0.0015 * rng.bi() + 0.002 * drift;
      tol.cut[i] = 1. + 0.04 * boardCut[i] + 0.0015 * rng.bi() + 0.002 * drift;
    }
    for (int i = 0; i < 4; ++i) tol.time[i] = 1. + 0.08 * boardTime[i];
  }
  const double va = clampd(p[velAmp] / 100., 0., 1.);
  const double amp = 0.8 * (1. - va + va * velocity);
  const double place = rng.bi() * clampd(p[spread] / 100., 0., 1.);
  target->start(shared, n, velocity, amp, place, tol, pressure, ++stamp, rng.next());
  live.triggers.fetch_add(1, std::memory_order_relaxed);
}

void Engine::noteOn(int n, double velocity)
{
  syncRate();
  n = std::clamp(n, 0, 127);
  held[n] = true;
  lastNote = n;
  strike(n, velocity);
  live.note.store(n, std::memory_order_relaxed);
}

void Engine::noteOff(int n)
{
  n = std::clamp(n, 0, 127);
  held[n] = false;
  for (auto& v : voices)
    if (v.gated() && v.note() == n) v.release();
  bool any = false;
  for (bool h : held) any = any || h;
  if (!any) live.note.store(-1, std::memory_order_relaxed);
}

void Engine::allNotesOff()
{
  std::fill(std::begin(held), std::end(held), false);
  for (auto& v : voices) v.release();
  live.note.store(-1, std::memory_order_relaxed);
}

void Engine::pitchBend(double v) { bend = clampd(v, -1., 1.); }

void Engine::controller(int cc, double v)
{
  switch (cc)
  {
    case 1: wheel = clampd(v, 0., 1.); break;
    case 120:
    case 123: allNotesOff(); break;
    default: break;
  }
}

void Engine::channelPressure(double v)
{
  pressure = clampd(v, 0., 1.);
  for (auto& vo : voices)
    if (vo.active()) vo.setPressure(pressure);
}

void Engine::polyPressure(int note, double v)
{
  // only the hit of that key (MDM1: the current hit)
  for (auto& vo : voices)
    if (vo.gated() && vo.note() == note) vo.setPressure(clampd(v, 0., 1.));
}

void Engine::hit(double velocity)
{
  syncRate();
  strike(lastNote, velocity);
  // the button is a trigger: its hit lets go by itself, like a 100 ms note
  for (auto& v : voices)
    if (v.gated() && v.age() == stamp && !held[lastNote]) v.oneShot(0.1);
}

// ===========================================================================
// Audio
// ===========================================================================

// 32-bit host buffers: the engine still runs in double, converted at the end
void Engine::process(float* outL, float* outR, int n)
{
  double l[kHostChunk], r[kHostChunk];
  for (int done = 0; done < n;)
  {
    const int len = std::min(kHostChunk, n - done);
    process(l, r, len);
    for (int i = 0; i < len; ++i)
    {
      outL[done + i] = float(l[i]);
      outR[done + i] = float(r[i]);
    }
    done += len;
  }
}

void Engine::process(double* outL, double* outR, int n)
{
  syncRate();
  const double levelTarget = [this] {
    const double o = p[output] / 10.;
    return o * o * 2.0;
  }();
  if (!levelInit)
  {
    level = levelTarget;
    levelInit = true;
  }
  const Strip::Settings st = stripSettings();
  double peak = 0.;
  int done = 0;
  while (done < n)
  {
    const int len = std::min(kHostChunk, n - done);
    const int need = len * osFactor;
    updateShared();
    // slow thermal drift of the board
    if (--driftCount <= 0)
    {
      driftCount = int(hostSr * 0.7 / double(kHostChunk));
      driftTarget = rng.bi();
    }
    drift += 0.02 * (driftTarget - drift);

    std::fill(bufL, bufL + need, 0.);
    std::fill(bufR, bufR + need, 0.);
    for (int s = 0; s < need; s += kSub)
    {
      const int m = std::min(kSub, need - s);
      for (auto& v : voices)
        if (v.active()) v.render(shared, bufL + s, bufR + s, m);
    }
    // the line amplifier of the track carries the sum of the hits (always on,
    // at the MDM1 level); then, at the engine rate: channel strip, level,
    // output coupling, output amplifier
    lineAmp.process(bufL, bufR, need, ideal ? 0. : kAnalog);
    strip.process(st, bufL, bufR, need);
    for (int i = 0; i < need; ++i)
    {
      level += levelCoef * (levelTarget - level);
      bufL[i] = dcL.nextFrame(bufL[i] * level, dcCoeffs);
      bufR[i] = dcR.nextFrame(bufR[i] * level, dcCoeffs);
    }
    for (int i = 0; i < need; ++i)
    {
      bufL[i] = outputStage(bufL[i]);
      bufR[i] = outputStage(bufR[i]);
    }
    double* L = outL + done;
    double* R = outR + done;
    if (osFactor == 1)
    {
      std::copy(bufL, bufL + len, L);
      std::copy(bufR, bufR + len, R);
    }
    else if (osFactor == 2)
    {
      decLongL.process(bufL, L, len);
      decLongR.process(bufR, R, len);
    }
    else
    {
      decShortL.process(bufL, tmp, 2 * len);
      decLongL.process(tmp, L, len);
      decShortR.process(bufR, tmp, 2 * len);
      decLongR.process(tmp, R, len);
    }
    for (int i = 0; i < len; ++i)
    {
      L[i] = clampd(L[i], -1., 1.);
      R[i] = clampd(R[i], -1., 1.);
      peak = std::max(peak, std::max(std::abs(L[i]), std::abs(R[i])));
      const int fp = live.specPos.load(std::memory_order_relaxed);
      live.spec[size_t(fp & (LiveState::kSpecSize - 1))].store(0.5 * (L[i] + R[i]), std::memory_order_relaxed);
      live.specPos.store((fp + 1) & (LiveState::kSpecSize - 1), std::memory_order_relaxed);
      if (++scopeDecim >= 2)
      {
        scopeDecim = 0;
        const int sp = live.scopePos.load(std::memory_order_relaxed);
        live.scope[size_t(sp & (LiveState::kScopeSize - 1))].store(0.5 * (L[i] + R[i]), std::memory_order_relaxed);
        live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
      }
    }
    done += len;
  }

  // live values: the newest sounding hit
  const Voice* newest = nullptr;
  int count = 0;
  unsigned mask = 0;
  for (int i = 0; i < kVoices; ++i)
    if (voices[size_t(i)].active())
    {
      ++count;
      mask |= 1u << i;
      if (newest == nullptr || voices[size_t(i)].age() > newest->age()) newest = &voices[size_t(i)];
    }
  live.voices.store(count, std::memory_order_relaxed);
  live.voiceMask.store(mask, std::memory_order_relaxed);
  if (newest != nullptr)
  {
    live.env.store(newest->liveEnv(), std::memory_order_relaxed);
    live.pitchHz.store(newest->pitchHz(), std::memory_order_relaxed);
    live.distIn.store(std::max(newest->liveDistIn, live.distIn.load(std::memory_order_relaxed) * 0.9),
                      std::memory_order_relaxed);
    live.distGate.store(newest->distGain(), std::memory_order_relaxed);
  }
  else
  {
    live.env.store(0., std::memory_order_relaxed);
    live.distIn.store(live.distIn.load(std::memory_order_relaxed) * 0.9, std::memory_order_relaxed);
    live.distGate.store(0., std::memory_order_relaxed);
  }
  live.peak.store(std::max(peak, live.peak.load(std::memory_order_relaxed) * 0.97), std::memory_order_relaxed);
}

} // namespace clp
