#include "EvolverEngine.h"

#include <algorithm>

namespace evo
{

// analog output stage: transparent below -2 dBFS, then a soft knee that never
// lets the plug-in go over 0 dBFS
static inline float outputStage(float x)
{
  const float a = std::abs(x);
  if (a <= 0.8f) return x;
  const float y = 0.8f + 0.2f * fastTanh((a - 0.8f) / 0.2f);
  return x < 0.f ? -y : y;
}

static const float kClockMults[] = {0.5f, 1, 2, 2, 2, 3, 4, 4, 4, 6, 8, 12, 24};

EvolverEngine::EvolverEngine()
{
  loadDefaults();
  ctx.p = p.data();
  ctx.chBendSemis = chBendSemis;
  ctx.chPressure = chPressure;
  ctx.chTimbre = chTimbre;
  ctx.chModWheel = chModWheel;
  ctx.fb2 = taps;
  for (int n = 0; n < 128; ++n) tuningTable[size_t(n)] = float(n);
  ctx.tuning = tuningTable.data();
}

void EvolverEngine::loadDefaults()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = float(defs[i].def);
}

void EvolverEngine::prepare(double sampleRate)
{
  hostSr = float(sampleRate);
  const float maxRate = hostSr * float(factorFor(3));
  for (int i = 0; i < kMaxVoices; ++i)
    voiceArr[size_t(i)].prepare(hostSr, 0x1234567u + 0x9E3779B9u * uint32_t(i + 1), maxRate);
  delay.allocate(maxRate);
  heldNotes.reserve(128);
  heldMpe.reserve(128);
  chorus.prepare(hostSr);
  wide.allocate(hostSr);
  wide.setRate(hostSr);
  // 2x -> 1x: 95 taps, ~90 dB stop band from 0.56 fs (flat to ~21 kHz at 48k)
  // 4x -> 2x, 8x -> 4x: 23 taps (they only protect what the next stage keeps)
  for (int c = 0; c < 2; ++c)
  {
    dec[0][c].design(47, 9.0);
    dec[1][c].design(11, 8.0);
    dec[2][c].design(11, 8.0);
  }
  osIndex = -1;
  applyOversampling(pi(oversampling));
}

int EvolverEngine::factorFor(int index) const { return rnode::oversamplingFactor(double(hostSr), std::clamp(index, 0, 3)); }

// engine rate = host rate x 1/2/4/8. Never allocates (audio thread).
void EvolverEngine::applyOversampling(int index)
{
  osIndex = std::clamp(index, 0, 3);
  osFactor = factorFor(osIndex);
  sr = hostSr * float(osFactor);
  block = std::clamp(int(std::lround(sr / 1500.f)), 8, kMaxBlock);
  ctx.sr = sr;
  // the analog filters run 2x on top of the engine rate: their tanh stages
  // alias 5..7 dB less (more than 2x measured no further gain)
  for (auto& v : voiceArr) v.setRate(sr, 2);
  delay.setRate(sr);
  for (int c = 0; c < 2; ++c)
  {
    for (auto& stage : dec) stage[c].reset();
  }
  fifoFill = 0;
  reset();
}

void EvolverEngine::reset()
{
  for (auto& v : voiceArr) v.reset();
  heldNotes.clear();
  heldMpe.clear();
  sustained.clear();
  seqRunning = false;
  seqGateOn = false;
}

// ===========================================================================
// MIDI / voice allocation
// ===========================================================================

static int selectNote(const std::vector<int>& held, int keyMode)
{
  switch (keyMode / 2)
  {
    case 0: return *std::min_element(held.begin(), held.end());
    case 1: return *std::max_element(held.begin(), held.end());
    default: return held.back();
  }
}

bool EvolverEngine::anyKeyHeld() const
{
  for (const auto& v : voiceArr)
    if (v.keyHeld) return true;
  return false;
}

Voice* EvolverEngine::allocate(int channel, int note)
{
  const int count = voiceCount();
  const bool mpe = mode() == kModeMpe;
  // same key again: reuse its voice
  for (int i = 0; i < count; ++i)
  {
    auto& v = voiceArr[size_t(i)];
    if (v.keyHeld && v.note == note && (!mpe || v.channel == channel)) return &v;
  }
  // Retrig key modes in poly / MPE: choke per key, like a drum. Striking a
  // key whose sound still rings takes that voice again (envelopes and Plaits
  // engines retriggered, the resonators keep their ring) instead of stacking
  // a new voice on the same note; the voice moves to the new MPE channel.
  if ((pi(keyMode) & 1) != 0)
  {
    int b = -1;
    for (int i = 0; i < count; ++i)
    {
      const auto& v = voiceArr[size_t(i)];
      if (!v.isFree() && v.note == note && (b < 0 || v.age > voiceArr[size_t(b)].age)) b = i;
    }
    if (b >= 0) return &voiceArr[size_t(b)];
  }
  auto pick = [&](auto pred) {
    int best = -1;
    for (int i = 0; i < count; ++i)
      if (pred(voiceArr[size_t(i)]) && (best < 0 || voiceArr[size_t(i)].age < voiceArr[size_t(best)].age)) best = i;
    return best;
  };
  int b = pick([](const Voice& v) { return v.isFree(); });        // idle
  if (b < 0) b = pick([](const Voice& v) { return !v.keyHeld; }); // releasing
  if (b < 0) b = pick([](const Voice&) { return true; });         // steal the oldest
  return &voiceArr[size_t(std::max(b, 0))];
}

void EvolverEngine::noteOn(int channel, int note, float vel)
{
  sustained.erase(std::remove(sustained.begin(), sustained.end(), std::make_pair(channel, note)), sustained.end());
  const int tm = pi(trigMode);
  if (tm == 3 || tm == 5) seqRunning = false; // MIDI note resets the sequence
  lastNote = note;
  lastVelocity = vel;

  if (mode() == kModeMono)
  {
    const bool wasEmpty = heldNotes.empty();
    heldNotes.erase(std::remove(heldNotes.begin(), heldNotes.end(), note), heldNotes.end());
    heldNotes.push_back(note);
    const int sel = selectNote(heldNotes, pi(keyMode));
    auto& v = voiceArr[0];
    const bool retrig = (pi(keyMode) & 1) != 0;
    const bool trig = midiGates() && (wasEmpty || retrig);
    const bool glide = glideAllowed(!wasEmpty);
    v.seqOwned = false;
    if (wasEmpty || trig) v.noteOn(ctx, sel, vel, channel, trig, glide);
    else v.legato(ctx, sel, glide);
    v.age = ++ageCounter;
    displayVoice = 0;
    return;
  }

  if (mpeMono())
  {
    // one voice: the new note steals it (Retrig key modes retrigger the
    // envelopes, the others play legato while a key is held); Low / High /
    // Last priority picks the sounding note among the held ones
    const bool wasEmpty = heldMpe.empty();
    heldMpe.erase(std::remove(heldMpe.begin(), heldMpe.end(), std::make_pair(channel, note)), heldMpe.end());
    heldMpe.push_back({channel, note});
    const auto sel = selectHeldMpe();
    auto& v = voiceArr[0];
    v.seqOwned = false;
    if (sel.first == channel && sel.second == note)
    {
      const bool retrig = (pi(keyMode) & 1) != 0;
      const bool trig = midiGates() && (wasEmpty || retrig || !v.keyHeld);
      if (trig || wasEmpty) v.noteOn(ctx, note, vel, channel, trig, glideAllowed(!wasEmpty));
      else
      {
        v.channel = channel;
        v.legato(ctx, note, glideAllowed(true));
      }
      v.age = ++ageCounter;
    }
    displayVoice = 0;
    return;
  }

  const bool legatoNow = anyKeyHeld();
  Voice* v = allocate(channel, note);
  v->seqOwned = false;
  v->noteOn(ctx, note, vel, channel, midiGates(), glideAllowed(legatoNow));
  v->age = ++ageCounter;
  displayVoice = int(v - voiceArr.data());
}

void EvolverEngine::noteOff(int channel, int note)
{
  if (sustain)
  {
    sustained.emplace_back(channel, note);
    return;
  }
  noteOffInternal(channel, note);
}

void EvolverEngine::noteOffInternal(int channel, int note)
{
  // with sequencer gating, the envelopes are released at the end of the step
  auto release = [&](Voice& v) {
    if (!midiGates() && seqGateOn)
    {
      v.keyHeld = false;
      v.seqOwned = true;
    }
    else
      v.keyOff(true);
  };

  if (mode() == kModeMono)
  {
    heldNotes.erase(std::remove(heldNotes.begin(), heldNotes.end(), note), heldNotes.end());
    auto& v = voiceArr[0];
    if (heldNotes.empty())
    {
      if (v.keyHeld) release(v);
    }
    else
    {
      const int sel = selectNote(heldNotes, pi(keyMode));
      if (sel != v.note) v.legato(ctx, sel, glideAllowed(true));
    }
    return;
  }

  if (mpeMono())
  {
    heldMpe.erase(std::remove(heldMpe.begin(), heldMpe.end(), std::make_pair(channel, note)), heldMpe.end());
    auto& v = voiceArr[0];
    if (!v.keyHeld || v.channel != channel || v.note != note) return; // not the sounding note
    if (heldMpe.empty()) release(v);
    else
    {
      // back to a held note, legato, on its own channel
      const auto sel = selectHeldMpe();
      v.channel = sel.first;
      v.legato(ctx, sel.second, glideAllowed(true));
    }
    return;
  }

  const bool mpe = mode() == kModeMpe;
  for (auto& v : voiceArr)
    if (v.keyHeld && v.note == note && (!mpe || v.channel == channel)) release(v);
}

std::pair<int, int> EvolverEngine::selectHeldMpe() const
{
  switch (pi(keyMode) / 2)
  {
    case 0: return *std::min_element(heldMpe.begin(), heldMpe.end(), [](auto a, auto b) { return a.second < b.second; });
    case 1: return *std::max_element(heldMpe.begin(), heldMpe.end(), [](auto a, auto b) { return a.second < b.second; });
    default: return heldMpe.back();
  }
}

void EvolverEngine::allNotesOff()
{
  heldNotes.clear();
  heldMpe.clear();
  sustained.clear();
  for (auto& v : voiceArr)
  {
    v.keyOff(true);
    v.seqOwned = false;
  }
}

void EvolverEngine::pitchBend(int channel, float v)
{
  if (mode() == kModeMpe && channel != 0) chBendSemis[channel & 15] = v * p[mpeBendRange];
  else bend = v;
}

void EvolverEngine::channelPressure(int channel, float v)
{
  if (mode() == kModeMpe && channel != 0) chPressure[channel & 15] = v;
  else pressure = v;
}

void EvolverEngine::polyPressure(int channel, int note, float v)
{
  for (auto& vc : voiceArr)
    if (vc.keyHeld && vc.note == note && (mode() != kModeMpe || vc.channel == channel)) vc.polyPressure = v;
}

void EvolverEngine::controller(int channel, int cc, float v)
{
  if (mode() == kModeMpe && channel != 0)
  {
    if (cc == 74) chTimbre[channel & 15] = v; // MPE slide
    if (cc == 1) chModWheel[channel & 15] = v; // controllers sending the mod wheel per note (Y axis)
    return;
  }
  switch (cc)
  {
    case 1: modWheel = v; break;
    case 2: breath = v; break;
    case 4: foot = v; break;
    case 11: expression = v; break;
    case 74: timbre = v; break;
    case 64:
    {
      const bool on = v >= 0.5f;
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

void EvolverEngine::setTransport(bool playing, double bpmHost, double ppq)
{
  hostPlaying = playing;
  if (bpmHost > 1.0) hostBpm = bpmHost;
  hostPpq = ppq;
}

// ===========================================================================
// Sequencer
// ===========================================================================

int EvolverEngine::seqLength(int s) const
{
  for (int k = 0; k < 16; ++k)
    if (p[size_t(kSeqStepBase + s * 16 + k)] > 100.5f) return std::max(k, 1);
  return 16;
}

float EvolverEngine::stepSeconds() const
{
  const double tempo = hostPlaying ? hostBpm : double(p[bpm]);
  const float mult = kClockMults[std::clamp(pi(clockDiv), 0, 12)];
  return float(60.0 / (std::max(tempo, 1.0) * double(mult)));
}

void EvolverEngine::seqStepTrigger()
{
  const int tm = pi(trigMode);
  if (!(tm == 0 || tm == 1 || tm == 4 || tm == 5)) return;
  bool any = false;
  for (auto& v : voiceArr)
    if (v.keyHeld)
    {
      v.trigger(ctx);
      any = true;
    }
  if (!any && (tm == 0 || tm == 1))
  {
    // the sequencer plays on its own, on the last note
    Voice* v = mode() == kModeMono ? &voiceArr[0] : allocate(0, lastNote);
    v->noteOn(ctx, lastNote, lastVelocity, 0, true, glideAllowed(false));
    v->keyHeld = false;
    v->seqOwned = true;
    v->age = ++ageCounter;
    displayVoice = int(v - voiceArr.data());
  }
  seqGateOn = true;
  seqGateLeft = 0.5f * stepSeconds() / std::max(clockMul, 0.05f);
}

void EvolverEngine::seqStepRelease()
{
  const int tm = pi(trigMode);
  const bool keyRun = tm == 4 || tm == 5;
  for (auto& v : voiceArr)
  {
    if (v.seqOwned)
    {
      v.untrigger();
      v.seqOwned = false;
    }
    else if (v.keyHeld && (tm == 1 || keyRun))
      v.untrigger();
  }
  seqGateOn = false;
}

void EvolverEngine::advanceSequencer(int n)
{
  const int tm = pi(trigMode);
  const bool keyRun = tm == 4 || tm == 5;
  const bool shouldRun = pi(seqOn) != 0 && (!keyRun || anyKeyHeld());
  const float dt = float(n) / sr;

  auto newStep = [&] {
    for (int s = 0; s < 4; ++s)
    {
      seqIndex[s] = (seqIndex[s] + 1) % seqLength(s);
      seqValue[s] = std::min(p[size_t(kSeqStepBase + s * 16 + seqIndex[s])], 100.f) / 100.f;
    }
    seqStepTrigger();
  };

  if (!shouldRun)
  {
    if (seqGateOn) seqStepRelease();
    seqRunning = false;
    return;
  }

  if (!seqRunning)
  {
    seqRunning = true;
    for (auto& i : seqIndex) i = -1;
    stepPhase = 0.0;
    lastHostStep = -1;
    if (!hostPlaying) newStep();
  }

  if (hostPlaying)
  {
    const double mult = kClockMults[std::clamp(pi(clockDiv), 0, 12)];
    const long long step = (long long)std::floor(hostPpq * mult);
    if (step != lastHostStep)
    {
      if (lastHostStep < 0 || step < lastHostStep)
        for (int s = 0; s < 4; ++s)
        {
          const int len = seqLength(s);
          seqIndex[s] = int(((step - 1) % len + len) % len);
        }
      lastHostStep = step;
      newStep();
    }
    hostPpq += double(dt) * hostBpm / 60.0;
  }
  else
  {
    stepPhase += double(dt) * double(clockMul) / double(stepSeconds());
    if (stepPhase >= 1.0)
    {
      stepPhase -= std::floor(stepPhase);
      newStep();
    }
  }

  if (seqGateOn)
  {
    seqGateLeft -= dt;
    if (seqGateLeft <= 0.f) seqStepRelease();
  }
}

// ===========================================================================
// Audio
// ===========================================================================

void EvolverEngine::fillContext(int n)
{
  const float dt = float(n) / sr;
  for (int s = 0; s < 4; ++s) ctx.seqValue[s] = seqValue[s];
  ctx.seqRunning = seqRunning;
  ctx.stepSeconds = stepSeconds();
  ctx.clockMul = clockMul;
  ctx.bendNorm = bend;
  ctx.bendSemis = bend * p[bendRange];
  ctx.modWheel = modWheel;
  ctx.breath = breath;
  ctx.foot = foot;
  ctx.expression = expression;
  ctx.pressure = pressure;
  ctx.timbre = timbre;
  ctx.mpe = mode() == kModeMpe;

  // reference phase of the free-running LFOs, so a new voice joins in phase
  static const int lfoFreqIds[4] = {l1Freq, l2Freq, l3Freq, l4Freq};
  for (int i = 0; i < 4; ++i)
  {
    const int fv = pi(lfoFreqIds[i]);
    const float hz = fv > 150 ? 1.f / (syncSteps(fv - 151) * ctx.stepSeconds / std::max(clockMul, 0.05f))
                              : lfoHz(float(fv));
    lfoRef[i] += hz * dt;
    lfoRef[i] -= std::floor(lfoRef[i]);
    ctx.lfoRefPhase[i] = lfoRef[i];
  }
}

void EvolverEngine::process(float* outL, float* outR, int n)
{
  if (pi(oversampling) != osIndex) applyOversampling(pi(oversampling));
  int done = 0;
  while (done < n)
  {
    const int len = std::min(kHostChunk, n - done);
    const int need = len * osFactor;
    // control blocks of ~0.7 ms, cut at the end of the request: the caller
    // splits the buffer at the MIDI events, so a note starts on its sample
    while (fifoFill < need)
    {
      const int b = rnode::controlBlock(need - fifoFill, block);
      renderBlock(fifoL + fifoFill, fifoR + fifoFill, b);
      fifoFill += b;
    }
    float* L = outL + done;
    float* R = outR + done;
    if (osFactor == 1)
    {
      std::copy(fifoL, fifoL + len, L);
      std::copy(fifoR, fifoR + len, R);
    }
    else
    {
      // halfband stages down to the host rate (in place in the FIFO, the
      // last one writes the output)
      int count = need;
      for (int f = osFactor, stage = 0; f > 1; f >>= 1)
      {
        stage = f == 8 ? 2 : (f == 4 ? 1 : 0);
        count >>= 1;
        dec[stage][0].process(fifoL, f == 2 ? L : fifoL, count);
        dec[stage][1].process(fifoR, f == 2 ? R : fifoR, count);
      }
    }
    fifoFill -= need;
    std::copy(fifoL + need, fifoL + need + fifoFill, fifoL);
    std::copy(fifoR + need, fifoR + need + fifoFill, fifoR);
    postProcess(L, R, len);
    done += len;
  }
}

void EvolverEngine::renderBlock(float* outL, float* outR, int n)
{
  if (mode() != lastMode)
  {
    if (lastMode >= 0) allNotesOff();
    lastMode = mode();
  }
  // voices above the current voice count are released
  for (int i = voiceCount(); i < kMaxVoices; ++i)
    if (voiceArr[size_t(i)].keyHeld) voiceArr[size_t(i)].keyOff(true);

  // global destinations follow the last played voice
  const auto& goff = voiceArr[size_t(displayVoice)].off;
  const float cm = goff[dClockMul];
  clockMul = cm > 0.5f ? 40.f / clampf(cm, 5.f, 200.f) : 1.f;

  advanceSequencer(n);
  fillContext(n);

  // --- delay taps first (they feed the filters through Feedback 2) -----------
  static const int dts[3] = {dTime1, dTime2, dTime3};
  static const int dls[3] = {dLevel1, dLevel2, dLevel3};
  // Delay time like the Evolver: the read head GLIDES to a new time instead
  // of jumping, so turning Time bends the pitch of what is in the line
  // (longer = down, shorter = up), tape-like. Modulation of the times (LFO,
  // envelopes...) stays fast for flanging / vibrato.
  float baseTarget[3], modTarget[3], dLvl[3];
  for (int k = 0; k < 3; ++k)
  {
    const int v = pi(dts[k]);
    modTarget[k] = 1.f;
    if (v > 150)
    {
      float t = syncSteps(v - 151) * ctx.stepSeconds / std::max(clockMul, 0.05f);
      while (t > 1.f) t *= 0.5f;
      baseTarget[k] = t;
    }
    else
    {
      baseTarget[k] = delaySeconds(float(v));
      const float m = goff[size_t(dDt1 + k)] + goff[dDtAll];
      if (baseTarget[k] > 0.f && m != 0.f) modTarget[k] = delaySeconds(float(v) + m) / baseTarget[k];
    }
    dLvl[k] = clampf(p[size_t(dls[k])] + goff[size_t(dDa1 + k)] + goff[dDaAll], 0.f, 100.f) / 100.f;
  }
  const float dfb1 = clampf(p[dFb1] + goff[dDFb1], 0.f, 100.f) / 100.f * 0.98f;
  const float glide = 1.f - std::exp(-1.f / (kDelayGlideTime * sr));
  const float maxSlew = kDelayMaxSlew / sr; // seconds of delay per sample
  const float modSmooth = 1.f - std::exp(-1.f / (0.004f * sr));
  const float minDelay = float(n + 1);
  // audio-rate modulation of the times (noise / osc 3 / osc 4 of the last
  // played voice, previous block: the voices run after the taps)
  const Voice& dv = voiceArr[size_t(displayVoice)];
  const int arN = dv.isFree() ? 0 : dv.arDtN;
  for (int i = 0; i < n; ++i)
  {
    float t = 0.f;
    const float ar = arN > 0 ? std::exp2(clampf(dv.arDt[std::min(i, arN - 1)], -150.f, 150.f) / 12.f) : 1.f;
    for (int k = 0; k < 3; ++k)
    {
      const float step = clampf(glide * (baseTarget[k] - delayBase[k]), -maxSlew, maxSlew);
      delayBase[k] += step;
      delayMod[k] += modSmooth * (modTarget[k] - delayMod[k]);
      delayTimes[k] = std::min(delayBase[k] * delayMod[k] * ar, 1.f);
      if (dLvl[k] > 0.f) t += dLvl[k] * delay.readRel(i, delayTimes[k], minDelay);
    }
    taps[i] = t;
  }

  // --- voices -------------------------------------------------------------------
  std::fill(mixL, mixL + n, 0.f);
  std::fill(mixR, mixR + n, 0.f);
  int active = 0;
  for (auto& v : voiceArr)
    if (!v.isFree())
    {
      v.render(ctx, mixL, mixR, n);
      ++active;
    }

  // --- shared back end (engine rate): Evolver delay -------------------------------
  for (int i = 0; i < n; ++i)
  {
    delay.write(0.5f * (mixL[i] + mixR[i]) + taps[i] * dfb1);
    outL[i] = mixL[i] + taps[i];
    outR[i] = mixR[i] + taps[i];
  }

  // --- live state for the editor ----------------------------------------------------
  for (int d = 0; d < kNumDests; ++d) live.mod[size_t(d)].store(dv.off[size_t(d)], std::memory_order_relaxed);
  for (int i = 0; i < 4; ++i) live.lfo[size_t(i)].store(dv.lfoOut[i], std::memory_order_relaxed);
  live.env[0].store(dv.filtEnv, std::memory_order_relaxed);
  live.env[1].store(dv.ampEnv, std::memory_order_relaxed);
  live.env[2].store(dv.env3, std::memory_order_relaxed);
  for (int s = 0; s < 4; ++s) live.seqStep[size_t(s)].store(seqRunning ? seqIndex[s] : -1, std::memory_order_relaxed);
  live.activeVoices.store(active, std::memory_order_relaxed);
}

// host rate: volume, output hack (the Evolver's 48 kHz DSP), effects, output
void EvolverEngine::postProcess(float* outL, float* outR, int n)
{
  const auto& goff = voiceArr[size_t(displayVoice)].off;
  const float vol = p[voiceVol] / 100.f * (mode() == kModeMono ? kOutGainMono : kOutGainPoly);
  const int hackAmt = pi(outHack);
  for (int i = 0; i < n; ++i)
  {
    float oL = outL[i] * vol;
    float oR = outR[i] * vol;
    hack.process(oL, oR, hackAmt);
    outL[i] = float(dcL.nextFrame(double(oL), dcL.coeffs));
    outR[i] = float(dcR.nextFrame(double(oR), dcR.coeffs));
  }
  // (no output EQ: the Evolver's DAC -> op-amps -> coupling caps are flat in
  // the audio band; the former +0.6 dB at 90 Hz / -1 dB above 14 kHz of the
  // Analog Character had no circuit behind it)
  chorus.process(outL, outR, n, pi(chorusMode), clampf(p[chorusMix] + goff[dChorusMix], 0.f, 100.f) / 100.f);
  wide.process(clampf(p[haasTime] + goff[dWide], 0.f, 100.f) / 100.f, outL, outR, n);
  float peak = 0.f;
  for (int i = 0; i < n; ++i)
  {
    outL[i] = outputStage(outL[i]);
    outR[i] = outputStage(outR[i]);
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

} // namespace evo
