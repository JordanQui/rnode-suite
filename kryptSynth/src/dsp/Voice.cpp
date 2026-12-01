#include "Voice.h"

#include <algorithm>

namespace krypt
{

static inline int ip(float v) { return int(std::lround(v)); }
static inline float cosPi(float x) { return sin2pi(0.5f * x + 0.25f); }

void Voice::prepare(float sr, uint32_t seed)
{
  hostSr = sr;
  rng.s = seed | 1u;
  reset();
}

void Voice::reset()
{
  stage = kIdle;
  sample = nullptr;
  pad = note = -1;
  gateHeld = false;
  env = 0.f;
  for (auto& g : grains) g.active = false;
  for (auto& f : flt) f.reset();
  sourceDone = true;
}

double Voice::shownPos() const
{
  if (sample == nullptr || sample->length <= 0) return -1.0;
  const double v = std::clamp(playhead, 0.0, double(sample->length - 1));
  return toReal(v) / double(sample->length);
}

// raised cosine ramps around a flat top: rises over [0, a], flat to h, falls
// over [h, h + a]. With a hop of h the ramps of two grains sum to one.
float Voice::window(const Grain& g)
{
  if (g.t < g.a) return 0.5f - 0.5f * cosPi(g.t * g.invA);
  if (g.t < g.h) return 1.f;
  const float x = (g.t - g.h) * g.invA;
  return x >= 1.f ? 0.f : 0.5f + 0.5f * cosPi(x);
}

// reads inside the selection only; an edge inside the sample gets a 1.5 ms
// fade so that END (or START) cuts without a click
void Voice::readAt(int level, double virt, float& l, float& r) const
{
  if (virt < loV || virt > hiV)
  {
    l = r = 0.f;
    return;
  }
  const double real = reversed ? double(sample->length - 1) - virt : virt;
  sample->read(level, real / double(1 << level), l, r);
  float g = 1.f;
  if (taperLo) g = std::min(g, float((virt - loV) * invFade));
  if (taperHi) g = std::min(g, float((hiV - virt) * invFade));
  if (g < 1.f)
  {
    l *= g;
    r *= g;
  }
}

// ---------------------------------------------------------------------------

void Voice::start(const VoiceCtx& c, int pd, int nt, const SampleData* s, float vel)
{
  const float* p = c.p;
  pad = pd;
  note = nt;
  sample = s;
  velocity = clampf(vel, 0.f, 1.f);
  stage = kPlay;
  sourceDone = false;
  firstGrain = true;
  lifeSamples = 0;
  spawned = 0;
  gateHeld = false;
  for (auto& g : grains) g.active = false;

  // Krypt Rnge / Phs: the phase turns the velocity curve; 0 = louder hits push
  // the value up, 180 deg = down, 90 deg = mid velocities go furthest
  for (int d = 0; d < kNumDyn; ++d)
    velMod[size_t(d)] = p[modRange(d)] / 100.f * 0.5f
                        * -std::cos(kPi * velocity + kPi * p[modPhase(d)] / 100.f);

  const int base = padParam(pd, 0);
  const float* lm = c.lfoMod + pd * kNumDyn;
  for (int d = 0; d < kNumDyn; ++d)
    dyn[size_t(d)] = clampf(normOf(base + d, p[base + d]) + velMod[size_t(d)] + lm[d], 0.f, 1.f);

  mode = std::clamp(ip(p[base + pf_mode]), 0, 2);
  reversed = ip(p[base + pf_reverse]) != 0;

  // the selection START .. END (in the real sample), then in the playing
  // direction: REVERSE plays it from END down to START
  const double len = double(s->length);
  const auto rg = playRegion(normOf(base + pf_start, p[base + pf_start]), normOf(base + pf_end, p[base + pf_end]),
                             dyn[kDynStart], mode, ip(p[base + pf_slices]), 0.005 * s->sampleRate / len);
  const double loR = std::min(rg.lo * len, len - 1.0), hiR = std::min(rg.hi * len, len - 1.0);
  loV = reversed ? (len - 1.0) - hiR : loR;
  hiV = reversed ? (len - 1.0) - loR : hiR;
  invFade = 1.0 / std::min(0.0015 * s->sampleRate, std::max(1.0, (hiV - loV) * 0.25));
  taperLo = loV > 0.5;
  taperHi = hiV < len - 1.5;
  // a negative speed plays the selection backwards, from its end
  playhead = nativeOf(base + pf_speed, dyn[kDynSpeed]) < 0.f ? hiV : loV;

  // a start inside the sample gets a 1 ms ramp, the beginning keeps its attack
  const bool inside = toReal(playhead) > 1.0;
  attackGain = inside ? 0.f : 1.f;
  attackInc = 1.f / std::max(1.f, 0.001f * hostSr);
  env = 1.f;
  fenvLevel = 1.f;
  for (auto& f : flt) f.reset();
  lastG = -1.f;
  gainSm = -1.f;
  countdown = 0.0;
}

void Voice::choke()
{
  if (stage == kIdle) return;
  stage = kRelease;
  relCoef = std::exp(-6.9f / (0.003f * hostSr));
}

void Voice::release()
{
  if (stage != kPlay) return;
  stage = kRelease;
  relCoef = std::exp(-6.9f / (0.03f * hostSr));
}

// ---------------------------------------------------------------------------

void Voice::spawn(int at, double pos, float rate, float h, float a, bool flatStart)
{
  Grain* g = nullptr;
  for (auto& q : grains)
    if (!q.active)
    {
      g = &q;
      break;
    }
  if (g == nullptr) return; // grain size jumped down a lot: this one is skipped
  g->pos = pos;
  g->rate = rate;
  g->a = a;
  g->h = h;
  g->invA = 1.f / a;
  g->t = flatStart ? a : 0.f;
  g->startAt = at;
  g->active = true;
  ++spawned;
}

void Voice::renderGrains(int n, float* L, float* R)
{
  for (auto& g : grains)
  {
    if (!g.active) continue;
    const float as = std::abs(g.rate);
    // pitched up grains read the band limited mip levels
    const int level = as <= 1.25f ? 0 : (as <= 2.5f ? 1 : 2);
    const float end = g.h + g.a;
    for (int i = g.startAt; i < n; ++i)
    {
      const float w = window(g);
      float l, r;
      readAt(level, g.pos, l, r);
      L[i] += l * w;
      R[i] += r * w;
      g.pos += double(g.rate);
      g.t += 1.f;
      if (g.t >= end)
      {
        g.active = false;
        break;
      }
    }
    g.startAt = 0;
  }
}

void Voice::render(const VoiceCtx& c, float* dryL, float* dryR, float* sendL, float* sendR, bool& sent)
{
  if (stage == kIdle || sample == nullptr) return;
  const float* p = c.p;
  const int n = c.n;
  const float sr = hostSr;
  const int base = padParam(pad, 0);
  const float* lm = c.lfoMod + pad * kNumDyn;
  const auto& s = *sample;

  // --- dynamic parameters: pad value + velocity (drawn at the trigger) + LFOs --
  for (int d = 1; d < kNumDyn; ++d)
    dyn[size_t(d)] = clampf(normOf(base + d, p[base + d]) + velMod[size_t(d)] + lm[d], 0.f, 1.f);
  auto nat = [&](int d) { return nativeOf(base + d, dyn[size_t(d)]); };
  const float semis = nat(kDynPitch) + p[tune];
  const float speed = nat(kDynSpeed) / 100.f;
  const float grainSec = grainSeconds(nat(kDynGrain));
  const float pan = nat(kDynPan) / 100.f;
  const float cutHz = cutoffHz(nat(kDynCutoff));
  const float send = nat(kDynSend) / 100.f;

  const double len = double(s.length);
  const double srRatio = s.sampleRate / double(sr);
  const double pitchRatio = std::exp2(double(semis) / 12.0);
  double headRate = double(speed) * srRatio;
  float grainRate = float(pitchRatio * srRatio);
  if (mode == kModeTape) headRate = double(speed) * pitchRatio * srRatio;
  else if (mode == kModeSlice)
  {
    double beats = loopBeatsOf(ip(p[base + pf_bars]));
    if (beats <= 0.0) beats = autoLoopBeats(s.seconds());
    const double loopSec = beats * 60.0 / std::max(c.bpm, 20.0);
    headRate = double(speed) * len / (loopSec * double(sr));
  }

  // --- source ---------------------------------------------------------------------
  std::fill(srcL, srcL + n, 0.f);
  std::fill(srcR, srcR + n, 0.f);
  if (mode == kModeTape)
  {
    const double ar = std::abs(headRate);
    const int level = ar <= 1.25 ? 0 : (ar <= 2.5 ? 1 : 2);
    for (int i = 0; i < n && !sourceDone; ++i)
    {
      readAt(level, playhead, srcL[i], srcR[i]);
      playhead += headRate;
      if (playhead > hiV || playhead < loV) sourceDone = true;
    }
  }
  else
  {
    // hop and ramps in whole samples: the overlaps sum exactly to one
    const float h = std::max(16.f, std::round(grainSec * sr * 0.5f));
    const float a = std::clamp(std::round(p[smooth] / 100.f * h), std::min(h, std::round(0.0005f * sr)), h);
    const float pj = pitchJitterSemis(p[pitchJitter]);
    const double tj = double(timeJitterSeconds(p[timeJitter])) * s.sampleRate;
    for (int i = 0; i < n && !sourceDone; ++i)
    {
      if (firstGrain)
      {
        // the first grain starts at full level: the attack stays intact
        spawn(i, playhead, grainRate, h, a, true);
        firstGrain = false;
        countdown = double(h - a);
      }
      else if ((countdown -= 1.0) <= 0.0)
      {
        const double pos = playhead + (tj > 0.0 ? tj * double(rng.bipolar()) : 0.0);
        const float rate = pj > 0.f ? grainRate * std::exp2(pj * rng.bipolar() / 12.f) : grainRate;
        spawn(i, pos, rate, h, a, false);
        countdown += double(h);
      }
      playhead += headRate;
      if (playhead > hiV || playhead < loV) sourceDone = true;
    }
    renderGrains(n, srcL, srcR);
  }
  bool grainsOn = false;
  for (const auto& g : grains) grainsOn = grainsOn || g.active;

  // --- filter (12 dB, its own decay envelope) ------------------------------------
  const float fdec = fdecaySeconds(p[base + pf_fdecay]);
  const float fOct = fenvOctaves(p[base + pf_fenv]);
  const float fe0 = fenvLevel;
  fenvLevel *= std::exp(-6.9f * float(n) / (fdec * sr));
  const float baseOct = std::log2(cutHz);
  const float oct0 = baseOct + fOct * fe0, oct1 = baseOct + fOct * fenvLevel;
  const float res = p[base + pf_reso] / 100.f;
  const float g1 = SvfLowpass::gOf(std::exp2(oct1), sr);
  const float g0 = lastG < 0.f ? SvfLowpass::gOf(std::exp2(oct0), sr) : lastG;
  const float k1 = SvfLowpass::kOf(res), k0 = lastG < 0.f ? k1 : lastK;
  lastG = g1;
  lastK = k1;
  static const float kOpen = std::log2(19000.f);
  const bool bypass = std::min(oct0, oct1) >= kOpen && res < 0.005f;

  // --- amp, pan, level, send ---------------------------------------------------------
  const float decayV = p[base + pf_decay];
  const bool hold = decayHold(decayV);
  const float decCoef = hold ? 1.f : std::exp(-6.9f / (decaySeconds(decayV) * sr));
  const float lv = p[base + pf_level] / 100.f;
  const float vs = p[velLevel] / 100.f;
  const float gain = lv * lv * (1.f - vs + vs * velocity) * (ip(p[normalize]) != 0 ? s.normGain : 1.f);
  if (gainSm < 0.f)
  {
    gainSm = gain;
    panSm = pan;
    sendSm = send;
  }
  const float inv = 1.f / float(n);
  const float dGain = (gain - gainSm) * inv, dPan = (pan - panSm) * inv, dSend = (send - sendSm) * inv;
  const bool sends = send > 0.f || sendSm > 0.f;
  for (int i = 0; i < n; ++i)
  {
    if (attackGain < 1.f) attackGain = std::min(1.f, attackGain + attackInc);
    env *= stage == kPlay ? decCoef : relCoef;
    const float t = float(i + 1) * inv;
    const float g = g0 + (g1 - g0) * t, k = k0 + (k1 - k0) * t;
    float l = flt[0].process(srcL[i], g, k);
    float r = flt[1].process(srcR[i], g, k);
    if (bypass)
    {
      l = srcL[i];
      r = srcR[i];
    }
    gainSm += dGain;
    panSm += dPan;
    sendSm += dSend;
    const float a = env * attackGain * gainSm;
    const float gl = std::min(1.f, 1.f - panSm) * a, gr = std::min(1.f, 1.f + panSm) * a;
    l *= gl;
    r *= gr;
    dryL[i] += l;
    dryR[i] += r;
    if (sends)
    {
      sendL[i] += l * sendSm;
      sendR[i] += r * sendSm;
    }
  }
  gainSm = gain;
  panSm = pan;
  sendSm = send;
  if (sends) sent = true;

  // --- end of the voice -----------------------------------------------------------
  lifeSamples += n;
  if (hold && stage == kPlay && lifeSamples > int64_t(60.f * sr)) release(); // HOLD never drones forever
  if ((sourceDone && !grainsOn) || env < 1e-4f)
  {
    stage = kIdle;
    for (auto& gr : grains) gr.active = false;
    sample = nullptr;
  }
}

} // namespace krypt
