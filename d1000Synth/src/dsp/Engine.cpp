#include "Engine.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace d1k
{

namespace
{
// level constants (volts in the circuit <-> digital full scale)
constexpr float kBus = 0.06f;     // passive mix network: voice volts -> preamp grid volts at drive x1
constexpr float kOut = 1.f / 18.f; // preamp plate volts -> full scale
constexpr float kDirect = 1.f / 14.f;
constexpr float kSub = 16;          // control update period (engine samples)

// output amplifier: transparent below -2 dBFS, then a soft knee (as evoPlugin)
inline float outputStage(float x)
{
  const float a = std::abs(x);
  if (a <= 0.8f) return x;
  const float y = 0.8f + 0.2f * softSat((a - 0.8f) / 0.2f);
  return x < 0.f ? -y : y;
}

inline float hpCoefFor(float hz, float sr) { return std::exp(-kTwoPi * hz / sr); }

// Component spread of this unit: every voice has its own tube emission and
// LDR cells (fixed seed: the same "box" in every instance).
struct Spread
{
  double emission[3], follower[3], ldr[3][3];
};
const Spread& spread()
{
  static const Spread s = [] {
    Spread r{};
    uint32_t st = 0xD1000u;
    auto rnd = [&] {
      st = st * 1664525u + 1013904223u;
      return double(st >> 8) / double(1u << 24) * 2.0 - 1.0;
    };
    for (int v = 0; v < 3; ++v)
    {
      r.emission[v] = 1.0 + 0.08 * rnd();
      r.follower[v] = 1.0 + 0.08 * rnd();
      for (int k = 0; k < 3; ++k) r.ldr[v][k] = 1.0 + 0.012 * rnd();
    }
    return r;
  }();
  return s;
}

DrumCircuit::Design designFor(int v)
{
  DrumCircuit::Design d;
  if (v == 2)
  {
    // SNARE: "harder" - hotter bias: the plate sits lower (16 V), more gain,
    // the ring reaches the plate knee sooner (asymmetric, even harmonics)
    d.rk = 6.8e3;
  }
  return d;
}

constexpr double kNominalSupply = 44.5;

// Calibration tables are the same for every instance (same design, same
// spread): built once per process.
const DrumCircuit::Calibration& calibrationFor(int v)
{
  static DrumCircuit::Calibration cal[3];
  static std::once_flag once[3];
  std::call_once(once[v], [v] {
    DrumCircuit c;
    c.setDesign(designFor(v));
    c.tube.scale = spread().emission[v];
    c.follower.scale = spread().follower[v];
    for (int k = 0; k < 3; ++k) c.ldr[k].sens = spread().ldr[v][k];
    c.setRate(96000.0);
    c.jumpNetwork(100.0, 1.0);
    c.dcInit(kNominalSupply);
    cal[v].build(c);
  });
  return cal[v];
}
} // namespace

Engine::Engine()
{
  loadDefaults();
  for (int v = 0; v < 3; ++v)
  {
    auto& c = ring[v].circuit;
    c.setDesign(designFor(v));
    c.tube.scale = spread().emission[v];
    c.follower.scale = spread().follower[v];
    for (int k = 0; k < 3; ++k) c.ldr[k].sens = spread().ldr[v][k];
    c.cal = calibrationFor(v);
  }
  ring[2].circuit.kicker.re = 3.3e3; // the snare is hit harder
  cymbal.tube.scale = 0.95;
  snap.tube.scale = 1.05;
  noise.state = 0xC1A5u;
}

void Engine::loadDefaults()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) p[i] = defs[i].def;
}

void Engine::prepare(double sampleRate)
{
  hostSr = float(sampleRate);
  decLong.design(47, 9.0);
  decShort.design(11, 8.0);
  for (int v = 0; v < kNumVoices; ++v)
  {
    dLong[v].design(31, 8.0);
    dShort[v].design(9, 7.0);
  }
  osIndex = -1;
  applyOversampling(pi(oversampling));
}

void Engine::applyOversampling(int index)
{
  osIndex = std::clamp(index, 0, 2);
  osFactor = rnode::oversamplingFactor(double(hostSr), osIndex);
  sr = hostSr * float(osFactor);
  for (auto& r : ring) r.circuit.setRate(sr);
  cymbal.setRate(sr);
  snap.setRate(sr);
  noise.setRate(sr);
  supply.setRate(sr);
  preamp.setRate(sr);
  dist.setRate(sr);
  levelOutCoef = 1.f - std::exp(-1.f / (0.006f * sr));
  levelCoef = 1.f - std::exp(-1.f / (0.01f * sr));
  outDcCoef = hpCoefFor(6.f, sr);
  preHpCoef = hpCoefFor(8.f, sr);
  for (auto& r : ring) r.hpCoef = hpCoefFor(5.f, sr);
  cymTrigCoef = std::exp(-1.f / (0.002f * sr));
  reset();
}

void Engine::reset()
{
  decLong.reset();
  decShort.reset();
  for (int v = 0; v < kNumVoices; ++v)
  {
    dLong[v].reset();
    dShort[v].reset();
  }
  // supply settled under the quiescent load
  supply.mainsHz = pi(mains) ? 60.0 : 50.0;
  supply.reset();
  for (int i = 0; i < int(sr * 0.4f); ++i) supply.step(0.0042);
  const double vs = supply.v;
  for (auto& r : ring)
  {
    r.baseHz = tuneHz(p[d1Tune]);
    r.sweepEnv = 0.f;
    r.baseVolts = 0.f;
    r.out = r.hpState = r.hpPrev = 0.f;
    r.peak = 0.f;
    r.active = false;
  }
  for (int v = 0; v < 3; ++v)
  {
    auto& r = ring[v];
    const float hz = tuneHz(p[size_t(drumParam(v, kSlotTune))]);
    double f0, rho;
    r.circuit.cal.lookup(hz, decayT60(p[size_t(drumParam(v, kSlotDecay))]), f0, rho);
    r.circuit.jumpNetwork(f0, rho);
    r.circuit.dcInit(vs);
    r.ringNow = hz;
    r.lastTarget = -1.0;
  }
  cymbal.reset();
  snap.reset();
  cymTrig = snapTrig = 0.f;
  cymHp = cymHpPrev = cymLp = snapHp = snapHpPrev = 0.f;
  cymActive = snapActive = false;
  cymDc = snapDc = 0.f;
  cymDcInit = snapDcInit = false;
  preamp.dcInit(vs);
  preHp = preHpPrev = 0.f;
  dist.reset();
  levelInit = false;
  outDcState = outDcPrev = 0.f;
  for (int v = 0; v < kNumVoices; ++v)
  {
    levelTarget[v] = levelGain(p[size_t(levelParam(v))]);
    levelSm[v] = levelTarget[v];
    pending[size_t(v)] = false;
  }
  driveSm = driveGain(p[drive]);
  loadCurrent = 0.0042;
}

double Engine::newtonIterations() const
{
  double it = 0, s = 0;
  for (auto& r : ring)
  {
    it += r.circuit.iterations;
    s += r.circuit.samples;
  }
  return s > 0 ? it / s : 0.0;
}

// ===========================================================================
// Pads
// ===========================================================================

float Engine::trigVolts(float velocity) const
{
  const float s = clampf(p[velSens] / 100.f, 0.f, 1.f);
  return 5.f * (1.f - s + s * clampf(velocity, 0.f, 1.f));
}

void Engine::noteOn(int note, float velocity)
{
  for (int v = 0; v < kNumVoices; ++v)
    if (pi(noteParam(v)) == note) hit(v, velocity);
}

void Engine::hit(int v, float velocity)
{
  if (v < 0 || v >= kNumVoices) return;
  // engine rate first: a rate change resets the voices, it must not eat a
  // hit arriving in the same block
  syncRate();
  pendingVel[size_t(v)] = pending[size_t(v)] ? std::max(pendingVel[size_t(v)], velocity) : velocity;
  pending[size_t(v)] = true;
  live.hits[size_t(v)].fetch_add(1, std::memory_order_relaxed);
}

// ===========================================================================
// Controls (every kSub engine samples)
// ===========================================================================

void Engine::updateControls(int n)
{
  for (int v = 0; v < 3; ++v)
  {
    auto& r = ring[v];
    r.baseHz = tuneHz(p[size_t(drumParam(v, kSlotTune))]);
    r.t60 = decayT60(p[size_t(drumParam(v, kSlotDecay))]);
    r.sweepOctaves = sweepOct(p[size_t(drumParam(v, kSlotSweep))]);
    r.sweepCoef = std::exp(-1.f / (sweepTau(p[size_t(drumParam(v, kSlotSweepTime))]) * sr));
    r.baseCoef = std::exp(-1.f / (punchTau(p[size_t(drumParam(v, kSlotPunch))]) * sr));
    // the sweep envelope is patched into the tune CV: the LDRs follow it
    // with their own lag. The trimmer keeps the Q (decay in cycles).
    const float oct = r.sweepOctaves * r.sweepEnv;
    const double target = std::clamp(double(r.baseHz) * std::exp2(double(oct)), 10.0, 4000.0);
    double t60 = double(r.t60) * double(r.baseHz) / target;
    const double tMax = 6.9078 * 500.0 / (3.14159265 * target); // Q <= 500
    t60 = std::min(t60, tMax);
    // the table is only searched again when the pitch or the decay moved
    if (std::abs(target - r.lastTarget) > 1e-4 * target || std::abs(t60 - r.lastT60) > 1e-4 * t60)
    {
      r.circuit.cal.lookup(target, t60, r.f0, r.rho);
      r.lastTarget = target;
      r.lastT60 = t60;
    }
    r.circuit.setNetwork(r.f0, r.rho, n);
    r.ringNow = target * r.circuit.hzNow() / r.f0;
  }
  for (int v = 0; v < kNumVoices; ++v) levelTarget[v] = levelGain(p[size_t(levelParam(v))]);

  cymbal.setTimes(cymAttack(p[cyAttack]), cymDecay(p[cyDecay]) / 6.9f);
  const float snT = decayT60(p[snDecay]);
  snap.setTimes(0.0003f, std::max(0.012f, snT * 0.11f));
  cymHpCoef = hpCoefFor(cymToneHz(p[cyTone]), sr);
  cymLpCoef = 1.f - std::exp(-kTwoPi * 13000.f / sr);
  snapHpCoef = hpCoefFor(1400.f, sr);

  // hum: a tired reservoir capacitor (ripple) and heater leakage
  const double h = clampf(p[hum] / 100.f, 0.f, 1.f);
  supply.cRes = 2200e-6 * std::pow(47.0 / 2200.0, h);
  supply.mainsHz = pi(mains) ? 60.0 : 50.0;
}

// ===========================================================================
// Audio
// ===========================================================================

void Engine::process(float* outL, float* outR, int n, float* const* direct)
{
  syncRate();
  const float distAmt = clampf(std::round(p[distortion]), 0.f, 99.f);
  const float levelOut = [this] {
    const float o = p[output] / 10.f;
    return o * o * 2.f;
  }();
  if (!levelInit)
  {
    level = levelOut;
    levelInit = true;
  }
  const float driveTarget = driveGain(p[drive]);
  const float humAmp = 0.012f * std::pow(clampf(p[hum] / 100.f, 0.f, 1.f), 2.f);
  const float humInc = float(supply.mainsHz) / sr;
  const float snapAmt = levelGain(p[snSnap]) * 1.6f;

  float peak = 0.f, distPeak = 0.f, preInPeak = 0.f;
  float vPeak[kNumVoices]{};
  int done = 0;
  while (done < n)
  {
    const int len = std::min(kHostChunk, n - done);
    const int need = len * osFactor;
    for (int i = 0; i < need; ++i)
    {
      if ((i % int(kSub)) == 0) updateControls(int(kSub));

      // hits
      for (int v = 0; v < kNumVoices; ++v)
      {
        if (!pending[size_t(v)]) continue;
        pending[size_t(v)] = false;
        const float tv = trigVolts(pendingVel[size_t(v)]);
        pendingVel[size_t(v)] = 0.f;
        if (v < 3)
        {
          auto& r = ring[v];
          r.baseVolts = std::max(r.baseVolts, tv);
          r.sweepEnv = 1.f;
          r.active = true;
          r.quiet = 0;
          if (v == 2)
          {
            snapTrig = std::max(snapTrig, tv);
            snapActive = true;
          }
        }
        else
        {
          cymTrig = std::max(cymTrig, tv);
          cymActive = true;
        }
      }

      const double vs = supply.v;
      double load = 0.0;
      const float nz = noise.next();

      // DRUM 1, DRUM 2, SNARE
      float vo[kNumVoices]{};
      for (int v = 0; v < 3; ++v)
      {
        auto& r = ring[v];
        r.sweepEnv *= r.sweepCoef;
        if (r.active)
        {
          const double y = r.circuit.step(double(r.baseVolts), vs) - r.circuit.outDc();
          r.baseVolts *= r.baseCoef;
          // output coupling capacitor
          r.hpState = r.hpCoef * (r.hpState + float(y) - r.hpPrev);
          r.hpPrev = float(y);
          r.out = r.hpState;
          const float a = std::abs(r.out);
          r.peak = std::max(a, r.peak * 0.9999f);
          if (a < 3e-4f && r.baseVolts < 0.2f)
          {
            if (++r.quiet > int(sr * 0.05f)) r.active = false;
          }
          else
            r.quiet = 0;
          if (!r.active) r.out = 0.f;
        }
        load += r.active ? r.circuit.current() : 1.05e-3;
        vo[v] = r.out;
      }

      // snare snap: noise through its own pentode gate
      if (snapActive)
      {
        const float y = snap.step(snapTrig, nz * 0.35f, float(vs));
        snapTrig *= cymTrigCoef;
        if (!snapDcInit)
        {
          snapDc = y;
          snapDcInit = true;
        }
        snapDc += 0.0005f * (y - snapDc);
        const float ac = y - snapDc;
        snapHp = snapHpCoef * (snapHp + ac - snapHpPrev);
        snapHpPrev = ac;
        snapOut = snapHp;
        if (snap.gateLevel() < 1e-4f && snapTrig < 0.05f) snapActive = false;
        load += snap.plateCurrent();
      }
      else
        snapOut *= 0.999f;
      vo[2] += snapOut * snapAmt;

      // CYMBAL
      if (cymActive)
      {
        const float y = cymbal.step(cymTrig, nz * 0.4f, float(vs));
        cymTrig *= cymTrigCoef;
        if (!cymDcInit)
        {
          cymDc = y;
          cymDcInit = true;
        }
        cymDc += 0.0005f * (y - cymDc);
        const float ac = y - cymDc;
        // tone: two coupling stages (highpass) and the plate capacitance
        cymHp = cymHpCoef * (cymHp + ac - cymHpPrev);
        cymHpPrev = ac;
        cymLp += cymLpCoef * (cymHp - cymLp);
        cymOut = cymLp;
        if (cymbal.gateLevel() < 1e-4f && cymTrig < 0.05f) cymActive = false;
        load += cymbal.plateCurrent();
      }
      else
        cymOut *= 0.999f;
      vo[3] = cymOut;

      // mix bus -> tube preamp
      float bus = 0.f;
      for (int v = 0; v < kNumVoices; ++v)
      {
        levelSm[v] += levelCoef * (levelTarget[v] - levelSm[v]);
        bus += levelSm[v] * vo[v];
        vPeak[v] = std::max(vPeak[v], std::abs(vo[v]));
      }
      driveSm += levelCoef * (driveTarget - driveSm);
      humPhase += humInc;
      if (humPhase >= 1.f) humPhase -= 1.f;
      const double vin = double(bus * kBus * driveSm) + double(humAmp * std::sin(kTwoPi * humPhase));
      preInPeak = std::max(preInPeak, float(std::abs(vin)));
      const double pre = preamp.step(vin, vs) - preamp.plateDc();
      load += preamp.plateCurrent() + 0.4e-3; // + the gates' idle current
      loadCurrent = load;
      supply.step(load);

      // output coupling, back end
      preHp = preHpCoef * (preHp + float(pre) - preHpPrev);
      preHpPrev = float(pre);
      float m = preHp * kOut;
      distPeak = std::max(distPeak, std::abs(m));
      level += levelOutCoef * (levelOut - level);
      m = dist.process(m, distAmt) * level;
      outDcState = outDcCoef * (outDcState + m - outDcPrev);
      outDcPrev = m;
      buf[i] = outputStage(outDcState);
      if (direct != nullptr)
        for (int v = 0; v < kNumVoices; ++v) dbuf[v][i] = levelSm[v] * vo[v] * kDirect;
    }

    // decimation
    auto decimate = [&](float* src, float* dst, HalfbandDecimator& dl, HalfbandDecimator& ds) {
      if (osFactor == 1)
        std::copy(src, src + len, dst);
      else if (osFactor == 2)
        dl.process(src, dst, len);
      else
      {
        ds.process(src, tmp, 2 * len);
        dl.process(tmp, dst, len);
      }
    };
    float* L = outL + done;
    decimate(buf, L, decLong, decShort);
    if (direct != nullptr)
      for (int v = 0; v < kNumVoices; ++v)
        if (direct[v] != nullptr) decimate(dbuf[v], direct[v] + done, dLong[v], dShort[v]);
    for (int i = 0; i < len; ++i)
    {
      const float y = clampf(L[i], -1.f, 1.f);
      L[i] = y;
      peak = std::max(peak, std::abs(y));
      if (++scopeDecim >= 2)
      {
        scopeDecim = 0;
        const int sp = live.scopePos.load(std::memory_order_relaxed);
        live.scope[size_t(sp & (LiveState::kScopeSize - 1))].store(y, std::memory_order_relaxed);
        live.scopePos.store((sp + 1) & (LiveState::kScopeSize - 1), std::memory_order_relaxed);
      }
    }
    if (outR != nullptr && outR != outL) std::copy(L, L + len, outR + done);
    done += len;
  }

  for (int v = 0; v < kNumVoices; ++v)
  {
    const float prev = live.level[size_t(v)].load(std::memory_order_relaxed);
    live.level[size_t(v)].store(std::max(vPeak[v], prev * 0.85f), std::memory_order_relaxed);
  }
  for (int v = 0; v < 3; ++v)
  {
    live.ringHz[size_t(v)].store(float(ring[v].ringNow), std::memory_order_relaxed);
    live.current[size_t(v)].store(float(ring[v].circuit.current() * 1e3), std::memory_order_relaxed);
  }
  live.current[3].store(float(cymbal.plateCurrent() * 1e3), std::memory_order_relaxed);
  live.supply.store(float(supply.v), std::memory_order_relaxed);
  live.preampIn.store(std::max(preInPeak, live.preampIn.load(std::memory_order_relaxed) * 0.85f),
                      std::memory_order_relaxed);
  live.preampI.store(float(preamp.plateCurrent() * 1e3), std::memory_order_relaxed);
  live.peak.store(std::max(peak, live.peak.load(std::memory_order_relaxed) * 0.97f), std::memory_order_relaxed);
  live.distIn.store(std::max(distPeak, live.distIn.load(std::memory_order_relaxed) * 0.9f), std::memory_order_relaxed);
  live.distGate.store(dist.gain(), std::memory_order_relaxed);
  live.cpu.store(float(newtonIterations()), std::memory_order_relaxed);
}

} // namespace d1k
