#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace evry
{

// output amplifier: transparent below -2 dBFS, then a soft knee that never
// lets the plug-in go over 0 dBFS
static inline Real outputStage(Real x)
{
  const Real a = std::abs(x);
  if (a <= 0.8) return x;
  const Real y = 0.8 + 0.2 * softSat((a - 0.8) / 0.2);
  return x < 0. ? -y : y;
}

static constexpr double kMinHold = 0.03;                       // ~makeMpeVoice minHold
static const int kMinHoldBlocks = int(std::ceil(kMinHold * kKR)); // in server blocks
static constexpr int kFadeBlocks = 3;                          // stolen voice: ~4 ms

Engine::Engine()
{
  loadDefaults();
  for (int n = 0; n < 128; ++n) tuningTable[size_t(n)] = Real(n);
  for (int i = 0; i < kMaxVoices; ++i)
  {
    auto& v = voices[size_t(i)];
    const uint32_t seed = 0x1234567u + 0x9E3779B9u * uint32_t(i + 1);
    v.tol.init(seed);
    v.jitter.seed = seed * 747796405u + 2891336453u;
    v.dist.setRate(Real(kSR));
  }
}

void Engine::loadDefaults()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
}

void Engine::prepare(double sampleRate)
{
  hostSr = sampleRate;
  resampler.prepare(kSR, hostSr);
  strip.prepare(Real(kSR), Real(kSR));
  levelCoef = 1. - std::exp(-1. / (0.006 * kSR));
  reset();
}

void Engine::reset()
{
  for (auto& v : voices)
  {
    v.slot.destroy();
    v.synth = nullptr;
    v.active = v.held = v.listening = v.tail = false;
    v.dist.reset();
  }
  chMod.fill(0.);
  chBend.fill(0.);
  chTouch.fill(0.);
  chTouchSeen.fill(false);
  wheel = masterBend = 0.;
  strip.reset();
  chorusL = DelayC<8192>{};
  chorusR = DelayC<8192>{};
  chorusLfoL = SinOscK{};
  chorusLfoR = SinOscK{};
  dc[0].clear();
  dc[1].clear();
  ampDc[0].clear();
  ampDc[1].clear();
  lineAmp.setRate(kSR);
  lineAmp.reset();
  resampler.reset();
  blockPos = kB;
  levelInit = false;
}

// ---------------------------------------------------------------------------
// expression curves: + = more sensitive at the start of the travel
Real Engine::effAmp(Real raw) const
{
  const Real c = clampf(p[pressCurve], -1., 1.);
  return std::pow(clampf(raw, 0., 1.), std::pow(4., -c));
}
Real Engine::effMod(Real raw) const
{
  const Real c = clampf(p[slideCurve], -1., 1.);
  return std::pow(clampf(raw, 0., 1.), std::pow(4., -c));
}

void Engine::startVoice(Voice& v, int ch, int note, Real vel)
{
  const int idx = std::clamp(pi(synth), 0, numSynths() - 1);
  const auto& spec = synthSpec(idx);
  v.synthIndex = idx;
  v.synth = v.slot.create(idx);
  v.offset = blockPos; // 1..kB
  v.tail = false;
  std::fill(std::begin(v.lateL), std::end(v.lateL), 0.);
  std::fill(std::begin(v.lateR), std::end(v.lateR), 0.);
  v.active = v.held = v.listening = true;
  v.releasePending = false;
  v.blocks = 0;
  v.fade = 0;
  v.ch = ch;
  v.note = note;
  v.age = ++stamp;
  v.polyAmp = -1.;
  v.dist.reset();
  v.jitter.slow = v.jitter.fast = 0.0;
  // the arguments of Synth(curSynth, [...])
  v.ctl = Ctl{};
  v.ctl.vel = clampf(vel, 0., 1.);
  v.ctl.amp = effAmp(vel * p[velPress] / 100.);
  v.ctl.mod = effMod(chMod[size_t(ch)]);
  v.ctl.bend = bendOf(ch);
  v.ctl.wheel = wheel;
  v.ctl.pan = p[spread] / 100.;
  v.ctl.rls = spec.rls * p[release];
  v.ctl.ctrl1 = p[ctrl1];
  v.ctl.ctrl2 = p[ctrl2];
  v.ctl.gate = true;
  const Real tuned = tuningTable[size_t(std::clamp(note, 0, 127))] + p[tune];
  v.ctl.freq = 440. * std::pow(2., (tuned - 69.) / 12.);
  seedCounter = seedCounter * 1664525u + 1013904223u;
  v.synth->start(v.ctl, seedCounter);
  live.note.store(note, std::memory_order_relaxed);
}

void Engine::noteOn(int ch, int note, Real vel)
{
  if (vel <= 0.)
  {
    noteOff(ch, note);
    return;
  }
  ch = std::clamp(ch, 1, 16);
  // MPE: one note per channel (objects[chan]); standard: the same key
  for (auto& v : voices)
    if (v.active && v.held && v.ch == ch && (mpeChannel(ch) || v.note == note))
    {
      v.held = v.listening = false;
      v.releasePending = true;
    }
  // polyphony limit: the oldest sounding note fades out
  const int limit = std::clamp(pi(ParamId::voices), 1, kMaxVoices - 2);
  int sounding = 0;
  for (auto& v : voices)
    if (v.active && !v.tail && v.fade == 0) ++sounding;
  if (sounding >= limit)
  {
    Voice* oldest = nullptr;
    for (auto& v : voices)
      if (v.active && !v.tail && v.fade == 0 && (oldest == nullptr || v.age < oldest->age)) oldest = &v;
    if (oldest)
    {
      oldest->fade = kFadeBlocks;
      oldest->held = oldest->listening = false;
    }
  }
  Voice* slot = nullptr;
  for (auto& v : voices)
    if (!v.active)
    {
      slot = &v;
      break;
    }
  if (slot == nullptr) // every voice fading: the oldest is reused at once
    for (auto& v : voices)
      if (slot == nullptr || v.age < slot->age) slot = &v;
  startVoice(*slot, ch, note, vel);
}

void Engine::noteOff(int ch, int note)
{
  ch = std::clamp(ch, 1, 16);
  for (auto& v : voices)
    if (v.active && v.held && v.ch == ch && v.note == note)
    {
      v.held = v.listening = false;
      v.releasePending = true;
    }
}

void Engine::pressure(int ch, Real val)
{
  ch = std::clamp(ch, 1, 16);
  chTouch[size_t(ch)] = val;
  chTouchSeen[size_t(ch)] = true;
  for (auto& v : voices)
    if (v.active && v.listening && v.ch == ch && (mpeChannel(ch) || v.polyAmp < 0.)) v.ctl.amp = effAmp(val);
  live.amp.store(float(val), std::memory_order_relaxed);
}

void Engine::polyPressure(int ch, int note, Real val)
{
  ch = std::clamp(ch, 1, 16);
  for (auto& v : voices)
    if (v.active && v.listening && v.ch == ch && v.note == note)
    {
      v.polyAmp = val;
      v.ctl.amp = effAmp(val);
    }
}

void Engine::pitchBend(int ch, Real val)
{
  ch = std::clamp(ch, 1, 16);
  if (masterChannel(ch))
  {
    // lower zone master channel: moves every note; in Auto its own notes too
    masterBend = val * p[bendRange];
    chBend[1] = pi(keyMode) == kKeyAuto ? val * p[bendRange] : 0.;
  }
  else
    chBend[size_t(ch)] = val * (mpeChannel(ch) ? p[mpeBendRange] : p[bendRange]);
  for (auto& v : voices)
    if (v.active && v.listening && (v.ch == ch || masterChannel(ch))) v.ctl.bend = bendOf(v.ch);
  live.bend.store(float(val), std::memory_order_relaxed);
}

void Engine::controller(int ch, int cc, Real val)
{
  ch = std::clamp(ch, 1, 16);
  const bool hasWheel = synthSpec(pi(synth)).wheel;
  if (cc == 74 || (cc == 1 && !hasWheel))
  {
    // slide of the channel (CC1 too for the synths without \wheel)
    chMod[size_t(ch)] = val;
    for (auto& v : voices)
      if (v.active && v.listening && v.ch == ch) v.ctl.mod = effMod(val);
    live.mod.store(float(val), std::memory_order_relaxed);
  }
  else if (cc == 1)
  {
    wheel = val;
    for (auto& v : voices)
      if (v.active && v.listening) v.ctl.wheel = val;
    live.wheel.store(float(val), std::memory_order_relaxed);
  }
  else if (cc == 123)
    allNotesOff();
  else if (cc == 120)
    allSoundOff();
}

// panic (~mpeKillAll): every voice cut, a short fade instead of a click
void Engine::allSoundOff()
{
  for (auto& v : voices)
    if (v.active)
    {
      v.held = v.listening = false;
      if (v.fade == 0) v.fade = kFadeBlocks;
    }
}

void Engine::allNotesOff()
{
  for (auto& v : voices)
    if (v.active)
    {
      v.held = v.listening = false;
      v.releasePending = true;
    }
}

// ---------------------------------------------------------------------------
void Engine::renderBlock(Real* L, Real* R)
{
  std::fill(L, L + kB, 0.);
  std::fill(R, R + kB, 0.);
  const double an = clampf(p[analog], 0., 100.) / 50.;
  const Real distAmt = clampf(std::round(p[distortion]), 0., 99.);
  const double dt = double(kB) / kSR;
  int active = 0;
  Real distPeak = 0.;
  for (auto& v : voices)
  {
    if (v.tail) // the voice has ended, its delayed output has not
    {
      for (int i = 0; i < v.offset; ++i)
      {
        L[i] += v.lateL[i];
        R[i] += v.lateR[i];
      }
      v.tail = v.active = false;
      continue;
    }
    if (!v.active || v.synth == nullptr) continue;
    ++active;
    ++v.blocks;
    // the gate closes at least minHold after the start
    if (v.releasePending && v.blocks >= kMinHoldBlocks)
    {
      v.releasePending = false;
      v.ctl.gate = false;
    }
    Ctl c = v.ctl;
    // analog character: tuning tolerance + VCO jitter, envelope tolerance
    if (an > 0.)
    {
      c.freq *= std::pow(2., (v.tol.tuneSemis(an, 0) + an * v.jitter.process(dt)) / 12.);
      c.timeScale = v.tol.timeFactor(an, 0);
    }
    for (int i = 0; i < v.offset; ++i)
    {
      L[i] += v.lateL[i];
      R[i] += v.lateR[i];
    }
    Real l[kB], r[kB];
    const bool alive = v.synth->block(c, l, r);
    v.vca.setVca(an, v.tol.bias[0]);
    const double g = v.tol.gainFactor(an);
    for (int i = 0; i < kB; ++i)
    {
      Real x = l[i], y = r[i];
      if (an > 0.)
      {
        x = Real(v.vca.process(x) * g);
        y = Real(v.vca.process(y) * g);
        if (distAmt > 0.)
        {
          x = Real(ac::softKnee(x, an));
          y = Real(ac::softKnee(y, an));
        }
      }
      if (distAmt > 0.)
      {
        distPeak = std::max(distPeak, std::max(std::abs(x), std::abs(y)));
        v.dist.processStereo(x, y, distAmt);
      }
      if (v.fade > 0)
      {
        const Real fg = (Real(v.fade) - Real(i + 1) / Real(kB)) / Real(kFadeBlocks);
        x *= fg;
        y *= fg;
      }
      const int at = i + v.offset;
      if (at < kB)
      {
        L[at] += x;
        R[at] += y;
      }
      else
      {
        v.lateL[at - kB] = x;
        v.lateR[at - kB] = y;
      }
    }
    // doneAction 2, or a stolen voice at the end of its fade
    bool ended = !alive;
    if (alive && v.fade > 0 && --v.fade == 0) ended = true;
    if (ended)
    {
      v.slot.destroy();
      v.synth = nullptr;
      v.held = v.listening = v.releasePending = false;
      v.tail = v.offset > 0;
      v.active = v.tail; // the slot is kept for the block that ends the sound
    }
  }
  live.voices.store(active, std::memory_order_relaxed);
  live.distIn.store(float(distPeak), std::memory_order_relaxed);

  // the mpeStrip: EQ, Haas, pan, then the chorus
  Strip::Settings st;
  st.eq.freq[0] = p[lowFreq];
  st.eq.freq[1] = p[mid1Freq];
  st.eq.freq[2] = p[mid2Freq];
  st.eq.freq[3] = p[highFreq];
  st.eq.gain[0] = p[lowGain];
  st.eq.gain[1] = p[mid1Gain];
  st.eq.gain[2] = p[mid2Gain];
  st.eq.gain[3] = p[highGain];
  st.eq.q[0] = p[lowQ];
  st.eq.q[1] = p[mid1Q];
  st.eq.q[2] = p[mid2Q];
  st.eq.q[3] = p[highQ];
  st.haasMix = p[haasMix] / 100.;
  st.haasDelay = p[haasDelay] / 1000.;
  st.haasFreq = p[haasFreq];
  st.pan = p[pan] / 100.;
  strip.process(st, L, R, kB);

  const Real mix = clampf(p[chorusMix] / 100., 0., 1.);
  if (mix > 0.)
  {
    // SinOsc.kr([0.23, 0.27], 0, depth * 0.02 + 0.001, 0.005).clip(0.001, 0.03)
    const Real mul = clampf(p[chorusDepth] / 100., 0., 1.) * 0.02 + 0.001;
    const Real dl = clampf(chorusLfoL.next(0.23) * mul + 0.005, 0.001, 0.03);
    const Real dr = clampf(chorusLfoR.next(0.27) * mul + 0.005, 0.001, 0.03);
    chorusL.block(dl, 0.05);
    chorusR.block(dr, 0.05);
    const Real fb = clampf(p[chorusFb] / 100., 0., 1.2);
    double gl, gr;
    PanGains::gains(mix * 2. - 1., 1., gl, gr);
    for (int i = 0; i < kB; ++i)
    {
      const Real wl = chorusL.next(L[i] + (L[i] * fb));
      const Real wr = chorusR.next(R[i] + (R[i] * fb));
      L[i] = L[i] * gl + wl * gr;
      R[i] = R[i] * gl + wr * gr;
    }
  }
  else
  {
    // keep the delay lines running so the chorus fades in cleanly
    chorusL.block(0.005, 0.05);
    chorusR.block(0.005, 0.05);
    for (int i = 0; i < kB; ++i)
    {
      chorusL.next(L[i]);
      chorusR.next(R[i]);
    }
  }

  // level, coupling capacitor, line amplifier (analog character), output
  // amplifier. OUTPUT comes first: it is the gain trim of the SynthDefs, whose
  // levels differ by more than 20 dB (the hot ones have presets trimmed down),
  // so it sets the drive of the line amplifier.
  const Real o = p[output] / 10.;
  const Real levelTarget = o * o * 2.0;
  if (!levelInit)
  {
    level = levelTarget;
    levelInit = true;
  }
  for (int i = 0; i < kB; ++i)
  {
    level += levelCoef * (levelTarget - level);
    L[i] = dc[0].nextFrame(L[i] * level, dcCoeffs);
    R[i] = dc[1].nextFrame(R[i] * level, dcCoeffs);
  }
  if (an > 0.)
  {
    lineAmp.process(L, R, kB, an);
    // output capacitor of the amplifier (its asymmetry rectifies), ~8 Hz
    for (int i = 0; i < kB; ++i)
    {
      L[i] = ampDc[0].nextFrame(L[i], ampDcCoeffs);
      R[i] = ampDc[1].nextFrame(R[i], ampDcCoeffs);
    }
  }
  else
  {
    lineAmp.reset();
    ampDc[0].clear();
    ampDc[1].clear();
  }
  Real peak = 0.;
  for (int i = 0; i < kB; ++i)
  {
    L[i] = outputStage(L[i]);
    R[i] = outputStage(R[i]);
    peak = std::max(peak, std::max(std::abs(L[i]), std::abs(R[i])));
    if (++scopeDecim >= 2)
    {
      scopeDecim = 0;
      const int sp = live.scopePos.load(std::memory_order_relaxed);
      live.scope[size_t(sp & (LiveState::kScopeSize - 1))].store(float(0.5 * (L[i] + R[i])), std::memory_order_relaxed);
      live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
    }
  }
  live.peak.store(std::max(float(peak), live.peak.load(std::memory_order_relaxed) * 0.97f), std::memory_order_relaxed);
}

double Engine::latency() const
{
  const double block = double(kB) * hostSr / kSR;
  return block + (resampler.isBypassed() ? 0. : double(Resampler::kHalf) * hostSr / kSR);
}

void Engine::process(Real* outL, Real* outR, int n)
{
  for (int i = 0; i < n; ++i)
  {
    Real l, r;
    if (resampler.isBypassed())
    {
      if (blockPos >= kB)
      {
        renderBlock(blockL, blockR);
        blockPos = 0;
      }
      l = blockL[blockPos];
      r = blockR[blockPos];
      ++blockPos;
    }
    else
    {
      for (int need = resampler.needed(1); need > 0; --need)
      {
        if (blockPos >= kB)
        {
          renderBlock(blockL, blockR);
          blockPos = 0;
        }
        resampler.push(blockL[blockPos], blockR[blockPos]);
        ++blockPos;
      }
      resampler.pull(l, r);
    }
    outL[i] = l;
    if (outR != outL) outR[i] = r;
  }
}

} // namespace evry
