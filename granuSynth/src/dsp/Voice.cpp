#include "Voice.h"

#include <algorithm>

namespace granu
{

static inline int ip(double v) { return int(std::lround(v)); }
static inline double wrapN(double x) { return x - std::floor(x); }

void Voice::prepare(double sr, int o, uint32_t seed)
{
  rng.s = seed | 1u;
  drift.rng.s = seed * 31u + 977u;
  cvCut.rng.s = seed ^ 0x85EBCA6Bu;
  cvLvl.rng.s = seed ^ 0xC2B2AE35u;
  for (int i = 0; i < 2; ++i) lfo[i].rng.s = seed * 7919u + uint32_t(i) * 104729u + 3u;
  // analog tolerances: every voice (and each side of its stereo filter) sits a little apart
  tol[0] = 1.0 + 0.012 * rng.bipolar();
  tol[1] = tol[0] * (1.0 + 0.006 * rng.bipolar());
  acTol.init(seed);
  for (int c = 0; c < 2; ++c)
  {
    upLong[c].design(47, 9.0);
    upShort[c].design(11, 8.0);
  }
  spec.prepare(seed);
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
  amp.reset();
  aux.reset();
  for (auto& g : grains) g.active = false;
  for (int c = 0; c < 2; ++c)
  {
    upLong[c].reset();
    upShort[c].reset();
    clip[c].reset();
    ota[c].reset();
    mixCap[c] = 0.0;
    svf[c].reset();
  }
  cvCut.reset(0.0);
  cvLvl.reset(0.0);
  lastEnv = lastRes = lastDrive = 0.0;
  started = false;
  spec.reset(spec.order());
  lastEngine = -1;
  polyPressure = 0.0;
}

void Voice::dropSample()
{
  for (auto& g : grains) g.active = false;
  spec.reset(spec.order());
}

void Voice::noteOn(int ch, int nt, double p, double vel, bool glideFrom, double fromPitch, bool resetScan)
{
  const bool wasFree = isFree();
  channel = ch;
  note = nt;
  targetPitch = p;
  pitch = glideFrom ? fromPitch : p;
  velocity = vel;
  random = rng.bipolar();
  polyPressure = 0.0;
  gate = true;
  amp.gateOn(); // piles up from the current level (stolen voice: no click)
  aux.gateOn();
  for (auto& l : lfo) l.restart();
  if (resetScan)
  {
    scanOffset = 0.0;
    scanAnchorPending = true; // tempo synced scan restarts on the next block
  }
  countdown = 0.0; // first grain right away
  gridPrimed = false;
  if (wasFree)
  {
    for (auto& g : grains) g.active = false;
    spec.reset(spec.order());
    started = false;
  }
}

void Voice::gateOff()
{
  gate = false;
  amp.gateOff();
  aux.gateOff();
}

// ---------------------------------------------------------------------------

void Voice::spawn(const VoiceCtx& c, int at, double centreN, double sprayFrac, double sizeSec, double ratio, double norm)
{
  Grain* g = nullptr;
  for (auto& q : grains)
    if (!q.active)
    {
      g = &q;
      break;
    }
  if (g == nullptr) return; // 64 grains playing: this one is skipped
  const double* p = c.p;
  const auto& s = *c.sample;
  const double centre = wrapN(centreN + double(sprayFrac) * 0.5 * double(rng.bipolar()));
  const double lenOut = std::max(sizeSec * c.hostSr, 8.0);
  g->dir = rng.unipolar() * 100.0 < p[direction] ? 1.0 : -1.0;
  const double ps = pitchSpraySemis(p[pitchSpray]);
  g->pitchMul = ps > 0.0 ? std::exp2(ps * rng.bipolar() / 12.0) : 1.0;
  // the grain is centred on its position in the sample
  const double extent = double(lenOut) * double(ratio * g->pitchMul);
  g->pos = centre * double(s.length) - double(g->dir) * 0.5 * extent;
  g->phase = 0.0;
  g->inc = 1.0 / lenOut;
  const double pan = clampf(0.5 + 0.5 * dstNorm[kDstPanSpray] * rng.bipolar(), 0.0, 1.0);
  g->gL = std::min(1.0, 2.0 - 2.0 * pan) * norm; // balance law: centre = unity
  g->gR = std::min(1.0, 2.0 * pan) * norm;
  g->lane = rng.unipolar();
  g->startAt = at;
  g->active = true;
  ++spawnCount;
}

void Voice::renderGrains(const VoiceCtx& c, double ratio, double* L, double* R)
{
  const auto& s = *c.sample;
  const int n = c.n;
  for (auto& g : grains)
  {
    if (!g.active) continue;
    const double step = g.dir * g.pitchMul * ratio;
    const double as = std::abs(step);
    // pitched up grains read the band limited mip levels
    const int level = as <= 1.25 ? 0 : (as <= 2.5 ? 1 : 2);
    const double scale = 1.0 / double(1 << level);
    double pos = g.pos;
    double ph = g.phase;
    for (int i = g.startAt; i < n; ++i)
    {
      const double w = windowAt(c.window, ph);
      double l, r;
      s.read(level, pos * scale, l, r);
      L[i] += l * w * g.gL;
      R[i] += r * w * g.gR;
      pos += double(step);
      ph += g.inc;
      if (ph >= 1.0)
      {
        g.active = false;
        break;
      }
    }
    g.pos = pos;
    g.phase = ph;
    g.startAt = 0;
  }
}

// ---------------------------------------------------------------------------

void Voice::render(const VoiceCtx& c, double* mixL, double* mixR)
{
  const double* p = c.p;
  const int n = c.n;
  const double dt = c.dt;

  // --- modulation sources -------------------------------------------------------
  const bool perNote = c.mpe && channel != 0;
  const int chn = std::clamp(channel, 0, 15);
  const double sm = 1.0 - std::exp(-dt / 0.006);
  smWheel += sm * (c.modWheel - smWheel);
  smBend += sm * ((perNote ? c.chBend[chn] : 0.0) - smBend);
  smGlobalBend += sm * (c.bend - smGlobalBend);
  smPressure += sm * ((perNote ? c.chPressure[chn] : std::max(c.pressure, polyPressure)) - smPressure);
  smTimbre += sm * ((perNote ? c.chTimbre[chn] : c.timbre) - smTimbre);
  for (int i = 0; i < 2; ++i)
  {
    // key sync: the voice's own LFO, restarted by the note (at the tempo when synced);
    // otherwise the engine's LFO, shared by every voice
    const int base = i == 0 ? lfo1Rate : lfo2Rate;
    if (ip(p[base + kLfKey]) != 0)
    {
      const double hz = ip(p[base + kLfSync]) != 0
                           ? double(c.beatsPerSample * double(c.hostSr) / lfoDivBeats(ip(p[base + kLfDiv])))
                           : lfoHz(p[base]);
      src[size_t(i)] = lfo[i].process(ip(p[base + kLfShape]), hz, dt);
    }
    else
      src[size_t(i)] = c.lfo[i];
  }
  src[kSrcAux] = aux.process(envSeconds(p[auxA]), envSeconds(p[auxD]), p[auxS] / 100.0, envSeconds(p[auxR]), dt);
  src[kSrcModWheel] = smWheel;
  src[kSrcVelocity] = velocity;
  src[kSrcKey] = clampf((double(note) - 60.0) / 48.0, -1.0, 1.0);
  src[kSrcBend] = perNote ? smBend : smGlobalBend;
  src[kSrcPressure] = smPressure;
  src[kSrcTimbre] = smTimbre;
  src[kSrcRandom] = random;

  // --- matrix -------------------------------------------------------------------
  double mod[kNumDests]{};
  for (int i = 0; i < c.numMods; ++i) mod[c.mods[i].dst] += c.mods[i].amount * src[size_t(c.mods[i].src)];
  for (int d = 0; d < kNumDests; ++d)
  {
    const int id = destParam(d);
    dstNorm[size_t(d)] = id < 0 ? clampf(0.5 + 0.5 * mod[d], 0.0, 1.0) : clampf(normOf(id, p[id]) + mod[d], 0.0, 1.0);
  }
  auto nat = [&](int d) { return nativeOf(destParam(d), dstNorm[size_t(d)]); };

  // --- pitch ----------------------------------------------------------------------
  const double gl = p[glide];
  if (gl <= 0.0) pitch = targetPitch;
  else
  {
    const double t = 0.002 * std::pow(1000.0, gl / 100.0);
    pitch += (targetPitch - pitch) * (1.0 - std::exp(-dt * 3.0 / t));
  }
  const double bendSemis = smBend * p[mpeBendRange] + smGlobalBend * p[bendRange];
  const double played = pitch + bendSemis;
  const double semis = played - p[rootKey] + p[transpose] + p[fine] / 100.0 + mod[kDstPitch] * kPitchModSemis
                      + drift.process(dt) * p[granu::drift] / 100.0 * 0.25;

  // --- amp envelope ---------------------------------------------------------------
  const double envStart = lastEnv;
  const double tf = acTol.timeFactor(c.analog, 0); // analog character: envelope RC tolerance
  const double envEnd = amp.process(envSeconds(p[ampA]) * tf, envSeconds(p[ampD]) * tf, p[ampS] / 100.0,
                                    envSeconds(p[ampR]) * tf, dt);
  lastEnv = envEnd;

  // --- source: grains or spectral blocks (host rate) -------------------------------
  std::fill(gL, gL + n, 0.0);
  std::fill(gR, gR + n, 0.0);
  const SampleData* s = c.sample;
  const int eng = std::clamp(ip(p[engine]), 0, 1);
  if (eng != lastEngine)
  {
    for (auto& g : grains) g.active = false;
    spec.reset(spec.order());
    countdown = 0.0;
    lastEngine = eng;
  }
  engineUsed = eng;
  if (s != nullptr && s->length > 16)
  {
    const double rateRatio = double(s->sampleRate) / c.hostSr;
    const double ratio = std::exp2(semis / 12.0) * rateRatio;
    const double gain = ip(p[normalize]) ? s->normGain : 1.0;
    // playhead
    const bool scanSynced = ip(p[scanTempo]) != 0 && c.beatsPerSample > 0.0;
    if (scanSynced)
    {
      // the whole sample in one division, locked to the song (Free) or
      // restarted by the note (Key / Legato); SCAN sign = direction, the SCAN
      // column of the matrix steps through the divisions
      const int sd = std::clamp(ip(p[scanDiv]) + int(std::lround(mod[kDstScan] * double(kNumScanDivs - 1))), 0,
                                kNumScanDivs - 1);
      scanDivUsed = sd;
      if (scanAnchorPending)
      {
        scanAnchor = c.beatStart;
        scanAnchorPending = false;
      }
      const double beats = ip(p[scanSync]) == kScanFree ? c.beatStart : c.beatStart - scanAnchor;
      const double cyc = wrapN(beats / scanDivBeats(sd));
      scanOffset = p[scan] < 0.0 ? wrapN(1.0 - cyc) : cyc;
    }
    else
    {
      scanDivUsed = -1;
      if (ip(p[scanSync]) == kScanFree) scanOffset = c.freeScan;
      else
        scanOffset = wrapN(scanOffset + double(scanSpeed(nat(kDstScan))) * double(dt) * s->sampleRate / double(s->length));
    }
    const double centreN = wrapN(double(dstNorm[kDstPosition]) + scanOffset);
    playhead = centreN;
    const double sprayN = dstNorm[kDstSpray];

    if (eng == kEngineGranular)
    {
      const bool synced = ip(p[grainSync]) != 0 && c.beatsPerSample > 0.0;
      // tempo sync: the RATE column of the matrix steps through the divisions
      const int div = std::clamp(ip(p[grainDiv]) + int(std::lround(mod[kDstRate] * double(kNumGrainDivs - 1))), 0,
                                 kNumGrainDivs - 1);
      const double divBeats = grainDivBeats(div);
      divUsed = synced ? div : -1;
      const double rateHz = synced ? double(c.beatsPerSample * double(c.hostSr) / divBeats) : grainHz(nat(kDstRate));
      const double sizeSec = grainSeconds(nat(kDstSize));
      const double norm = (ip(p[compress]) ? 1.0 / std::sqrt(std::max(1.0, rateHz * sizeSec)) : 1.0) * gain;
      const double sprayFrac = sprayAmount(sprayN * 100.0);
      sprayShown = sprayFrac;
      if (synced)
      {
        // grains on the song grid (every voice on the same grid); a note
        // still starts its first grain right away
        for (int i = 0; i < n; ++i)
        {
          const double b = c.beatStart + double(i) * c.beatsPerSample;
          const auto k = int64_t(std::floor(b / divBeats + 1e-9));
          if (!gridPrimed || k != lastGrid)
          {
            if (gridPrimed) lastSpawnBeat = b;
            gridPrimed = true;
            lastGrid = k;
            spawn(c, i, centreN, sprayFrac, sizeSec, ratio, norm);
          }
        }
        countdown = 0.0;
      }
      else
      {
        gridPrimed = false;
        const double interval = double(c.hostSr / rateHz);
        for (int i = 0; i < n; ++i)
        {
          countdown -= 1.0;
          if (countdown <= 0.0)
          {
            spawn(c, i, centreN, sprayFrac, sizeSec, ratio, norm);
            countdown = std::max(0.0, countdown + interval);
          }
        }
      }
      renderGrains(c, ratio, gL, gR);
    }
    else
    {
      SpectralParams sp;
      sp.order = kMinFftOrder + std::clamp(ip(p[fftSize]), 0, 4);
      sp.ratio = ratio;
      sp.rateRatio = rateRatio;
      sp.hostSr = c.hostSr;
      sp.threshold = dstNorm[kDstThreshold];
      sp.phaseSmear = dstNorm[kDstSmear];
      sp.ampSmear = p[ampSmear] / 100.0;
      sp.freeze = dstNorm[kDstFreeze];
      const double b = p[specBend] / 100.0;
      sp.bendExp = 0.5 * b * b * b;
      const double f = nat(kDstFold) / 100.0;
      sp.foldBins = (f < 0.0 ? -1.0 : 1.0) * f * f * double((1 << sp.order) / 2);
      sp.formantRatio = std::exp2(p[formant] / 12.0);
      sp.formantLock = ip(p[formantLock]) != 0;
      sp.specDepth = p[specDepth] / 100.0;
      sp.window = c.window;
      sp.gain = gain;
      const double N = double(1 << sp.order);
      sprayShown = double(sprayN * N / double(s->length));
      spec.render(*s, *c.spectral, sp, centreN * double(s->length), double(sprayN) * N * 0.5, gL, gR, n);
    }
  }

  // --- analog stage, oversampled ---------------------------------------------------
  const int m = n * os;
  const double sr = c.hostSr * double(os);
  if (os == 1)
  {
    std::copy(gL, gL + n, eL);
    std::copy(gR, gR + n, eR);
  }
  else if (os == 2)
  {
    upLong[0].process(gL, eL, n);
    upLong[1].process(gR, eR, n);
  }
  else
  {
    upLong[0].process(gL, tL, n);
    upLong[1].process(gR, tR, n);
    upShort[0].process(tL, eL, 2 * n);
    upShort[1].process(tR, eR, 2 * n);
  }

  const double d = p[drive] / 100.0;
  const double driveGain = 1.0 + 24.0 * d * d;
  const double driveWet = std::min(1.0, d * 4.0);
  const bool driveOn = driveWet > 0.0 || lastDrive > 0.0;
  const int type = std::clamp(ip(p[fltType]), 0, 3);
  const bool fourPole = type == kLp24;
  const double an = c.analog;
  const double res = std::clamp(dstNorm[kDstReso] + acTol.resOffset(an, 0), 0.0, 1.0);
  if (!started)
  {
    lastRes = res;
    started = true;
  }
  const double k0 = OtaLowpass::loopGain(lastRes, fourPole), k1 = OtaLowpass::loopGain(res, fourPole);
  const double oct = std::log2(cutoffHz(nat(kDstCutoff))) + p[keyTrack] / 100.0 * (played - 60.0) / 12.0;
  const double vintage = p[cvNoise] / 100.0;
  const double cvLp = 1.0 - std::exp(-kTwoPi * 1000.0 / sr);
  const double cutNoise = vintage * 0.06;
  const double lvlNoise = vintage * 0.0012;
  const double vs = p[velSens] / 100.0;
  const double lvl = dstNorm[kDstLevel];
  const double vcaScale = (1.0 - vs + vs * velocity) * lvl * lvl;
  const int filterOvs = os == 1 ? 2 : 1;
  const double logTol0 = std::log2(tol[0] * acTol.cutFactor(an, 0)), logTol1 = std::log2(tol[1] * acTol.cutFactor(an, 1));
  for (int ch = 0; ch < 2; ++ch)
  {
    acMix[ch].setMixer(an, acTol.bias[ch]);
    acVca[ch].setVca(an, acTol.bias[2 + ch]);
  }
  const double vcaGain = acTol.gainFactor(an);
  // Coupling capacitors in front of the filter inputs (hypothesis: 1 uF into
  // the ~47 k input network, 3.4 Hz). The mixer stage is slightly asymmetric
  // (and the drive clips), so a loud or driven voice carries a DC part that
  // follows its level; the capacitor charges to it and the filter's
  // transconductors work around a shifted operating point, which comes back
  // with the 47 ms of the RC: level-dependent bias memory. Analog 0: none.
  const bool capOn = an > 0.0;
  const double capW = 1.0 - std::exp(-kTwoPi * 3.39 / sr);
  if (!capOn) mixCap[0] = mixCap[1] = 0.0;

  const double inv = 1.0 / double(m);
  for (int i = 0; i < m; ++i)
  {
    const double t = double(i + 1) * inv;
    double x[2] = {eL[i], eR[i]};
    const double cv = cvCut.process(oct, 0.0, cutNoise, cvLp);
    const double g = cvLvl.process((envStart + (envEnd - envStart) * t) * vcaScale, 1.0 / 4096.0, lvlNoise, cvLp);
    for (int ch = 0; ch < 2; ++ch)
    {
      if (acMix[ch].on) x[ch] = acMix[ch].process(x[ch]);
      if (driveOn)
      {
        const double wet = lastDrive + (driveWet - lastDrive) * t;
        x[ch] += wet * (0.8 * clip[ch].process(x[ch] * driveGain) - x[ch]);
      }
      if (capOn)
      {
        x[ch] -= mixCap[ch];
        mixCap[ch] += capW * x[ch];
      }
      const double hz = std::exp2(cv + (ch == 0 ? logTol0 : logTol1));
      if (type <= kLp12) x[ch] = ota[ch].process(x[ch], hz, k0 + (k1 - k0) * t, fourPole, sr, filterOvs);
      else x[ch] = svf[ch].process(x[ch], hz, lastRes + (res - lastRes) * t, type == kHp, sr);
    }
    if (acVca[0].on)
    {
      mixL[i] += acVca[0].process(x[0]) * std::max(g, 0.0) * vcaGain;
      mixR[i] += acVca[1].process(x[1]) * std::max(g, 0.0) * vcaGain;
    }
    else
    {
      mixL[i] += x[0] * std::max(g, 0.0);
      mixR[i] += x[1] * std::max(g, 0.0);
    }
  }
  lastRes = res;
  lastDrive = driveWet;
}

} // namespace granu
