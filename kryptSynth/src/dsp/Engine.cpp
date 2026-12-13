#include "Engine.h"

#include <algorithm>

namespace krypt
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
  for (int pd = 0; pd < kNumPads; ++pd) padSizeNorm[pd] = normOf(padParam(pd, pf_size), p[size_t(padParam(pd, pf_size))]);
}

void Engine::prepare(double sampleRate)
{
  hostSr = float(sampleRate);
  for (int i = 0; i < kMaxVoices; ++i) voices[size_t(i)].prepare(hostSr, 0x1234567u + 0x9E3779B9u * uint32_t(i + 1));
  for (int i = 0; i < kNumPads; ++i) reverbs[size_t(i)].prepare(hostSr, i);
  dcL.prepare(hostSr);
  dcR.prepare(hostSr);
  lineAmp.setRate(hostSr);
  reset();
}

void Engine::reset()
{
  for (auto& v : voices) v.reset();
  for (auto& r : reverbs) r.reset();
  dcL.reset();
  dcR.reset();
  lineAmp.reset();
}

void Engine::setPadSample(int pad, const SampleData* s)
{
  if (pad < 0 || pad >= kNumPads || pads[size_t(pad)] == s) return;
  pads[size_t(pad)] = s;
  for (auto& v : voices)
    if (v.pad == pad) v.reset(); // nothing reads the old sample any more
  live.padSeq[size_t(pad)].store(s != nullptr ? s->seq : 0ull, std::memory_order_relaxed);
}

// ===========================================================================
// Triggers
// ===========================================================================

int Engine::padOfNote(int note) const
{
  const int pd = note - pi(baseNote);
  return pd >= 0 && pd < kNumPads ? pd : -1;
}

bool Engine::padAudible(int pad) const
{
  if (pi(padParam(pad, pf_mute)) != 0) return false;
  bool anySolo = false;
  for (int i = 0; i < kNumPads; ++i) anySolo = anySolo || pi(padParam(i, pf_solo)) != 0;
  return !anySolo || pi(padParam(pad, pf_solo)) != 0;
}

VoiceCtx Engine::ctx(int n) const
{
  VoiceCtx c;
  c.p = p.data();
  c.hostSr = hostSr;
  c.n = n;
  c.bpm = bpm;
  c.lfoMod = lfoMod;
  return c;
}

void Engine::trigger(int pad, float vel, int note)
{
  if (pad < 0 || pad >= kNumPads) return;
  live.padHits[size_t(pad)].fetch_add(1, std::memory_order_relaxed);
  live.padVel[size_t(pad)].store(vel, std::memory_order_relaxed);
  if (!padAudible(pad)) return;
  const SampleData* s = pads[size_t(pad)];
  if (s == nullptr || s->length < 16) return;
  // a pad is one Krypt channel: the new hit chokes the previous one
  for (auto& v : voices)
    if (v.pad == pad && !v.isFree()) v.choke();
  Voice* best = nullptr;
  for (auto& v : voices)
    if (v.isFree() && (best == nullptr || v.age < best->age)) best = &v;
  if (best == nullptr)
    for (auto& v : voices)
      if (v.isReleasing() && (best == nullptr || v.age < best->age)) best = &v;
  if (best == nullptr)
    for (auto& v : voices)
      if (best == nullptr || v.age < best->age) best = &v;
  best->start(ctx(kChunk), pad, note, s, vel);
  best->age = ++ageCounter;
  best->gateHeld = note >= 0;
  padSizeNorm[pad] = clampf(normOf(padParam(pad, pf_size), p[size_t(padParam(pad, pf_size))]) + best->velMod[kDynSize],
                            0.f, 1.f);
}

void Engine::noteOn(int, int note, float vel)
{
  if (vel <= 0.f)
  {
    noteOff(0, note);
    return;
  }
  const int pd = padOfNote(note);
  if (pd >= 0) trigger(pd, vel, note);
}

void Engine::noteOff(int, int note)
{
  if (pi(noteMode) != kGate) return; // one shot: the hit plays out
  for (auto& v : voices)
    if (v.gateHeld && v.note == note && !v.isFree())
    {
      v.gateHeld = false;
      v.release();
    }
}

void Engine::allNotesOff()
{
  for (auto& v : voices) v.choke();
}

void Engine::controller(int, int cc, float)
{
  if (cc == 120 || cc == 123) allNotesOff();
}

void Engine::setTransport(bool playing, double tempoBpm, double ppq)
{
  if (tempoBpm > 1.0) bpm = tempoBpm;
  if (playing) hostBeat = ppq; // follows the song position (loops, jumps)
  hostPlaying = playing;
}

// ===========================================================================
// Audio
// ===========================================================================

void Engine::process(float* outL, float* outR, int n)
{
  for (int pos = 0; pos < n; pos += kChunk) renderChunk(outL + pos, outR + pos, std::min(kChunk, n - pos));
  const double adv = double(n) * bpm / 60.0 / double(hostSr);
  hostBeat += adv;
  freeBeat += adv;
}

static float lfoShape(int shape, double phase, uint32_t seed)
{
  const double c = std::floor(phase);
  const float f = float(phase - c);
  switch (shape)
  {
    case kLfoSine: return sin2pi(f);
    case kLfoTri:
    {
      const float x = f + 0.25f;
      return 1.f - 4.f * std::abs(x - std::floor(x) - 0.5f);
    }
    case kLfoSaw: return 2.f * f - 1.f;
    case kLfoSquare: return f < 0.5f ? 1.f : -1.f;
    case kLfoSH: return hashNoise(int64_t(c), seed);
    default:
    {
      const float a = hashNoise(int64_t(c), seed), b = hashNoise(int64_t(c) + 1, seed);
      return a + (b - a) * (0.5f - 0.5f * sin2pi(0.25f + 0.5f * f));
    }
  }
}

// Krypt LFOs: one destination each, a cycle in bars locked to the song
// position, phase offset; SPREAD shifts the phase from pad to pad
void Engine::computeLfos()
{
  std::fill(std::begin(lfoMod), std::end(lfoMod), 0.f);
  const double beat = beatNow();
  for (int i = 0; i < 2; ++i)
  {
    const int b = i == 0 ? lfo1Dest : lfo2Dest;
    const int shape = std::clamp(pi(b + kLfShape), 0, kNumLfoShapes - 1);
    const double ph = beat / lfoLenBeats(pi(b + kLfLen)) + double(p[size_t(b + kLfPhase)]) / 100.0;
    live.lfo[size_t(i)].store(lfoShape(shape, ph, 0xA511u + uint32_t(i)), std::memory_order_relaxed);
    const int dest = pi(b) - 1;
    if (dest < 0 || dest >= kNumDyn) continue;
    const float depth = p[size_t(b + kLfDepth)] / 100.f * 0.5f;
    const double spread = double(p[size_t(b + kLfSpread)]) / 100.0;
    for (int pd = 0; pd < kNumPads; ++pd)
      lfoMod[pd * kNumDyn + dest] += depth * lfoShape(shape, ph + spread * double(pd) / kNumPads, 0xA511u + uint32_t(i));
  }
}

void Engine::renderChunk(float* outL, float* outR, int n)
{
  computeLfos();
  for (auto& v : voices)
    if (!v.isFree() && !padAudible(v.pad)) v.choke();

  std::fill(mixL, mixL + n, 0.f);
  std::fill(mixR, mixR + n, 0.f);
  // a pad's send buffer is cleared by its first voice of the block
  std::fill(std::begin(revHasIn), std::end(revHasIn), false);
  const VoiceCtx c = ctx(n);
  int active = 0;
  for (auto& v : voices)
    if (!v.isFree())
    {
      const int pd = v.pad;
      bool sent = false;
      if (!revHasIn[pd])
      {
        std::fill(revInL[pd], revInL[pd] + n, 0.f);
        std::fill(revInR[pd], revInR[pd] + n, 0.f);
      }
      v.render(c, mixL, mixR, revInL[pd], revInR[pd], sent);
      revHasIn[pd] = revHasIn[pd] || sent;
      ++active;
    }
  live.activeVoices.store(active, std::memory_order_relaxed);

  // pad reverbs (Krypt: size and level per voice, global mix and damping)
  const float wet = p[revMix] / 100.f, damp = p[revDamp] / 100.f;
  for (int pd = 0; pd < kNumPads; ++pd)
  {
    const int sid = padParam(pd, pf_size);
    const float sz = clampf(padSizeNorm[pd] + lfoMod[pd * kNumDyn + kDynSize], 0.f, 1.f);
    reverbs[size_t(pd)].process(revInL[pd], revInR[pd], mixL, mixR, n, revSizeSeconds(nativeOf(sid, sz)), damp, wet,
                                revHasIn[pd]);
  }

  // line amplifier of the summed pads (the warming circuit, LineAmp.h), then
  // volume, output stage
  lineAmp.process(mixL, mixR, n, 2.f);
  // VOLUME 100 = unity: 16 normalised pads keep some room before the soft knee
  const float vol = p[volume] / 100.f;
  const float target = vol * vol;
  float peak = 0.f;
  for (int i = 0; i < n; ++i)
  {
    volSm += 0.002f * (target - volSm);
    outL[i] = outputStage(dcL.process(mixL[i] * volSm));
    outR[i] = outputStage(dcR.process(mixR[i] * volSm));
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
  publish(n);
}

// display data, ~60 times per second
void Engine::publish(int n)
{
  publishCount += n;
  if (publishCount < int(hostSr / 60.f)) return;
  publishCount = 0;
  const auto rl = std::memory_order_relaxed;
  for (int pd = 0; pd < kNumPads; ++pd)
  {
    const Voice* latest = nullptr;
    for (const auto& v : voices)
      if (!v.isFree() && v.pad == pd && !v.isReleasing() && (latest == nullptr || v.age > latest->age)) latest = &v;
    live.padLevel[size_t(pd)].store(latest != nullptr ? latest->env : 0.f, rl);
    live.padPos[size_t(pd)].store(latest != nullptr ? float(latest->shownPos()) : -1.f, rl);
    for (int d = 0; d < kNumDyn; ++d)
      live.padDyn[size_t(pd * kNumDyn + d)].store(latest != nullptr ? latest->dyn[size_t(d)] : -1.f, rl);
  }
  int count = 0;
  for (const auto& v : voices)
  {
    if (v.isFree() || v.sample == nullptr) continue;
    const double len = double(std::max<int64_t>(v.sample->length, 1));
    for (const auto& g : v.grains)
    {
      if (!g.active || count >= LiveState::kMaxShownGrains) continue;
      live.grainPos[size_t(count)].store(float(v.toReal(g.pos) / len), rl);
      live.grainAmp[size_t(count)].store(v.grainLevel(g) * v.env, rl);
      live.grainPad[size_t(count)].store(v.pad, rl);
      ++count;
    }
  }
  live.grainCount.store(count, rl);
}

} // namespace krypt
