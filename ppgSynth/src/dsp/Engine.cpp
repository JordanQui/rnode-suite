#include "Engine.h"

#include <algorithm>

namespace ppg
{

// analog output stage: transparent below -2 dBFS, then a soft knee that
// never goes over 0 dBFS (from evoPlugin)
static inline double outputStage(double x)
{
  const double a = std::abs(x);
  if (a <= 0.8) return x;
  const double y = 0.8 + 0.2 * fastTanh((a - 0.8) / 0.2);
  return x < 0. ? -y : y;
}

Engine::Engine()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
  for (int n = 0; n < 128; ++n) tuningTable[size_t(n)] = double(n);
  arpRng.s = 0xA5A5F00Du;
  held.reserve(128);
  sustained.reserve(256);
  arpKeys.reserve(128);
  arpSeq.reserve(512);
}

void Engine::prepare(double sampleRate)
{
  hostSr = double(sampleRate);
  // voice cards spread over the stereo field (Pan Spread)
  static const double slots[kMaxVoices] = {-0.9, 0.9, -0.5, 0.5, -0.2, 0.2, -0.7, 0.7,
                                          -0.35, 0.35, -0.8, 0.8, -0.1, 0.1, -0.6, 0.6};
  for (int i = 0; i < kMaxVoices; ++i)
    voiceArr[size_t(i)].prepare(hostSr, 1, 0x1234567u + 0x9E3779B9u * uint32_t(i + 1), slots[i]);
  chorus.prepare(hostSr);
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

// engine rate = host rate x 1/2/4. Never allocates (audio thread).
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
  arpKeys.clear();
  arpPhysical = 0;
  arpSounding = false;
  arpPrimed = false;
  chorus.reset();
  delay.reset();
  reverb.reset();
  lastMode = mode();
  lastArp = arpOn();
}

void Engine::setWaveBank(const WaveBank* b)
{
  bank = b;
  live.bankSeq.store(b != nullptr ? b->seq : 0ull, std::memory_order_relaxed);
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

Voice* Engine::allocate(int channel, int note)
{
  const int count = voiceCount();
  const bool mpe = mode() == kPlayMpe;
  // same key again: reuse its voice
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
  if (arpOn())
  {
    // a new chord after every key was released replaces the held one (Hold)
    if (arpPhysical == 0 && pi(arpHold) != 0) arpKeys.clear();
    const bool wasEmpty = arpKeys.empty();
    arpKeys.erase(std::remove_if(arpKeys.begin(), arpKeys.end(), [note](const ArpKey& k) { return k.note == note; }),
                  arpKeys.end());
    if (arpKeys.size() < 128) arpKeys.push_back({channel, note, vel});
    ++arpPhysical;
    if (wasEmpty)
    {
      arpPrimed = false; // first step right away
      arpStep = 0;
    }
    return;
  }
  if (mode() == kPlayMpe && channel != 0) chPressure[channel] = 0.; // pressure follows the note on
  voiceOn(channel, note, vel);
}

void Engine::voiceOn(int channel, int note, double vel)
{
  const bool first = !anyKeyHeld();
  const double pitch = notePitch(note);
  const double lfoPhase = pi(lfoSync) == kLfoKey ? 0. : lfoMasterPhase;
  if (mode() == kPlayMono)
  {
    held.erase(std::remove(held.begin(), held.end(), note), held.end());
    held.push_back(note);
    auto& v = voiceArr[0];
    if (first || !v.gate) v.noteOn(channel, note, pitch, vel, p[glide] > 0. && !v.isFree(), lastPitch, lfoPhase);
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
    v->noteOn(channel, note, pitch, vel, p[glide] > 0. && !first, lastPitch, lfoPhase);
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
  if (arpOn())
  {
    arpPhysical = std::max(0, arpPhysical - 1);
    if (pi(arpHold) == 0)
    {
      arpKeys.erase(std::remove_if(arpKeys.begin(), arpKeys.end(), [note](const ArpKey& k) { return k.note == note; }),
                    arpKeys.end());
      if (arpKeys.empty()) arpRelease();
    }
    return;
  }
  voiceOff(channel, note);
}

void Engine::voiceOff(int channel, int note)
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
  arpKeys.clear();
  arpPhysical = 0;
  arpSounding = false;
  arpPrimed = false;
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
// Arpeggiator (tempo synced; free running at the host tempo when stopped)
// ===========================================================================

void Engine::arpRelease()
{
  if (!arpSounding) return;
  voiceOff(arpChannel, arpNoteNum);
  arpSounding = false;
  live.arpNote.store(-1, std::memory_order_relaxed);
}

void Engine::runArp(double b0, double b1)
{
  if (arpKeys.empty())
  {
    arpRelease();
    return;
  }
  const double div = divBeats(pi(arpDiv));
  if (arpSounding && b1 >= arpOffBeat) arpRelease();
  const auto k = int64_t(std::floor(b1 / div + 1e-9));
  if (arpPrimed && k == arpTick) return;
  const bool first = !arpPrimed;
  arpPrimed = true;
  arpTick = k;

  // sequence: the held keys over the octaves
  const int am = pi(arpMode);
  const int octs = std::clamp(pi(arpOct), 1, 4);
  arpSeq.clear();
  std::vector<ArpKey>& seq = arpSeq;
  if (am == kArpOrder)
  {
    for (int o = 0; o < octs; ++o)
      for (const auto& key : arpKeys) seq.push_back({key.channel, key.note + 12 * o, key.velocity});
  }
  else
  {
    for (int o = 0; o < octs; ++o)
      for (const auto& key : arpKeys) seq.push_back({key.channel, key.note + 12 * o, key.velocity});
    std::sort(seq.begin(), seq.end(), [](const ArpKey& a, const ArpKey& b) { return a.note < b.note; });
  }
  const int len = int(seq.size());
  int idx = 0;
  switch (am)
  {
    case kArpDown: idx = len - 1 - arpStep % len; break;
    case kArpUpDown:
    {
      const int period = std::max(1, 2 * len - 2);
      const int i = arpStep % period;
      idx = len < 2 ? 0 : (i < len ? i : period - i);
      break;
    }
    case kArpRandom: idx = int(arpRng.unipolar() * double(len)) % len; break;
    default: idx = arpStep % len; break;
  }
  ++arpStep;
  ++arpCount;

  arpRelease();
  const auto& key = seq[size_t(std::clamp(idx, 0, len - 1))];
  const int note = std::clamp(key.note, 0, 127);
  voiceOn(key.channel, note, key.velocity);
  arpSounding = true;
  arpNoteNum = note;
  arpChannel = key.channel;
  arpOffBeat = (first ? b0 : double(k) * div) + div * std::clamp(p[arpGate], 5., 100.) / 100.;
  live.arpNote.store(note, std::memory_order_relaxed);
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
  // play mode or arpeggiator change: everything is released
  if (mode() != lastMode || arpOn() != lastArp)
  {
    allNotesOff();
    lastMode = mode();
    lastArp = arpOn();
  }
  if (mode() != kPlayMono)
    for (int i = voiceCount(); i < kMaxVoices; ++i)
      if (voiceArr[size_t(i)].gate)
      {
        voiceArr[size_t(i)].gateOff();
        voiceArr[size_t(i)].keyHeld = false;
      }

  const double dt = double(n) / hostSr;
  const double beatsPerSample = hostBpm / 60.0 / double(hostSr);
  const double b0 = beatPos, b1 = beatPos + double(n) * beatsPerSample;
  beatPos = b1;

  if (arpOn()) runArp(b0, b1);

  // LFO clock: master phase (Free: copied by the voices at note on), tempo phase
  lfoMasterPhase += lfoHz(p[lfoRate]) * dt;
  lfoMasterPhase -= std::floor(lfoMasterPhase);
  const double lfoBeats = divBeats(pi(lfoDiv));
  const double lp = b0 / lfoBeats;

  // active cells of the matrix
  int nm = 0;
  for (int s = 0; s < kNumSources; ++s)
    for (int d = 0; d < kNumDests; ++d)
    {
      const double a = p[size_t(modParam(s, d))];
      if (std::abs(a) > 0.01) mods[size_t(nm++)] = {s, d, a / 100.};
    }

  // tuned pitch read every block, so a retuning (MTS-ESP, new scale) follows live
  for (auto& v : voiceArr)
    if (!v.isFree() && v.keyHeld) v.setPitch(notePitch(v.note));

  VoiceCtx ctx;
  ctx.p = p.data();
  ctx.bank = bank;
  ctx.hostSr = hostSr;
  ctx.os = osFactor;
  ctx.n = n;
  ctx.dt = dt;
  ctx.analog = p[analog] / 50.;
  ctx.mpe = mode() == kPlayMpe;
  ctx.modWheel = modWheel;
  ctx.bend = bend;
  ctx.pressure = pressure;
  ctx.timbre = timbre;
  ctx.chBend = chBend;
  ctx.chPressure = chPressure;
  ctx.chTimbre = chTimbre;
  ctx.lfoTempoPhase = double(lp - std::floor(lp));
  ctx.mods = mods.data();
  ctx.numMods = nm;

  const int m = n * osFactor;
  std::fill(mixL, mixL + m, 0.);
  std::fill(mixR, mixR + m, 0.);
  int active = 0;
  for (auto& v : voiceArr)
    if (!v.isFree())
    {
      v.render(ctx, mixL, mixR);
      ++active;
    }
  live.activeVoices.store(active, std::memory_order_relaxed);

  // back to the host rate
  const double g = 0.5;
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

// host rate: chorus, delay, reverb, volume, output stage
void Engine::postProcess(double* outL, double* outR, int n)
{
  analogOut.process(outL, outR, n, p[analog] / 50., hostSr); // analog character: output op-amps
  chorus.process(outL, outR, n, pi(chorusMode), p[chorusMix] / 100.);
  delay.process(outL, outR, n, delaySeconds(p[dlyTime]), p[dlyFb] / 100., p[dlyMix] / 100.);
  reverb.process(outL, outR, n, decaySeconds(p[revSize]), p[revDamp] / 100., p[revMix] / 100.);

  const double v = p[volume] / 100.;
  const double target = v * v * 1.6;
  double peak = 0.;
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
  if (publishCount < int(hostSr / 60.)) return;
  publishCount = 0;
  const auto rl = std::memory_order_relaxed;
  const auto& dv = voiceArr[size_t(std::clamp(displayVoice, 0, kMaxVoices - 1))];
  const bool on = !dv.isFree();
  live.displayVoice.store(displayVoice, rl);
  live.posA.store(on ? dv.posA : -1., rl);
  live.posB.store(on ? dv.posB : -1., rl);
  live.env1.store(on ? dv.env1Level() : 0., rl);
  live.env2.store(on ? dv.env2Level() : 0., rl);
  live.env3.store(on ? dv.env3Level() : 0., rl);
  live.cutoffHz.store(on ? dv.cutoffShown : 0., rl);
  for (int s = 0; s < kNumSources; ++s) live.src[size_t(s)].store(dv.src[size_t(s)], rl);
  for (int d = 0; d < kNumDests; ++d) live.dst[size_t(d)].store(dv.dstNorm[size_t(d)], rl);
}

} // namespace ppg
