#include "Engine.h"

#include <algorithm>

namespace granu
{

// analog output stage: transparent below -2 dBFS, then a soft knee that
// never goes over 0 dBFS (from evoPlugin)
static inline double outputStage(double x)
{
  const double a = std::abs(x);
  if (a <= 0.8) return x;
  const double y = 0.8 + 0.2 * fastTanh((a - 0.8) / 0.2);
  return x < 0.0 ? -y : y;
}

Engine::Engine()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
  for (int n = 0; n < 128; ++n) tuningTable[size_t(n)] = double(n);
  for (int i = 0; i < 2; ++i) lfo[i].rng.s = 0x51ED270Bu + uint32_t(i) * 0x9E3779B9u;
  fillGrainWindow(0.0, 0.0, window.data());
}

void Engine::prepare(double sampleRate)
{
  hostSr = double(sampleRate);
  spectral.prepare();
  for (int i = 0; i < kMaxVoices; ++i)
    voiceArr[size_t(i)].prepare(hostSr, 1, 0x1234567u + 0x9E3779B9u * uint32_t(i + 1));
  delay.prepare(hostSr);
  reverb.prepare(hostSr);
  dcL.prepare(hostSr);
  dcR.prepare(hostSr);
  for (int c = 0; c < 2; ++c)
  {
    decLong[c].design(47, 9.0);
    decShort[c].design(11, 8.0);
  }
  osIndex = -1;
  applyOversampling(pi(oversampling));
}

// analog stage rate = host rate x 1/2/4.0 Never allocates (audio thread).
void Engine::applyOversampling(int index)
{
  osIndex = std::clamp(index, 0, 2);
  osFactor = 1 << osIndex;
  for (auto& v : voiceArr) v.setRate(hostSr, osFactor);
  for (int c = 0; c < 2; ++c)
  {
    decLong[c].reset();
    decShort[c].reset();
  }
  reset();
}

void Engine::reset()
{
  for (auto& v : voiceArr) v.reset();
  held.clear();
  sustained.clear();
  delay.reset();
  reverb.reset();
  lastMode = mode();
}

void Engine::setSample(const SampleData* s)
{
  if (s == smp) return;
  smp = s;
  for (auto& v : voiceArr) v.dropSample();
  freeScan = 0.0;
  live.sampleSeq.store(s != nullptr ? s->seq : 0ull, std::memory_order_relaxed);
}

// ===========================================================================
// Notes
// ===========================================================================

bool Engine::anyKeyHeld() const
{
  for (int i = 0; i < voiceCount(); ++i)
    if (voiceArr[size_t(i)].keyHeld) return true;
  return false;
}

bool Engine::scanReset(bool firstNote) const
{
  switch (pi(scanSync))
  {
    case kScanKey: return true;
    case kScanLegato: return firstNote;
    default: return false;
  }
}

Voice* Engine::allocate(int channel, int note)
{
  const int count = voiceCount();
  const bool mpe = mode() == kPlayMpe;
  // same key again: reuse its voice (the envelope piles up, GR-2 style)
  for (int i = 0; i < count; ++i)
  {
    auto& v = voiceArr[size_t(i)];
    if (v.note == note && !v.isFree() && (!mpe || v.channel == channel)) return &v;
  }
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

void Engine::noteOn(int channel, int note, double vel)
{
  channel &= 15;
  sustained.erase(std::remove(sustained.begin(), sustained.end(), std::make_pair(channel, note)), sustained.end());
  const bool first = !anyKeyHeld();
  const double pitch = notePitch(note);
  const bool mpe = mode() == kPlayMpe;
  if (mpe && channel != 0) chPressure[channel] = 0.0; // pressure follows the note on

  if (mode() == kPlayMono)
  {
    held.erase(std::remove(held.begin(), held.end(), note), held.end());
    held.push_back(note);
    auto& v = voiceArr[0];
    if (first || !v.gate) v.noteOn(channel, note, pitch, vel, p[glide] > 0.0 && !v.isFree(), lastPitch, scanReset(first));
    else
    {
      v.setPitch(pitch); // legato
      v.note = note;
      v.channel = channel;
    }
    v.keyHeld = true;
    v.age = ++ageCounter;
    displayVoice = 0;
  }
  else
  {
    Voice* v = allocate(channel, note);
    v->noteOn(channel, note, pitch, vel, p[glide] > 0.0 && !first, lastPitch, scanReset(first));
    v->keyHeld = true;
    v->age = ++ageCounter;
    displayVoice = int(v - voiceArr.data());
  }
  lastPitch = pitch;
}

void Engine::noteOff(int channel, int note)
{
  channel &= 15;
  if (sustain)
  {
    sustained.emplace_back(channel, note);
    return;
  }
  noteOffInternal(channel, note);
}

void Engine::noteOffInternal(int channel, int note)
{
  if (mode() == kPlayMono)
  {
    held.erase(std::remove(held.begin(), held.end(), note), held.end());
    auto& v = voiceArr[0];
    if (held.empty())
    {
      if (v.keyHeld)
      {
        v.gateOff();
        v.keyHeld = false;
      }
    }
    else if (v.note == note)
    {
      v.note = held.back();
      v.setPitch(notePitch(v.note));
    }
    return;
  }
  const bool mpe = mode() == kPlayMpe;
  for (auto& v : voiceArr)
    if (v.keyHeld && v.note == note && (!mpe || v.channel == channel))
    {
      v.gateOff();
      v.keyHeld = false;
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

void Engine::setTransport(bool playing, double bpm, double ppq)
{
  if (bpm > 1.0) hostBpm = bpm;
  if (playing) beatPos = ppq; // follows the song position (loops, jumps)
  hostPlaying = playing;
}

void Engine::pitchBend(int channel, double v)
{
  if (mode() == kPlayMpe && channel != 0) chBend[channel & 15] = v;
  else bend = v;
}

void Engine::channelPressure(int channel, double v)
{
  if (mode() == kPlayMpe && channel != 0) chPressure[channel & 15] = v;
  else pressure = v;
}

void Engine::polyPressure(int channel, int note, double v)
{
  const bool mpe = mode() == kPlayMpe;
  for (auto& vc : voiceArr)
    if (vc.keyHeld && vc.note == note && (!mpe || vc.channel == channel)) vc.polyPressure = v;
}

void Engine::controller(int channel, int cc, double v)
{
  if (cc == 74)
  {
    if (mode() == kPlayMpe && channel != 0) chTimbre[channel & 15] = v; // MPE timbre (Y)
    else timbre = v;
    return;
  }
  switch (cc)
  {
    case 1: modWheel = v; break; // from any channel (MPE controllers send it on the master channel)
    case 64:
    {
      const bool on = v >= 0.5;
      if (sustain && !on)
      {
        sustain = false;
        auto pending = sustained;
        sustained.clear();
        for (auto [c, nn] : pending) noteOffInternal(c, nn);
      }
      sustain = on;
      break;
    }
    case 120:
    case 123: allNotesOff(); break;
    default: break;
  }
}

// ===========================================================================
// Audio
// ===========================================================================

void Engine::process(double* outL, double* outR, int n)
{
  if (pi(oversampling) != osIndex) applyOversampling(pi(oversampling));
  int done = 0;
  while (done < n)
  {
    const int len = std::min(kChunk, n - done);
    renderChunk(outL + done, outR + done, len);
    done += len;
  }
}

void Engine::renderChunk(double* outL, double* outR, int n)
{
  // play mode change: everything is released
  if (mode() != lastMode)
  {
    allNotesOff();
    lastMode = mode();
  }
  if (mode() != kPlayMono)
    for (int i = voiceCount(); i < kMaxVoices; ++i)
      if (voiceArr[size_t(i)].gate)
      {
        voiceArr[size_t(i)].gateOff();
        voiceArr[size_t(i)].keyHeld = false;
      }

  const double dt = double(n) / hostSr;

  // shared grain window (GR-2: one window per part)
  if (std::abs(p[winTilt] - shownTilt) > 1e-6 || std::abs(p[winCurve] - shownCurve) > 1e-6)
  {
    shownTilt = p[winTilt];
    shownCurve = p[winCurve];
    fillGrainWindow(shownTilt / 100.0, shownCurve / 100.0, window.data());
  }

  // free running clocks
  double lfoVal[2];
  for (int i = 0; i < 2; ++i)
  {
    const int base = i == 0 ? lfo1Rate : lfo2Rate;
    if (pi(base + kLfSync) != 0)
      lfoVal[i] = lfo[i].processAt(pi(base + kLfShape), beatPos / lfoDivBeats(pi(base + kLfDiv)));
    else
      lfoVal[i] = lfo[i].process(pi(base + kLfShape), lfoHz(p[size_t(base)]), dt);
  }
  if (smp != nullptr && smp->length > 0)
    freeScan = freeScan + double(scanSpeed(p[scan])) * double(dt) * smp->sampleRate / double(smp->length);
  freeScan -= std::floor(freeScan);

  // active cells of the matrix
  int nm = 0;
  for (int s = 0; s < kNumSources; ++s)
    for (int d = 0; d < kNumDests; ++d)
    {
      const double a = p[size_t(modParam(s, d))];
      if (std::abs(a) > 0.01) mods[size_t(nm++)] = {s, d, a / 100.0};
    }

  // tuned pitch read every block, so a retuning (MTS-ESP, new scale) follows live
  for (auto& v : voiceArr)
    if (!v.isFree() && v.keyHeld) v.setPitch(notePitch(v.note));

  VoiceCtx ctx;
  ctx.p = p.data();
  ctx.sample = smp;
  ctx.window = window.data();
  ctx.spectral = &spectral;
  ctx.tuning = tuningTable.data();
  ctx.hostSr = hostSr;
  ctx.os = osFactor;
  ctx.n = n;
  ctx.dt = dt;
  ctx.analog = p[analog] / 50.0;
  ctx.mpe = mode() == kPlayMpe;
  ctx.modWheel = modWheel;
  ctx.bend = bend;
  ctx.pressure = pressure;
  ctx.timbre = timbre;
  ctx.chBend = chBend;
  ctx.chPressure = chPressure;
  ctx.chTimbre = chTimbre;
  ctx.lfo[0] = lfoVal[0];
  ctx.lfo[1] = lfoVal[1];
  ctx.freeScan = freeScan;
  ctx.beatStart = beatPos;
  ctx.beatsPerSample = hostBpm / 60.0 / double(hostSr);
  beatPos += double(n) * ctx.beatsPerSample;
  ctx.mods = mods.data();
  ctx.numMods = nm;

  const int m = n * osFactor;
  std::fill(mixL, mixL + m, 0.0);
  std::fill(mixR, mixR + m, 0.0);
  int active = 0;
  for (auto& v : voiceArr)
    if (!v.isFree())
    {
      v.render(ctx, mixL, mixR);
      ++active;
    }
  live.activeVoices.store(active, std::memory_order_relaxed);

  // back to the host rate
  const double g = 0.9;
  if (osFactor == 1)
    for (int i = 0; i < n; ++i)
    {
      outL[i] = mixL[i] * g;
      outR[i] = mixR[i] * g;
    }
  else if (osFactor == 2)
  {
    decLong[0].process(mixL, outL, n);
    decLong[1].process(mixR, outR, n);
    for (int i = 0; i < n; ++i)
    {
      outL[i] *= g;
      outR[i] *= g;
    }
  }
  else
  {
    double tL[2 * kChunk], tR[2 * kChunk];
    decShort[0].process(mixL, tL, 2 * n);
    decShort[1].process(mixR, tR, 2 * n);
    decLong[0].process(tL, outL, n);
    decLong[1].process(tR, outR, n);
    for (int i = 0; i < n; ++i)
    {
      outL[i] *= g;
      outR[i] *= g;
    }
  }
  postProcess(outL, outR, n);
  publish(n);
}

// host rate: delay, reverb, volume, output stage
void Engine::postProcess(double* outL, double* outR, int n)
{
  analogOut.process(outL, outR, n, p[analog] / 50.0, hostSr); // analog character: output op-amps
  delay.process(outL, outR, n, delaySeconds(p[dlyTime]), p[dlyFb] / 100.0, p[dlyMix] / 100.0);
  reverb.process(outL, outR, n, decaySeconds(p[revSize]), p[revDamp] / 100.0, p[revMix] / 100.0);

  const double v = p[volume] / 100.0;
  const double target = v * v * 1.6;
  double peak = 0.0;
  for (int i = 0; i < n; ++i)
  {
    volSm += 0.002 * (target - volSm);
    outL[i] = outputStage(dcL.process(outL[i] * volSm));
    outR[i] = outputStage(dcR.process(outR[i] * volSm));
    peak = std::max(peak, std::max(std::abs(outL[i]), std::abs(outR[i])));
    if (++scopeDecim >= 2)
    {
      scopeDecim = 0;
      const int sp = live.scopePos.load(std::memory_order_relaxed);
      live.scope[size_t(sp & (LiveState::kScopeSize - 1))].store(0.5 * (outL[i] + outR[i]), std::memory_order_relaxed);
      live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
    }
  }
  live.peak.store(std::max(peak, live.peak.load(std::memory_order_relaxed) * 0.97), std::memory_order_relaxed);
}

// display data, ~60 times per second
void Engine::publish(int n)
{
  publishCount += n;
  if (publishCount < int(hostSr / 60.0)) return;
  publishCount = 0;
  const auto rl = std::memory_order_relaxed;
  int count = 0, grainsOn = 0;
  const double len = smp != nullptr ? double(std::max<int64_t>(smp->length, 1)) : 1.0;
  for (int vi = 0; vi < kMaxVoices; ++vi)
  {
    const auto& v = voiceArr[size_t(vi)];
    const bool on = !v.isFree() && smp != nullptr;
    live.playhead[size_t(vi)].store(on ? double(v.playhead) : -1.0, rl);
    live.voiceAmp[size_t(vi)].store(on ? v.ampLevel() : 0.0, rl);
    live.frame[size_t(vi)].store(on && v.engineUsed == kEngineSpectral
                                     ? double(v.spectralVoice().lastFrameCentre / len)
                                     : -1.0,
                                 rl);
    if (!on) continue;
    for (const auto& g : v.grains)
    {
      if (!g.active) continue;
      ++grainsOn;
      if (count >= LiveState::kMaxShownGrains) continue;
      live.grainPos[size_t(count)].store(double(g.pos / len), rl);
      live.grainAmp[size_t(count)].store(windowAt(window.data(), g.phase) * v.ampLevel(), rl);
      live.grainLane[size_t(count)].store(g.lane, rl);
      ++count;
    }
  }
  live.grainCount.store(count, rl);
  live.activeGrains.store(grainsOn, rl);
  const auto& dv = voiceArr[size_t(std::clamp(displayVoice, 0, kMaxVoices - 1))];
  live.displayVoice.store(displayVoice, rl);
  live.sprayWidth.store(dv.sprayShown, rl);
  live.grainDiv.store(dv.isFree() ? -1 : dv.divUsed, rl);
  live.scanDiv.store(dv.isFree() ? -1 : dv.scanDivUsed, rl);
  for (int s = 0; s < kNumSources; ++s) live.src[size_t(s)].store(dv.src[size_t(s)], rl);
  for (int d = 0; d < kNumDests; ++d) live.dst[size_t(d)].store(dv.dstNorm[size_t(d)], rl);
  for (int b = 0; b < kSpecBands; ++b)
    live.spectrum[size_t(b)].store(dv.isFree() ? -120.0 : dv.spectralVoice().band(b), rl);
}

} // namespace granu
