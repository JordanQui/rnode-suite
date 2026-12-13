#include "Voice.h"

#include <algorithm>

namespace ppg
{

static inline int ip(double v) { return int(std::lround(v)); }

void Voice::prepare(double sr, int o, uint32_t seed, double slot)
{
  rng.s = seed | 1u;
  drift.rng.s = seed * 31u + 977u;
  driftF.rng.s = seed * 131u + 71u;
  cvCut.rng.s = seed ^ 0x85EBCA6Bu;
  cvLvl.rng.s = seed ^ 0xC2B2AE35u;
  lfo1.rng.s = seed * 7919u + 3u;
  lfo2.rng.s = seed * 104729u + 5u;
  // analog tolerances: every voice card sits a little apart (filter, VCA).
  // The oscillators are digital (crystal clock): only a hair of pitch offset.
  tolCut = 1. + 0.03 * rng.bipolar();
  tolLvl = 1. + 0.04 * rng.bipolar();
  tolPitch = 0.004 * rng.bipolar();
  acTol.init(seed);
  panSlot = slot;
  setRate(sr, o);
}

void Voice::setRate(double sr, int o)
{
  hostSr = sr;
  os = o;
  reset();
}

void Voice::reset()
{
  gate = keyHeld = false;
  env1.reset();
  env2.reset();
  env3.reset();
  clip.reset();
  vcf.reset();
  mixCap = 0.;
  cvCut.reset(0.);
  cvLvl.reset(0.);
  lastEnv = lastRes = lastDrive = lastGA = lastGB = 0.;
  oscA = WaveOsc{};
  oscB = WaveOsc{};
  started = false;
  polyPressure = 0.;
}

void Voice::noteOn(int ch, int nt, double p, double vel, bool glideFrom, double fromPitch, double lfoPhase)
{
  const bool wasFree = isFree();
  channel = ch;
  note = nt;
  targetPitch = p;
  pitch = glideFrom ? fromPitch : p;
  velocity = vel;
  random = rng.bipolar();
  polyPressure = 0.;
  gate = true;
  noteAge = 0.;
  env1.gateOn();
  env2.gateOn();
  env3.reset(); // attack / decay: always from zero
  env3.gateOn();
  lfo1.restart(lfoPhase);
  freshNote = true;
  if (wasFree)
  {
    oscA.phase = oscB.phase = 0.0; // digital oscillators: same start at every note
    started = false;
  }
}

void Voice::gateOff()
{
  gate = false;
  env1.gateOff();
  env2.gateOff();
  // env 3 (attack / decay) runs to its end
}

// ---------------------------------------------------------------------------

void Voice::render(const VoiceCtx& c, double* mixL, double* mixR)
{
  const double* p = c.p;
  const int n = c.n;
  const double dt = c.dt;
  const bool stepped = ip(p[envClock]) == kEnvPpg;
  noteAge += dt;

  // --- controllers / MPE ---------------------------------------------------------
  const bool perNote = c.mpe && channel != 0;
  const int chn = std::clamp(channel, 0, 15);
  const double sm = 1. - std::exp(-dt / 0.006);
  smWheel += sm * (c.modWheel - smWheel);
  smBend += sm * ((perNote ? c.chBend[chn] : 0.) - smBend);
  smGlobalBend += sm * (c.bend - smGlobalBend);
  smPressure += sm * ((perNote ? c.chPressure[chn] : std::max(c.pressure, polyPressure)) - smPressure);
  smTimbre += sm * ((perNote ? c.chTimbre[chn] : c.timbre) - smTimbre);

  // --- envelopes -----------------------------------------------------------------------
  // analog character: envelope RC tolerances of this voice card
  const double acTf0 = acTol.timeFactor(c.analog, 0), acTf1 = acTol.timeFactor(c.analog, 1),
               acTf2 = acTol.timeFactor(c.analog, 2);
  const double e1 = env1.process(envSeconds(p[env1A]) * acTf0, envSeconds(p[env1D]) * acTf0, p[env1S] / 100., envSeconds(p[env1R]) * acTf0,
                                dt, stepped);
  const double envStart = lastEnv;
  const double e2 = env2.process(envSeconds(p[env2A]) * acTf1, envSeconds(p[env2D]) * acTf1, p[env2S] / 100., envSeconds(p[env2R]) * acTf1,
                                dt, stepped);
  lastEnv = e2;
  const double e3 = env3.process(envSeconds(p[env3A]) * acTf2, envSeconds(p[env3D]) * acTf2, 0., envSeconds(p[env3D]) * acTf2, dt, stepped);

  // --- matrix (LFO rate / amount columns need it before the LFO) -------------------------
  src[kSrcEnv1] = e1;
  src[kSrcEnv3] = e3;
  src[kSrcModWheel] = smWheel;
  src[kSrcVelocity] = velocity;
  src[kSrcKey] = clampf((double(note) - 60.) / 48., -1., 1.);
  src[kSrcBend] = perNote ? smBend : smGlobalBend;
  src[kSrcPressure] = smPressure;
  src[kSrcTimbre] = smTimbre;
  src[kSrcRandom] = random;

  // LFO 2 (matrix only)
  if (freshNote && ip(p[lfo2Key]) != 0) lfo2.restart(0.);
  freshNote = false;
  lfo2.advance(lfoHz(p[lfo2Rate]), dt);
  src[kSrcLfo2] = lfo2.value(ip(p[lfo2Shape]));

  // LFO 1: modulated rate (matrix), tempo or free / key
  double mod[kNumDests]{};
  for (int i = 0; i < c.numMods; ++i)
    if (c.mods[i].src != kSrcLfo1) mod[c.mods[i].dst] += c.mods[i].amount * src[size_t(c.mods[i].src)];
  const double rateNorm = clampf(normOf(lfoRate, p[lfoRate]) + mod[kDstLfoRate], 0., 1.);
  if (ip(p[lfoSync]) == kLfoTempo) lfo1.setPhase(c.lfoTempoPhase);
  else lfo1.advance(lfoHz(nativeOf(lfoRate, rateNorm)), dt);
  const double delay = lfoDelaySeconds(p[lfoDelay]);
  const double fade = delay > 1e-3 ? clampf(noteAge / delay, 0., 1.) : 1.;
  const double lfoV = lfo1.value(ip(p[lfoShape])) * fade;
  src[kSrcLfo1] = lfoV;
  for (int i = 0; i < c.numMods; ++i)
    if (c.mods[i].src == kSrcLfo1) mod[c.mods[i].dst] += c.mods[i].amount * lfoV;

  for (int d = 0; d < kNumDests; ++d)
  {
    const int id = destParam(d);
    dstNorm[size_t(d)] = id < 0 ? clampf(0.5 + 0.5 * mod[d], 0., 1.) : clampf(normOf(id, p[id]) + mod[d], 0., 1.);
  }
  dstNorm[kDstLfoRate] = rateNorm;
  const double wheelAmt = p[lfoWheel] / 100.;
  const double lfoDepth = (1. - wheelAmt + wheelAmt * smWheel) * clampf(1. + mod[kDstLfoAmt], 0., 2.);
  const double lfoMod = lfoV * lfoDepth; // the LFO as the panel routings see it

  // --- pitch -----------------------------------------------------------------------------
  const double gl = p[glide];
  if (gl <= 0.) pitch = targetPitch;
  else
  {
    const double t = 0.002 * std::pow(1000., gl / 100.);
    pitch += (targetPitch - pitch) * (1. - std::exp(-dt * 3. / t));
  }
  const double bendSemis = smBend * p[mpeBendRange] + smGlobalBend * p[bendRange];
  const double played = pitch + bendSemis;
  const double driftAmt = p[ppg::drift] / 100.;
  const int e3dest = std::clamp(ip(p[env3Dest]), 0, 3);
  const double e3Semis = e3 * p[env3Amt] / 100. * kEnv3PitchSemis;
  const double base = played + 12. * p[octave] + mod[kDstPitch] * kPitchModSemis
                     + lfoMod * p[lfoPitch] / 100. * kLfoPitchSemis
                     + (drift.process(dt) * 0.04 + tolPitch) * driftAmt;
  pitchA = base + (e3dest == kE3PitchAB ? e3Semis : 0.);
  pitchB = base + p[semiB] + p[detuneB] / 100. + mod[kDstPitchB] * kPitchModSemis
           + (e3dest == kE3PitchAB || e3dest == kE3PitchB ? e3Semis : 0.);

  // --- wave positions --------------------------------------------------------------------
  const double common = e1 * p[env1Wave] / 100. * kWaveModPositions
                       + lfoMod * p[lfoWave] / 100. * 0.5 * kWaveModPositions
                       + p[keyWave] / 100. * kKeyWavePerOctave * (played - 60.) / 12.;
  const double e3Waves = e3 * p[env3Amt] / 100. * kWaveModPositions;
  auto place = [](double start, double pos) {
    // modulations sweep 0..59; a start on the upper waves stays on them
    return start < double(kScanWaves) - 0.5 ? clampf(pos, 0., double(kScanWaves - 1))
                                            : clampf(pos, double(kScanWaves), double(kWavesPerTable - 1));
  };
  posA = place(p[waveA], p[waveA] + common + mod[kDstWaveA] * kWaveModPositions + (e3dest == kE3WavesAB ? e3Waves : 0.));
  posB = place(p[waveB], p[waveB] + common + mod[kDstWaveB] * kWaveModPositions
                             + (e3dest == kE3WavesAB || e3dest == kE3WavesB ? e3Waves : 0.));
  dstNorm[kDstWaveA] = posA / 63.;
  dstNorm[kDstWaveB] = posB / 63.;

  // --- oscillator levels (A/B MIX column moves the balance) -------------------------------
  const double la = p[levelA] / 100., lb = p[levelB] / 100.;
  const double x = clampf(mod[kDstMix], -1., 1.);
  const double top = std::max(la, lb);
  double gA = la, gB = lb;
  if (x > 0.)
  {
    gA = la * (1. - x);
    gB = lb + (top - lb) * x;
  }
  else if (x < 0.)
  {
    gB = lb * (1. + x);
    gA = la + (top - la) * -x;
  }

  // --- oscillators at the engine rate --------------------------------------------------
  const int m = n * os;
  const double sr = c.hostSr * double(os);
  std::fill(buf, buf + m, 0.);
  if (!started)
  {
    oscA.lastPos = posA;
    oscB.lastPos = posB;
    oscA.latched = ip(posA);
    oscB.latched = ip(posB);
    lastGA = gA;
    lastGB = gB;
  }
  if (c.bank != nullptr)
  {
    const int dac = std::clamp(ip(p[oscDac]), 0, kNumDacModes - 1);
    const bool smooth = ip(p[waveScan]) == kScanSmooth;
    auto runOsc = [&](WaveOsc& o, double pitchSemis, double pos, double g0, double g1) {
      if (g0 <= 0. && g1 <= 0.)
      {
        // silent oscillator: keeps its phase running
        const double inc = double(midiToHz(pitchSemis)) / double(sr);
        o.phase += inc * double(m);
        o.phase -= std::floor(o.phase);
        o.lastPos = pos;
        o.latched = ip(pos);
        return;
      }
      const double f0 = midiToHz(pitchSemis);
      const double inc = double(f0) / double(sr);
      const int level = mipLevel(f0, sr);
      const double invM = 1. / double(m);
      if (!smooth)
      {
        // stepped scan (PPG): the new wave starts with the next cycle
        const int target = ip(pos);
        const double* tab = c.bank->table(dac, o.latched, level);
        for (int i = 0; i < m; ++i)
        {
          o.phase += inc;
          if (o.phase >= 1.0)
          {
            o.phase -= 1.0;
            if (o.latched != target)
            {
              o.latched = target;
              tab = c.bank->table(dac, o.latched, level);
            }
          }
          const double g = g0 + (g1 - g0) * double(i + 1) * invM;
          buf[i] += g * readTable(tab, double(o.phase));
        }
      }
      else
      {
        const double hi = pos < double(kScanWaves) - 0.5 ? double(kScanWaves - 1) : double(kWavesPerTable - 1);
        const double p0 = o.lastPos;
        for (int i = 0; i < m; ++i)
        {
          o.phase += inc;
          if (o.phase >= 1.0) o.phase -= 1.0;
          const double t = double(i + 1) * invM;
          const double ps = p0 + (pos - p0) * t;
          const int w0 = int(ps);
          const int w1 = std::min(w0 + 1, int(hi));
          const double f = ps - double(w0);
          const double ph = double(o.phase);
          const double a = readTable(c.bank->table(dac, w0, level), ph);
          const double b = f > 1e-4 ? readTable(c.bank->table(dac, w1, level), ph) : a;
          buf[i] += (g0 + (g1 - g0) * t) * (a + f * (b - a));
        }
        o.latched = ip(pos);
      }
      o.lastPos = pos;
    };
    runOsc(oscA, pitchA, posA, lastGA, gA);
    runOsc(oscB, pitchB, posB, lastGB, gB);
  }
  lastGA = gA;
  lastGB = gB;

  // --- VCF / VCA ----------------------------------------------------------------------
  const double d = p[vcfDrive] / 100.;
  const double driveGain = 1. + 12. * d * d;
  const double driveWet = std::min(1., d * 4.);
  const bool driveOn = driveWet > 0. || lastDrive > 0.;
  const double an = c.analog;
  const double res = std::clamp(dstNorm[kDstEmph] + acTol.resOffset(an, 0), 0., 1.);
  acMix.setMixer(an, acTol.bias[0]);
  acVca.setVca(an, acTol.bias[1]);
  const double vcaGain = acTol.gainFactor(an);
  if (!started)
  {
    lastRes = res;
    lastDrive = driveWet;
    started = true;
  }
  const double k0 = Ssm2044::loopGain(lastRes), k1 = Ssm2044::loopGain(res);
  const double oct = std::log2(cutoffHz(nativeOf(cutoff, dstNorm[kDstCutoff]))) + e1 * p[env1Vcf] / 100. * kEnv1VcfOctaves
                    + velocity * p[vcfVel] / 100. * kVelVcfOctaves + p[vcfKey] / 100. * (played - 60.) / 12.
                    + lfoMod * p[lfoVcf] / 100. * kLfoVcfOctaves + driftF.process(dt) * driftAmt * 0.3
                    + std::log2(tolCut * acTol.cutFactor(an, 0));
  cutoffShown = std::exp2(oct);
  const double vintage = p[cvNoise] / 100.;
  const double cvLp = 1. - std::exp(-kTwoPi * 1000. / sr);
  const double cutNoise = vintage * 0.05;
  const double lvlNoise = vintage * 0.0012;
  const double vs = p[vcaVel] / 100.;
  const double lvl = dstNorm[kDstLevel];
  const double trem = std::max(0., 1. - p[lfoVca] / 100. * 0.5 * (1. - lfoMod));
  const double vcaScale = (1. - vs + vs * velocity) * lvl * lvl * trem * tolLvl;
  const int filterOvs = os == 1 ? 2 : 1;

  // pan: voice cards spread across the stereo field + PAN column
  const double pan = clampf(panSlot * p[panSpread] / 100. + mod[kDstPan], -1., 1.);
  const double tl = std::cos((pan + 1.) * kPi * 0.25) * 1.4142, tr = std::sin((pan + 1.) * kPi * 0.25) * 1.4142;
  const double pl0 = panL, pr0 = panR;
  panL = std::min(tl, 1.);
  panR = std::min(tr, 1.);

  // Coupling capacitor in front of the SSM 2044 input (hypothesis: 1 uF into
  // the ~47 k input network, 3.4 Hz). The mixer stage is slightly asymmetric
  // (and the drive clips), so a loud or driven voice carries a DC part that
  // follows its level; the capacitor charges to it and the filter's
  // transconductors work around a shifted operating point, which comes back
  // with the 47 ms of the RC: level-dependent bias memory. Analog 0: none.
  const bool capOn = an > 0.;
  const double capW = 1. - std::exp(-kTwoPi * 3.39 / sr);
  if (!capOn) mixCap = 0.;

  const double inv = 1. / double(m);
  for (int i = 0; i < m; ++i)
  {
    const double t = double(i + 1) * inv;
    double s = buf[i];
    if (acMix.on) s = acMix.process(s);
    if (driveOn)
    {
      const double wet = lastDrive + (driveWet - lastDrive) * t;
      s += wet * (0.8 * clip.process(s * driveGain) - s);
    }
    if (capOn)
    {
      s -= mixCap;
      mixCap += capW * s;
    }
    const double cv = cvCut.process(oct, 0., cutNoise, cvLp);
    const double g = cvLvl.process((envStart + (e2 - envStart) * t) * vcaScale, 1. / 4096., lvlNoise, cvLp);
    s = vcf.process(s, std::exp2(cv), k0 + (k1 - k0) * t, sr, filterOvs);
    s = acVca.on ? acVca.process(s) * std::max(g, 0.) * vcaGain : s * std::max(g, 0.);
    mixL[i] += s * (pl0 + (panL - pl0) * t);
    mixR[i] += s * (pr0 + (panR - pr0) * t);
  }
  lastRes = res;
  lastDrive = driveWet;
}

} // namespace ppg
