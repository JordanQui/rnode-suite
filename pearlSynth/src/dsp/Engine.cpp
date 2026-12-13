#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace prl
{

// output amplifier: transparent below -2 dBFS, then a soft knee that never
// lets the plug-in go over 0 dBFS (same stage as evoPlugin)
static inline float outputStage(float x)
{
  const float a = std::abs(x);
  if (a <= 0.8f) return x;
  const float y = 0.8f + 0.2f * softSat((a - 0.8f) / 0.2f);
  return x < 0.f ? -y : y;
}

Engine::Engine()
{
  loadDefaults();
  for (int n = 0; n < 128; ++n) tuningTable[size_t(n)] = float(n);
  voice.prepare(0x5EED1979u);
}

void Engine::loadDefaults()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
}

void Engine::prepare(double sampleRate)
{
  hostSr = float(sampleRate);
  // 2x -> 1x: 95 taps, ~90 dB stop band. 4x -> 2x: 23 taps.
  decLong.design(47, 9.0);
  decShort.design(11, 8.0);
  osIndex = -1;
  applyOversampling(pi(oversampling));
}

void Engine::applyOversampling(int index)
{
  osIndex = std::clamp(index, 0, 2);
  osFactor = rnode::oversamplingFactor(double(hostSr), osIndex);
  sr = hostSr * float(osFactor);
  voice.setRate(sr);
  decLong.reset();
  decShort.reset();
  dc.clear();
  dcCoeffs = {1.f - kTwoPi * 8.f / sr}; // ~8 Hz whatever the engine rate
  dist.setRate(sr);
  levelCoef = 1.f - std::exp(-1.f / (0.006f * sr));
  levelInit = false;
  reset();
}

void Engine::reset()
{
  voice.reset();
  held.clear();
  sustained.clear();
  kbdInit = false;
  live.note.store(-1);
}

// ===========================================================================
// Keyboard
// ===========================================================================

void Engine::strike(float velocity)
{
  voice.trigger(p.data(), velocity);
  live.triggers.fetch_add(1, std::memory_order_relaxed);
}

void Engine::noteOn(int n, float velocity)
{
  syncRate();
  sustained.erase(std::remove(sustained.begin(), sustained.end(), n), sustained.end());
  held.erase(std::remove(held.begin(), held.end(), n), held.end());
  held.push_back(n);
  note = n;
  voice.setGate(pi(envMode) == kEnvGate);
  // every key strikes the drum (the SY-1 trigger input sees a new hit)
  strike(velocity);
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
  if (held.empty())
  {
    voice.setGate(false);
    live.note.store(-1, std::memory_order_relaxed);
  }
  else if (n == note)
  {
    // back to the previous key: the pitch moves, the drum is not struck again
    note = held.back();
    live.note.store(note, std::memory_order_relaxed);
  }
}

void Engine::allNotesOff()
{
  held.clear();
  sustained.clear();
  sustain = false;
  voice.setGate(false);
  live.note.store(-1, std::memory_order_relaxed);
}

void Engine::pitchBend(float v) { bend = clampf(v, -1.f, 1.f); }

void Engine::controller(int cc, float v)
{
  switch (cc)
  {
    case 1: wheel = clampf(v, 0.f, 1.f); break;
    case 64:
    {
      const bool on = v >= 0.5f;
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

void Engine::hit(float velocity)
{
  syncRate();
  if (held.empty()) voice.setGate(false);
  strike(velocity);
}

// keyboard CV: key tracking (through the tuning table) and glide (RC lag)
void Engine::updateKeyboardCv(int nEngine)
{
  const float target = clampf(p[keyTrack] / 100.f, 0.f, 1.f) * (tuningTable[size_t(std::clamp(note, 0, 127))] - 60.f);
  const float t = glideSeconds(p[glide]);
  if (!kbdInit || t <= 0.f)
  {
    kbdCv = target;
    kbdInit = true;
    return;
  }
  kbdCv += (1.f - std::exp(-float(nEngine) / (sr * t))) * (target - kbdCv);
}

// ===========================================================================
// Audio
// ===========================================================================

void Engine::process(float* outL, float* outR, int n)
{
  syncRate();
  const float bendSemis = bend * p[bendRange];
  const float distAmt = clampf(std::round(p[distortion]), 0.f, 99.f);
  const float levelTarget = [this] {
    const float o = p[output] / 10.f;
    return o * o * 2.0f;
  }();
  if (!levelInit)
  {
    level = levelTarget;
    levelInit = true;
  }
  float peak = 0.f, distPeak = 0.f;
  int done = 0;
  while (done < n)
  {
    const int len = std::min(kHostChunk, n - done);
    const int need = len * osFactor;
    for (int s = 0; s < need; s += 16)
    {
      const int m = std::min(16, need - s);
      updateKeyboardCv(m);
      voice.render(p.data(), kbdCv, bendSemis, wheel, buf + s, m);
    }
    // back end, at the engine rate so that the clipper and the amplifier's
    // soft knee are decimated with the rest (at the host rate they would
    // fold back): the Evolver's distortion + gate after the VCA, the OUTPUT
    // level, the output coupling capacitor and the output amplifier
    for (int i = 0; i < need; ++i)
    {
      distPeak = std::max(distPeak, std::abs(buf[i]));
      level += levelCoef * (levelTarget - level);
      const float v = dist.process(buf[i], distAmt) * level;
      buf[i] = outputStage(dc.nextFrame(v, dcCoeffs));
    }
    float* L = outL + done;
    if (osFactor == 1)
      std::copy(buf, buf + len, L);
    else if (osFactor == 2)
      decLong.process(buf, L, len);
    else
    {
      decShort.process(buf, tmp, 2 * len);
      decLong.process(tmp, L, len);
    }
    for (int i = 0; i < len; ++i)
    {
      // decimation filter ringing can exceed the knee by a hair
      const float y = clampf(L[i], -1.f, 1.f);
      L[i] = y;
      peak = std::max(peak, std::abs(y));
      if (++scopeDecim >= 2)
      {
        scopeDecim = 0;
        const int sp = live.scopePos.load(std::memory_order_relaxed);
        live.scope[size_t(sp & (LiveState::kScopeSize - 1))].store(y, std::memory_order_relaxed);
        live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
      }
    }
    if (outR != outL) std::copy(L, L + len, outR + done);
    done += len;
  }

  live.eg1.store(voice.liveEg1, std::memory_order_relaxed);
  live.eg2.store(voice.liveEg2, std::memory_order_relaxed);
  live.lfo.store(voice.liveLfo, std::memory_order_relaxed);
  live.cut1.store(voice.liveCut1, std::memory_order_relaxed);
  live.cut2.store(voice.liveCut2, std::memory_order_relaxed);
  live.res.store(voice.liveRes, std::memory_order_relaxed);
  live.pitchHz.store(voice.livePitchHz, std::memory_order_relaxed);
  live.peak.store(std::max(peak, live.peak.load(std::memory_order_relaxed) * 0.97f), std::memory_order_relaxed);
  live.distIn.store(std::max(distPeak, live.distIn.load(std::memory_order_relaxed) * 0.9f), std::memory_order_relaxed);
  live.distGate.store(dist.gain(), std::memory_order_relaxed);
}

} // namespace prl
