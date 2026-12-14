#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace clp
{

// The reference peaks at 0 dBFS. Straight up to there, then a soft knee: Level
// above 0 dB and the peaks drawn by Variation never go over +2 dBFS.
static inline double outputStage(double x)
{
  const double a = std::abs(x);
  if (a <= 1.05) return x;
  const double y = 1.05 + 0.2 * std::tanh((a - 1.05) / 0.2);
  return x < 0. ? -y : y;
}

Engine::Engine() { loadDefaults(); }

void Engine::loadDefaults()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = double(defs[i].def);
}

void Engine::prepare(double sampleRate)
{
  sr = sampleRate;
  gainCoef = 1. - std::exp(-1. / (0.005 * sr));
  reset();
}

void Engine::reset()
{
  for (auto& v : voices) v = Hit();
  gainInit = false;
  sincePos = -1;
}

// host parameters travel as normalised floats: within rounding of the default,
// it is the default, and the hit is the reference to the sample
Settings Engine::settingsOf(const std::array<double, kNumParams>& v)
{
  auto snap = [](double x, double to) { return std::abs(x - to) < 1e-3 ? to : x; };
  Settings s;
  s.tone = std::exp2(snap(v[tone], 0.) / 12.);
  s.airDb = snap(v[air], 0.);
  s.hands = std::clamp(int(std::lround(v[hands])), 1, kMaxHands);
  s.spacing = std::clamp(snap(v[spacing], 100.) / 100., 0.25, 4.);
  s.decay = std::clamp(snap(v[decay], 100.) / 100., 0.25, 4.);
  s.variation = std::clamp(snap(v[variation], 0.) / 100., 0., 1.);
  return s;
}

void Engine::hit(double velocity)
{
  Hit* target = &voices[0];
  for (auto& v : voices)
  {
    v.choke();
    if (!v.active() || (target->active() && v.age < target->age)) target = &v;
  }
  ++stamp;
  target->age = stamp;
  target->start(settingsOf(p), std::clamp(velocity, 0., 1.), sr, uint64_t(stamp) * 0x9E3779B9ull);
  sincePos = 0;
  live.triggers.fetch_add(1, std::memory_order_relaxed);
}

void Engine::process(float* outL, float* outR, int n)
{
  double l[kChunk], r[kChunk];
  for (int done = 0; done < n;)
  {
    const int len = std::min(kChunk, n - done);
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
  const double target = std::pow(10., p[level] / 20.);
  if (!gainInit)
  {
    gain = target;
    gainInit = true;
  }
  std::fill(outL, outL + n, 0.);
  for (auto& v : voices)
    if (v.active()) v.render(outL, n);
  double peak = 0.;
  for (int i = 0; i < n; ++i)
  {
    gain += gainCoef * (target - gain);
    const double y = outputStage(outL[i] * gain);
    outL[i] = outR[i] = y;
    peak = std::max(peak, std::abs(y));
    if (++scopeDecim >= 2)
    {
      scopeDecim = 0;
      const int sp = live.scopePos.load(std::memory_order_relaxed);
      live.scope[size_t(sp & (LiveState::kScopeSize - 1))].store(y, std::memory_order_relaxed);
      live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
    }
  }
  double env = 0.;
  for (auto& v : voices)
    if (v.active() && v.age == stamp) env = v.level();
  if (env <= 0.) sincePos = -1;
  else if (sincePos >= 0) sincePos += n;
  live.since.store(sincePos < 0 ? -1. : double(sincePos) / sr, std::memory_order_relaxed);
  live.env.store(env, std::memory_order_relaxed);
  live.peak.store(std::max(peak, live.peak.load(std::memory_order_relaxed) * 0.97), std::memory_order_relaxed);
}

} // namespace clp
