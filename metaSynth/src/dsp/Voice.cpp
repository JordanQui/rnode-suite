#include "Voice.h"

namespace meta
{

static inline int ip(float v) { return int(std::lround(v)); }

float curveHz(float rate, float beatsPerSec)
{
  if (rateIsSync(rate)) return beatsPerSec / syncBeats(rate);
  return rateHz(rate);
}

bool deClicked(int fader)
{
  static const auto table = [] {
    std::array<bool, kNumFaders> t{};
    const auto& defs = paramDefs();
    for (int f = 0; f < kNumFaders; ++f) t[size_t(f)] = !defs[size_t(f)].stepped && defs[size_t(f)].fmt != kSemis;
    return t;
  }();
  return fader >= 0 && fader < kNumFaders && table[size_t(fader)];
}

float applyCurve(const float* p, const CurveTables* curves, int f, float phase, float& native)
{
  static const auto& defs = paramDefs();
  const auto& d = defs[size_t(f)];
  const float span = d.max - d.min;
  const float n0 = (p[f] - d.min) / span;
  float n = n0;
  const int mode = ip(p[curveParam(f, kCurveMode)]);
  if (mode != kModeOff && curves != nullptr)
  {
    const float depth = clampf(p[curveParam(f, kCurveDepth)] / 100.f, -1.f, 1.f);
    const float c = curves->read(f, phase);
    if (mode == kModeAbsolute)
    {
      // the curve replaces the fader (depth < 0: upside down), partial depth
      // = between the fader position and the curve
      const float target = depth >= 0.f ? c : 1.f - c;
      n = n0 + std::abs(depth) * (target - n0);
    }
    else
      n = n0 + depth * (c - 0.5f); // around the fader position
  }
  n = clampf(n, 0.f, 1.f);
  native = d.min + n * span;
  if (d.stepped) native = std::round(native);
  return n;
}

// ===========================================================================

void Voice::prepare(float sampleRate, uint32_t seed)
{
  rng.s = seed | 1u;
  for (int s = 0; s < 2; ++s)
  {
    auto& S = sec[s];
    S.noise.s = seed * 747796405u + 2891336453u * uint32_t(s + 1);
    S.cvCut.rng.s = seed ^ (0x85EBCA6Bu + uint32_t(s));
    S.cvLvl.rng.s = seed ^ (0xC2B2AE35u + uint32_t(s));
    for (int k = 0; k < 5; ++k) S.drift[k].rng.s = seed * 31u + 977u * uint32_t(k + 5 * s) + 1u;
    // analog tolerances: every voice's filters sit a little apart
    S.tol = 1.f + 0.012f * rng.bipolar();
    for (int k = 0; k < 5; ++k) S.jitter[k].seed = seed * 2891336453u + 747796405u * uint32_t(k + 5 * s + 1);
  }
  tol.init(seed);
  setRate(sampleRate);
}

void Voice::setRate(float sampleRate)
{
  sr = sampleRate;
  reset();
}

void Voice::reset()
{
  gate = keyHeld = false;
  env = envTarget = 0.f;
  for (auto& S : sec)
  {
    for (int k = 0; k < 3; ++k)
    {
      S.sp[k] = 0.0;
      S.inc[k] = 0.f;
    }
    S.tri.init();
    S.pls.init();
    S.clip.reset();
    S.ota.reset();
    S.mixCap = 0.f;
    S.svf.reset();
    S.cvCut.reset(0.f);
    S.cvLvl.reset(0.f);
    for (auto& l : S.l) l = 0.f;
    S.fm = S.drive = S.res = S.lvl = 0.f;
    S.driveGain = 1.f;
    S.oct = -100.f;
    S.active = false;
  }
  dist.reset();
  phase.fill(0.0);
  shownPhase.fill(0.f);
  snapControls = true;
}

void Voice::noteOn(float p, float vel, bool glideFrom, float fromPitch)
{
  if (isFree()) snapControls = true;
  targetPitch = p;
  pitch = glideFrom ? fromPitch : p;
  velocity = vel;
  gate = true;
  envTarget = 1.f;
  retrigCurves();
}

void Voice::retrigCurves() { phase.fill(0.0); }

// ---------------------------------------------------------------------------

void Voice::computeControls(const VoiceCtx& c, float dt)
{
  const float* p = c.p;
  const float k = smoothCoef(dt, kDeClickSeconds);
  for (int f = 0; f < kVoiceFaders; ++f)
  {
    float ph = 0.f;
    if (ip(p[curveParam(f, kCurveMode)]) != kModeOff)
    {
      const int trig = ip(p[curveParam(f, kCurveTrig)]);
      if (trig == kTrigFree)
        ph = float(c.freePhase[f]);
      else
      {
        double& q = phase[size_t(f)];
        ph = float(q);
        q += double(curveHz(p[curveParam(f, kCurveRate)], c.beatsPerSec)) * double(dt);
        if (trig == kTrigRetrig) q -= std::floor(q);
        else q = std::min(q, 1.0);
      }
    }
    shownPhase[size_t(f)] = ph;
    norm[size_t(f)] = applyCurve(p, c.curves, f, ph, val[size_t(f)]);
    if (deClicked(f))
    {
      auto& sm = valSm[size_t(f)];
      if (snapControls) sm.reset(val[size_t(f)]);
      val[size_t(f)] = sm.process(val[size_t(f)], k);
    }
  }
  snapControls = false;
}

bool Voice::renderSection(const VoiceCtx& c, int s, float* out, int n, float dt)
{
  const float* p = c.p;
  auto& S = sec[s];
  const float* v = val.data() + s * kSectionFaders;
  const int st = aFltType + s * kSectionSettings;
  // offsets inside a section (same order as META_SECTION_FADERS)
  enum { S1P, S2P, S3P, S1L, S2L, S3L, FM, TRIP, TRIL, PLSP, PLSW, PLSL, NOISE, DRIVE, CUT, RES, LVL, PAN };

  const float level = v[LVL] / 100.f;
  const float levelG = level * level;
  if (levelG < 1e-6f && S.cvLvl.y < 1e-5f)
  {
    S.active = false;
    return false;
  }
  S.active = true;

  // --- pitch: keyboard or drone note per oscillator (pitch matrix) ---------
  const float keyP = pitch + c.bendSemis;
  const float droneP = c.dronePitch + c.bendSemis;
  const float driftAmt = p[drift] / 100.f * 0.25f;
  const float an = c.analog;
  static const int pitchIdx[5] = {S1P, S2P, S3P, TRIP, PLSP};
  float f[5];
  for (int k = 0; k < 5; ++k)
  {
    const float base = ip(p[st + 2 + k]) ? keyP : droneP;
    float semis = base + v[pitchIdx[k]] + S.drift[k].process(dt) * driftAmt;
    if (an > 0.f) semis += float(tol.tuneSemis(an, k + 5 * s) + an * S.jitter[k].process(dt));
    f[k] = std::min(midiToHz(semis) / sr, 0.24f);
  }
  for (int k = 0; k < 3; ++k)
    if (S.inc[k] <= 0.f) S.inc[k] = f[k];

  // --- levels (audio taper) ------------------------------------------------
  static const int lvlIdx[6] = {S1L, S2L, S3L, TRIL, PLSL, NOISE};
  float lv[6];
  for (int k = 0; k < 6; ++k)
  {
    const float x = v[lvlIdx[k]] / 100.f;
    lv[k] = x * x;
  }
  const float fm = (v[FM] / 100.f) * (v[FM] / 100.f) * 1.5f; // phase modulation, in cycles
  const bool triOn = lv[3] > 0.f || S.l[3] > 0.f;
  const bool plsOn = lv[4] > 0.f || S.l[4] > 0.f;
  if (triOn) S.tri.render(BlepOscillator::kTriangle, f[3], 0.5f, c.wideBlep, S.triBuf, n);
  if (plsOn)
  {
    const float pw = 0.5f + (clampf(v[PLSW] / 100.f, 0.f, 1.f) - 0.5f) * 0.96f;
    S.pls.render(BlepOscillator::kPulse, f[4], pw, c.wideBlep, S.plsBuf, n);
  }
  const bool noiseOn = lv[5] > 0.f || S.l[5] > 0.f;
  // same level per Hz at any engine rate (reference: 4x at 48 kHz): generated
  // at a fixed amplitude, the noise lost 3 dB in the audio band each time the
  // engine rate doubled
  const float noiseGain = 0.7f * std::sqrt(sr / 192000.f);

  // --- drive / filter / level CV ----------------------------------------------
  const float d = v[DRIVE] / 100.f;
  const float driveGain = 1.f + 24.f * d * d;
  const float driveWet = std::min(1.f, d * 4.f);
  const bool driveOn = driveWet > 0.f || S.drive > 0.f;
  const int type = std::clamp(ip(p[st]), 0, 3);
  const bool keyTrack = ip(p[st + 1]) != 0;
  const float oct = std::log2(cutoffHz(v[CUT]) * S.tol * float(tol.cutFactor(an, s)))
                    + (keyTrack ? (pitch - 60.f) / 24.f : 0.f);
  const float res = clampf(v[RES] / 100.f + float(tol.resOffset(an, s)), 0.f, 1.f);
  S.mixer.setMixer(an, tol.bias[s]);
  S.vca.setVca(an, tol.bias[2 + s]);
  const float vcaGain = float(tol.gainFactor(an));
  const bool fourPole = type == kLp24;
  const float k0 = OtaLowpass::loopGain(S.res, fourPole), k1 = OtaLowpass::loopGain(res, fourPole);
  const float vintage = p[cvNoise] / 100.f;
  const float cvLp = 1.f - std::exp(-kTwoPi * 1000.f / sr);
  const float cutNoise = vintage * 0.06f; // octaves
  const float lvlNoise = vintage * 0.0012f;
  // control rate targets, ramped over the block (no staircase on fast curves)
  if (S.oct < -50.f) S.oct = oct;
  // Coupling capacitor in front of the filter input (hypothesis: 1 uF into
  // the ~47 k input network, 3.4 Hz). The mixer stage is slightly asymmetric
  // (and the drive clips), so a loud or driven section carries a DC part
  // that follows its level; the capacitor charges to it and the filter's
  // transconductors work around a shifted operating point, which comes back
  // with the 47 ms of the RC: level-dependent bias memory. Analog 0: none.
  const bool capOn = an > 0.f;
  const float capW = 1.f - std::exp(-kTwoPi * 3.39f / sr);
  if (!capOn) S.mixCap = 0.f;

  const float inv = 1.f / float(n);
  for (int i = 0; i < n; ++i)
  {
    const float t = float(i + 1) * inv;
    // sines, FM chain 3 -> 2 -> 1
    for (int k = 0; k < 3; ++k)
    {
      S.sp[k] += double(S.inc[k] + (f[k] - S.inc[k]) * t);
      if (S.sp[k] >= 1.0) S.sp[k] -= 1.0;
    }
    const float fmi = S.fm + (fm - S.fm) * t;
    const float s3 = sin2pi(float(S.sp[2]));
    const float s2 = sin2pi(float(S.sp[1]) + fmi * s3);
    const float s1 = sin2pi(float(S.sp[0]) + fmi * s2);
    auto L = [&](int k) { return S.l[k] + (lv[k] - S.l[k]) * t; };
    float x = s1 * L(0) + s2 * L(1) + s3 * L(2);
    if (triOn) x += S.triBuf[i] * L(3);
    if (plsOn) x += S.plsBuf[i] * L(4);
    if (noiseOn) x += S.noise.bipolar() * noiseGain * L(5);
    x *= 0.5f;
    if (S.mixer.on) x = float(S.mixer.process(x));

    if (driveOn)
    {
      const float wet = S.drive + (driveWet - S.drive) * t;
      const float gain = S.driveGain + (driveGain - S.driveGain) * t;
      x += wet * (0.8f * S.clip.process(x * gain) - x);
    }
    if (capOn)
    {
      x -= S.mixCap;
      S.mixCap += capW * x;
    }

    const float hz = std::exp2(S.cvCut.process(S.oct + (oct - S.oct) * t, 0.f, cutNoise, cvLp));
    float y;
    if (type <= kLp12) y = S.ota.process(x, hz, k0 + (k1 - k0) * t, fourPole, sr, c.filterOvs);
    else y = S.svf.process(x, hz, S.res + (res - S.res) * t, type == kHp, sr);

    const float g = S.cvLvl.process(S.lvl + (levelG - S.lvl) * t, 1.f / 4096.f, lvlNoise, cvLp);
    out[i] = S.vca.on ? float(S.vca.process(y)) * std::max(g, 0.f) * vcaGain : y * std::max(g, 0.f);
  }
  for (int k = 0; k < 3; ++k) S.inc[k] = f[k];
  for (int k = 0; k < 6; ++k) S.l[k] = lv[k];
  S.fm = fm;
  S.drive = driveWet;
  S.driveGain = driveGain;
  S.res = res;
  S.oct = oct;
  S.lvl = levelG;
  return true;
}

void Voice::render(const VoiceCtx& c, float* outL, float* outR, int n)
{
  const float* p = c.p;
  const float dt = float(n) / sr;
  const bool fromSilence = snapControls;
  computeControls(c, dt);

  // glide (RC, like a portamento circuit)
  const float gl = p[glide];
  if (gl <= 0.f) pitch = targetPitch;
  else
  {
    const float t = 0.002f * std::pow(1000.f, gl / 100.f);
    pitch += (targetPitch - pitch) * (1.f - std::exp(-dt * 3.f / t));
  }

  // amp envelope: RC charge towards 1.3 (fast analog-like attack), exp release
  const float envStart = env;
  if (gate)
  {
    const float tau = ampSeconds(p[ampAttack]) * float(tol.timeFactor(c.analog, 0)) / 1.466f;
    env = std::min(1.f, 1.3f + (env - 1.3f) * std::exp(-dt / tau));
  }
  else
  {
    env *= std::exp(-dt * 6.9f / (ampSeconds(p[ampRelease]) * float(tol.timeFactor(c.analog, 1))));
    if (env < 1e-4f)
    {
      env = 0.f;
      envTarget = 0.f;
    }
  }
  const float envEnd = env;
  const float vs = p[velSens] / 100.f;
  const float vg = 1.f - vs + vs * velocity;

  const float mix = clampf(c.abMix / 100.f, 0.f, 1.f);
  const float gA = std::cos(mix * kPi * 0.5f), gB = std::sin(mix * kPi * 0.5f);
  const float ring = clampf(c.ring / 100.f, 0.f, 1.f);
  const bool ringOn = ring > 0.f || lastRing > 0.f;
  const bool hasA = (gA > 1e-4f || lastMixA > 1e-4f || ringOn) && renderSection(c, 0, bufA, n, dt);
  const bool hasB = (gB > 1e-4f || lastMixB > 1e-4f || ringOn) && renderSection(c, 1, bufB, n, dt);
  if (!hasA) std::fill(bufA, bufA + n, 0.f);
  if (!hasB) std::fill(bufB, bufB + n, 0.f);

  float pan[2][2];
  for (int s = 0; s < 2; ++s)
  {
    const float pos = clampf(val[size_t(s * kSectionFaders + kSectionFaders - 1)] / 50.f, -1.f, 1.f);
    const float a = (pos + 1.f) * kPi * 0.25f;
    pan[s][0] = std::cos(a);
    pan[s][1] = std::sin(a);
  }
  const float inv = 1.f / float(n);
  if (hasA || hasB)
    for (int i = 0; i < n; ++i)
    {
      const float t = float(i + 1) * inv;
      const float amp = (envStart + (envEnd - envStart) * t) * vg;
      const float ma = lastMixA + (gA - lastMixA) * t;
      const float mb = lastMixB + (gB - lastMixB) * t;
      const float r = lastRing + (ring - lastRing) * t;
      const float aL = sec[0].panL + (pan[0][0] - sec[0].panL) * t, aR = sec[0].panR + (pan[0][1] - sec[0].panR) * t;
      const float bL = sec[1].panL + (pan[1][0] - sec[1].panL) * t, bR = sec[1].panR + (pan[1][1] - sec[1].panR) * t;
      const float a = bufA[i], b = bufB[i];
      const float rm = r > 0.f ? r * 0.7071f * fastTanh(3.f * a * b) : 0.f;
      bufA[i] = ((1.f - r) * (ma * a * aL + mb * b * bL) + rm) * amp; // left, in place
      bufB[i] = ((1.f - r) * (ma * a * aR + mb * b * bR) + rm) * amp; // right
    }
  if (hasA || hasB)
  {
    // the Evolver distortion stage, after the VCA
    dist.process(bufA, bufB, n, c.dist, sr, fromSilence);
    for (int i = 0; i < n; ++i)
    {
      outL[i] += bufA[i];
      outR[i] += bufB[i];
    }
  }
  for (int s = 0; s < 2; ++s)
  {
    sec[s].panL = pan[s][0];
    sec[s].panR = pan[s][1];
  }
  lastMixA = gA;
  lastMixB = gB;
  lastRing = ring;
}

} // namespace meta
