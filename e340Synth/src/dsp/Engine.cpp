#include "Engine.h"

#include "../../../common/dsp/Halfband.h"

#include <algorithm>
#include <cmath>

namespace e340
{

static inline double clampd(double x, double a, double b) { return x < a ? a : (x > b ? b : x); }
static inline float clampf(double x, double a, double b) { return float(clampd(x, a, b)); }

// output amplifier: transparent below -2 dBFS, then a soft knee that never
// lets the plug-in go over 0 dBFS (same stage as the rest of the suite)
static inline double outputStage(double x)
{
  const double a = std::abs(x);
  if (a <= 0.8) return x;
  const double y = 0.8 + 0.2 * std::tanh((a - 0.8) / 0.2);
  return x < 0. ? -y : y;
}

Engine::Engine()
{
  loadDefaults();
  for (int n = 0; n < 128; ++n) tuningTable[size_t(n)] = double(n);
  for (int i = 0; i < kVoices; ++i) voice_[size_t(i)].init(i);
}

void Engine::loadDefaults()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = double(defs[i].def);
  matrixDirty = true;
}

void Engine::prepare(double sampleRate)
{
  hostSr = sampleRate;
  dn1.design(47, 9.0);
  dn2.design(11, 8.0);
  osIndex = -1;
  applyOversampling(pi(oversampling));
  reset();
}

void Engine::applyOversampling(int index)
{
  osIndex = std::clamp(index, 0, 2);
  osFactor = rnode::oversamplingFactor(double(hostSr), osIndex);
  const double sr = hostSr * double(osFactor);
  for (auto& v : voice_) v.setRate(hostSr, osFactor);
  dn1.reset();
  dn2.reset();
  amp.setRate(sr);
  for (auto& d : dist) d.setRate(sr);
  dcX = dcY = (d2)0.;
  dcK = 1. - 2. * kPi * 4. / sr;
  latencySamples = (osFactor == 1 ? 0. : 0.5 * dn1.delay()) + (osFactor == 4 ? 0.25 * dn2.delay() : 0.);
  numHeld = 0;
  smoothInit = false;
}

void Engine::reset()
{
  applyOversampling(osIndex < 0 ? pi(oversampling) : osIndex);
  idle = 1e9;
  live.note.store(-1);
}

void Engine::setTransport(bool pl, double b, double q)
{
  playing = pl;
  bpm = clampd(b, 20., 999.);
  ppq = q;
}

void Engine::rebuildMatrix()
{
  matrixDirty = false;
  numCells = 0;
  for (int s = 0; s < kNumSources; ++s)
    for (int d = 0; d < kNumDests; ++d)
    {
      const double a = p[size_t(modParam(s, d))] / 100.;
      if (std::abs(a) > 0.0004) cells[size_t(numCells++)] = {s, d, float(a)};
    }
}

// ===========================================================================
// Keyboard
// ===========================================================================

// the voice of the same key if it still sounds, a sleeping one, the quietest
// released one, the oldest one
Voice& Engine::pickVoice(int note, int channel)
{
  const int limit = std::clamp(pi(voices), 1, kVoices);
  int best = 0;
  double score = -1e30;
  for (int i = 0; i < limit; ++i)
  {
    const Voice& v = voice_[size_t(i)];
    double s;
    if (v.active() && v.note == note && v.channel == channel) s = 4e6;
    else if (!v.active()) s = 2e6 - double(v.age % 1000000u) * 0.5;
    else if (v.releasing() && !v.sustained) s = 1e6 - 1e5 * double(v.loudness());
    else s = double(clock - v.age) * 0.01;
    if (s > score) { score = s; best = i; }
  }
  for (int i = limit; i < kVoices; ++i)
    if (voice_[size_t(i)].active() && !voice_[size_t(i)].releasing()) releaseVoice(voice_[size_t(i)]);
  return voice_[size_t(best)];
}

void Engine::startNote(Voice& v, int note, int channel, float velocity, bool restart)
{
  fillContext(kBlock);
  v.note = note;
  v.channel = channel;
  v.key = true;
  v.sustained = false;
  v.age = ++clock;
  // the controller has sent the first bend, slide and pressure before the note
  const Channel16 c = channel != 0 ? chan[size_t(channel)] : Channel16{};
  v.bend = c.bend;
  v.touch = c.pressure;
  v.slide = c.slide;
  v.wheel = c.wheel;
  const double pitch = tuningTable[size_t(note)];
  const bool gl = glideSeconds(p[glide]) > 0.0005 && (pi(keyMode) != 2 || !restart || v.active());
  v.noteOn(ctx, pitch, velocity, restart, gl, lastPitch);
  lastPitch = pitch;
  lastVoice = int(&v - voice_.data());
  idle = 0.;
  live.note.store(note, std::memory_order_relaxed);
}

void Engine::pushHeld(int note, int channel, float velocity)
{
  dropHeld(note, channel);
  if (numHeld == int(heldNotes.size()))
  {
    std::copy(heldNotes.begin() + 1, heldNotes.end(), heldNotes.begin());
    --numHeld;
  }
  heldNotes[size_t(numHeld++)] = {note, channel, velocity};
}

void Engine::dropHeld(int note, int channel)
{
  int w = 0;
  for (int i = 0; i < numHeld; ++i)
    if (heldNotes[size_t(i)].note != note || heldNotes[size_t(i)].channel != channel) heldNotes[size_t(w++)] = heldNotes[size_t(i)];
  numHeld = w;
}

// Poly / Mono, MPE / Standard: the note offs of the keys still down would go to
// other voices, so everything is released. Before a note too: a preset and its
// first note can come in the same block
void Engine::followModes()
{
  if (pi(playMode) != lastPlayMode || pi(keyMode) != lastKeyMode) // the note offs would go to other voices
  {
    if (pi(playMode) != lastPlayMode)
    {
      chan = {};
      bend = pressure = slide = wheel = 0.f;
    }
    lastPlayMode = pi(playMode);
    lastKeyMode = pi(keyMode);
    allNotesOff();
  }
}

void Engine::noteOn(int channel, int n, double velocity)
{
  followModes();
  n = std::clamp(n, 0, 127);
  const int c = perNote(channel) ? channel & 15 : 0;
  const float vel = clampf(velocity, 0., 1.);
  if (pi(keyMode) == 0)
  {
    startNote(pickVoice(n, c), n, c, vel, true);
    return;
  }
  const bool wasHeld = numHeld > 0;
  pushHeld(n, c, vel);
  startNote(voice_[0], n, c, vel, pi(keyMode) == 1 || !wasHeld || !voice_[0].active() || voice_[0].releasing());
}

void Engine::releaseVoice(Voice& v)
{
  v.key = false;
  if (pedal) v.sustained = true;
  else v.noteOff();
}

void Engine::noteOff(int channel, int n)
{
  n = std::clamp(n, 0, 127);
  const int c = perNote(channel) ? channel & 15 : 0;
  if (pi(keyMode) != 0)
  {
    const bool current = numHeld > 0 && heldNotes[size_t(numHeld - 1)].note == n && heldNotes[size_t(numHeld - 1)].channel == c;
    dropHeld(n, c);
    if (numHeld > 0)
    {
      if (current) // back to the key still down
      {
        const HeldNote h = heldNotes[size_t(numHeld - 1)];
        startNote(voice_[0], h.note, h.channel, h.velocity, false);
      }
      return;
    }
  }
  for (auto& v : voice_)
    if (v.active() && v.key && v.note == n && v.channel == c) releaseVoice(v);
  bool any = false;
  for (auto& v : voice_) any = any || (v.active() && v.key);
  if (!any) live.note.store(-1, std::memory_order_relaxed);
}

void Engine::allNotesOff()
{
  numHeld = 0;
  for (auto& v : voice_)
  {
    v.key = v.sustained = false;
    if (v.active()) v.noteOff();
  }
  live.note.store(-1, std::memory_order_relaxed);
}

void Engine::pitchBend(int channel, double x)
{
  const float b = clampf(x, -1., 1.);
  if (!perNote(channel)) { bend = b; return; }
  chan[size_t(channel & 15)].bend = b;
  for (auto& v : voice_)
    if (v.active() && v.key && v.channel == (channel & 15)) v.bend = b;
}

void Engine::channelPressure(int channel, double x)
{
  const float q = clampf(x, 0., 1.);
  if (!perNote(channel)) { pressure = q; return; }
  chan[size_t(channel & 15)].pressure = q;
  for (auto& v : voice_)
    if (v.active() && v.key && v.channel == (channel & 15)) v.touch = q;
}

void Engine::polyPressure(int channel, int note, double x)
{
  const int c = perNote(channel) ? channel & 15 : 0;
  for (auto& v : voice_)
    if (v.active() && (v.key || v.sustained) && v.note == note && v.channel == c) v.touch = clampf(x, 0., 1.);
}

void Engine::controller(int channel, int cc, double x)
{
  const float q = clampf(x, 0., 1.);
  const int c = channel & 15;
  if (perNote(channel))
  {
    auto own = [&](float Channel16::*f, float Voice::*g) {
      chan[size_t(c)].*f = q;
      for (auto& v : voice_)
        if (v.active() && v.key && v.channel == c) v.*g = q;
    };
    switch (cc)
    {
      case 1: own(&Channel16::wheel, &Voice::wheel); return;
      case 74: own(&Channel16::slide, &Voice::slide); return;
      case 120:
      case 123: // this channel only
        for (auto& v : voice_)
          if (v.active() && v.channel == c) { v.key = v.sustained = false; v.noteOff(); }
        return;
      default: break; // pedals: for the whole instrument
    }
  }
  switch (cc)
  {
    case 1: wheel = q; break;
    case 2: if (breath < 0.f) sBreath = q; breath = q; break;
    case 4: if (foot < 0.f) sFoot = q; foot = q; break;
    case 11: expression = q; break;
    case 74: slide = q; break;
    case 64:
      pedal = q >= 0.5f;
      if (!pedal)
        for (auto& v : voice_)
          if (v.sustained)
          {
            v.sustained = false;
            if (!v.key) v.noteOff();
          }
      break;
    case 120:
    case 123: allNotesOff(); break;
    default: break;
  }
}

// ===========================================================================
// Control
// ===========================================================================

void Engine::fillContext(int n)
{
  ctx.p = p.data();
  ctx.hostSr = hostSr;
  ctx.os = osFactor;
  ctx.n = n;
  ctx.cells = cells.data();
  ctx.numCells = numCells;
  ctx.breath = breath < 0.f ? -1.f : sBreath;
  ctx.foot = foot < 0.f ? -1.f : sFoot;
  ctx.globalTouch = pressure;
  ctx.globalSlide = slide;
  ctx.globalWheel = wheel;
  ctx.bendSemis = globalBend * p[bendRange];
}

// ===========================================================================
// Audio
// ===========================================================================

// 32-bit host buffers: converted at the end
void Engine::process(float* outL, float* outR, int n)
{
  double l[64], r[64];
  for (int done = 0; done < n;)
  {
    const int len = std::min(64, n - done);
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
  if (pi(oversampling) != osIndex) applyOversampling(pi(oversampling));
  if (matrixDirty) rebuildMatrix();
  followModes();

  double peak = 0., distPk = 0.;
  for (int done = 0; done < n;)
  {
    const int len = std::min(kBlock, n - done), m = len * osFactor;
    const double dt = double(len) / hostSr;
    double *L = outL + done, *R = outR + done;

    // --- shared movement ---------------------------------------------------------
    for (int i = 0; i < 2; ++i)
    {
      const int shape = pi(i == 0 ? l1Shape : l2Shape);
      const double beats = lfoBeats(pi(i == 0 ? l1Sync : l2Sync));
      double ph = lfoPhase[size_t(i)];
      if (beats > 0. && playing)
      {
        const double q = ppq / beats;
        const double x = q - std::floor(q);
        if (x < ph - 0.5) ++lfoCount[size_t(i)];
        ph = x;
      }
      else
      {
        ph += dt * (beats > 0. ? bpm / 60. / beats : p[size_t(i == 0 ? l1Rate : l2Rate)]);
        if (ph >= 1.) { ph -= std::floor(ph); ++lfoCount[size_t(i)]; }
      }
      lfoPhase[size_t(i)] = ph;
      double y = 0.;
      switch (shape)
      {
        case kLfoTri: y = ph < 0.25 ? 4. * ph : (ph < 0.75 ? 2. - 4. * ph : 4. * ph - 4.); break;
        case kLfoSaw: y = 1. - 2. * ph; break;
        case kLfoSquare: y = ph < 0.5 ? 1. : -1.; break;
        default: y = std::sin(2. * kPi * ph); break;
      }
      ctx.lfo[i] = float(y);
      ctx.lfoSh[i] = shape == kLfoSh;
      ctx.shCount[i] = lfoCount[size_t(i)];
    }
    if (playing) ppq += dt * bpm / 60.;
    const float sm = float(1. - std::exp(-dt / 0.005));
    globalBend += double(sm) * (double(bend) - globalBend);
    sBreath += sm * (std::max(breath, 0.f) - sBreath);
    sFoot += sm * (std::max(foot, 0.f) - sFoot);
    expNow += sm * (expression - expNow);
    fillContext(len);

    // --- voices ----------------------------------------------------------------------
    int sounding = 0;
    for (auto& v : voice_) sounding += v.active() ? 1 : 0;
    live.voices.store(sounding, std::memory_order_relaxed);
    if (sounding > 0) idle = 0.;
    else idle += dt;
    if (idle > 0.5) // the line amplifier has settled: nothing to compute
    {
      std::fill(L, L + len, 0.);
      std::fill(R, R + len, 0.);
      if (idle < 1e8)
      {
        amp.reset();
        dn1.reset();
        dn2.reset();
        dcX = dcY = (d2)0.;
        idle = 1e9;
      }
      done += len;
      for (int i = 0; i < len; i += 2)
      {
        const int sp = live.scopePos.load(std::memory_order_relaxed);
        live.scope[size_t(sp)].store(0., std::memory_order_relaxed);
        live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
      }
      continue;
    }
    std::fill(bus, bus + m, (d2)0.);
    for (auto& v : voice_)
      if (v.active()) v.render(ctx, bus);

    // --- the line amplifier carries all the voices ---------------------------------------
    const bool direct = pi(outputRoute) == 1;
    if (!direct) amp.process(bus, m);

    // --- back end of the suite --------------------------------------------------------------
    const int dst = pi(distortion);
    if (dst > 0 && !direct)
      for (int i = 0; i < m; ++i)
      {
        distPk = std::max(distPk, std::abs(bus[i].x));
        bus[i] = (d2){dist[0].process(bus[i].x, double(dst)), dist[1].process(bus[i].y, double(dst))};
      }
    const double o = p[output] / 10.;
    outPrev = outNow;
    outNow += (smoothInit ? 1. - std::exp(-dt / 0.012) : 1.) * (1.6 * o * o * double(expNow) - outNow);
    if (!smoothInit) { outPrev = outNow; smoothInit = true; }
    const double dG = (outNow - outPrev) / double(m);
    double g = outPrev;
    for (int i = 0; i < m; ++i)
    {
      const d2 x = bus[i] * g;
      g += dG;
      const d2 y = x - dcX + dcK * dcY;
      dcX = x;
      dcY = y;
      bus[i] = y.x > 0.8 || y.x < -0.8 || y.y > 0.8 || y.y < -0.8 ? (d2){outputStage(y.x), outputStage(y.y)} : y;
    }
    if (osFactor == 4) dn2.process(bus, bus, 2 * len);
    if (osFactor >= 2) dn1.process(bus, bus, len);

    for (int i = 0; i < len; ++i)
    {
      L[i] = clampd(bus[i].x, -1., 1.);
      R[i] = clampd(bus[i].y, -1., 1.);
      peak = std::max(peak, std::max(std::abs(L[i]), std::abs(R[i])));
      if (++scopeDecim >= 2)
      {
        scopeDecim = 0;
        const int sp = live.scopePos.load(std::memory_order_relaxed);
        live.scope[size_t(sp)].store(0.5 * (L[i] + R[i]), std::memory_order_relaxed);
        live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
      }
    }
    done += len;
  }

  // --- display -------------------------------------------------------------------------------------
  const auto rl = std::memory_order_relaxed;
  const Voice& v = voice_[size_t(lastVoice)];
  if (v.active())
  {
    const double f0 = std::max(v.hz() / (hostSr * double(osFactor)), 1e-9);
    for (int i = 0; i < 8; ++i)
    {
      live.phase[size_t(i)].store(float(v.cloudRef().phase(i)), rl);
      live.ratio[size_t(i)].store(float(std::abs(v.cloudRef().instant(i)) / f0), rl);
    }
    live.count.store(v.count(), rl);
    live.order.store(float(v.order()), rl);
    live.pitchHz.store(v.hz(), rl);
    live.loop.store(v.loopLevel(), rl);
    for (int i = 0; i < kNumSources; ++i) live.src[size_t(i)].store(v.src(i), rl);
  }
  live.envelope.store(v.active() ? v.envelope() : 0.f, rl);
  live.gate.store(v.active() ? v.gateLevel() : 0.f, rl);
  live.bias.store(float(amp.bias().x), rl);
  live.distIn.store(std::max(distPk, live.distIn.load(rl) * 0.97), rl);
  live.distGate.store(pi(distortion) > 0 ? dist[0].gain() : 0., rl);
  live.peak.store(std::max(peak, live.peak.load(rl) * 0.97), rl);
}

} // namespace e340
