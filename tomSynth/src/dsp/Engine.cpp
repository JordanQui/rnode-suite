#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace tom
{

// output amplifier: transparent below -2 dBFS, then a soft knee that never
// lets the plug-in go over 0 dBFS (same stage as evoPlugin / PearlSynth)
static inline Real outputStage(Real x)
{
  const Real a = std::abs(x);
  if (a <= 0.8) return x;
  const Real y = 0.8 + 0.2 * softSat((a - 0.8) / 0.2);
  return x < 0. ? -y : y;
}

Engine::Engine()
{
  loadDefaults();
  for (int n = 0; n < 128; ++n) tuningTable[size_t(n)] = Real(n);
  rng.seed(0x4D444D31u); // "MDM1"
  // each voice of the pool has its own components (Analog Character)
  for (size_t i = 0; i < voices.size(); ++i) voices[i].setTolerances(0x1234567u + 0x9E3779B9u * uint32_t(i + 1));
}

void Engine::loadDefaults()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
}

void Engine::prepare(double sampleRate)
{
  hostSr = Real(sampleRate);
  // 2x -> 1x: 95 taps, ~90 dB stop band. 4x -> 2x: 23 taps.
  for (int c = 0; c < 2; ++c)
  {
    decLong[c].design(47, 9.0);
    decShort[c].design(11, 8.0);
  }
  strip.prepare(hostSr, hostSr * Real(kMaxOversampling));
  hitStepSamples = std::max(1, int(LiveState::kHitStep * hostSr));
  osIndex = -1;
  applyOversampling(pi(oversampling));
}

void Engine::applyOversampling(int index)
{
  osIndex = std::clamp(index, 0, 2);
  osFactor = rnode::oversamplingFactor(double(hostSr), osIndex);
  sr = hostSr * Real(osFactor);
  ctx.setRate(sr);
  for (auto& v : voices) v.setRate(ctx);
  for (int c = 0; c < 2; ++c)
  {
    decLong[c].reset();
    decShort[c].reset();
    dc[c].clear();
  }
  strip.prepare(sr, hostSr * Real(kMaxOversampling));
  lineAmp.setRate(sr);
  lineAmp.reset();
  dcCoeffs = {1. - kTwoPi * 8. / sr}; // ~8 Hz whatever the engine rate
  levelCoef = 1. - std::exp(-1. / (0.006 * sr));
  levelInit = false;
  reset();
}

void Engine::reset()
{
  for (auto& v : voices) v.setRate(ctx);
  current = -1;
  held.clear();
  sustained.clear();
  live.note.store(-1);
}

VoiceControl Engine::control()
{
  for (int k = 0; k < kNumSlots; ++k)
  {
    slotPos[k] = p[size_t(slotParam(k))];
    velDepth[k] = p[size_t(velParam(k))];
    wheelDepth[k] = p[size_t(wheelParam(k))];
  }
  VoiceControl vc;
  vc.engine = std::clamp(pi(engine), 0, int(kNumEngines) - 1);
  vc.slots = slotPos;
  vc.velDepth = velDepth;
  vc.wheelDepth = wheelDepth;
  vc.wheel = wheel;
  vc.pitchOffset = p[tune] + bend * p[bendRange];
  vc.keyTrack = clampf(p[keyTrack] / 100., 0., 1.);
  vc.tuning = tuningTable.data();
  vc.touchDepth = p[touchDepth];
  vc.touchTime = p[touchTime];
  vc.dist = clampf(std::round(p[distortion]), 0., 99.);
  vc.analog = clampf(p[analog], 0., 100.) / 50.;
  return vc;
}

// ===========================================================================
// Keyboard
// ===========================================================================

void Engine::strike(int note, Real velocity)
{
  syncRate();
  const auto vc = control();
  // the previous hit rings out with its release (main.scd: prev.set(\gate, 0))
  if (current >= 0) voices[size_t(current)].gateOff();
  // at most kVoices hits ring: beyond, the oldest fades out in 3 ms while
  // the new hit starts in one of the spare voices
  int ringing = 0;
  for (auto& v : voices) ringing += v.active() && !v.fading() ? 1 : 0;
  if (ringing >= kVoices)
  {
    int oldest = -1;
    for (int i = 0; i < kPool; ++i)
      if (voices[size_t(i)].active() && !voices[size_t(i)].fading()
          && (oldest < 0 || voices[size_t(i)].age() < voices[size_t(oldest)].age()))
        oldest = i;
    if (oldest >= 0) voices[size_t(oldest)].steal();
  }
  int slot = -1;
  for (int i = 0; i < kPool && slot < 0; ++i)
    if (!voices[size_t(i)].active()) slot = i;
  if (slot < 0) // hits closer than the fades: reuse the oldest one
    for (int i = 0; i < kPool; ++i)
      if (slot < 0 || voices[size_t(i)].age() < voices[size_t(slot)].age()) slot = i;
  // amp = gain of the mixer x velocity (~drumGains 0.8), Vel > Amp 100 % = MDM1
  const Real sens = clampf(p[velAmp] / 100., 0., 1.);
  const Real amp = 0.8 * (1. - sens * (1. - clampf(velocity, 0., 1.)));
  // Spread: random position in +-spread, drawn at the hit
  const Real spreadPos = rng.bipolar() * clampf(p[spread] / 100., 0., 1.);
  auto& v = voices[size_t(slot)];
  v.startStamp = ++stamp;
  v.start(vc.engine, note, velocity, amp, spreadPos, touch, rng.next(), vc);
  if (pi(envMode) == kEnvOneShot) v.gateOff();
  current = slot;
  lastNote = note;
  hitCount = 0;
  hitPos = 0;
  hitPeak = 0.;
  live.hitId.fetch_add(1, std::memory_order_relaxed);
  live.hitLen.store(0, std::memory_order_relaxed);
  live.triggers.fetch_add(1, std::memory_order_relaxed);
}

void Engine::noteOn(int n, Real velocity)
{
  if (velocity <= 0.)
  {
    noteOff(n);
    return;
  }
  sustained.erase(std::remove(sustained.begin(), sustained.end(), n), sustained.end());
  held.erase(std::remove(held.begin(), held.end(), n), held.end());
  held.push_back(n);
  strike(n, velocity);
  live.note.store(n, std::memory_order_relaxed);
}

void Engine::noteOff(int n)
{
  if (sustain)
  {
    if (std::find(sustained.begin(), sustained.end(), n) == sustained.end()) sustained.push_back(n);
    return;
  }
  held.erase(std::remove(held.begin(), held.end(), n), held.end());
  // the note off closes the gate of the hit it started (later hits closed it
  // already)
  if (current >= 0 && voices[size_t(current)].note() == n) voices[size_t(current)].gateOff();
  if (held.empty()) live.note.store(-1, std::memory_order_relaxed);
}

void Engine::allNotesOff()
{
  held.clear();
  sustained.clear();
  sustain = false;
  for (auto& v : voices) v.gateOff();
  live.note.store(-1, std::memory_order_relaxed);
}

void Engine::pitchBend(Real v) { bend = clampf(v, -1., 1.); }

void Engine::controller(int cc, Real v)
{
  switch (cc)
  {
    case 1: wheel = clampf(v, 0., 1.); break;
    case 64:
    {
      const bool on = v >= 0.5;
      if (sustain && !on)
      {
        sustain = false;
        const auto pending = sustained;
        sustained.clear();
        for (int n : pending) noteOff(n);
      }
      sustain = on;
      break;
    }
    case 120:
    case 123: allNotesOff(); break;
    default: break;
  }
}

// channel pressure: the hit being played; after its note off, the tail keeps
// the last pressure received (main.scd)
void Engine::channelPressure(Real v)
{
  touch = clampf(v, 0., 1.);
  if (current >= 0) voices[size_t(current)].setTouch(touch);
}

// poly aftertouch: only the key of the hit being played
void Engine::polyPressure(int note, Real v)
{
  if (current >= 0 && voices[size_t(current)].note() == note)
  {
    touch = clampf(v, 0., 1.);
    voices[size_t(current)].setTouch(touch);
  }
}

void Engine::hit(Real velocity) { strike(lastNote, velocity); }

// ===========================================================================
// Audio
// ===========================================================================

void Engine::process(Real* outL, Real* outR, int n)
{
  syncRate();
  const auto vc = control();
  Strip::Settings st;
  const int fq[4] = {lowFreq, mid1Freq, mid2Freq, highFreq};
  const int gn[4] = {lowGain, mid1Gain, mid2Gain, highGain};
  const int qq[4] = {lowQ, mid1Q, mid2Q, highQ};
  for (int b = 0; b < 4; ++b)
  {
    st.eq.freq[b] = p[size_t(fq[b])];
    st.eq.gain[b] = p[size_t(gn[b])];
    st.eq.q[b] = p[size_t(qq[b])];
  }
  st.haasMix = p[haasMix] / 100.;
  st.haasDelay = p[haasDelay] / 1000.;
  st.haasFreq = p[haasFreq];
  st.pan = p[pan] / 100.;
  const Real levelTarget = [this] {
    const Real o = p[output] / 10.;
    return o * o * 2.0;
  }();
  if (!levelInit)
  {
    level = levelTarget;
    levelInit = true;
  }

  Real peak = 0.;
  int done = 0;
  while (done < n)
  {
    const int len = std::min(kHostChunk, n - done);
    const int need = len * osFactor;
    std::fill(bufL, bufL + need, 0.);
    std::fill(bufR, bufR + need, 0.);
    for (int s = 0; s < need; s += Voice::kMaxBlock)
    {
      const int m = std::min(Voice::kMaxBlock, need - s);
      for (auto& v : voices) v.render(vc, bufL + s, bufR + s, m);
      // the line amplifier of the track (Analog Character) carries the sum
      // of the hits into the mixer channel
      lineAmp.process(bufL + s, bufR + s, m, vc.analog);
      strip.process(st, bufL + s, bufR + s, m);
    }
    // level, output coupling capacitor and output amplifier at the engine
    // rate: the soft knee is decimated with the rest instead of folding back
    for (int i = 0; i < need; ++i)
    {
      level += levelCoef * (levelTarget - level);
      bufL[i] = dc[0].nextFrame(bufL[i] * level, dcCoeffs);
      bufR[i] = dc[1].nextFrame(bufR[i] * level, dcCoeffs);
    }
    for (int i = 0; i < need; ++i)
    {
      bufL[i] = outputStage(bufL[i]);
      bufR[i] = outputStage(bufR[i]);
    }
    Real* L = outL + done;
    Real* R = outR + done;
    Real* src[2] = {bufL, bufR};
    Real* dst[2] = {L, R};
    for (int c = 0; c < 2; ++c)
    {
      if (outR == outL && c == 1) break;
      if (osFactor == 1)
        std::copy(src[c], src[c] + len, dst[c]);
      else if (osFactor == 2)
        decLong[c].process(src[c], dst[c], len);
      else
      {
        decShort[c].process(src[c], tmp, 2 * len);
        decLong[c].process(tmp, dst[c], len);
      }
    }
    const Real hz = current >= 0 ? voices[size_t(current)].hz() : 0.;
    for (int i = 0; i < len; ++i)
    {
      // decimation filter ringing can exceed the knee by a hair
      L[i] = clampf(L[i], -1., 1.);
      if (outR != outL) R[i] = clampf(R[i], -1., 1.);
      const Real a = std::max(std::abs(L[i]), std::abs(R[i]));
      peak = std::max(peak, a);
      if (++scopeDecim >= 2)
      {
        scopeDecim = 0;
        const int sp = live.scopePos.load(std::memory_order_relaxed);
        live.scope[size_t(sp & (LiveState::kScopeSize - 1))].store(float(0.5 * (L[i] + R[i])), std::memory_order_relaxed);
        live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
      }
      // hit recorder
      if (hitPos < LiveState::kHitSize)
      {
        hitPeak = std::max(hitPeak, a);
        if (++hitCount >= hitStepSamples)
        {
          live.hitAmp[size_t(hitPos)].store(float(hitPeak), std::memory_order_relaxed);
          live.hitHz[size_t(hitPos)].store(float(hz), std::memory_order_relaxed);
          ++hitPos;
          live.hitLen.store(hitPos, std::memory_order_relaxed);
          hitCount = 0;
          hitPeak = 0.;
        }
      }
    }
    done += len;
  }

  int sounding = 0;
  for (auto& v : voices) sounding += v.active() ? 1 : 0;
  live.voices.store(sounding, std::memory_order_relaxed);
  if (current >= 0)
  {
    const auto& v = voices[size_t(current)];
    live.env.store(float(v.active() ? v.level() : 0.), std::memory_order_relaxed);
    live.hz.store(float(v.active() ? v.hz() : 0.), std::memory_order_relaxed);
    live.distGate.store(float(v.active() ? v.distGain() : 0.), std::memory_order_relaxed);
    live.distIn.store(float(std::max(v.active() ? v.distPeak() : 0., live.distIn.load(std::memory_order_relaxed) * 0.9)),
                      std::memory_order_relaxed);
  }
  live.wheel.store(float(wheel), std::memory_order_relaxed);
  live.touch.store(float(touch), std::memory_order_relaxed);
  live.peak.store(float(std::max(peak, live.peak.load(std::memory_order_relaxed) * 0.97)), std::memory_order_relaxed);
}

} // namespace tom
