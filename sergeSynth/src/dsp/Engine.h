// Real-time engine: one rack, one patch. Volts everywhere, double precision, no
// allocation and no lock in process(). See docs/03-architecture.md.
#pragma once

#include "Oversampling.h"
#include "Rack.h"

#include <atomic>
#include <memory>
#include <mutex>

namespace serge
{

constexpr int kSub = 16;                       // host samples per control step
constexpr int kMaxOs = 8;
constexpr int kMaxBlock = kSub * kMaxOs;
constexpr int kQualities = 3;                  // Eco, Studio, High Fidelity

// type-erased module: one object, four functions
struct Slot
{
  void* obj = nullptr;
  void (*block)(void*, const double* const*, double* const*, int) = nullptr;
  void (*step)(void*, const double*, double*) = nullptr;
  void (*update)(void*, const double*, const Env&) = nullptr;
  void (*reset)(void*) = nullptr;
};
template <class M> Slot makeSlot(M& m)
{
  Slot s;
  s.obj = &m;
  s.block = [](void* o, const double* const* in, double* const* out, int n) {
    M& q = *static_cast<M*>(o);
    double x[M::kIn > 0 ? M::kIn : 1] = {}, y[M::kOut];
    for (int i = 0; i < n; ++i)
    {
      for (int j = 0; j < int(M::kIn); ++j) x[j] = in[j][i];
      q.step(x, y);
      for (int j = 0; j < int(M::kOut); ++j) out[j][i] = y[j];
    }
  };
  s.step = [](void* o, const double* x, double* y) { static_cast<M*>(o)->step(x, y); };
  s.update = [](void* o, const double* k, const Env& e) { static_cast<M*>(o)->update(k, e); };
  s.reset = [](void* o) { static_cast<M*>(o)->reset(); };
  return s;
}

// all the circuits at one internal rate (one bank per quality)
struct Bank
{
  Nto nto[2]; Dsg dsg[2]; Dtg dtg[2]; Ssg ssg; RandomSource rnd; VcmTop top; VcmMid mid; VcmBot bot; Vcfq vcf[2];
  ResEq eq; Ring ring; Vca vca[2]; Uap uap; Comp comp[2]; Schmitt smt; Proc prc[3]; PeakTrough pkt; Mixer mix[2];
  std::array<Slot, kModules> slot{};
  double fs = 0;
  int os = 1;

  void setup(double hostRate, int oversampling, uint64_t unit)
  {
    os = oversampling;
    fs = hostRate * os;
    int count[32] = {};
    for (int m = 0; m < kModules; ++m)
    {
      const Type t = rack()[size_t(m)].type;
      const int i = count[int(t)]++;
      Rng r(unit * 1000003ull + uint64_t(m) * 7919ull);     // each circuit has its own parts
      r.nominal = unit == 0;
      auto put = [&](auto& obj) { obj.setup(fs, r); slot[size_t(m)] = makeSlot(obj); };
      switch (t)
      {
      case Type::Nto: put(nto[i]); break;
      case Type::Dsg: put(dsg[i]); break;
      case Type::Dtg: put(dtg[i]); break;
      case Type::Ssg: put(ssg); break;
      case Type::Rnd: put(rnd); break;
      case Type::VcmTop: put(top); break;
      case Type::VcmMid: put(mid); break;
      case Type::VcmBot: put(bot); break;
      case Type::Vcfq: put(vcf[i]); break;
      case Type::ResEq: put(eq); break;
      case Type::Ring: put(ring); break;
      case Type::Vca: put(vca[i]); break;
      case Type::Uap: put(uap); break;
      case Type::Comp: put(comp[i]); break;
      case Type::Schmitt: put(smt); break;
      case Type::Proc: put(prc[i]); break;
      case Type::PkTr: put(pkt); break;
      case Type::Mixer: put(mix[i]); break;
      case Type::Key: case Type::Ext: case Type::Out: break;
      }
    }
  }
};

// External input at the internal rate: 16-tap windowed sinc per phase
struct Upsampler
{
  int os = 1, pos = 0;
  std::array<std::array<double, 16>, kMaxOs> h{};
  std::array<double, 32> z{};
  void setup(int o)
  {
    os = o;
    for (int p = 0; p < os; ++p)
    {
      double sum = 0;
      for (int k = 0; k < 16; ++k)
      {
        const double t = (k - 8) + double(p + 1) / os, x = kPi * t;
        const double w = 0.42 + 0.5 * std::cos(kPi * t / 8.0) + 0.08 * std::cos(kTwoPi * t / 8.0);
        h[size_t(p)][size_t(15 - k)] = (std::abs(t) < 1e-9 ? 1.0 : std::sin(x) / x) * (std::abs(t) < 8 ? w : 0.0);
        sum += h[size_t(p)][size_t(15 - k)];
      }
      for (auto& c : h[size_t(p)]) c /= sum;
    }
    z.fill(0);
  }
  void process(double x, double* out)
  {
    pos = (pos + 1) & 15;
    z[size_t(pos)] = z[size_t(pos + 16)] = x;
    for (int p = 0; p < os; ++p)
    {
      double y = 0;
      for (int k = 0; k < 16; ++k) y += h[size_t(p)][size_t(k)] * z[size_t(pos + 1 + k)];
      out[p] = y;
    }
  }
};

class Engine
{
public:
  static constexpr double kDac = 1.0 / 11.5;      // output amplifier -> full scale: its rails stay under 0 dBFS
  static constexpr double kOutGain = 2.0;         // output mixer at 0 dB: 5.75 V = full scale

  // values written by the host thread, read at each control step
  std::array<float, size_t(160)> knob{};
  float volume = 70.f, bendRange = 2.f, keyOctave = 0.f;
  int quality = 1;

  static int factorFor(double hostRate, int q)
  {
    // Eco >= 88 kHz, Studio >= 176 kHz, High Fidelity >= 352 kHz internal
    const double target = q == 0 ? 88000.0 : (q == 1 ? 176000.0 : 352000.0);
    int f = 1;
    while (hostRate * f < target && f < kMaxOs) f *= 2;
    return f;
  }

  // Not real-time: builds the three banks. `unit` is the serial number of the
  // instrument, it draws every component inside its tolerance.
  void prepare(double hostRate, uint64_t unit)
  {
    rate = hostRate;
    for (int q = 0; q < kQualities; ++q)
    {
      if (!bank[size_t(q)]) bank[size_t(q)] = std::make_unique<Bank>();
      *bank[size_t(q)] = Bank();
      const int os = factorFor(rate, q);
      bank[size_t(q)]->setup(rate, os, unit);
      for (auto& d : dec[size_t(q)]) d.setup(os, q == 2);
      for (auto& u : up[size_t(q)]) u.setup(os);
    }
    buf.assign(size_t(numOut()) * (kMaxBlock + 1), 0.0);
    inMix.assign(size_t(kModules * kMaxIn) * kMaxBlock, 0.0);
    zero.assign(size_t(kMaxBlock + 1), 0.0);
    sm = cv;
    for (int i = 0; i < numKnobs(); ++i) kn[size_t(i)] = knob[size_t(i)];
    drift.reseed(unit * 77777ull + 5);
    temp.fill(0.0);
    ambient = 0.6 * drift.gauss();
    dcL = dcR = 0;
    outGain = volumeGain();
    tempNext = 0;
    bendSm = bend;
    cableGain.fill(0.f);
    for (int i = 0; i < plans[size_t(cur)].patch.n; ++i) cableGain[size_t(i)] = -2.f;
    active = -1;
    trigLeft = 0;
  }

  // Any thread but the audio one. Triple buffer: the audio thread picks the
  // newest plan at the next control step.
  void setPatch(const Patch& p)
  {
    const std::lock_guard<std::mutex> l(writer);
    compilePlan(p, plans[size_t(back)]);
    back = middle.exchange(back | 4) & 3;
  }

  int latencySamples() const
  {
    const auto& d = dec[size_t(std::clamp(quality, 0, 2))][0];
    return d.ratio() > 1 ? int(d.latency() + 0.5) : 0;
  }
  int oversampling() const { return bank[size_t(std::clamp(quality, 0, 2))]->os; }

  // new program: knobs jump to their values, every circuit starts from rest
  void startProgram()
  {
    snapKnobs();
    resetCircuits();
  }
  void snapKnobs() { for (int i = 0; i < numKnobs(); ++i) kn[size_t(i)] = knob[size_t(i)]; }
  void resetCircuits()
  {
    for (auto& b : bank)
      if (b)
        for (auto& s : b->slot)
          if (s.obj) s.reset(s.obj);
    std::fill(buf.begin(), buf.end(), 0.0);
  }

  // ------------------------------------------------------------------- MIDI
  void noteOn(int note, float vel)
  {
    noteOffRemove(note);
    if (nHeld < int(held.size())) held[size_t(nHeld++)] = note;
    cv[0] = (note - 48) / 12.0;
    cv[3] = 5.0 * vel;
    sm[0] = cv[0];
    sm[3] = cv[3];
    gate = true;
    trigLeft = int(0.0015 * rate);
    trigGap = 1;
  }
  void noteOff(int note)
  {
    noteOffRemove(note);
    if (nHeld > 0) cv[0] = (held[size_t(nHeld - 1)] - 48) / 12.0, sm[0] = cv[0];
    else gate = false;
  }
  void allNotesOff() { nHeld = 0; gate = false; trigLeft = 0; cv[4] = 0; }
  void pitchBend(float b) { bend = b; cv[8] = 5.0 * b; }
  void aftertouch(float v) { cv[4] = 5.0 * v; }
  void modWheel(float v) { cv[5] = 5.0 * v; }
  void breathCtl(float v) { cv[6] = 5.0 * v; }
  void footCtl(float v) { cv[7] = 5.0 * v; }

  // ------------------------------------------------------------------ audio
  void process(const float* inL, const float* inR, float* outL, float* outR, int n)
  {
    while (n > 0)
    {
      const int m = std::min(n, kSub);
      sub(inL, inR, outL, outR, m);
      if (inL) inL += m;
      if (inR) inR += m;
      outL += m;
      outR += m;
      n -= m;
    }
  }

  // level of each output jack for the editor (last value of the control step)
  std::array<std::atomic<float>, size_t(128)> jackLevel{};
  int activeModules() const { return plans[size_t(cur)].nMods; }

private:
  double volumeGain() const { return volume <= 0.f ? 0.0 : std::pow(10.0, (volume - 70.0) * 0.5 / 20.0) * kOutGain; }
  double* out(int port) { return buf.data() + size_t(port) * (kMaxBlock + 1); }
  void noteOffRemove(int note)
  {
    int w = 0;
    for (int i = 0; i < nHeld; ++i)
      if (held[size_t(i)] != note) held[size_t(w++)] = held[size_t(i)];
    nHeld = w;
  }
  void takePlan()
  {
    if (!(middle.load(std::memory_order_acquire) & 4)) return;
    const int old = cur;
    cur = middle.exchange(cur) & 3;
    // a cable that stays keeps its gain (and ramps to the new one); a new one is
    // plugged at once: its edge is what starts a slope whose END feeds its TRIG
    const Patch &a = plans[size_t(old)].patch, &b = plans[size_t(cur)].patch;
    std::array<float, kMaxCables> g;
    for (int i = 0; i < b.n; ++i)
    {
      const int k = a.find(b.c[size_t(i)].src, b.c[size_t(i)].dst);
      g[size_t(i)] = k >= 0 ? cableGain[size_t(k)] : -2.f;
    }
    for (int i = 0; i < b.n; ++i) cableGain[size_t(i)] = g[size_t(i)];
    // a circuit that was not computed starts again from rest, not from the
    // charge its capacitors had when its last cable was pulled out
    uint32_t was = 0;
    for (int i = 0; i < plans[size_t(old)].nMods; ++i) was |= 1u << plans[size_t(old)].mods[size_t(i)].module;
    for (int i = 0; i < plans[size_t(cur)].nMods; ++i)
    {
      const int m = plans[size_t(cur)].mods[size_t(i)].module;
      if (was & (1u << m)) continue;
      for (int o = ports().firstOut[m]; o < ports().firstOut[m + 1]; ++o) std::fill_n(out(o), kMaxBlock + 1, 0.0);
      for (auto& k : bank)
        if (k->slot[size_t(m)].obj) k->slot[size_t(m)].reset(k->slot[size_t(m)].obj);
    }
  }

  void sub(const float* inL, const float* inR, float* outL, float* outR, int n)
  {
    takePlan();
    const int q = std::clamp(quality, 0, 2);
    Bank& b = *bank[size_t(q)];
    const int os = b.os, N = n * os;
    const Plan& p = plans[size_t(cur)];
    const auto& pt = ports();
    if (active != q)
    {
      active = q;
      for (auto& d : dec[size_t(q)]) d.reset();
    }

    // ---- knobs: 6 ms one-pole at the control rate; switches jump
    const double kc = 1.0 - std::exp(-double(n) / (0.006 * rate));
    for (int i = 0; i < numKnobs(); ++i)
    {
      const double t = knob[size_t(i)];
      kn[size_t(i)] = pt.knobs[size_t(i)].choices || std::abs(t - kn[size_t(i)]) < 1e-5 ? t : kn[size_t(i)] + kc * (t - kn[size_t(i)]);
    }

    // ---- temperature: the room moves slowly, each circuit a little around it.
    // One circuit per control step, so the whole rack costs one gaussian.
    {
      const double dt = double(n) / rate * kModules;
      const double g = drift.gauss();
      ambient += (-ambient / 180.0) * dt / kModules + 1.1 * std::sqrt(2.0 / 180.0 * dt / kModules) * g;
      auto& t = temp[size_t(tempNext)];
      t += -t / 25.0 * dt + 0.25 * std::sqrt(2.0 / 25.0 * dt) * drift.gauss();
      tempNext = (tempNext + 1) % kModules;
    }

    // ---- keyboard and controllers
    fillKey(n, os, N);
    if (p.mods[0].module == 1 || usesExt(p)) fillExt(inL, inR, n, os, q);

    // ---- modules
    for (int gi = 0; gi < p.nGroups; ++gi)
    {
      const auto& g = p.groups[size_t(gi)];
      for (int k = 0; k < g.count; ++k)
      {
        const int pos = g.first + k, m = p.mods[size_t(pos)].module;
        Slot& s = b.slot[size_t(m)];
        if (!s.obj) continue;
        Env e;
        e.vt = kVt * (1.0 + (ambient + temp[size_t(m)]) / 300.15);
        e.patched = p.mods[size_t(pos)].patched;
        e.keyed = p.mods[size_t(pos)].keyed;
        e.used = p.mods[size_t(pos)].used;
        s.update(s.obj, kn.data() + pt.firstKnob[m], e);
      }
      if (g.loop) runLoop(b, p, g, N);
      else if (b.slot[size_t(p.mods[g.first].module)].obj) runBlock(b, p, g.first, N);
      else if (p.mods[g.first].module == kModules - 1) mixInputs(p, g.first, N);
    }
    // ---- cable gains reached
    for (int i = 0; i < p.nIn; ++i) cableGain[size_t(p.ins[size_t(i)].cable)] = p.ins[size_t(i)].gain;

    // ---- output amplifier, decimation, coupling capacitor
    const int posOut = p.nMods - 1;
    const double gain = volumeGain();
    const double *l = input(posOut, 0), *r = input(posOut, 1), *c = input(posOut, 2);
    double tl[kMaxOs], tr[kMaxOs];
    const double aDc = 1.0 - std::exp(-kTwoPi * 4.0 / rate);
    bool bad = false;
    for (int i = 0; i < n; ++i)
    {
      // the volume comes before the amplifier: too much of it is the clipping of
      // an op-amp at the internal rate, never of the converter
      outGain += 0.02 * (gain - outGain);
      for (int k = 0; k < os; ++k)
      {
        const int s = i * os + k;
        tl[k] = opClip(outGain * (l[s] + c[s]));
        tr[k] = opClip(outGain * (r[s] + c[s]));
      }
      const double yl = dec[size_t(q)][0].process(tl), yr = dec[size_t(q)][1].process(tr);
      dcL += aDc * (yl - dcL);
      dcR += aDc * (yr - dcR);
      outL[i] = float(clampd((yl - dcL) * kDac, -1.0, 1.0));
      outR[i] = float(clampd((yr - dcR) * kDac, -1.0, 1.0));
      bad |= !std::isfinite(yl) || !std::isfinite(yr);
    }
    if (bad)
    {
      // cannot happen with bounded circuits; if a host feeds NaN, power-cycle
      resetCircuits();
      dcL = dcR = 0;
      for (auto& d : dec[size_t(q)]) d.reset();
      std::fill(outL, outL + n, 0.f);
      std::fill(outR, outR + n, 0.f);
    }
    for (int pos = 0; pos < p.nMods; ++pos)
    {
      const int m = p.mods[size_t(pos)].module;
      for (int o = pt.firstOut[m]; o < pt.firstOut[m + 1]; ++o)
      {
        double* x = out(o);
        jackLevel[size_t(o)].store(float(x[N]), std::memory_order_relaxed);
        x[0] = x[N];
      }
    }
  }

  static bool usesExt(const Plan& p)
  {
    for (int i = 0; i < p.nMods; ++i)
      if (p.mods[size_t(i)].module == 1) return true;
    return false;
  }

  void fillKey(int n, int os, int N)
  {
    const double a = 1.0 - std::exp(-double(n) / (0.004 * rate));
    for (int i = 0; i < 9; ++i)
    {
      if (i == 1 || i == 2) continue;
      double* x = out(i) + 1;
      const bool jump = i == 0 || i == 3;      // pitch and velocity step with the note
      const double v0 = sm[size_t(i)];
      const double v1 = jump ? cv[size_t(i)] : v0 + a * (cv[size_t(i)] - v0);
      const double d = (v1 - v0) / N, add = i == 0 ? keyOctave + bendSm * bendRange / 12.0 : 0.0;
      for (int s = 0; s < N; ++s) x[s] = v0 + d * (s + 1) + add;
      sm[size_t(i)] = v1;
    }
    bendSm += a * (bend - bendSm);
    double *g = out(1) + 1, *t = out(2) + 1;
    for (int s = 0; s < N; ++s)
    {
      // a new note drops the gate for a few samples, so GATE retriggers too
      g[s] = gate && !(trigGap > 0 && s < os) ? 5.0 : 0.0;
      t[s] = trigLeft * os - s > 0 && !(trigGap > 0 && s < os) ? 5.0 : 0.0;
    }
    trigGap = 0;
    trigLeft = std::max(0, trigLeft - n);
  }
  void fillExt(const float* inL, const float* inR, int n, int os, int q)
  {
    double *l = out(ports().firstOut[1]) + 1, *r = out(ports().firstOut[1] + 1) + 1;
    for (int i = 0; i < n; ++i)
    {
      const double a = inL ? double(inL[i]) : 0.0, b = inR ? double(inR[i]) : a;
      up[size_t(q)][0].process(std::isfinite(a) ? 5.0 * a : 0.0, l + i * os);      // full scale = 5 V
      up[size_t(q)][1].process(std::isfinite(b) ? 5.0 * b : 0.0, r + i * os);
    }
  }

  const double* input(int pos, int j) const { return inPtr[size_t(pos)][size_t(j)]; }

  // Sums the cables of each input of a module. Cables from inside a loop
  // (inLoop) are left out, the loop adds them sample by sample.
  void mixInputs(const Plan& p, int pos, int N, int loopFirst = -1, int loopLast = -1)
  {
    for (int j = 0; j < kMaxIn; ++j)
    {
      const int a = p.inStart[size_t(pos)][size_t(j)], e = p.inStart[size_t(pos)][size_t(j + 1)];
      double* mix = inMix.data() + size_t(pos * kMaxIn + j) * kMaxBlock;
      int used = 0;
      const double* single = nullptr;
      for (int i = a; i < e; ++i)
      {
        const auto& c = p.ins[size_t(i)];
        if (loopFirst >= 0)
        {
          const int sp = posOf(p, ports().out[size_t(c.src)].module);
          if (sp >= loopFirst && sp < loopLast) continue;
        }
        const double* s = out(c.src) + 1;
        float& cg = cableGain[size_t(c.cable)];
        if (cg < -1.5f) cg = c.gain;
        const double g0 = cg, dg = (double(c.gain) - g0) / N;
        if (used == 0)
          for (int k = 0; k < N; ++k) mix[k] = (g0 + dg * (k + 1)) * s[k];
        else
          for (int k = 0; k < N; ++k) mix[k] += (g0 + dg * (k + 1)) * s[k];
        ++used;
        single = mix;
      }
      inPtr[size_t(pos)][size_t(j)] = used ? single : zero.data();
    }
  }
  static int posOf(const Plan& p, int module)
  {
    for (int i = 0; i < p.nMods; ++i)
      if (p.mods[size_t(i)].module == module) return i;
    return -1;
  }

  void runBlock(Bank& b, const Plan& p, int pos, int N)
  {
    mixInputs(p, pos, N);
    const int m = p.mods[size_t(pos)].module;
    const auto& pt = ports();
    double* o[kMaxOut];
    for (int k = pt.firstOut[m]; k < pt.firstOut[m + 1]; ++k) o[k - pt.firstOut[m]] = out(k) + 1;
    Slot& s = b.slot[size_t(m)];
    s.block(s.obj, inPtr[size_t(pos)].data(), o, N);
  }

  void runLoop(Bank& b, const Plan& p, const Plan::Group& g, int N)
  {
    const auto& pt = ports();
    struct Wire { const double* src; double gain, d; int in; };
    struct Node { Slot* s; double* out[kMaxOut]; const double* const* ext; int nIn, nOut, w0, w1; };
    std::array<Wire, kMaxCables> w;
    std::array<Node, kModules> nodes;
    int nw = 0;
    for (int k = 0; k < g.count; ++k)
    {
      const int pos = g.first + k, m = p.mods[size_t(pos)].module;
      mixInputs(p, pos, N, g.first, g.first + g.count);
      Node& nd = nodes[size_t(k)];
      nd.s = &b.slot[size_t(m)];
      nd.ext = inPtr[size_t(pos)].data();
      nd.nIn = pt.firstIn[m + 1] - pt.firstIn[m];
      nd.nOut = pt.firstOut[m + 1] - pt.firstOut[m];
      for (int o = 0; o < nd.nOut; ++o) nd.out[o] = out(pt.firstOut[m] + o) + 1;
      nd.w0 = nw;
      for (int j = 0; j < nd.nIn; ++j)
        for (int i = p.inStart[size_t(pos)][size_t(j)]; i < p.inStart[size_t(pos)][size_t(j + 1)]; ++i)
        {
          const auto& c = p.ins[size_t(i)];
          const int sp = posOf(p, pt.out[size_t(c.src)].module);
          if (sp < g.first || sp >= g.first + g.count) continue;
          float& cg = cableGain[size_t(c.cable)];
          if (cg < -1.5f) cg = c.gain;
          w[size_t(nw++)] = {out(c.src) + (c.late ? 0 : 1), double(cg), (double(c.gain) - cg) / N, j};
        }
      nd.w1 = nw;
    }
    double x[kMaxIn], y[kMaxOut];
    for (int s = 0; s < N; ++s)
      for (int k = 0; k < g.count; ++k)
      {
        Node& nd = nodes[size_t(k)];
        for (int j = 0; j < nd.nIn; ++j) x[j] = nd.ext[j][s];
        for (int i = nd.w0; i < nd.w1; ++i)
        {
          const Wire& c = w[size_t(i)];
          x[c.in] += (c.gain + c.d * (s + 1)) * c.src[s];
        }
        nd.s->step(nd.s->obj, x, y);
        for (int o = 0; o < nd.nOut; ++o) nd.out[o][s] = y[o];
      }
  }

  double rate = 48000.0;
  std::array<std::unique_ptr<Bank>, kQualities> bank;
  std::array<std::array<Decimator, 2>, kQualities> dec;
  std::array<std::array<Upsampler, 2>, kQualities> up;
  std::vector<double> buf, inMix, zero;
  std::array<std::array<const double*, kMaxIn>, kModules> inPtr{};
  std::array<double, size_t(160)> kn{};
  std::array<double, kModules> temp{};
  double ambient = 0, dcL = 0, dcR = 0, outGain = 0, bend = 0, bendSm = 0;
  int tempNext = 0, active = -1;
  Rng drift;
  std::array<float, kMaxCables> cableGain{};
  // keyboard
  std::array<int, 32> held{};
  int nHeld = 0, trigLeft = 0, trigGap = 0;
  bool gate = false;
  std::array<double, 9> cv{}, sm{};
  // plans
  std::array<Plan, 3> plans{};
  int cur = 0, back = 1;
  std::atomic<int> middle{2};
  std::mutex writer;

public:
  Engine()
  {
    for (auto& p : plans) compilePlan(Patch(), p);
    for (int i = 0; i < numKnobs(); ++i) knob[size_t(i)] = ports().knobs[size_t(i)].def;
  }
  Bank& bankForTest(int q) { return *bank[size_t(q)]; }
};

} // namespace serge
