#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace mlt
{

static inline double clampd(double x, double a, double b) { return x < a ? a : (x > b ? b : x); }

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
  // the adjustment of the 35 keys: one machine, the same at every launch.
  // The extra keys share the tape, the roller and the pad of the end keys.
  Rng r;
  r.seed(400);
  std::array<KeyAdjust, kKeys> a;
  for (auto& k : a)
  {
    const auto tri = [&r] { return 0.5 * (r.bi() + r.bi()); };
    k.gain = tri();
    k.spacing = std::abs(tri());
    k.tune = tri();
    k.late = 0.5 + 0.5 * r.bi();
    k.roller = 0.5 + 0.5 * r.bi();
    k.phase = 0.5 + 0.5 * r.bi();
  }
  for (int n = 0; n < 128; ++n)
  {
    const int t = std::clamp(n - kFirstKey, 0, kKeys - 1);
    adjust[size_t(n)] = a[size_t(t)];
    keys[size_t(n)].note = n;
    keys[size_t(n)].tape = t;
    keys[size_t(n)].rng.seed(uint32_t(n) + 7u);
    keys[size_t(n)].rollerPh = a[size_t(t)].phase;
  }
  ch[0].rng.seed(11);
  ch[1].rng.seed(12);
  capstan.rng.seed(182);
}

void Engine::loadDefaults()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
}

void Engine::prepare(double sampleRate)
{
  hostSr = sampleRate;
  for (auto& c : ch)
  {
    c.up1.design(47, 9.0);
    c.dn1.design(47, 9.0);
    c.up2.design(11, 8.0);
    c.dn2.design(11, 8.0);
  }
  for (auto& k : keys) k.rec.setRate(hostSr);
  osIndex = -1;
  applyOversampling(pi(oversampling));
  if (tapesPending) // nothing plays: change the frame at once
  {
    tapes = nextTapes;
    tapesPending = false;
    tapesAck.store(nextVersion, std::memory_order_release);
  }
  reset();
}

void Engine::applyOversampling(int index)
{
  osIndex = std::clamp(index, 0, 2);
  osFactor = rnode::oversamplingFactor(double(hostSr), osIndex);
  const double sr = hostSr * double(osFactor);
  for (auto& c : ch)
  {
    c.up1.reset();
    c.up2.reset();
    c.dn1.reset();
    c.dn2.reset();
    c.emf.reset();
    c.pre.setRate(sr);
    c.line.setRate(sr);
    c.dist.setRate(sr);
    c.dcX = c.dcY = 0.;
    c.dcK = 1. - 2. * kPi * 4. / sr;
  }
  smoothInit = false;
  twin = true;
}

void Engine::reset()
{
  for (auto& k : keys)
  {
    k.state = Key::kIdle;
    k.held = k.sustained = false;
    k.pos = k.v = k.contact = k.level = k.lpA = k.lpB = 0.;
    k.pitchFactor = k.bendFactor = 1.;
    k.headPos = -1.;
    k.rec.reset();
  }
  capstan.reset(1. + p[pitch] / 100.);
  applyOversampling(osIndex < 0 ? pi(oversampling) : osIndex);
  idle = 1e9;
  frameGain = 1.;
  live.note.store(-1);
}

void Engine::setTapes(const std::array<const TapeData*, 3>& t, int version)
{
  nextTapes = t;
  nextVersion = version;
  tapesPending = true;
}

// ===========================================================================
// Keyboard
// ===========================================================================

void Engine::startTape(Key& k, bool rewound)
{
  // a tape that is not back yet starts from where it is, like the real one
  if (rewound) k.pos = clampd(p[start] / 100., 0., 0.98) * double(kTapeLength);
  k.state = Key::kDown;
  k.v = 0.;
  k.contact = 0.;
  const double w = p[wear] / 100.;
  k.wait = 0.018 * w * adjust[size_t(k.note)].late;
  k.rec.reset();
  k.lpA = k.lpB = 0.;
}

void Engine::noteOn(int channel, int n, double velocity)
{
  n = std::clamp(n, 0, 127);
  if (pi(range) == 0 && (n < kFirstKey || n >= kFirstKey + kKeys)) return;
  Key& k = keys[size_t(n)];
  k.held = true;
  k.sustained = false;
  k.velocity = clampd(velocity, 0., 1.);
  // the controller has sent the first bend, slide and pressure before the note
  k.channel = perNote(channel) ? channel & 15 : 0;
  const Channel16 c = k.channel != 0 ? chan[size_t(k.channel)] : Channel16{};
  k.bend = c.bend;
  k.pressure = c.pressure;
  k.slide = c.slide;
  k.wheel = c.wheel;
  const bool wasIdle = k.state == Key::kIdle;
  if (!k.sounding())
  {
    k.level = 0.;
    k.sBend = k.bend;
    k.sPressure = std::max(k.pressure, pressure);
    k.sSlide = std::max(k.slide, slide);
    k.sWheel = std::max(k.wheel, wheel);
    k.headPos = -1.; // straight to its place
  }
  startTape(k, wasIdle || pi(rewind) == 0);
  idle = 0.;
  shownKey = n;
  live.note.store(n, std::memory_order_relaxed);
}

void Engine::noteOff(int channel, int n)
{
  n = std::clamp(n, 0, 127);
  Key& k = keys[size_t(n)];
  // the same key taken over by another finger: the first one no longer counts
  if (!k.held || k.channel != (perNote(channel) ? channel & 15 : 0)) return;
  k.held = false;
  if (pedal) k.sustained = true;
  else if (k.state == Key::kDown) k.state = Key::kLifting;
  bool any = false;
  for (auto& x : keys) any = any || x.held;
  if (!any) live.note.store(-1, std::memory_order_relaxed);
}

void Engine::allNotesOff()
{
  for (auto& k : keys)
  {
    k.held = k.sustained = false;
    if (k.state == Key::kDown) k.state = Key::kLifting;
  }
  live.note.store(-1, std::memory_order_relaxed);
}

void Engine::pitchBend(int channel, double v)
{
  v = clampd(v, -1., 1.);
  if (!perNote(channel)) bend = v;
  else
  {
    chan[size_t(channel & 15)].bend = v;
    eachKeyOf(channel & 15, [v](Key& k) { k.bend = v; });
  }
}

void Engine::channelPressure(int channel, double v)
{
  v = clampd(v, 0., 1.);
  if (!perNote(channel)) pressure = v;
  else
  {
    chan[size_t(channel & 15)].pressure = v;
    eachKeyOf(channel & 15, [v](Key& k) { k.pressure = v; });
  }
}

void Engine::polyPressure(int channel, int note, double v)
{
  Key& k = keys[size_t(std::clamp(note, 0, 127))];
  if ((k.held || k.sustained) && k.channel == (perNote(channel) ? channel & 15 : 0)) k.pressure = clampd(v, 0., 1.);
}

void Engine::controller(int channel, int cc, double v)
{
  v = clampd(v, 0., 1.);
  const size_t c = size_t(channel & 15);
  if (perNote(channel))
  {
    switch (cc)
    {
      case 1:
        chan[c].wheel = v;
        eachKeyOf(int(c), [v](Key& k) { k.wheel = v; });
        return;
      case 74:
        chan[c].slide = v;
        eachKeyOf(int(c), [v](Key& k) { k.slide = v; });
        return;
      case 120:
      case 123: // this note only
        for (auto& k : keys)
          if (k.channel == int(c))
          {
            k.held = k.sustained = false;
            if (k.state == Key::kDown) k.state = Key::kLifting;
          }
        return;
      default: break; // pedals: for the whole instrument
    }
  }
  switch (cc)
  {
    case 1: wheel = v; break;
    case 2: breath = v; break;
    case 4: foot = v; break;
    case 11: expression = v; break; // the swell pedal of the M400
    case 74: slide = v; break;
    case 64:
      pedal = v >= 0.5;
      if (!pedal)
        for (auto& k : keys)
          if (k.sustained)
          {
            k.sustained = false;
            if (!k.held && k.state == Key::kDown) k.state = Key::kLifting;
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

Engine::Mods Engine::computeMods(double touch, double wheelValue, double slideValue) const
{
  Mods m;
  const struct { int dest; double amount, value; } src[5] = {
      {pi(atDest), p[atAmt] / 100., touch},
      {pi(mwDest), p[mwAmt] / 100., wheelValue},
      {pi(slDest), p[slAmt] / 100., slideValue},
      {pi(brDest), p[brAmt] / 100., breath},
      {pi(ftDest), p[ftAmt] / 100., foot}};
  for (const auto& s : src)
  {
    if (s.dest == kDestOff || s.amount == 0. || s.value < 0.) continue; // < 0: a pedal that never sent anything
    const double a = s.amount * s.value;
    switch (s.dest)
    {
      case kDestVca: m.vca *= gate(s.amount, s.value); break;
      case kDestPad: m.pad *= gate(s.amount, s.value); break;
      case kDestPitch: m.pitch += 12. * a; break;
      case kDestTrack: m.track += 2. * a; break;
      case kDestTone: m.tone += 10. * a; break;
      case kDestWow: m.wow += a; break;
      case kDestFlutter: m.flutter += a; break;
      case kDestHead: m.head += 42. * a; break;
      default: break;
    }
  }
  return m;
}

void Engine::control(double dt)
{
  if (pi(playMode) != lastPlayMode) // the note offs would come on other channels
  {
    lastPlayMode = pi(playMode);
    allNotesOff();
    chan = {};
    bend = pressure = slide = wheel = 0.;
  }

  // what the keys share (tone, head gain) follows the finger that asks the most
  double touch = pressure, wh = wheel, sl = slide, factor = 0.;
  int sounding = 0;
  for (const auto& k : keys)
    if (k.sounding())
    {
      touch = std::max(touch, k.sPressure);
      wh = std::max(wh, k.sWheel);
      sl = std::max(sl, k.sSlide);
      factor += k.pitchFactor;
      ++sounding;
    }
  const Mods mods = computeMods(touch, wh, sl);
  const double glide = 1. - std::exp(-dt / 0.012);

  // --- capstan ---------------------------------------------------------------
  double load = 0.;
  for (const auto& k : keys)
    if (k.sounding()) load += 0.75 + 0.5 * std::min(1., k.pos / double(kTapeLength)); // the spring pulls harder and harder
  const double cap = capstan.tick(dt, 1. + p[pitch] / 100., pi(motor), load, p[wow] / 100., p[flutter] / 100.);
  globalBend += (1. - std::exp(-dt / 0.004)) * (bend - globalBend);
  const double semis = p[tune] + globalBend * p[bendRange] + 12. * double(pi(speed) - 1);
  ratePrev = rateNow;
  rateNow = cap * std::exp2(clampd(semis, -60., 60.) / 12.);

  // --- panel -----------------------------------------------------------------
  const double k = smoothInit ? glide : 1.;
  auto step = [k](double& prev, double& now, double target) {
    prev = now;
    now += k * (target - now);
  };
  step(volPrev, volNow, VolumeToneLine::volumeGain(p[volume]));
  step(swellPrev, swellNow, expression);
  step(headPrev, headNow, std::pow(10., clampd(p[headGain] + mods.head, 0., 48.) / 20.));
  const double o = p[output] / 10.;
  step(outPrev, outNow, o * o);
  toneDial += k * (clampd(p[tone] + mods.tone, 0., 10.) - toneDial);
  recGain = recGain + k * (std::pow(10., p[recLevel] / 20.) - recGain);
  if (!smoothInit)
  {
    ratePrev = rateNow;
    volPrev = volNow;
    swellPrev = swellNow;
    headPrev = headNow;
    outPrev = outNow;
    smoothInit = true;
  }
  for (auto& c : ch)
  {
    c.emf.set(rateNow * (sounding > 0 ? factor / double(sounding) : 1.), hostSr * double(osFactor));
    c.line.setTone(VolumeToneLine::toneOhms(toneDial));
  }

  // --- change of tape frame ----------------------------------------------------
  if (tapesPending)
  {
    frameGain -= dt / 0.008;
    if (frameGain <= 0.)
    {
      frameGain = 0.;
      tapes = nextTapes;
      tapesPending = false;
      tapesAck.store(nextVersion, std::memory_order_release);
    }
  }
  else if (frameGain < 1.)
    frameGain = std::min(1., frameGain + dt / 0.008);

  // --- display -------------------------------------------------------------------
  const Key* shown = shownKey >= 0 && keys[size_t(shownKey)].sounding() ? &keys[size_t(shownKey)] : nullptr;
  live.headPos.store(shown != nullptr && shown->headPos >= 0. ? shown->headPos : clampd(p[track] + mods.track, 0., 2.), std::memory_order_relaxed);
  live.toneDial.store(toneDial, std::memory_order_relaxed);
  live.swell.store(swellNow, std::memory_order_relaxed);
  live.load.store(load, std::memory_order_relaxed);
  live.capstanPhase.store(capstan.phase(), std::memory_order_relaxed);
  speedCount += kBlock;
  if (double(speedCount) >= hostSr / 60.)
  {
    speedCount = 0;
    const int sp = live.speedPos.load(std::memory_order_relaxed);
    live.speed[size_t(sp)].store(float(1200. * std::log2(cap * (shown != nullptr ? shown->pitchFactor / shown->bendFactor : 1.) / (1. + p[pitch] / 100.))), std::memory_order_relaxed);
    live.speedPos.store((sp + 1) % LiveState::kSpeedSize, std::memory_order_relaxed);
  }
}

// ===========================================================================
// One tape under its head
// ===========================================================================

void Engine::renderKey(Key& k, int n)
{
  const double dt = double(n) / hostSr;
  const KeyAdjust& a = adjust[size_t(k.note)];
  const double wear01 = p[wear] / 100.;

  // --- rewinding: the spring pulls 8 s of tape back in about 0.7 s ----------------
  if (k.state == Key::kRewinding)
  {
    k.v = std::min(k.v + dt * 60., 14.);
    k.pos -= k.v * kTapeRate * dt;
    const double home = clampd(p[start] / 100., 0., 0.98) * double(kTapeLength);
    if (k.pos <= home || pi(rewind) == 0)
    {
      k.pos = home;
      k.v = 0.;
      k.state = Key::kIdle;
    }
    return;
  }

  // --- expression of this key ------------------------------------------------------
  const double sm = 1. - std::exp(-dt / 0.005);
  const bool attached = k.held || (k.sustained && k.channel == 0); // released: the last values stay
  k.sBend += sm * (k.bend - k.sBend);
  if (attached)
  {
    k.sPressure += sm * (std::max(k.pressure, pressure) - k.sPressure);
    k.sSlide += sm * (std::max(k.slide, slide) - k.sSlide);
    k.sWheel += sm * (std::max(k.wheel, wheel) - k.sWheel);
  }
  const Mods mods = computeMods(k.sPressure, k.sWheel, k.sSlide);
  const double flut = clampd(p[flutter] / 100. + mods.flutter, 0., 1.5), wow01 = clampd(p[wow] / 100. + mods.wow, 0., 1.5);
  // more wow or flutter than the capstan gives to the others, and the bend of the note
  const double factor0 = k.pitchFactor;
  k.bendFactor = std::exp2(clampd(k.sBend * p[mpeBendRange] + mods.pitch, -96., 96.) / 12.);
  k.pitchFactor = k.bendFactor * (1. + capstan.movement(wow01, flut)) / (1. + capstan.movement(p[wow] / 100., p[flutter] / 100.));
  // the head block (one for the machine, one per finger with the controllers)
  const double place = clampd(p[track] + mods.track, 0., 2.);
  const bool fresh = k.headPos < 0.;
  k.headPos = fresh ? place : k.headPos + (1. - std::exp(-dt / 0.02)) * (place - k.headPos);
  const std::array<double, 3> trackGain = trackGains(k.headPos), trackPrev = fresh ? trackGain : k.trackGain;
  k.trackGain = trackGain;

  // --- roller: the tape is grabbed and reaches the speed of the capstan --------------
  const double soft = p[velPress] / 100. * (1. - k.velocity);
  const double grab = (0.004 + 0.006 * wear01 * a.roller) * (1. + 12. * soft * soft);
  double contactGoal = 1.;
  if (k.state == Key::kLifting)
  {
    contactGoal = 0.;
    // a quick release lets the tape slow down under the pad
    const double slump = std::min(1., 0.05 / std::max(p[release], 0.005));
    k.v += (1. - std::exp(-dt / 0.08)) * ((1. - 0.5 * slump) - k.v);
  }
  else
    k.v += (1. - std::exp(-dt / grab)) * (1. - k.v);

  // the pad comes after the roller (attack), and leaves with the key (release)
  double c = k.contact;
  if (k.wait > 0.) k.wait -= dt;
  else
  {
    const double t = contactGoal > 0.5 ? p[attack] * (1. + 2. * soft) : p[release];
    // 99 % in the time shown, with a finite end
    c += (1. - std::exp(-dt * 4.6 / std::max(t, 0.001))) * ((contactGoal > 0.5 ? 1.01 : -0.01) - c);
    c = clampd(c, 0., 1.);
  }
  const double c0 = k.contact;
  k.contact = c;

  // --- speed of this tape: wow of its own roller, scrape -------------------------------
  k.rollerPh += dt * (4.6 + 0.8 * a.roller) * k.v;
  k.rollerPh -= std::floor(k.rollerPh);
  const double own = flut * flut * (0.0016 * a.roller * std::sin(6.283185307 * k.rollerPh) + 0.0011 * k.scrape.tick(k.rng, 60., dt));
  const double cents = (wear01 * 14. * a.tune) / 1200.;
  const double interval = tuningTable[size_t(k.note)] - double(kFirstKey + k.tape);
  const double ratio = kTapeRate / hostSr * std::exp2(interval / 12. + cents) * k.v * (1. + own);
  const double inc0 = ratePrev * (fresh ? k.pitchFactor : factor0) * ratio, inc1 = rateNow * k.pitchFactor * ratio, dInc = (inc1 - inc0) / double(n);

  // --- contact: spacing loss exp(-2 pi d f / v), level ------------------------------------
  // pad fully down: 1 um (with the gap), more on badly set keys, up to 25 um
  // when the key is barely pressed (H-2)
  const double lift = 1. - clampd(mods.pad * (1. - 0.6 * soft), 0., 1.);
  const double micron = 1. + 4. * wear01 * a.spacing + 24. * lift * lift + 10. * (1. - c) * (1. - c);
  const double tau = micron * 1e-6 / (0.1905 * std::max(rateNow * k.pitchFactor * k.v, 0.05));
  // two equal one-poles with the same -3 dB point as the exponential
  const double coef = 1. - std::exp(-0.539 / (tau * hostSr));
  const double va = p[velAmp] / 100.;
  const double target = std::pow(10., wear01 * 4. * a.gain / 20.) * (1. - va + va * k.velocity) * (1. - 0.94 * lift) * mods.vca;
  const double l0 = k.level <= 0. && c0 <= 0. ? target : k.level;
  const double l1 = l0 + (1. - std::exp(-dt / 0.008)) * (target - l0);
  k.level = l1;
  const double g0 = l0 * c0 * c0 * (3. - 2. * c0), g1 = l1 * c * c * (3. - 2. * c);
  const double dG = (g1 - g0) / double(n);

  // --- head gains: the track(s) under the head ------------------------------------------------
  const int16_t* src[3] = {nullptr, nullptr, nullptr};
  int len = 0;
  for (size_t t = 0; t < 3; ++t)
    if (tapes[t] != nullptr && (trackGain[t] > 1e-6 || trackPrev[t] > 1e-6))
    {
      src[t] = tapes[t]->key(k.tape);
      len = std::max(len, tapes[t]->length[size_t(k.tape)]);
    }
  const bool loop = pi(tapeEnd) == 1, reverse = pi(direction) == 1;
  const double first = clampd(p[start] / 100., 0., 0.98) * double(kTapeLength);
  // loop: from 2 s (or the start point) to the end of the recording, 0.8 s cross-fade
  const double fadeLen = std::min(25600., 0.3 * double(len));
  const double loopIn = std::min(std::max(first, 0.25 * double(len)), 0.5 * double(len));
  const double loopOut = double(len) - 9000.; // before the player stops
  const bool looping = loop && loopOut - fadeLen > loopIn + fadeLen;

  // noise of the moving tape: hiss in the gap, asperities (level modulation)
  const double nz = p[noise] / 50., hiss = 0.0024 * nz * nz;
  const double asper = 1. + 0.018 * (0.3 + wear01) * k.asperity.tick(k.rng, 90., dt);

  const double panPos = clampd((double(k.tape) - 17.) / 17., -1., 1.) * p[spread] / 100.;
  const double angle = (panPos + 1.) * 0.25 * kPi;
  const double gL = panPos == 0. ? 1. : std::sqrt(2.) * std::cos(angle), gR = panPos == 0. ? 1. : std::sqrt(2.) * std::sin(angle);

  auto read = [&](double at, double u) {
    const double x = reverse ? double(len) - 1. - at : at;
    double y = 0.;
    for (size_t t = 0; t < 3; ++t)
      if (src[t] != nullptr) y += (trackPrev[t] + u * (trackGain[t] - trackPrev[t])) * interp.read(src[t], x);
    return y;
  };

  for (int i = 0; i < n; ++i)
  {
    const double u = double(i) / double(n);
    double x = 0.;
    if (k.pos < double(kTapeLength))
    {
      x = read(k.pos, u);
      if (looping && k.pos > loopOut - fadeLen)
      {
        const double q = std::min(1., (k.pos - (loopOut - fadeLen)) / fadeLen);
        const double back = k.pos - (loopOut - fadeLen) + loopIn;
        x = x * std::cos(0.5 * kPi * q) + read(back, u) * std::sin(0.5 * kPi * q);
        if (k.pos >= loopOut) k.pos = back;
      }
      k.pos += inc0 + dInc * double(i);
    }
    x = k.rec.process(x * (1. / kOperatingLevel) * asper, recGain) + hiss * k.rng.bi();
    k.lpA += coef * (x - k.lpA);
    k.lpB += coef * (k.lpA - k.lpB);
    const double y = k.lpB * (g0 + dG * double(i));
    bufL[i] += gL * y;
    bufR[i] += gR * y;
  }
  if (k.pos >= double(kTapeLength)) k.pos = double(kTapeLength);

  if (k.state == Key::kLifting && k.contact <= 0.)
  {
    k.state = Key::kRewinding;
    k.v = 0.;
  }
}

// ===========================================================================
// Electronics and back end of one side
// ===========================================================================

void Engine::renderElectronics(Channel& c, const double* in, double* out, int n)
{
  const int m = n * osFactor;
  if (osFactor == 1) std::copy(in, in + n, os);
  else if (osFactor == 2) c.up1.process(in, os, n);
  else
  {
    c.up1.process(in, osTmp, n);
    c.up2.process(osTmp, os, 2 * n);
  }
  // noise of the 35 heads in series and of Q1, hum picked up by the head block
  const double active = clampd(4. - idle, 0., 1.);
  const double nz = p[noise] / 50., amp = nz * nz * active;
  const double hissV = 0.28e-6 * amp * std::sqrt(double(osFactor)), humV = 0.045e-6 * amp;
  const double dHum = 50. / (hostSr * double(osFactor));
  double hs = std::sin(6.283185307 * humPh), hc = std::cos(6.283185307 * humPh);
  const double rs = std::sin(6.283185307 * dHum), rc = std::cos(6.283185307 * dHum);
  const double inv = 1. / double(m);
  const int dist = pi(distortion);
  const double undo0 = std::pow(headPrev, -0.8), undo1 = std::pow(headNow, -0.8);
  // volts to full scale (set on the bank: one note about -14 dBFS, a loud chord below 0)
  constexpr double kScale = 1.85;
  double prePk = 0., linePk = 0., distPk = 0.;
  for (int i = 0; i < m; ++i)
  {
    const double u = double(i) * inv;
    const double head = headPrev + u * (headNow - headPrev);
    const double vol = volPrev + u * (volNow - volPrev);
    const double s = hs;
    hs = s * rc + hc * rs;
    hc = hc * rc - s * rs;
    const double volts = kEmf * c.emf.process(os[i]) + hissV * c.rng.bi() + humV * (s + 1.6 * s * (1. - 2. * s * s));
    const double v1 = c.pre.process(volts * head);
    const double v2 = c.line.process(v1, vol);
    prePk = std::max(prePk, std::abs(v1));
    linePk = std::max(linePk, std::abs(v2));
    // the swell pedal comes after the line amplifier; the head gain is undone
    // here, so it changes how hard the circuits work, not the loudness
    double y = v2 * (swellPrev + u * (swellNow - swellPrev)) * kScale * (undo0 + u * (undo1 - undo0));
    distPk = std::max(distPk, std::abs(y));
    if (dist > 0) y = c.dist.process(y, double(dist));
    y *= 1.6 * (outPrev + u * (outNow - outPrev));
    // output coupling 80 uF / 5 k
    const double d = y - c.dcX + c.dcK * c.dcY;
    c.dcX = y;
    c.dcY = d;
    os[i] = outputStage(d);
  }
  humNext = humPh + double(m) * dHum;
  humNext -= std::floor(humNext); // both sides hear the same mains
  live.preampPeak.store(std::max(prePk, live.preampPeak.load(std::memory_order_relaxed) * 0.995), std::memory_order_relaxed);
  live.linePeak.store(std::max(linePk, live.linePeak.load(std::memory_order_relaxed) * 0.995), std::memory_order_relaxed);
  live.distIn.store(std::max(distPk, live.distIn.load(std::memory_order_relaxed) * 0.995), std::memory_order_relaxed);
  live.distGate.store(dist > 0 ? c.dist.gain() : 0., std::memory_order_relaxed);
  if (osFactor == 1) std::copy(os, os + n, out);
  else if (osFactor == 2) c.dn1.process(os, out, n);
  else
  {
    c.dn2.process(os, osTmp, 2 * n);
    c.dn1.process(osTmp, out, n);
  }
}

// ===========================================================================
// Audio
// ===========================================================================

// 32-bit host buffers: the engine still runs in double, converted at the end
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
  double peak = 0.;
  for (int done = 0; done < n;)
  {
    const int len = std::min(kBlock, n - done);
    const double dt = double(len) / hostSr;
    control(dt);
    std::fill(bufL, bufL + len, 0.);
    std::fill(bufR, bufR + len, 0.);
    int sounding = 0;
    for (auto& k : keys)
      if (k.state != Key::kIdle)
      {
        renderKey(k, len);
        if (k.sounding()) ++sounding;
      }
    if (sounding > 0) idle = 0.;
    else idle += dt;
    live.voices.store(sounding, std::memory_order_relaxed);
    double *L = outL + done, *R = outR + done;

    if (idle > 5.) // the machine has settled: nothing to compute
    {
      std::fill(L, L + len, 0.);
      std::fill(R, R + len, 0.);
      if (idle < 1e8)
      {
        applyOversampling(osIndex);
        idle = 1e9;
      }
    }
    else
    {
      if (frameGain < 1.)
        for (int i = 0; i < len; ++i)
        {
          bufL[i] *= frameGain;
          bufR[i] *= frameGain;
        }
      if (p[spread] > 0. && twin)
      {
        const Rng r = ch[1].rng;
        ch[1] = ch[0]; // the second set of amplifiers starts in the same state
        ch[1].rng = r;
        twin = false;
      }
      renderElectronics(ch[0], bufL, L, len);
      if (twin) std::copy(L, L + len, R);
      else renderElectronics(ch[1], bufR, R, len);
      humPh = humNext;
    }

    for (int i = 0; i < len; ++i)
    {
      L[i] = clampd(L[i], -1., 1.);
      R[i] = clampd(R[i], -1., 1.);
      peak = std::max(peak, std::max(std::abs(L[i]), std::abs(R[i])));
      if (++scopeDecim >= 2)
      {
        scopeDecim = 0;
        const int sp = live.scopePos.load(std::memory_order_relaxed);
        live.scope[size_t(sp & (LiveState::kScopeSize - 1))].store(0.5 * (L[i] + R[i]), std::memory_order_relaxed);
        live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
      }
    }
    done += len;
  }

  // the 35 tapes, for the display (extra keys show on the end tapes)
  std::array<float, kKeys> pos{}, con{};
  for (const auto& k : keys)
    if (k.state != Key::kIdle)
    {
      auto& q = pos[size_t(k.tape)];
      q = std::max(q, float(k.pos / double(kTapeLength)));
      con[size_t(k.tape)] = std::max(con[size_t(k.tape)], k.sounding() ? float(k.contact) : 0.f);
    }
  for (size_t t = 0; t < size_t(kKeys); ++t)
  {
    live.keyPos[t].store(pos[t], std::memory_order_relaxed);
    live.keyContact[t].store(con[t], std::memory_order_relaxed);
  }
  const int nn = live.note.load(std::memory_order_relaxed);
  if (nn >= 0)
    live.pitchHz.store(440. * std::exp2((tuningTable[size_t(nn)] - 69.) / 12.) * rateNow * keys[size_t(nn)].pitchFactor, std::memory_order_relaxed);
  live.peak.store(std::max(peak, live.peak.load(std::memory_order_relaxed) * 0.97), std::memory_order_relaxed);
}

} // namespace mlt
