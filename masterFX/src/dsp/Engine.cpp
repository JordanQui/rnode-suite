#include "Engine.h"

#include <cstring>

namespace mfx
{

namespace
{
// halfband designs: stage A (base <-> 2x) must keep 20 kHz flat at 44.1 kHz
// and reject its image (transition 0.227..0.273 of the 2x rate, ~-80 dB);
// stage B (2x <-> 4x) has a wide transition band.
constexpr int kMA = 55, kMB = 11;
constexpr double kBetaA = 8.0, kBetaB = 7.0;

void storeMax(std::atomic<float>& a, float v)
{
  float cur = a.load(std::memory_order_relaxed);
  while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed))
  {
  }
}
} // namespace

int Engine::latencyFor(int osIdx)
{
  if (osIdx <= 0) return 0;
  if (osIdx == 1) return kMA;
  return kMA + (kMB + 1) / 2; // +2 samples at 4x keep it an integer
}

Engine::Engine()
{
  for (int i = 0; i < kNumParams; ++i) target[size_t(i)] = applied[size_t(i)] = defaultValue(i);
}

void Engine::prepare(double sampleRate)
{
  baseRate = sampleRate;
  prepared = true;
  for (auto& k : ch) // allocates: never on the audio thread
  {
    k.upA.design(kMA, kBetaA);
    k.downA.design(kMA, kBetaA);
    k.upB.design(kMB, kBetaB);
    k.downB.design(kMB, kBetaB);
  }
  configure(true);
}

void Engine::reset() { configure(true); }

float Engine::staticGrDb(float peakDbfs, float thresholdDb, int ratio, int release, int attack)
{
  const double v = double(kVoltsPerFs) * std::pow(10.0, double(peakDbfs) / 20.0);
  return float(BusCompDetector::grDb(BusCompDetector::staticVolts(v, thresholdDb, ratio, release, attack)));
}

// ---------------------------------------------------------------------------
void Engine::configure(bool force)
{
  const auto& t = target;
  const int os = std::clamp(int(std::lround(t[oversampling])), 0, 2);
  const bool an = t[analog] >= 0.5f;

  if (force || os != osIndex || an != analogOn)
  {
    osIndex = os;
    // same engine rate whatever the host rate (the host may already be there)
    osFactor = rnode::oversamplingFactor(baseRate, os);
    osRate = float(baseRate) * float(osFactor);
    analogOn = an;
    const float tol = analogOn ? 1.f : 0.f;
    for (int c = 0; c < 2; ++c)
    {
      auto& k = ch[size_t(c)];
      const float side = c == 0 ? 1.f : -1.f;
      k.receiver.prepare(osRate);
      k.hpf1.reset();
      k.hpf2.clear();
      k.scHpf.clear();
      k.lfShelf.clear();
      k.hfShelf.clear();
      k.lfBell.clear();
      k.lmf.clear();
      k.hmf.clear();
      k.hfBell.clear();
      // class A drive: 1 mA, Re 220R, Rc 4k7, 18 V, base pad (0 dBFS -> 9 mV)
      k.drive.design(1e-3 * (1.0 + 0.03 * tol * side), 220.0, 4700.0 * (1.0 + 0.01 * tol * side), 18.0, 0.0008);
      k.drive.prepare(osRate);
      k.vca = BlackmerVca{};
      k.vca.symN = tol * (c == 0 ? 0.04e-3f : -0.03e-3f);
      k.vca.symP = tol * (c == 0 ? -0.02e-3f : 0.03e-3f);
      k.tolGr = tol * (c == 0 ? 0.004f : -0.003f);
      k.tolMakeup = tol * (c == 0 ? 0.05f : -0.04f);
      k.lineAmp.prepare(osRate, 16.5f, 9e6f); // NE5532 I/V + line amp
      k.hx.prepare(osRate, tol * side);
      k.noise.setSeed(c == 0 ? 0x1234567u : 0x7654321u);
      k.noiseColour.set(8000.f, osRate);
      k.driveHeat = 0.f;
      k.upA.reset();
      k.downA.reset();
      k.upB.reset();
      k.downB.reset();
      k.delay4 = {0.f, 0.f};
    }
    det.prepare(osRate);
    cvFilter.set(1.f / (kTwoPi * 100.f * 100e-9f), osRate);
    cvFilter.reset();
    smoothA = 1.f - std::exp(-1.f / (0.02f * osRate));
    eqSmoothA = 1.f - std::exp(-(float(kChunk) / float(baseRate)) / 0.03f);
    force = true;
  }

  // switches
  compOn = t[compIn] >= 0.5f;
  eqOn = t[eqIn] >= 0.5f;
  hxOn = t[hxIn] >= 0.5f;
  curveOn = t[hxCurve] >= 0.5f;
  satOn = t[hxSat] >= 0.5f;
  hexOn = t[hxHex] >= 0.5f;
  clipOn = t[clip] >= 0.5f;
  noiseOn = t[noise] >= 0.5f;
  // analog noise floor of the mix bus: -100 dBFS rms (uniform noise, rms 1/sqrt(3))
  noiseAmp = noiseOn ? kVoltsPerFs * std::pow(10.f, -100.f / 20.f) * 1.732f : 0.f;
  masIdx = std::clamp(int(std::lround(t[hxMas])), 0, 2);

  const int rat = std::clamp(int(std::lround(t[ratio])), 0, 3);
  const int att = std::clamp(int(std::lround(t[attack])), 0, 5);
  const int rel = std::clamp(int(std::lround(t[release])), 0, 4);
  if (force || rat != ratioIdx || att != attackIdx || rel != releaseIdx)
  {
    ratioIdx = rat;
    attackIdx = att;
    releaseIdx = rel;
    det.configure(att, rel, rat);
  }
  const int sc = std::clamp(int(std::lround(t[scHpf])), 0, kNumScHpf - 1);
  const int et = std::clamp(int(std::lround(t[eqType])), 0, 1);
  if (force || sc != scHpfIdx || et != eqTypeIdx || (t[hfBell] >= 0.5f) != (applied[hfBell] >= 0.5f)
      || (t[lfBell] >= 0.5f) != (applied[lfBell] >= 0.5f))
  {
    scHpfIdx = sc;
    eqTypeIdx = et;
    eqDirty = true;
  }

  // continuous controls (smoothed per sample at the oversampled rate)
  trimG.tgt = dbToGain(t[inTrim]);
  driveG.tgt = dbToGain(t[drive]);
  thr.tgt = t[threshold];
  makeup.tgt = t[mfx::makeup];
  mix.tgt = t[mfx::mix] / 100.f;
  hxDriveG.tgt = dbToGain(hxDriveDb(t[hxDrive]));
  satFeed.tgt = feedGain(t[hxSatFeed]);
  dryFeed.tgt = feedGain(t[hxDryFeed]);
  outG.tgt = dbToGain(t[output]);
  ceilV.tgt = kVoltsPerFs * dbToGain(t[ceiling]);
  if (force)
  {
    for (Smooth* s : {&trimG, &driveG, &thr, &makeup, &mix, &hxDriveG, &satFeed, &dryFeed, &outG, &ceilV})
      s->snap(s->tgt);
    eqCur = {t[hfGain], t[hfFreq], t[hmfGain], t[hmfFreq], t[hmfQ], t[lmfGain], t[lmfFreq], t[lmfQ], t[lfGain],
             t[lfFreq], t[hpf]};
    eqShown = eqCur;
    hpfOn = !hpfOff(t[hpf]);
    updateEq(true);
  }
  applied = target;
}

// ---------------------------------------------------------------------------
// E: constant Q (the "brown knob" card); G: proportional Q (the bandwidth
// narrows as the gain goes up) and shelves with a small overshoot.
void Engine::updateEq(bool force)
{
  const auto& t = target;
  const EqState goal{t[hfGain], t[hfFreq], t[hmfGain], t[hmfFreq], t[hmfQ], t[lmfGain], t[lmfFreq], t[lmfQ], t[lfGain],
                     t[lfFreq], t[hpf]};
  const float* g = &goal.hfG;
  float* cur = &eqCur.hfG;
  bool moved = false;
  for (int i = 0; i < 11; ++i)
  {
    const float d = g[i] - cur[i];
    if (std::abs(d) > 1e-4f * (1.f + std::abs(g[i])))
    {
      cur[i] += force ? d : eqSmoothA * d;
      moved = true;
    }
    else cur[i] = g[i];
  }
  hpfOn = !hpfOff(t[hpf]);
  if (!(moved || force || eqDirty)) return;
  eqDirty = false;

  const float sr = osRate;
  const bool G = eqTypeIdx == kEqG;
  auto A = [](float db) { return std::pow(10.f, db / 40.f); };
  auto qProp = [G](float q, float db) { return G ? q * (0.55f + 0.75f * std::abs(db) / 15.f) : q; };
  const float kShelf = G ? 1.f / 1.1f : 1.41421356f;
  const float kBellShelf = 1.f / 0.9f;

  hpfC = ml::Hipass<float>::makeCoeffs({std::max(eqCur.hpf, 10.f) / sr, 1.f});
  for (auto& k : ch) k.hpf1.set(std::max(eqCur.hpf, 10.f), sr);
  if (scHpfIdx > 0) scHpfC = ml::Hipass<float>::makeCoeffs({scHpfHz(scHpfIdx) / sr, 1.41421356f});

  lfShelfC = ml::LoShelf<float>::makeCoeffs({eqCur.lfF / sr, kShelf, A(eqCur.lfG)});
  lfBellC = ml::Bell<float>::makeCoeffs({eqCur.lfF / sr, kBellShelf, A(eqCur.lfG)});
  hfShelfC = ml::HiShelf<float>::makeCoeffs({eqCur.hfF / sr, kShelf, A(eqCur.hfG)});
  hfBellC = ml::Bell<float>::makeCoeffs({eqCur.hfF / sr, kBellShelf, A(eqCur.hfG)});
  lmfC = ml::Bell<float>::makeCoeffs({eqCur.lmfF / sr, 1.f / qProp(eqCur.lmfQ, eqCur.lmfG), A(eqCur.lmfG)});
  hmfC = ml::Bell<float>::makeCoeffs({eqCur.hmfF / sr, 1.f / qProp(eqCur.hmfQ, eqCur.hmfG), A(eqCur.hmfG)});
}

// ---------------------------------------------------------------------------
void Engine::process(float* L, float* R, int n)
{
  if (!prepared) prepare(baseRate);
  configure(false);
  for (int pos = 0; pos < n; pos += kChunk)
    processChunk(L + pos, R + pos, std::min(kChunk, n - pos));
}

void Engine::processChunk(float* L, float* R, int n)
{
  updateEq(false);
  float* io[2] = {L, R};
  const int N = n * osFactor;
  const bool hfAsBell = target[hfBell] >= 0.5f, lfAsBell = target[lfBell] >= 0.5f;

  // input meters + upsampling
  for (int c = 0; c < 2; ++c)
  {
    auto& k = ch[size_t(c)];
    float pk = 0.f;
    for (int i = 0; i < n; ++i) pk = std::max(pk, std::abs(io[c][i]));
    storeMax(live.inPeak[c], pk);
    if (osFactor == 1) std::memcpy(k.os.data(), io[c], sizeof(float) * size_t(n));
    else if (osFactor == 2) k.upA.process(io[c], k.os.data(), n);
    else
    {
      k.upA.process(io[c], k.os2.data(), n);
      k.upB.process(k.os2.data(), k.os.data(), 2 * n);
    }
  }

  const float a = smoothA;
  float grMax = 0.f, levelMax = -120.f, clipMax = 0.f;
  for (int i = 0; i < N; ++i)
  {
    const float tg = trimG.step(a), dg = driveG.step(a), th = thr.step(a), mk = makeup.step(a), mx = mix.step(a);
    const float hg = hxDriveG.step(a), sf = satFeed.step(a), df = dryFeed.step(a), og = outG.step(a);
    const float cv = ceilV.step(a);

    float v[2], sc[2];
    for (int c = 0; c < 2; ++c)
    {
      auto& k = ch[size_t(c)];
      float x = k.receiver.process(k.os[size_t(i)] * kVoltsPerFs * tg);
      if (noiseOn) x += noiseAmp * k.noiseColour.lp(k.noise.nextFrame());
      if (hpfOn) x = k.hpf2.nextFrame(k.hpf1.hp(x), hpfC);
      if (eqOn)
      {
        x = lfAsBell ? k.lfBell.nextFrame(x, lfBellC) : k.lfShelf.nextFrame(x, lfShelfC);
        x = k.lmf.nextFrame(x, lmfC);
        x = k.hmf.nextFrame(x, hmfC);
        x = hfAsBell ? k.hfBell.nextFrame(x, hfBellC) : k.hfShelf.nextFrame(x, hfShelfC);
      }
      // class A transistor drive (level compensated: DRIVE sets the colour)
      const float lin = x;
      x = k.drive.process(x * dg) / dg;
      k.driveHeat += 0.002f * (std::abs(x - lin) / (std::abs(lin) + 0.05f) - k.driveHeat);
      v[c] = x;
      sc[c] = scHpfIdx > 0 ? k.scHpf.nextFrame(x, scHpfC) : x;
    }

    float gr = 0.f;
    if (compOn)
    {
      const double V = det.process(sc[0], sc[1], th);
      gr = float(BusCompDetector::grDb(double(cvFilter.lp(float(V)))));
      grMax = std::max(grMax, gr);
      levelMax = std::max(levelMax, float(det.level()) * kDbPerNeper + th);
    }

    for (int c = 0; c < 2; ++c)
    {
      auto& k = ch[size_t(c)];
      float x = v[c];
      if (compOn)
      {
        const float wet = k.vca.process(x, mk + k.tolMakeup - gr * (1.f + k.tolGr));
        x += mx * (wet - x);
      }
      x = k.lineAmp.process(x);
      if (hxOn) x = k.hx.process(x, hg, masIdx, satOn, hexOn, curveOn, sf, df);
      x *= og;
      if (clipOn)
      {
        const float y = railClip(x, cv, 0.9f);
        if (std::abs(x) > 1e-6f) clipMax = std::max(clipMax, -gainToDb(std::abs(y) / std::abs(x)));
        x = y;
      }
      k.os[size_t(i)] = x / kVoltsPerFs;
    }
  }

  // decimation + output meters + exact ceiling (the decimation filter may
  // overshoot the clipped peaks by a fraction of a dB)
  const float ceilLin = ceilV.cur / kVoltsPerFs;
  for (int c = 0; c < 2; ++c)
  {
    auto& k = ch[size_t(c)];
    if (osFactor == 1) std::memcpy(io[c], k.os.data(), sizeof(float) * size_t(n));
    else if (osFactor == 2) k.downA.process(k.os.data(), io[c], n);
    else
    {
      const float t0 = k.os[size_t(N - 2)], t1 = k.os[size_t(N - 1)];
      std::memmove(k.os.data() + 2, k.os.data(), sizeof(float) * size_t(N - 2));
      k.os[0] = k.delay4[0];
      k.os[1] = k.delay4[1];
      k.delay4 = {t0, t1};
      k.downB.process(k.os.data(), k.os2.data(), 2 * n);
      k.downA.process(k.os2.data(), io[c], n);
    }
    float pk = 0.f;
    for (int i = 0; i < n; ++i)
    {
      if (clipOn) io[c][i] = clampf(io[c][i], -ceilLin, ceilLin);
      pk = std::max(pk, std::abs(io[c][i]));
    }
    storeMax(live.outPeak[c], pk);
  }

  live.grDb.store(grMax, std::memory_order_relaxed);
  live.levelDb.store(compOn ? levelMax : -120.f, std::memory_order_relaxed);
  storeMax(live.clipDb, clipMax);
  live.driveHeat.store(std::max(ch[0].driveHeat, ch[1].driveHeat), std::memory_order_relaxed);
  live.hxHeat.store(hxOn ? std::max(ch[0].hx.heat, ch[1].hx.heat) : 0.f, std::memory_order_relaxed);
}

} // namespace mfx
