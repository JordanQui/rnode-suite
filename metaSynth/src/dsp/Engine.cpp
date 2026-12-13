#include "Engine.h"

#include <algorithm>

namespace meta
{

// analog output stage: transparent below -2 dBFS, then a soft knee that
// never goes over 0 dBFS (from evoPlugin)
static inline float outputStage(float x)
{
  const float a = std::abs(x);
  if (a <= 0.8f) return x;
  const float y = 0.8f + 0.2f * fastTanh((a - 0.8f) / 0.2f);
  return x < 0.f ? -y : y;
}

Engine::Engine()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
  for (int n = 0; n < 128; ++n) tuningTable[size_t(n)] = float(n);
}

void Engine::prepare(double sampleRate)
{
  hostSr = float(sampleRate);
  for (int i = 0; i < kMaxVoices; ++i) voiceArr[size_t(i)].prepare(hostSr, 0x1234567u + 0x9E3779B9u * uint32_t(i + 1));
  reso.prepare(hostSr);
  delay.prepare(hostSr);
  reverb.prepare(hostSr);
  dcL.prepare(hostSr);
  dcR.prepare(hostSr);
  // 2x -> 1x: 95 taps, ~90 dB stop band from 0.56 fs (flat to ~21 kHz at 48k).
  // The earlier stages only have to protect what the next ones keep.
  static const int halfLen[kMaxOsIndex] = {47, 11, 5, 3};
  static const double beta[kMaxOsIndex] = {9.0, 8.0, 7.0, 6.0};
  for (int s = 0; s < kMaxOsIndex; ++s)
    for (auto& d : dec[s]) d.design(halfLen[s], beta[s]);
  osIndex = -1;
  applyOversampling(pi(oversampling));
}

// engine rate = host rate x 1/2/4/8 (16: bench only). Never allocates (audio thread).
void Engine::applyOversampling(int index)
{
  osIndex = std::clamp(index, 0, kMaxOsIndex);
  osFactor = rnode::oversamplingFactor(double(hostSr), osIndex);
  osStages = 0;
  while ((1 << osStages) < osFactor) ++osStages;
  sr = hostSr * float(osFactor);
  block = std::clamp(int(std::lround(sr / 1500.f)), 8, kMaxBlock); // ~1.5 kHz control rate
  for (auto& v : voiceArr) v.setRate(sr);
  for (auto& stage : dec)
    for (auto& d : stage) d.reset();
  fifoFill = 0;
  reset();
}

void Engine::reset()
{
  for (auto& v : voiceArr) v.reset();
  held.clear();
  sustained.clear();
  freePhase.fill(0.0);
  gPhase.fill(0.0);
  gSnap = true;
  reso.reset();
  delay.reset();
  reverb.reset();
  // not a play mode change: notes arriving before the first block are kept
  lastMode = mode();
}

// ===========================================================================
// Notes
// ===========================================================================

void Engine::retrigGlobalCurves()
{
  for (int f = kVoiceFaders; f < kNumFaders; ++f) gPhase[size_t(f)] = 0.0;
}

Voice* Engine::allocate(int note)
{
  const int count = std::clamp(pi(voices), 1, kMaxVoices);
  for (int i = 0; i < count; ++i)
    if (voiceArr[size_t(i)].keyHeld && voiceArr[size_t(i)].note == note) return &voiceArr[size_t(i)];
  auto pick = [&](auto pred) {
    int best = -1;
    for (int i = 0; i < count; ++i)
      if (pred(voiceArr[size_t(i)]) && (best < 0 || voiceArr[size_t(i)].age < voiceArr[size_t(best)].age)) best = i;
    return best;
  };
  int b = pick([](const Voice& v) { return v.isFree(); });
  if (b < 0) b = pick([](const Voice& v) { return !v.keyHeld; });
  if (b < 0) b = pick([](const Voice&) { return true; });
  return &voiceArr[size_t(std::max(b, 0))];
}

void Engine::noteOn(int note, float velocity)
{
  sustained.erase(std::remove(sustained.begin(), sustained.end(), note), sustained.end());
  const bool wasEmpty = held.empty();
  held.erase(std::remove(held.begin(), held.end(), note), held.end());
  held.push_back(note);
  lastVelocity = velocity;
  const float pitch = notePitch(note);
  resoKey = note;
  // every note restarts the Retrig / One-shot curves (like the slider
  // automation retrigger of the original)
  retrigGlobalCurves();

  switch (mode())
  {
    case kPlayMono:
    {
      auto& v = voiceArr[0];
      if (wasEmpty || !v.gate) v.noteOn(pitch, velocity, p[glide] > 0.f && !v.isFree(), lastPitch);
      else
      {
        v.setPitch(pitch);
        v.retrigCurves();
      }
      v.keyHeld = true;
      v.note = note;
      v.age = ++ageCounter;
      displayVoice = 0;
      break;
    }
    default:
    {
      Voice* v = allocate(note);
      const bool glideFrom = p[glide] > 0.f && !wasEmpty;
      v->noteOn(pitch, velocity, glideFrom, lastPitch);
      v->keyHeld = true;
      v->note = note;
      v->age = ++ageCounter;
      displayVoice = int(v - voiceArr.data());
      break;
    }
  }
  lastPitch = pitch;
}

void Engine::noteOff(int note)
{
  if (sustain)
  {
    sustained.push_back(note);
    return;
  }
  held.erase(std::remove(held.begin(), held.end(), note), held.end());
  switch (mode())
  {
    case kPlayMono:
    {
      auto& v = voiceArr[0];
      if (held.empty())
      {
        v.gateOff();
        v.keyHeld = false;
      }
      else
      {
        v.setPitch(notePitch(held.back()));
        v.note = held.back();
        resoKey = held.back();
      }
      break;
    }
    default:
      for (auto& v : voiceArr)
        if (v.keyHeld && v.note == note)
        {
          v.gateOff();
          v.keyHeld = false;
        }
      break;
  }
}

void Engine::allNotesOff()
{
  held.clear();
  sustained.clear();
  sustain = false;
  for (auto& v : voiceArr)
  {
    v.keyHeld = false;
    v.gateOff();
  }
}

void Engine::pitchBend(float v) { bend = v; }

void Engine::sustainPedal(bool down)
{
  if (sustain && !down)
  {
    sustain = false;
    auto pending = sustained;
    sustained.clear();
    for (int nn : pending) noteOff(nn);
  }
  sustain = down;
}

void Engine::setTransport(bool playing, double bpm, double ppq)
{
  hostPlaying = playing;
  if (bpm > 1.0) hostBpm = bpm;
  hostPpq = ppq;
}

// ===========================================================================
// Curve clocks
// ===========================================================================

void Engine::updateCurveClocks(float dt)
{
  const float bps = float(hostBpm / 60.0);
  const float k = smoothCoef(dt, kDeClickSeconds);
  for (int f = 0; f < kNumFaders; ++f)
  {
    const float rate = p[size_t(curveParam(f, kCurveRate))];
    const float hz = curveHz(rate, bps);
    // free running clock (tempo synced curves follow the song position)
    double& fp = freePhase[size_t(f)];
    if (rateIsSync(rate) && hostPlaying)
    {
      const double cyc = hostPpq / double(syncBeats(rate));
      fp = cyc - std::floor(cyc);
    }
    else
    {
      fp += double(hz) * double(dt);
      fp -= std::floor(fp);
    }
    if (f < kVoiceFaders) continue;

    // global faders (Resochord, delay, reverb, mix): evaluated once
    const int trig = pi(curveParam(f, kCurveTrig));
    float ph = float(fp);
    if (trig != kTrigFree)
    {
      double& q = gPhase[size_t(f)];
      ph = float(q);
      q += double(hz) * double(dt);
      if (trig == kTrigRetrig) q -= std::floor(q);
      else q = std::min(q, 1.0);
    }
    gShown[size_t(f)] = ph;
    gNorm[size_t(f)] = applyCurve(p.data(), curves, f, ph, gVal[size_t(f)]);
    if (deClicked(f))
    {
      if (gSnap) gSm[size_t(f)].reset(gVal[size_t(f)]);
      gVal[size_t(f)] = gSm[size_t(f)].process(gVal[size_t(f)], k);
    }
  }
  gSnap = false;
  if (hostPlaying) hostPpq += double(dt) * hostBpm / 60.0;
}

// ===========================================================================
// Audio
// ===========================================================================

void Engine::process(float* outL, float* outR, int n)
{
  if (pi(oversampling) != osIndex) applyOversampling(pi(oversampling));
  int done = 0;
  while (done < n)
  {
    const int len = std::min(kHostChunk, n - done);
    const int need = len * osFactor;
    while (fifoFill < need)
    {
      const int b = rnode::controlBlock(need - fifoFill, block);
      renderBlock(fifoL + fifoFill, fifoR + fifoFill, b);
      fifoFill += b;
    }
    float* L = outL + done;
    float* R = outR + done;
    // decimation cascade, highest rate first
    const float* srcL = fifoL;
    const float* srcR = fifoR;
    for (int st = osStages - 1; st >= 0; --st)
    {
      const int outLen = len << st;
      float* dL = st == 0 ? L : decTmp[st & 1][0];
      float* dR = st == 0 ? R : decTmp[st & 1][1];
      dec[st][0].process(srcL, dL, outLen);
      dec[st][1].process(srcR, dR, outLen);
      srcL = dL;
      srcR = dR;
    }
    if (osStages == 0)
    {
      std::copy(fifoL, fifoL + len, L);
      std::copy(fifoR, fifoR + len, R);
    }
    fifoFill -= need;
    std::copy(fifoL + need, fifoL + need + fifoFill, fifoL);
    std::copy(fifoR + need, fifoR + need + fifoFill, fifoR);
    postProcess(L, R, len);
    done += len;
  }
}

void Engine::renderBlock(float* outL, float* outR, int n)
{
  // play mode change: everything is released
  if (mode() != lastMode)
  {
    for (auto& v : voiceArr)
    {
      v.gateOff();
      v.keyHeld = false;
    }
    held.clear();
    lastMode = mode();
  }
  if (mode() == kPlayPoly)
    for (int i = std::clamp(pi(voices), 1, kMaxVoices); i < kMaxVoices; ++i)
      if (voiceArr[size_t(i)].gate) voiceArr[size_t(i)].gateOff();

  const float dt = float(n) / sr;
  updateCurveClocks(dt);

  // tuned pitch read every block, so a retuning (MTS-ESP, new scale) follows live
  for (auto& v : voiceArr)
    if (!v.isFree()) v.setPitch(notePitch(v.note));

  VoiceCtx ctx;
  ctx.p = p.data();
  ctx.curves = curves;
  ctx.freePhase = freePhase.data();
  ctx.sr = sr;
  ctx.filterOvs = osFactor == 1 ? 2 : 1;
  ctx.wideBlep = osFactor > 1;
  ctx.beatsPerSec = float(hostBpm / 60.0);
  ctx.bendSemis = bend * p[bendRange];
  ctx.abMix = gVal[abMix];
  ctx.ring = gVal[ringMod];
  ctx.dist = gVal[distortion];
  ctx.dronePitch = notePitch(pi(droneNote));
  ctx.analog = p[analog] / 50.f;

  std::fill(mixL, mixL + n, 0.f);
  std::fill(mixR, mixR + n, 0.f);
  int active = 0;
  for (auto& v : voiceArr)
    if (!v.isFree())
    {
      v.render(ctx, mixL, mixR, n);
      ++active;
    }
  const float g = mode() == kPlayPoly ? 1.4f : 2.f;
  for (int i = 0; i < n; ++i)
  {
    outL[i] = mixL[i] * g;
    outR[i] = mixR[i] * g;
  }

  // live state for the editor
  const auto& dv = voiceArr[size_t(std::clamp(displayVoice, 0, kMaxVoices - 1))];
  for (int f = 0; f < kNumFaders; ++f)
  {
    const bool vf = f < kVoiceFaders;
    live.norm[size_t(f)].store(vf ? dv.norm[size_t(f)] : gNorm[size_t(f)], std::memory_order_relaxed);
    live.phase[size_t(f)].store(vf ? dv.shownPhase[size_t(f)] : gShown[size_t(f)], std::memory_order_relaxed);
  }
  live.activeVoices.store(active, std::memory_order_relaxed);
}

// host rate: Resochord, delay, reverb, volume, output stage
void Engine::postProcess(float* outL, float* outR, int n)
{
  reso.process(outL, outR, n, tuningTable.data(), resoKey, gVal[resoPitch], int(gVal[resoChord]),
               decaySeconds(gVal[resoDecay]), gVal[resoDamp] / 100.f, gVal[resoMix] / 100.f, curveOn(resoMix));
  delay.process(outL, outR, n, delaySeconds(gVal[dlyTime]), gVal[dlyFb] / 100.f, gVal[dlyMix] / 100.f);
  reverb.process(outL, outR, n, decaySeconds(gVal[revSize]), gVal[revDamp] / 100.f, gVal[revMix] / 100.f,
                 curveOn(revMix));

  const float v = p[volume] / 100.f;
  const float target = v * v * 1.6f;
  float peak = 0.f;
  for (int i = 0; i < n; ++i)
  {
    volSm += 0.002f * (target - volSm);
    outL[i] = outputStage(dcL.process(outL[i] * volSm));
    outR[i] = outputStage(dcR.process(outR[i] * volSm));
    peak = std::max(peak, std::max(std::abs(outL[i]), std::abs(outR[i])));
    if (++scopeDecim >= 2)
    {
      scopeDecim = 0;
      const int sp = live.scopePos.load(std::memory_order_relaxed);
      live.scope[size_t(sp & (LiveState::kScopeSize - 1))].store(0.5f * (outL[i] + outR[i]), std::memory_order_relaxed);
      live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
    }
  }
  live.peak.store(std::max(peak, live.peak.load(std::memory_order_relaxed) * 0.97f), std::memory_order_relaxed);
}

} // namespace meta
