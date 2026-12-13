#include "Voice.h"

#include <algorithm>

namespace evo
{

static float glideTime(float amount) { return evoTime(amount * 0.85f); }

void Voice::prepare(float sampleRate, uint32_t seed, float maxRate)
{
  tfb[0].allocate(std::max(maxRate, sampleRate));
  tfb[1].allocate(std::max(maxRate, sampleRate));
  rng = seed | 1u;
  // analog component tolerances: each voice's filters sit slightly apart
  uint32_t t = seed * 2654435761u + 12345u;
  auto rnd = [&t] {
    t = t * 1664525u + 1013904223u;
    return float(int32_t(t)) * 4.6566129e-10f;
  };
  tolCut = 1.f + 0.006f * rnd();
  tolRes = 0.f;
  tol.cut = rnd();
  tol.res = rnd();
  for (int i = 0; i < 2; ++i)
  {
    tol.tune[i] = rnd();
    tol.curve[i] = rnd();
    tol.vcaBias[i] = rnd();
  }
  for (float& e : tol.env) e = rnd();
  tol.vcaGain = rnd();
  tol.mixBias = rnd();
  for (int c = 0; c < 2; ++c)
  {
    for (int i = 0; i < 5; ++i) tol.stageBias[i][c] = double(rnd());
    for (int i = 0; i < 4; ++i) tol.stageG[i][c] = double(rnd());
  }
  for (int i = 0; i < 2; ++i)
  {
    conv[i].tolOffset = tol.convOffset[i] = rnd();
    conv[i].tolGain = tol.convGain[i] = rnd();
    conv[i].tolCmp = tol.convCmp[i] = rnd();
    conv[i].tolLevel = tol.convLevel[i] = rnd();
  }
  conv[0].seed = seed * 2246822519u + 3266489917u;
  conv[1].seed = seed * 3266489917u + 668265263u;
  appliedAnalog = -1.f;
  jitter[0].seed = seed * 747796405u + 2891336453u;
  jitter[1].seed = seed * 2891336453u + 747796405u;
  lpf.nseed = seed * 1103515245u + 12345u;
  noise.setSeed(seed * 2654435761u + 1u);
  cvVca[0].seed = seed ^ 0x3779B97Fu;
  cvVca[1].seed = seed ^ 0x9E3779B1u;
  cvCut[0].seed = seed ^ 0x85EBCA6Bu;
  cvCut[1].seed = seed ^ 0xC2B2AE35u;
  for (int i = 0; i < 4; ++i) lfo[i].seed = seed * 31u + 77u * uint32_t(i) + 1u;
  osc3.seed = seed ^ 0xBEEFu;
  osc4.seed = seed ^ 0xF00Du;
  setRate(sampleRate, 2);
}

void Voice::setRate(float sampleRate, int ovs)
{
  sr = sampleRate;
  filterOvs = std::clamp(ovs, 1, 2);
  envF.sr = envA.sr = env3g.sr = sr;
  tfb[0].setRate(sr);
  tfb[1].setRate(sr);
  osc1.init();
  osc2.init();
  dspClock = sr > 60000.f;
  macro3.prepare(dspClock ? kDspRate : sr);
  macro4.prepare(dspClock ? kDspRate : sr);
  dac.reset();
  reset();
}

bool Voice::sourceUsed(const GlobalCtx& g, int s) const
{
  static const int srcs[4] = {m1Src, m2Src, m3Src, m4Src};
  for (int id : srcs)
    if (pi(g, id) == s) return true;
  return false;
}

void Voice::reset()
{
  envF.reset();
  envA.reset();
  env3g.reset();
  lpf.reset();
  for (auto& v : vco) v.reset();
  for (auto& c : conv) c.reset();
  for (auto& h : hpf) h.reset();
  fbSample[0] = fbSample[1] = 0.f;
  mixCap[0] = mixCap[1] = 0.f;
  keyHeld = false;
  seqOwned = false;
  hasPlayed = false;
}

// ---------------------------------------------------------------------------
// Keys and glide

void Voice::legato(const GlobalCtx& g, int newNote, bool glide)
{
  note = newNote;
  const int mode = pi(g, glideMode);
  static const int glides[4] = {o1Glide, o2Glide, o3Glide, o4Glide};
  for (int i = 0; i < 4; ++i)
  {
    const float amt = g.p[glides[i]];
    const float target = g.tuning[std::clamp(newNote, 0, 127)];
    if (!glide || !hasPlayed || amt <= 0.f)
    {
      pitchCur[i] = target;
      glideRate[i] = 0.f;
    }
    else if (mode == 1 || mode == 3) // fixed time: whole glide takes the same time
      glideRate[i] = std::abs(target - pitchCur[i]) / glideTime(amt);
  }
  hasPlayed = true;
}

void Voice::startEnvs(const GlobalCtx& g)
{
  envF.gateOn(0.f);
  envA.gateOn(0.f);
  const float d = g.p[e3Delay];
  env3g.gateOn(d > 0.f ? evoTime(d) : 0.f);
  static const int syncIds[4] = {l1Sync, l2Sync, l3Sync, l4Sync};
  for (int i = 0; i < 4; ++i)
    if (pi(g, syncIds[i])) lfo[i].restart();
  // strike the Plaits engines (drums, string, modal, 6-op FM, speech...)
  macro3.trigger();
  macro4.trigger();
}

void Voice::noteOn(const GlobalCtx& g, int newNote, float vel, int ch, bool triggerEnvs, bool glide)
{
  const bool wasFree = isFree();
  channel = ch;
  velocity = vel;
  keyHeld = true;
  polyPressure = 0.f;
  legato(g, newNote, glide);
  if (wasFree)
  {
    // free-running LFOs: join the engine's reference phase so voices agree
    static const int syncIds[4] = {l1Sync, l2Sync, l3Sync, l4Sync};
    for (int i = 0; i < 4; ++i)
      if (!pi(g, syncIds[i])) lfo[i].phase = g.lfoRefPhase[i];
  }
  if (triggerEnvs) startEnvs(g);
}

void Voice::keyOff(bool releaseEnvs)
{
  keyHeld = false;
  if (releaseEnvs)
  {
    envF.gateOff();
    envA.gateOff();
    env3g.gateOff();
  }
}

void Voice::trigger(const GlobalCtx& g) { startEnvs(g); }

void Voice::untrigger()
{
  envF.gateOff();
  envA.gateOff();
  env3g.gateOff();
}

void Voice::updateGlide(const GlobalCtx& g, float dt)
{
  const int mode = pi(g, glideMode);
  static const int glides[4] = {o1Glide, o2Glide, o3Glide, o4Glide};
  // tuned pitch, read every block so a retuning (MTS-ESP...) follows live
  const float target = g.tuning[std::clamp(note, 0, 127)];
  for (int i = 0; i < 4; ++i)
  {
    const float amt = g.p[glides[i]];
    const float diff = target - pitchCur[i];
    if (amt <= 0.f || diff == 0.f)
    {
      pitchCur[i] = target;
      continue;
    }
    const float t = glideTime(amt);
    if (mode == 4)
    {
      // Evolver-like RC glide
      pitchCur[i] += diff * (1.f - std::exp(-dt * 3.f / t));
      if (std::abs(target - pitchCur[i]) < 0.001f) pitchCur[i] = target;
      continue;
    }
    // linear in pitch: fixed rate = one octave per t, fixed time = t total
    float rate = (mode == 1 || mode == 3) ? glideRate[i] : 12.f / t;
    if (rate <= 0.f) rate = 12.f / t;
    const float step = rate * dt;
    pitchCur[i] = std::abs(diff) <= step ? target : pitchCur[i] + (diff > 0.f ? step : -step);
  }
}

// ---------------------------------------------------------------------------
// Modulation (control rate)

void Voice::computeModulation(const GlobalCtx& g, int n)
{
  const float* p = g.p;
  const float dt = float(n) / sr;
  const bool lin = pi(g, envShape) != 0;
  // analog character: each voice's envelope RCs differ by a few percent.
  // Times are exponential in Evolver units: 0.4 unit ~ 4 %.
  const float an = p[analog] / 50.f;
  const float eT[3] = {0.4f * an * tol.env[0], 0.4f * an * tol.env[1], 0.4f * an * tol.env[2]};
  auto velScale = [&](int id) {
    const float a = p[id] / 100.f;
    return 1.f - a + a * velocity;
  };

  static const int lf[4][5] = {{l1Freq, l1Shape, l1Amt, l1Sync, l1Dest},
                               {l2Freq, l2Shape, l2Amt, l2Sync, l2Dest},
                               {l3Freq, l3Shape, l3Amt, l3Sync, l3Dest},
                               {l4Freq, l4Shape, l4Amt, l4Sync, l4Dest}};
  static const int lfoShapeIds[4][2] = {{l1Morph, l1Sym}, {l2Morph, l2Sym}, {l3Morph, l3Sym}, {l4Morph, l4Sym}};
  for (int i = 0; i < 4; ++i)
  {
    const int fv = pi(g, lf[i][0]);
    float hz;
    if (fv > 150)
      hz = 1.f / (syncSteps(fv - 151) * g.stepSeconds / std::max(g.clockMul, 0.05f));
    else
      hz = lfoHz(float(fv) + off[size_t(dL1f + i)] + off[dLAllf]);
    const float amt = clampf(p[lf[i][2]] + off[size_t(dL1a + i)] + off[dLAlla], 0.f, 100.f) / 100.f;
    const float morph = clampf(p[lfoShapeIds[i][0]] + off[size_t(dL1Morph + i)] + off[dLAllMorph], 0.f, 100.f);
    const float sym = clampf(p[lfoShapeIds[i][1]] + off[size_t(dL1Sym + i)] + off[dLAllSym], 0.f, 100.f);
    lfoOut[i] = lfo[i].process(hz, pi(g, lf[i][1]), dt, morph / 100.f, sym / 100.f) * amt;
  }

  filtEnv = envF.process(dt, p[lpfAttack] + off[dE1a] + off[dEAlla] + eT[0],
                         p[lpfDecay] + off[dE1d] + off[dEAlld] + eT[0], p[lpfSustain] / 100.f,
                         p[lpfRelease] + off[dE1r] + off[dEAllr] + eT[0], lin);
  ampEnv = envA.process(dt, p[vcaAttack] + off[dE2a] + off[dEAlla] + eT[1],
                        p[vcaDecay] + off[dE2d] + off[dEAlld] + eT[1], p[vcaSustain] / 100.f,
                        p[vcaRelease] + off[dE2r] + off[dEAllr] + eT[1], lin);
  env3 = env3g.process(dt, p[e3Attack] + off[dE3a] + off[dEAlla] + eT[2],
                       p[e3Decay] + off[dE3d] + off[dEAlld] + eT[2], p[e3Sustain] / 100.f,
                       p[e3Release] + off[dE3r] + off[dEAllr] + eT[2], lin);

  const int ch = std::clamp(channel, 0, 15);
  rng = rng * 1664525u + 1013904223u;
  src.fill(0.f);
  for (int s = 0; s < 4; ++s) src[size_t(sSeq1 + s)] = g.seqValue[s];
  for (int i = 0; i < 4; ++i) src[size_t(sLfo1 + i)] = lfoOut[i];
  src[sFiltEnv] = filtEnv * velScale(lpfVel);
  src[sAmpEnv] = ampEnv * velScale(vcaVel);
  src[sEnv3] = env3 * velScale(e3Vel);
  src[sPitchBend] = g.mpe ? clampf(g.bendNorm + g.chBendSemis[ch] / std::max(p[mpeBendRange], 1.f), -1.f, 1.f)
                          : g.bendNorm;
  // MPE: the global wheel (master channel) and the note's own CC1, the larger
  const float wheel = g.mpe && g.chModWheel ? std::max(g.modWheel, g.chModWheel[ch]) : g.modWheel;
  src[sModWheel] = wheel;
  // MPE: the note's own pressure, or the aftertouch of a regular keyboard
  // (master channel / polyphonic), the larger
  src[sPressure] = std::max(g.mpe ? std::max(g.chPressure[ch], g.pressure) : g.pressure, polyPressure);
  src[sBreath] = g.breath;
  src[sFoot] = g.foot;
  src[sVelocity] = velocity;
  src[sNoteNum] = float(note) / 127.f;
  src[sExpression] = g.expression;
  src[sNoise] = float(int32_t(rng)) * 4.6566e-10f;
  src[sOsc3] = last3;
  src[sOsc4] = last4;
  src[sTimbre] = g.mpe ? g.chTimbre[ch] : g.timbre;

  off.fill(0.f);
  auto add = [&](int dest, float v) {
    if (dest > 0 && dest < kNumDests) off[size_t(dest)] += v * destScale(dest);
  };
  for (int i = 0; i < 4; ++i) add(pi(g, lf[i][4]), lfoOut[i]);
  add(pi(g, e3Dest), src[sEnv3] * p[e3Amt] / 99.f);
  add(pi(g, velDest), velocity * p[velAmt] / 99.f);
  add(pi(g, mwDest), wheel * p[mwAmt] / 99.f);
  add(pi(g, prDest), src[sPressure] * p[prAmt] / 99.f);
  add(pi(g, brDest), g.breath * p[brAmt] / 99.f);
  add(pi(g, ftDest), g.foot * p[ftAmt] / 99.f);
  add(pi(g, slDest), src[sTimbre] * p[slAmt] / 99.f);
  static const int sd[4] = {s1Dest, s2Dest, s3Dest, s4Dest};
  if (g.seqRunning)
    for (int s = 0; s < 4; ++s) add(pi(g, sd[s]), g.seqValue[s]);

  // The 4 mod slots, last, because their amounts are destinations too.
  // Slot i sees what the fixed routings and slots 1..i-1 put on its amount;
  // a later slot modulating an earlier one acts one control block later.
  static const int ms[4][3] = {{m1Src, m1Amt, m1Dest}, {m2Src, m2Amt, m2Dest},
                               {m3Src, m3Amt, m3Dest}, {m4Src, m4Amt, m4Dest}};
  float lateNext[4]{};
  arCount = 0;
  for (int i = 0; i < 4; ++i)
  {
    const int s = std::clamp(pi(g, ms[i][0]), 0, kNumSources - 1);
    if (s == sNone) continue;
    const float amt = clampf(p[ms[i][1]] + off[size_t(dM1Amt + i)] + slotLate[i], -99.f, 99.f) / 99.f;
    const int dest = pi(g, ms[i][2]);
    if (isAudioSource(s) && isAudioRateDest(dest))
    {
      arSlot[arCount++] = {s, dest, amt * destScale(dest)};
      continue;
    }
    const float v = src[size_t(s)] * amt;
    if (dest >= dM1Amt && dest <= dM4Amt && dest - dM1Amt <= i) lateNext[dest - dM1Amt] += v * destScale(dest);
    else add(dest, v);
  }
  for (int i = 0; i < 4; ++i)
  {
    slotLate[i] = lateNext[i];
    off[size_t(dM1Amt + i)] += lateNext[i]; // visible on the UI
  }
}

bool Voice::isAudioSource(int s) { return s == sNoise || s == sOsc3 || s == sOsc4; }

bool Voice::isAudioRateDest(int d)
{
  switch (d)
  {
    case dFilter: case dF1Freq: case dF2Freq: case dFbFreq: case dFbAmt:
    case dDt1: case dDt2: case dDt3: case dDtAll: return true;
    default: return false;
  }
}

// ---------------------------------------------------------------------------
// Audio

void Voice::render(const GlobalCtx& g, float* outL, float* outR, int n)
{
  const float* p = g.p;
  computeModulation(g, n);
  const float dt = float(n) / sr;
  updateGlide(g, dt);

  // --- pitch ------------------------------------------------------------------
  const float slopAmt = p[oscSlop] * 0.05f;
  for (int i = 0; i < 4; ++i)
  {
    rng = rng * 1664525u + 1013904223u;
    if ((rng >> 24) < 2) slopTarget[i] = float(int32_t(rng)) * 4.6566e-10f;
    slop[i] += (slopTarget[i] - slop[i]) * (1.f - std::exp(-dt / 0.4f));
  }
  static const int freqs[4] = {o1Freq, o2Freq, o3Freq, o4Freq};
  static const int fines[4] = {o1Fine, o2Fine, o3Fine, o4Fine};
  const float bendSemis = g.bendSemis + (g.mpe ? g.chBendSemis[std::clamp(channel, 0, 15)] : 0.f);
  float f[4], semis[4];
  for (int i = 0; i < 4; ++i)
  {
    semis[i] = p[freqs[i]] - 48.f + pitchCur[i] + p[fines[i]] / 100.f + bendSemis + off[dOAllFreq]
               + off[size_t(dO1Freq + i)] + slop[i] * slopAmt;
  }
  // analog character (an: 0 = ideal, 1 = nominal, 2 = worn)
  const float an = p[analog] / 50.f;
  // Evolver waves: the CEM3397 converters are clocked by the DSP's timers
  // (crystal exact pitch, no drift). The MI waves are modelled as VCOs.
  const bool evoWave[2] = {pi(g, o1Wave) == AnalogOsc::kEvolver, pi(g, o2Wave) == AnalogOsc::kEvolver};
  if (an > 0.f)
  {
    // VCOs: each voice tuned a few cents apart (+-2.5 cents at nominal) and
    // the continuous jitter of the cores
    for (int i = 0; i < 2; ++i)
      if (!evoWave[i]) semis[i] += an * (0.025f * tol.tune[i] + jitter[i].process(dt));
    // two VCOs on the same board pull each other when they are close
    // (supply / ground coupling): beats slow down near unison, not with sync
    if (!evoWave[0] && !evoWave[1] && !pi(g, sync21) && p[o1Level] > 0.f && p[o2Level] > 0.f)
    {
      const float d = semis[1] - semis[0];
      const float u = d / 0.06f;
      const float pull = 0.5f * std::min(0.2f * an, 0.4f) * std::exp(-u * u) * d;
      semis[0] += pull;
      semis[1] -= pull;
    }
  }
  for (int i = 0; i < 4; ++i) f[i] = midiToHz(semis[i]) / sr;

  // --- oscillators ------------------------------------------------------------
  const float pw1 = (off[dO1PW] + off[dOAllPW]) / 99.f;
  const float pw2 = (off[dO2PW] + off[dOAllPW]) / 99.f;
  const float syncF = pi(g, sync21) ? f[1] : 0.f;
  if (evoWave[1]) conv[1].render(f[1], 0.f, p[o2Shape], pw2, sr, an, n);
  else osc2.render(pi(g, o2Wave), f[1], 0.f, p[o2Shape], pw2, n);
  if (evoWave[0]) conv[0].render(f[0], syncF, p[o1Shape], pw1, sr, an, n);
  else osc1.render(pi(g, o1Wave), f[0], syncF, p[o1Shape], pw1, n);
  const float* const oscBuf[2] = {evoWave[0] ? conv[0].buffer : osc1.buffer, evoWave[1] ? conv[1].buffer : osc2.buffer};
  if (an > 0.f)
  {
    const float slew = 1.f - std::exp(-kTwoPi * std::min(26000.f, 0.45f * sr) / sr);
    const float dcR = std::exp(-kTwoPi * 8.f / sr);
    if (!evoWave[0]) vco[0].process(osc1.buffer, n, an * (0.02f + 0.012f * tol.curve[0]), slew, dcR);
    if (!evoWave[1]) vco[1].process(osc2.buffer, n, an * (0.02f + 0.012f * tol.curve[1]), slew, dcR);
  }

  auto lvl = [&](int id, int d1, int d2) {
    return clampf(p[id] + off[size_t(d1)] + (d2 ? off[size_t(d2)] : 0.f), 0.f, 100.f) / 100.f;
  };
  const float mixGain = 0.6f;
  const float l1 = lvl(o1Level, dO1Lvl, dOAllLvl) * mixGain;
  const float l2 = lvl(o2Level, dO2Lvl, dOAllLvl) * mixGain;
  const float l3 = lvl(o3Level, dO3Lvl, dOAllLvl) * mixGain;
  const float l4 = lvl(o4Level, dO4Lvl, dOAllLvl) * mixGain;
  const float nl = lvl(noiseVol, dNoiseLvl, 0) * mixGain;
  // each oscillator is panned (equal power) between the left and right analog
  // filters instead of being hardwired like on the Evolver (1+3 left, 2+4 right)
  static const int pans[4] = {o1Pan, o2Pan, o3Pan, o4Pan};
  float panL[4], panR[4];
  for (int i = 0; i < 4; ++i)
  {
    const float pos = clampf((p[pans[i]] + off[size_t(dO1Pan + i)]) / 50.f, -1.f, 1.f);
    const float a = (pos + 1.f) * kPi * 0.25f;
    panL[i] = std::cos(a);
    panR[i] = std::sin(a);
  }
  const float g1L = l1 * panL[0], g1R = l1 * panR[0], g2L = l2 * panL[1], g2R = l2 * panR[1];
  const float g3L = l3 * panL[2], g3R = l3 * panR[2], g4L = l4 * panL[3], g4R = l4 * panR[3];
  // FM index in cycles of phase modulation: cubic law, up to 24 cycles
  // (~150 rad): fine at low settings, noise at the top like on the Evolver
  auto fmIndex = [](float a) { return 24.f * a * a * a; };
  const float fm3 = fmIndex(lvl(fm43, dFM43, 0));
  const float fm4 = fmIndex(lvl(fm34, dFM34, 0));
  const float rm3 = lvl(rm43, dRM43, 0);
  const float rm4 = lvl(rm34, dRM34, 0);

  auto waveFor = [&](int shapeId, int seqId) {
    const int s = pi(g, seqId);
    if (s > 0 && g.seqRunning) return std::clamp(1 + int(g.seqValue[s - 1] * 100.f + 0.5f), 1, 128);
    return std::clamp(pi(g, shapeId), 1, 128);
  };
  const int w3 = waveFor(o3Shape, o3ShapeSeq);
  const int w4 = waveFor(o4Shape, o4ShapeSeq);

  // --- digital oscillators (DSP) ------------------------------------------------
  // Osc 3/4: Evolver waves or a Plaits engine. Computed for the block before
  // the analog part (they don't depend on it), at 48 kHz like the Evolver's
  // DSP when the engine is oversampled. Only when heard, used by the other
  // oscillator (FM / ring) or used as a modulation source.
  const int model3 = std::clamp(pi(g, o3Model), 0, kNumMacroModels);
  const int model4 = std::clamp(pi(g, o4Model), 0, kNumMacroModels);
  const bool need3 = l3 > 0.f || rm4 > 0.f || (fm4 > 0.f && model4 == 0) || sourceUsed(g, sOsc3);
  const bool need4 = l4 > 0.f || rm3 > 0.f || (fm3 > 0.f && model3 == 0) || sourceUsed(g, sOsc4);
  if (model3 > 0 && need3)
    macro3.setParams(model3, semis[2], (p[o3Harm] + off[dO3Harm]) / 100.f, (p[o3Timbre] + off[dO3Timbre]) / 100.f,
                     (p[o3Morph] + off[dO3Morph]) / 100.f, keyHeld, pi(g, o3Trig) != 0, pi(g, o3Out) != 0);
  if (model4 > 0 && need4)
    macro4.setParams(model4, semis[3], (p[o4Harm] + off[dO4Harm]) / 100.f, (p[o4Timbre] + off[dO4Timbre]) / 100.f,
                     (p[o4Morph] + off[dO4Morph]) / 100.f, keyHeld, pi(g, o4Trig) != 0, pi(g, o4Out) != 0);
  const float genRate = dspClock ? kDspRate : sr;
  const float f3n = midiToHz(semis[2]) / genRate, f4n = midiToHz(semis[3]) / genRate;
  // The white noise is made at the same 48 kHz rate: its level and colour
  // in the audio band don't depend on the oversampling (generated at the
  // engine rate, it spread over the whole oversampled band and got quieter
  // and duller with each factor).
  auto dsp = [&](float* v) {
    const float r3 = need3 ? (model3 > 0 ? macro3.tick() : osc3.tick(f3n, w3, fm3 * last4)) : 0.f;
    const float r4 = need4 ? (model4 > 0 ? macro4.tick() : osc4.tick(f4n, w4, fm4 * last3)) : 0.f;
    last3 = r3;
    last4 = r4;
    // Evolver ring mod: the ring modulator output is ADDED to the oscillator
    // (at full amount you hear the oscillator + the ring product)
    v[0] = r3 + rm3 * r3 * r4;
    v[1] = r4 + rm4 * r4 * r3;
    v[2] = noise.nextFrame();
  };
  if (!need3 && !need4) last3 = last4 = 0.f;
  if (dspClock)
  {
    float* const outs[3] = {dig[0], dig[1], dig[2]};
    dac.process(kDspRate / sr, outs, n, dsp);
  }
  else
    for (int i = 0; i < n; ++i)
    {
      float v[3];
      dsp(v);
      dig[0][i] = v[0];
      dig[1][i] = v[1];
      dig[2][i] = v[2];
    }

  // --- lowpass CV ---------------------------------------------------------------
  const float kUnitsPerSemi = 14.25f / 12.f;
  const float envAmt = clampf(p[lpfEnvAmt] + off[dE1Amt] + off[dEAllAmt], -99.f, 99.f) / 99.f;
  const float key = (pitchCur[0] - 60.f) * p[lpfKeyAmt] / 72.f * kUnitsPerSemi;
  const float base = p[lpfFreq] + off[dFilter] + envAmt * src[sFiltEnv] * 164.f + key;
  const float split = clampf(p[lpfSplit] + off[dSplit], 0.f, 100.f) * 0.24f;
  const float cutStep0 = base + split + off[dF1Freq];
  const float cutStep1 = base - split + off[dF2Freq];
  const float resTol = tolRes + 0.02f * an * tol.res;
  const float resL = clampf((p[lpfRes] + off[dRes] + off[dF1Res]) / 100.f + resTol, 0.f, 1.f);
  const float resR = clampf((p[lpfRes] + off[dRes] + off[dF2Res]) / 100.f + resTol, 0.f, 1.f) * 0.985f;
  if (an != appliedAnalog)
  {
    // mismatched stages: offsets of a few tens of mV relative to the tanh
    // scale (a small common part keeps the curve asymmetric on every voice),
    // integrator cutoffs +-1.2 %, thermal noise
    appliedAnalog = an;
    double b[5][2], gs[4][2];
    for (int c = 0; c < 2; ++c)
    {
      for (int i = 0; i < 5; ++i) b[i][c] = double(an) * (0.02 + 0.035 * tol.stageBias[i][c]);
      for (int i = 0; i < 4; ++i) gs[i][c] = 1.0 + 0.012 * double(an) * tol.stageG[i][c];
    }
    lpf.setCharacter(b, gs, 2e-5 * double(an));
  }
  const bool fourPole = pi(g, lpf4Pole) != 0;
  const float kL = EvoLowpass::loopGain(resL, fourPole), kR = EvoLowpass::loopGain(resR, fourPole);
  // Audio mod: the CEM3397's modulation VCA lets the converter's output
  // scale the filter's reference current, a LINEAR FM of the cutoff: at
  // full depth the cutoff swings from ~0 to twice its value, the average
  // cutoff does not move. Osc 1 modulates the left filter and osc 2 the
  // right one, after their level controls (an oscillator at level 0 does
  // not modulate); full depth is reached from level 50.
  const float audioMod = p[lpfAudioMod] / 100.f;
  const float am1 = audioMod * std::min(2.f * lvl(o1Level, dO1Lvl, dOAllLvl), 1.f);
  const float am2 = audioMod * std::min(2.f * lvl(o2Level, dO2Lvl, dOAllLvl), 1.f);
  const float cutTol = 8.f * tolCut * (1.f + 0.02f * an * tol.cut);

  // --- VCA CV ---------------------------------------------------------------------
  const float vcaEnv = clampf(p[vcaEnvAmt] + off[dE2Amt] + off[dEAllAmt], 0.f, 100.f) / 100.f;
  const float vcaStep = clampf(p[vcaLevel] / 100.f + vcaEnv * src[sAmpEnv] + off[dVca] / 100.f, 0.f, 1.f);

  const float drive = p[mixDrive] / 100.f;
  const bool mixerOn = an > 0.f || drive > 0.f;
  if (mixerOn) mixer.set(drive, an, tol.mixBias);
  // Coupling capacitor between the mixer op-amp and the filter input
  // (hypothesis: 1 uF into the ~47 k input network, 3.4 Hz). The mixer is
  // slightly asymmetric (MixerStage::b), so a loud or driven mix carries a
  // DC part that rises with the level; the capacitor charges to it and the
  // filter's transconductors then work around a shifted operating point,
  // which comes back with the 47 ms of the RC once the mix gets quieter:
  // level-dependent bias memory from the circuit, not an added effect. The
  // final DC blocker removed that DC anyway, so only what the filter's
  // non-linearity does with it changes. Analog 0: no capacitor (ideal path).
  const bool capOn = an > 0.f;
  const float capW = 1.f - std::exp(-kTwoPi * 3.39f / sr);
  if (!capOn) mixCap[0] = mixCap[1] = 0.f;
  vca[0].set(an, tol.vcaBias[0]);
  vca[1].set(an, tol.vcaBias[1]);
  const float vcaGain = 1.f + 0.03f * an * tol.vcaGain;

  const float vintage = p[cvNoise] / 100.f;
  const float cvLp = 1.f - std::exp(-kTwoPi * 1000.f / sr);
  const float cvSlow = 1.f - std::exp(-kTwoPi * 12.f / sr);
  const float vcaQuant = 1.f / 4096.f;
  const float vcaNoise = vintage * 0.0012f;
  const float cutNoise = vintage * 0.12f;
  const float bleed = vintage * 0.006f;

  // --- feedback & per-voice back end --------------------------------------------
  // key tracking: the loop follows the note and its per-note bend (C4 fixed)
  const float fbSemis = p[fbFreq] + off[dFbFreq] + (pitchCur[0] + bendSemis - 60.f) * p[fbKey] / 100.f;
  const float fbLvl = p[fbLevel] + off[dFbAmt];
  float fbHz = midiToHz(24.f + clampf(fbSemis, 0.f, 84.f));
  float fbGain = clampf(fbLvl, 0.f, 100.f) / 100.f * 1.12f;

  // audio-rate slots, sorted by what they drive
  bool arCut = false, arFb = false, arDly = false;
  for (int k = 0; k < arCount; ++k)
  {
    const int d = arSlot[k].dest;
    arCut |= d == dFilter || d == dF1Freq || d == dF2Freq;
    arFb |= d == dFbFreq || d == dFbAmt;
    arDly |= d >= dDt1 && d <= dDtAll;
  }
  arDtN = arDly ? n : 0;
  // The loop goes through the lowpass, whose phase lag at the loop frequency
  // (2 or 4 one-pole stages) would flatten it by up to several semitones at
  // low cutoffs: that lag is taken off the delay line, so Freq / key tracking
  // stay in tune whatever the filter does (block rate, base cutoff).
  auto loopLag = [&](float cutStep, float hz) {
    const float fc = std::max(cutTol * std::exp2(cutStep / 14.25f), 5.f);
    const float ph = (fourPole ? 4.f : 2.f) * std::atan(hz / fc);
    return ph / (kTwoPi * hz) * sr;
  };
  const float fbLag[2] = {loopLag(cutStep0, fbHz), loopLag(cutStep1, fbHz)};
  const bool grungeOn = pi(g, grunge) != 0;

  const float hpv = clampf(p[hpfFreq] + off[dHpf], 0.f, 99.f);
  Highpass4::Svf::Coeffs hca{}, hcb{};
  const bool hpOn = hpv > 0.5f;
  if (hpOn) Highpass4::coeffs(15.f * std::exp2(hpv / 10.4f) / sr, hca, hcb);
  const float distAmt = clampf(p[distortion] + (p[distortion] > 1.5f ? off[dDist] : 0.f), 0.f, 99.f);
  const float dfb2 = clampf(p[dFb2] + off[dDFb2], 0.f, 100.f) / 100.f;

  static const float widths[7] = {1.f, 0.66f, 0.33f, -1.f, -0.66f, -0.33f, 0.f};
  const float w = widths[std::clamp(pi(g, outPan), 0, 6)];
  const float angL = (clampf(-w + off[dPan], -1.f, 1.f) + 1.f) * kPi * 0.25f;
  const float angR = (clampf(w + off[dPan], -1.f, 1.f) + 1.f) * kPi * 0.25f;
  const float gLL = std::cos(angL), gLR = std::sin(angL), gRL = std::cos(angR), gRR = std::sin(angR);

  for (int i = 0; i < n; ++i)
  {
    const float a1 = oscBuf[0][i];
    const float a2 = oscBuf[1][i];

    const float d3 = dig[0][i];
    const float d4 = dig[1][i];

    const float nz = dig[2][i];
    const float hiss = nz * 3e-5f;
    const float fb2 = g.fb2 ? g.fb2[i] * dfb2 : 0.f;
    float mL = a1 * g1L + a2 * g2L + d3 * g3L + d4 * g4L + nz * nl + hiss;
    float mR = a1 * g1R + a2 * g2R + d3 * g3R + d4 * g4R + nz * nl + hiss;
    if (mixerOn)
    {
      mL = mixer.process(mL);
      mR = mixer.process(mR);
    }
    if (capOn)
    {
      mL -= mixCap[0];
      mR -= mixCap[1];
      mixCap[0] += capW * mL;
      mixCap[1] += capW * mR;
    }
    const float inL = mL + fbSample[0] + fb2;
    const float inR = mR + fbSample[1] + fb2;

    const float cL = cvCut[0].process(cutStep0, 0.f, cutNoise, cvLp);
    const float cR = cvCut[1].process(cutStep1, 0.f, cutNoise, cvLp);
    const float fmL = std::max(1.f + am1 * a1, 0.002f), fmR = std::max(1.f + am2 * a2, 0.002f);
    const float lpIn[2] = {inL, inR};
    float lpCut[2] = {cutTol * std::exp2(cL / 14.25f) * 1.002f * fmL, cutTol * std::exp2(cR / 14.25f) * 0.998f * fmR};
    if (arCount > 0)
    {
      float aC = 0.f, aC1 = 0.f, aC2 = 0.f, aFf = 0.f, aFa = 0.f, aD = 0.f;
      for (int k = 0; k < arCount; ++k)
      {
        const auto& a = arSlot[k];
        const float v = (a.src == sNoise ? nz : a.src == sOsc3 ? d3 : d4) * a.gain;
        switch (a.dest)
        {
          case dFilter: aC += v; break;
          case dF1Freq: aC1 += v; break;
          case dF2Freq: aC2 += v; break;
          case dFbFreq: aFf += v; break;
          case dFbAmt: aFa += v; break;
          default: aD += v; break; // delay times
        }
      }
      if (arCut)
      {
        lpCut[0] *= std::exp2(clampf(aC + aC1, -200.f, 200.f) / 14.25f);
        lpCut[1] *= std::exp2(clampf(aC + aC2, -200.f, 200.f) / 14.25f);
      }
      if (arFb)
      {
        fbHz = midiToHz(24.f + clampf(fbSemis + aFf, 0.f, 84.f));
        fbGain = clampf(fbLvl + aFa, 0.f, 100.f) / 100.f * 1.12f;
      }
      if (arDly) arDt[i] = aD;
    }
    const float lpK[2] = {kL, kR};
    float lpOut[2];
    lpf.process(lpIn, lpCut, lpK, fourPole, sr, filterOvs, lpOut);
    const float yL = lpOut[0], yR = lpOut[1];

    tfb[0].write(yL);
    tfb[1].write(yR);
    fbSample[0] = TunedFeedback::shape(tfb[0].read(fbHz, fbLag[0]) * fbGain, grungeOn);
    fbSample[1] = TunedFeedback::shape(tfb[1].read(fbHz, fbLag[1]) * fbGain, grungeOn);

    const float gL = cvVca[0].process(vcaStep, vcaQuant, vcaNoise, cvLp);
    const float gR = cvVca[1].process(vcaStep, vcaQuant, vcaNoise, cvLp);
    float vL = vca[0].process(yL, std::max(gL, 0.f)) * vcaGain + bleed * cvVca[0].feedthrough(cvSlow);
    float vR = vca[1].process(yR, std::max(gR, 0.f)) * vcaGain + bleed * cvVca[1].feedthrough(cvSlow);

    vL = adcFront(vL, an); // analog input stage, then A/D
    vR = adcFront(vR, an);

    dist.process(vL, vR, distAmt, sr);
    if (hpOn)
    {
      vL = hpf[0].process(vL, hca, hcb);
      vR = hpf[1].process(vR, hca, hcb);
    }

    outL[i] += vL * gLL + vR * gRL;
    outR[i] += vL * gLR + vR * gRR;
  }
}

} // namespace evo
