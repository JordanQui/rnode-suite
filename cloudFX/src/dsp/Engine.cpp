#include "Engine.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#include "clouds/dsp/granular_processor.h"

namespace cld
{

namespace
{
// memories of the module (clouds.cc): block_mem (SRAM) and block_ccm (CCM)
constexpr size_t kLargeBytes = 118784;
constexpr size_t kSmallBytes = 65536 - 128;

// one-pole coefficients of the module's CvScaler, applied once per block of
// 32 frames at 32 kHz (cv_scaler.cc)
constexpr float kSmoothPosition = 0.05f;
constexpr float kSmoothDensity = 0.01f;
constexpr float kSmoothSize = 0.01f;
constexpr float kSmoothPitch = 0.01f;
constexpr float kSmoothTexture = 0.01f;
constexpr float kSmoothBlend = 0.05f;

constexpr float kHalfPi = 1.5707963267948966f;
} // namespace

// GranularProcessor has an empty constructor and Init() leaves some members
// (freeze_lp_, silence_, the parameters) unset: the object is built on zeroed
// storage, like the VCV Rack port does
static clouds::GranularProcessor* newProcessor()
{
  void* mem = ::operator new(sizeof(clouds::GranularProcessor));
  std::memset(mem, 0, sizeof(clouds::GranularProcessor));
  return new (mem) clouds::GranularProcessor;
}

Engine::Engine()
    : proc(nullptr), memLarge(kLargeBytes, 0), memSmall(kSmallBytes, 0)
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
  proc.reset(newProcessor());
  prepare(48000.0);
}

Engine::~Engine()
{
  if (auto* pr = proc.release())
  {
    pr->~GranularProcessor();
    ::operator delete(pr);
  }
}

void Engine::setAll(const float* values)
{
  for (size_t i = 0; i < p.size(); ++i) p[i] = values[i];
}

double Engine::bufferSeconds(int q)
{
  const bool mono = (q & 1) != 0, lofi = (q & 2) != 0;
  // stereo: each channel gets the small memory; mono: the large one
  const double bytes = mono ? double(kLargeBytes) : double(kSmallBytes);
  const double samples = lofi ? bytes : bytes / 2.0; // 8 bit mu-law / 16 bit
  return samples / (lofi ? kCloudsRate / 2.0 : kCloudsRate);
}

void Engine::prepare(double sampleRate)
{
  hostSr = sampleRate > 0.0 ? sampleRate : 48000.0;
  down.prepare(hostSr, kCloudsRate);
  up.prepare(kCloudsRate, hostSr);
  latency = measureChainDelay(0);
  dryL.assign(size_t(latency + 1), 0.f);
  dryR.assign(size_t(latency + 1), 0.f);
  lineAmp.setRate(float(hostSr));
  ampCapW = float(1.0 - std::exp(-2.0 * 3.14159265358979 * 5.0 / hostSr));
  reset();
}

void Engine::reset()
{
  std::fill(memLarge.begin(), memLarge.end(), uint8_t(0));
  std::fill(memSmall.begin(), memSmall.end(), uint8_t(0));
  proc->~GranularProcessor();
  std::memset(static_cast<void*>(proc.get()), 0, sizeof(clouds::GranularProcessor));
  new (proc.get()) clouds::GranularProcessor;
  proc->Init(memLarge.data(), memLarge.size(), memSmall.data(), memSmall.size());
  proc->set_silence(false);
  proc->set_bypass(false);
  appliedMode = appliedQuality = -1;
  applyModeQuality();
  proc->Prepare();

  resetChain();
  std::fill(dryL.begin(), dryL.end(), 0.f);
  std::fill(dryR.begin(), dryR.end(), 0.f);
  dryPos = 0;
  lineAmp.reset();
  ampCap[0] = ampCap[1] = 0.f;
  underrunCount = 0;
  smoothInit = false;
  mixState = getParam(dryWet) * 0.01f;
  inGainState = std::pow(10.f, getParam(inGain) / 20.f);
  outGainState = std::pow(10.f, getParam(output) / 20.f);
  viewAcc = 0.0;
  viewPeak = 0.f;
  for (auto& v : live.view) v.store(0.f, std::memory_order_relaxed);
  live.viewHead = 0;
}

void Engine::resetChain()
{
  down.reset();
  up.reset();
  fifoFill = 0;
  // headroom: the output converter never waits for the next block
  for (int k = 0; k < kPrefill; ++k) up.push(0.f, 0.f);
}

// host sample in -> (down) -> blocks of 32 frames at 32 kHz -> (up) -> host
// sample out. The delay is constant: kPrefill frames + the two filters.
template <class Block>
void Engine::chain(float inL, float inR, float& outL, float& outR, Block&& block)
{
  down.push(inL, inR);
  while (down.needed() == 0)
  {
    auto& f = fifo[size_t(fifoFill)];
    down.pull(f.l, f.r);
    if (++fifoFill == kBlock)
    {
      block(fifo);
      for (const auto& o : fifo) up.push(o.l, o.r);
      fifoFill = 0;
    }
  }
  if (up.needed() == 0)
    up.pull(outL, outR);
  else
  {
    outL = outR = 0.f;
    ++underrunCount;
  }
}

// an impulse through the converters with an identity block
int Engine::measureChainDelay(int impulseAt)
{
  resetChain();
  const int kLen = impulseAt + 4096;
  int best = 0;
  float bestV = 0.f;
  for (int i = 0; i < kLen; ++i)
  {
    float l = 0.f, r = 0.f;
    chain(i == impulseAt ? 1.f : 0.f, 0.f, l, r, [](std::array<Frame, kBlock>&) {});
    if (std::abs(l) > bestV)
    {
      bestV = std::abs(l);
      best = i - impulseAt;
    }
  }
  resetChain();
  return best;
}

void Engine::applyModeQuality()
{
  const int m = std::clamp(int(std::lround(getParam(mode))), 0, kNumModes - 1);
  const int q = std::clamp(int(std::lround(getParam(quality))), 0, kNumQualities - 1);
  if (m != appliedMode)
  {
    proc->set_playback_mode(clouds::PlaybackMode(m));
    appliedMode = m;
  }
  if (q != appliedQuality)
  {
    proc->set_quality(q);
    appliedQuality = q;
    // a new quality empties the memories (the module does the same)
    viewAcc = 0.0;
    viewPeak = 0.f;
    for (auto& v : live.view) v.store(0.f, std::memory_order_relaxed);
  }
  live.mode.store(m, std::memory_order_relaxed);
  live.quality.store(q, std::memory_order_relaxed);
  live.bufferSeconds.store(float(bufferSeconds(q)), std::memory_order_relaxed);
}

// one block of the module: pots, Clouds, then its background task
void Engine::runBlock()
{
  applyModeQuality();

  const float tPos = getParam(position) * 0.01f, tSize = getParam(size) * 0.01f, tPitch = getParam(pitch);
  const float tDensity = getParam(density) * 0.01f, tTexture = getParam(texture) * 0.01f;
  const float tSpread = getParam(spread) * 0.01f, tFeedback = getParam(feedback) * 0.01f;
  const float tReverb = getParam(reverb) * 0.01f;
  if (!smoothInit)
  {
    sPos = tPos, sSize = tSize, sPitch = tPitch, sDensity = tDensity, sTexture = tTexture;
    sSpread = tSpread, sFeedback = tFeedback, sReverb = tReverb;
    smoothInit = true;
  }
  sPos += kSmoothPosition * (tPos - sPos);
  sSize += kSmoothSize * (tSize - sSize);
  sPitch += kSmoothPitch * (tPitch - sPitch);
  sDensity += kSmoothDensity * (tDensity - sDensity);
  sTexture += kSmoothTexture * (tTexture - sTexture);
  sSpread += kSmoothBlend * (tSpread - sSpread);
  sFeedback += kSmoothBlend * (tFeedback - sFeedback);
  sReverb += kSmoothBlend * (tReverb - sReverb);

  auto* pr = proc->mutable_parameters();
  pr->position = std::clamp(sPos, 0.f, 1.f);
  pr->size = std::clamp(sSize, 0.f, 1.f);
  pr->pitch = std::clamp(sPitch, -48.f, 48.f);
  pr->density = std::clamp(sDensity, 0.f, 1.f);
  pr->texture = std::clamp(sTexture, 0.f, 1.f);
  pr->dry_wet = 1.f; // the mix is done at the host rate
  pr->stereo_spread = std::clamp(sSpread, 0.f, 1.f);
  pr->feedback = std::clamp(sFeedback, 0.f, 1.f);
  pr->reverb = std::clamp(sReverb, 0.f, 1.f);
  const bool frozen = getParam(freeze) > 0.5f;
  pr->freeze = frozen;
  // a trigger lasts one block, like the module's trigger input
  bool trig = false;
  if (int t = pendingTriggers.load(std::memory_order_relaxed); t > 0)
  {
    pendingTriggers.fetch_sub(1, std::memory_order_relaxed);
    trig = true;
    live.triggers.fetch_add(1, std::memory_order_relaxed);
  }
  pr->trigger = trig;
  pr->gate = gate || trig;

  // 16-bit frames, like the codec
  clouds::ShortFrame in[kBlock], out[kBlock];
  const bool writes = !frozen && appliedMode != kSpectral;
  const double spc = bufferSeconds(appliedQuality) * kCloudsRate / double(LiveState::kView);
  for (int i = 0; i < kBlock; ++i)
  {
    const float l = fifo[size_t(i)].l, r = fifo[size_t(i)].r;
    if (std::abs(l) >= 1.f || std::abs(r) >= 1.f) ++clipCount;
    in[i].l = short(std::lround(std::clamp(l, -1.f, 1.f) * 32767.f));
    in[i].r = short(std::lround(std::clamp(r, -1.f, 1.f) * 32767.f));
    if (writes)
    {
      viewPeak = std::max(viewPeak, std::max(std::abs(l), std::abs(r)));
      viewAcc += 1.0;
      if (viewAcc >= spc)
      {
        viewAcc -= spc;
        const int head = (live.viewHead.load(std::memory_order_relaxed) + 1) % LiveState::kView;
        live.view[size_t(head)].store(std::min(viewPeak, 1.f), std::memory_order_relaxed);
        live.viewHead.store(head, std::memory_order_relaxed);
        viewPeak = 0.f;
      }
    }
  }
  proc->Process(in, out, size_t(kBlock));
  proc->Prepare(); // the module runs it in its main loop, between two blocks
  for (int i = 0; i < kBlock; ++i)
  {
    fifo[size_t(i)].l = float(out[i].l) / 32768.f;
    fifo[size_t(i)].r = float(out[i].r) / 32768.f;
  }

  live.frozen.store(frozen ? 1 : 0, std::memory_order_relaxed);
  live.position.store(pr->position, std::memory_order_relaxed);
  live.size.store(pr->size, std::memory_order_relaxed);
  live.pitch.store(pr->pitch, std::memory_order_relaxed);
  live.density.store(pr->density, std::memory_order_relaxed);
  live.texture.store(pr->texture, std::memory_order_relaxed);
}

void Engine::process(const float* inL, const float* inR, float* outL, float* outR, int n)
{
  const float mixTarget = std::clamp(getParam(dryWet) * 0.01f, 0.f, 1.f);
  const float inTarget = std::pow(10.f, getParam(inGain) / 20.f);
  const float outTarget = std::pow(10.f, getParam(output) / 20.f);
  const float kMix = 1.f - std::exp(-1.f / (0.02f * float(hostSr)));  // ~ the BLEND pot smoothing
  const float kGain = 1.f - std::exp(-1.f / (0.01f * float(hostSr))); // 10 ms
  const int dsize = int(dryL.size());
  float pin = peakIn, pout = peakOut;
  const float decay = std::exp(-1.f / (0.3f * float(hostSr)));
  int sp = live.scopePos.load(std::memory_order_relaxed);

  for (int c0 = 0; c0 < n; c0 += kChunk)
  {
    const int m = std::min(kChunk, n - c0);
    for (int j = 0; j < m; ++j)
    {
      const int i = c0 + j;
      const float xl = inL[i], xr = inR[i];
      // dry, delayed by the latency of the 32 kHz path
      dryL[size_t(dryPos)] = xl;
      dryR[size_t(dryPos)] = xr;
      dryPos = dryPos + 1 >= dsize ? 0 : dryPos + 1;
      chDl[j] = dryL[size_t(dryPos)];
      chDr[j] = dryR[size_t(dryPos)];

      inGainState += kGain * (inTarget - inGainState);
      outGainState += kGain * (outTarget - outGainState);
      mixState += kMix * (mixTarget - mixState);
      const float gl = xl * inGainState, gr = xr * inGainState;
      pin = std::max(pin * decay, std::max(std::abs(gl), std::abs(gr)));

      chain(gl, gr, chWl[j], chWr[j], [this](std::array<Frame, kBlock>&) { runBlock(); });

      // equal-power dry / wet (the module's sin / cos law, unity at both ends)
      if (mixState != mixAt) // only while the knob moves
      {
        mixAt = mixState;
        mixDryG = std::cos(mixState * kHalfPi);
        mixWetG = std::sin(mixState * kHalfPi);
      }
      chDryG[j] = mixDryG;
      chWetG[j] = mixWetG;
      chOutG[j] = outGainState;
    }
    // the wet signal leaves through the line amplifier (LineAmp.h), at the
    // drive of Analog Character 100 of the instruments
    lineAmp.process(chWl, chWr, m, 2.f);
    for (int j = 0; j < m; ++j)
    {
      // output capacitor of the amplifier: its asymmetry rectifies
      chWl[j] -= ampCap[0];
      chWr[j] -= ampCap[1];
      ampCap[0] += ampCapW * chWl[j];
      ampCap[1] += ampCapW * chWr[j];
      const float ol = (chDl[j] * chDryG[j] + chWl[j] * chWetG[j]) * chOutG[j];
      const float orr = (chDr[j] * chDryG[j] + chWr[j] * chWetG[j]) * chOutG[j];
      outL[c0 + j] = ol;
      outR[c0 + j] = orr;
      pout = std::max(pout * decay, std::max(std::abs(ol), std::abs(orr)));
      live.scope[size_t(sp)].store(0.5f * (ol + orr), std::memory_order_relaxed);
      sp = (sp + 1) & (LiveState::kScopeSize - 1);
    }
  }
  live.scopePos.store(sp, std::memory_order_relaxed);
  peakIn = pin;
  peakOut = pout;
  live.peakIn.store(pin, std::memory_order_relaxed);
  live.peakOut.store(pout, std::memory_order_relaxed);
  live.clips.store(clipCount, std::memory_order_relaxed);
}

void Engine::processBypassed(const float* inL, const float* inR, float* outL, float* outR, int n)
{
  const int dsize = int(dryL.size());
  for (int i = 0; i < n; ++i)
  {
    const float xl = inL[i], xr = inR[i];
    dryL[size_t(dryPos)] = xl;
    dryR[size_t(dryPos)] = xr;
    dryPos = dryPos + 1 >= dsize ? 0 : dryPos + 1;
    outL[i] = dryL[size_t(dryPos)];
    outR[i] = dryR[size_t(dryPos)];
  }
}

} // namespace cld
