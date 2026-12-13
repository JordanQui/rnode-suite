#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace snr
{

// output amplifier: transparent below -2 dBFS, then a soft knee that never
// lets the plug-in go over 0 dBFS (same stage as evoPlugin / pearlSynth)
static inline real outputStage(real x)
{
  const real a = std::abs(x);
  if (a <= 0.8) return x;
  const real y = 0.8 + 0.2 * softSat((a - 0.8) / 0.2);
  return x < 0.0 ? -y : y;
}

Engine::Engine()
{
  loadDefaults();
  voice.prepare(0x5A4E2026u);
  acTol.init(0x5A4E2026u);
  jitter.seed = 0x5A4E2026u * 747796405u + 2891336453u;
}

void Engine::loadDefaults()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
  pe = p;
}

void Engine::prepare(double sampleRate)
{
  hostSr = real(sampleRate);
  // 2x -> 1x: 95 taps, ~90 dB stop band. 4x -> 2x: 23 taps.
  for (auto* d : {&decLongL, &decLongR}) d->design(47, 9.0);
  for (auto* d : {&decShortL, &decShortR}) d->design(11, 8.0);
  haas.allocate(double(hostSr) * double(kMaxOversampling));
  osIndex = -1;
  applyOversampling(pi(oversampling));
}

void Engine::applyOversampling(int index)
{
  osIndex = std::clamp(index, 0, 2);
  osFactor = rnode::oversamplingFactor(double(hostSr), osIndex);
  sr = hostSr * real(osFactor);
  voice.setRate(sr);
  for (auto* d : {&decLongL, &decLongR, &decShortL, &decShortR}) d->reset();
  dcL.set(8.0, sr); // ~8 Hz whatever the engine rate
  dcR.set(8.0, sr);
  dcL.reset();
  dcR.reset();
  dist.setRate(sr);
  lineAmp.setRate(sr);
  lineAmp.reset();
  haas.setRate(double(sr));
  levelCoef = 1.0 - std::exp(-1.0 / (0.006 * sr));
  levelInit = false;
  panCoef = 1.0 - std::exp(-1.0 / (0.004 * sr));
  reset();
}

void Engine::reset()
{
  voice.reset();
  held.clear();
  sustained.clear();
  live.note.store(-1);
}

// the mod wheel moves one parameter (MDM1: +-100 % = the whole travel)
void Engine::updateEffective()
{
  pe = p;
  const int dest = wheelDestParam(pi(wheelDest));
  const auto& d = paramDefs()[size_t(dest)];
  pe[size_t(dest)] = clip(p[size_t(dest)] + p[wheelDepth] / 100.0 * wheel * (d.max - d.min), d.min, d.max);
}

// ===========================================================================
// Keys
// ===========================================================================

void Engine::strike(real velocity)
{
  updateEffective();
  voice.setGate(true);
  voice.hit(pe.data(), velocity, flamSeconds(p[flam]));
  live.triggers.fetch_add(1, std::memory_order_relaxed);
}

void Engine::noteOn(int n, real velocity)
{
  syncRate();
  sustained.erase(std::remove(sustained.begin(), sustained.end(), n), sustained.end());
  held.erase(std::remove(held.begin(), held.end(), n), held.end());
  held.push_back(n);
  note = n;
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
    // Gate: the note off releases the VCA (MDM1). One Shot: the drum rings out
    if (pi(envMode) == kEnvGate) voice.setGate(false);
    channelPressure(0.0);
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
  if (pi(envMode) == kEnvGate) voice.setGate(false);
  channelPressure(0.0);
  live.note.store(-1, std::memory_order_relaxed);
}

void Engine::pitchBend(real v) { bend = clip(v, -1.0, 1.0); }

void Engine::controller(int cc, real v)
{
  switch (cc)
  {
    case 1: wheel = clip(v, 0.0, 1.0); break;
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

void Engine::channelPressure(real v)
{
  voice.setTouch(v);
  live.touch.store(float(clip(v, 0.0, 1.0)), std::memory_order_relaxed);
}

void Engine::polyPressure(int n, real v)
{
  if (n == note && !held.empty()) channelPressure(v);
}

void Engine::hit(real velocity)
{
  syncRate();
  strike(velocity);
  // the pad has no note off: in Gate mode the VCA closes unless a key is held
  if (held.empty() && pi(envMode) == kEnvGate) voice.setGate(false);
}

// ===========================================================================
// Audio
// ===========================================================================

void Engine::process(real* outL, real* outR, int n)
{
  syncRate();
  updateEffective();
  const real kbdSemis = clip(p[keyTrack] / 100.0, 0.0, 1.0) * real(std::clamp(note, 0, 127) - kRefNote)
                         + bend * p[bendRange];
  const real distAmt = clip(std::round(p[distortion]), 0.0, 99.0);
  // analog character: OTA VCA, A/D in front of the distortion (when it is
  // on), VCO jitter of the drum's pitch, line amplifier
  const real an = clip(p[analog], 0.0, 100.0) / 50.0;
  vca.setVca(an, acTol.bias[0]);
  const real vcaGain = acTol.gainFactor(an);
  const bool adc = an > 0.0 && distAmt > 0.0;
  const real levelTarget = faderGain(p[output]);
  if (!levelInit)
  {
    level = levelTarget;
    levelInit = true;
  }
  Haas::Settings hs;
  hs.mix = std::clamp(double(p[haasMix]) / 100.0, 0.0, 1.0);
  hs.delay = double(haasSeconds(p[haasDelay]));
  hs.freq = double(haasHz(p[haasFreq]));
  real peak = 0.0, distPeak = 0.0;
  int done = 0;
  while (done < n)
  {
    const int len = std::min(kHostChunk, n - done);
    const int need = len * osFactor;
    const real semis = an > 0.0 ? kbdSemis + an * jitter.process(real(need) / sr) : kbdSemis;
    voice.render(pe.data(), semis, mono, need);
    // back end, at the engine rate so that the clippers are decimated with
    // the rest: the Evolver's distortion + gate after the VCA, the line
    // amplifier (Analog Character), the OUTPUT level, the hit position, the
    // output capacitors and amplifier
    for (int i = 0; i < need; ++i)
    {
      if (an > 0.0)
      {
        mono[i] = vca.process(mono[i]) * vcaGain;
        if (adc) mono[i] = ac::softKnee(mono[i], an);
      }
      distPeak = std::max(distPeak, std::abs(mono[i]));
      mono[i] = dist.process(mono[i], distAmt);
    }
    lineAmp.process(mono, need, an);
    for (int i = 0; i < need; ++i)
    {
      level += levelCoef * (levelTarget - level);
      const real v = mono[i] * level;
      panSm += panCoef * (voice.hitPan() - panSm);
      // equal power, centre = the mono level on both sides
      // (sin(a) written cos(pi/2 - a): in double cos(pi/4) != sin(pi/4) by
      // one ulp, the symmetric form keeps the centre bit-exact mono). The
      // gains are recomputed only when the position moves.
      const real x = clip(panSm, -1.0, 1.0);
      if (std::abs(x - panX) > 0.0)
      {
        panX = x;
        panGL = std::cos((1.0 + x) * (kPi * 0.25)) * 1.41421356;
        panGR = std::cos((1.0 - x) * (kPi * 0.25)) * 1.41421356;
      }
      bufL[i] = dcL.process(v * panGL);
      bufR[i] = dcR.process(v * panGR);
    }
    // the MDM1 channel strip: Haas (highs of the right side delayed)
    haas.process(hs, bufL, bufR, need);
    for (int i = 0; i < need; ++i)
    {
      bufL[i] = outputStage(bufL[i]);
      bufR[i] = outputStage(bufR[i]);
    }
    real* L = outL + done;
    real* R = outR + done;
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
      decShortL.process(bufL, tmpL, 2 * len);
      decLongL.process(tmpL, L, len);
      decShortR.process(bufR, tmpR, 2 * len);
      decLongR.process(tmpR, R, len);
    }
    for (int i = 0; i < len; ++i)
    {
      // decimation filter ringing can exceed the knee by a hair
      L[i] = clip(L[i], -1.0, 1.0);
      R[i] = clip(R[i], -1.0, 1.0);
      peak = std::max(peak, std::max(std::abs(L[i]), std::abs(R[i])));
      if (++scopeDecim >= 2)
      {
        scopeDecim = 0;
        const int sp = live.scopePos.load(std::memory_order_relaxed);
        live.scope[size_t(sp & (LiveState::kScopeSize - 1))].store(float(0.5 * (L[i] + R[i])), std::memory_order_relaxed);
        live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
      }
    }
    done += len;
  }

  live.body.store(float(voice.liveBody), std::memory_order_relaxed);
  live.wires.store(float(voice.liveWires), std::memory_order_relaxed);
  live.rattle.store(float(voice.liveRattle), std::memory_order_relaxed);
  live.gate.store(float(voice.liveGate), std::memory_order_relaxed);
  live.bend.store(float(voice.liveBend), std::memory_order_relaxed);
  live.pitchHz.store(float(voice.livePitchHz), std::memory_order_relaxed);
  live.pan.store(float(panSm), std::memory_order_relaxed);
  live.wheel.store(float(wheel), std::memory_order_relaxed);
  const int np = voice.livePartials;
  for (int k = 0; k < np; ++k)
  {
    live.partialHz[size_t(k)].store(float(voice.livePartialHz[k]), std::memory_order_relaxed);
    live.partialAmp[size_t(k)].store(float(voice.livePartialAmp[k]), std::memory_order_relaxed);
  }
  live.partialsBatter.store(voice.livePartialsBatter, std::memory_order_relaxed);
  live.partials.store(np, std::memory_order_relaxed);
  live.peak.store(std::max(float(peak), live.peak.load(std::memory_order_relaxed) * 0.97f), std::memory_order_relaxed);
  live.distIn.store(std::max(float(distPeak), live.distIn.load(std::memory_order_relaxed) * 0.9f), std::memory_order_relaxed);
  live.distGate.store(float(dist.gain()), std::memory_order_relaxed);
}

} // namespace snr
