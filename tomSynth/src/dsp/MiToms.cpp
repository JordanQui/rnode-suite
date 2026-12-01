#include "MiToms.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>

#include "braids/macro_oscillator.h"
#include "braids/signature_waveshaper.h"
#include "elements/dsp/dsp.h"
#include "elements/dsp/part.h"
#include "plaits/dsp/dsp.h"
#include "plaits/dsp/voice.h"
#include "rings/dsp/dsp.h"
#include "rings/dsp/part.h"
#include "rings/dsp/strummer.h"
#include "stmlib/utils/buffer_allocator.h"
#include "stmlib/utils/dsp.h"

// The sample rates of the mi-UGens copy are globals, set by the UGen
// constructors to the server rate: 48 kHz in the studio, here for good.
float elements::Dsp::kSampleRate = 48000.0f;
float elements::Dsp::kSrFactor = 32000.0f / 48000.0f;
float elements::Dsp::kIntervalCorrection = std::log(32000.0f / 48000.0f) / std::log(2.0f) * 12.0f;
float rings::Dsp::sr = 48000.0f;
float rings::Dsp::a3 = 440.0f / 48000.0f;
float kSampleRate = 48000.0f;
float a0 = (440.0f / 8.0f) / 48000.0f;

namespace tom
{

static inline float cf(Real x, float lo, float hi) { return std::min(std::max(float(x), lo), hi); }

// ===========================================================================
// MiElements
// ===========================================================================

ElementsTom::ElementsTom() : part(new elements::Part), reverb(32768, 0) {}
ElementsTom::~ElementsTom() = default;

void ElementsTom::start()
{
  std::memset(static_cast<void*>(part.get()), 0, sizeof(elements::Part));
  std::fill(reverb.begin(), reverb.end(), uint16_t(0));
  part->Init(reverb.data());
  uint32_t seed = 0x1fff7a10;
  part->Seed(&seed, 3);
  part->set_easter_egg(false);
  part->set_resonator_model(elements::RESONATOR_MODEL_MODAL);
}

// MiElements_next with the arguments of \drumTomElements
void ElementsTom::block(const Real* v, Real pit, bool gate, Real* L, Real* R)
{
  elements::PerformanceState ps{};
  elements::Patch* p = part->mutable_patch();
  part->set_resonator_model(elements::RESONATOR_MODEL_MODAL);
  ps.note = cf(pit, 8.f, 120.f);
  ps.strength = cf(v[1], 0.f, 1.f);
  ps.modulation = 0.f;
  ps.gate = gate;
  p->exciter_envelope_shape = 0.2f;              // contour
  p->exciter_bow_level = 0.f;
  p->exciter_blow_level = 0.f;
  p->exciter_strike_level = 0.9995f;             // strike_level 1, constrained
  p->exciter_blow_meta = 0.5f;                   // flow
  p->exciter_strike_meta = cf(v[6], 0.f, 0.9995f); // mallet
  p->exciter_bow_timbre = 0.5f;
  p->exciter_blow_timbre = 0.5f;
  p->exciter_strike_timbre = 0.5f;
  p->resonator_geometry = cf(v[2], 0.f, 0.9995f);
  p->resonator_brightness = cf(v[3], 0.f, 0.9995f);
  p->resonator_damping = cf(v[4], 0.f, 0.9995f);
  p->resonator_position = cf(v[5], 0.f, 0.9995f);
  p->space = 0.05f * 1.11f;
  part->set_easter_egg(false);
  float silence[elements::kMaxBlockSize]{};
  float out[kScBlock], aux[kScBlock];
  for (int c = 0; c < kScBlock; c += int(elements::kMaxBlockSize))
    part->Process(ps, silence, silence, out + c, aux + c, elements::kMaxBlockSize);
  // SoftLimit_block2: x * 0.5 through the soft knee
  for (int i = 0; i < kScBlock; ++i)
  {
    const Real l = Real(out[i]) * 0.5, r = Real(aux[i]) * 0.5;
    L[i] = l * (27. + l * l) / (27. + 9. * l * l);
    R[i] = r * (27. + r * r) / (27. + 9. * r * r);
  }
}

// ===========================================================================
// MiRings
// ===========================================================================

struct RingsTom::State
{
  rings::PerformanceState ps{};
  rings::Patch patch{};
};

RingsTom::RingsTom() : part(new rings::Part), strummer(new rings::Strummer), reverb(32768, 0), st(new State) {}
RingsTom::~RingsTom() = default;

void RingsTom::start()
{
  std::fill(reverb.begin(), reverb.end(), uint16_t(0));
  std::memset(static_cast<void*>(strummer.get()), 0, sizeof(rings::Strummer));
  std::memset(static_cast<void*>(part.get()), 0, sizeof(rings::Part));
  strummer->Init(0.01f, rings::Dsp::getSr() / float(rings::kMaxBlockSize));
  part->Init(reverb.data());
  part->set_polyphony(1);
  part->set_model(rings::RESONATOR_MODEL_MODAL);
  *st = State{};
  st->ps.fm = 0.f;
  st->ps.internal_exciter = true; // no audio input
  st->ps.internal_strum = false;  // trig is an audio signal (Impulse.ar(0))
  st->ps.internal_note = false;   // pit is a control
  prevTrig = false;
  prevPoly = 0;
  first = true;
}

void RingsTom::block(const Real* v, Real pit, Real* L, Real* R)
{
  auto& ps = st->ps;
  auto& patch = st->patch;
  ps.internal_exciter = true;
  const int model = std::clamp(int(std::lround(v[5])), 0, 5);
  part->set_model(static_cast<rings::ResonatorModel>(model));
  if (prevPoly != 1)
  {
    part->set_polyphony(1);
    prevPoly = 1;
  }
  ps.tonic = 12.f;
  ps.note = cf(pit, 0.f, 114.f);
  patch.structure = cf(v[1], 0.f, 1.f);
  ps.chord = int32_t(std::round(patch.structure * float(rings::kNumChords - 1)));
  patch.brightness = cf(v[2], 0.f, 1.f);
  patch.damping = cf(v[3], 0.f, 1.f);
  patch.position = cf(v[4], 0.f, 1.f);
  // Impulse.ar(0): the sum of the first block is 1, then 0
  const bool trig = first;
  first = false;
  if (trig) ps.strum = !prevTrig;
  prevTrig = trig;
  part->set_bypass(false);
  float silence[rings::kMaxBlockSize]{};
  float out[kScBlock], aux[kScBlock];
  for (int c = 0; c < kScBlock; c += int(rings::kMaxBlockSize))
  {
    strummer->Process(silence, rings::kMaxBlockSize, &ps);
    part->Process(ps, patch, silence, out + c, aux + c, rings::kMaxBlockSize);
  }
  for (int i = 0; i < kScBlock; ++i)
  {
    L[i] = out[i];
    R[i] = aux[i];
  }
}

// ===========================================================================
// MiPlaits
// ===========================================================================

PlaitsTom::PlaitsTom() : voice(new plaits::Voice), shared(32768, 0) {}
PlaitsTom::~PlaitsTom() = default;

void PlaitsTom::start()
{
  // the engines have virtual functions: rebuilt, not cleared
  voice->~Voice();
  new (voice.get()) plaits::Voice;
  std::fill(shared.begin(), shared.end(), char(0));
  stmlib::BufferAllocator allocator(shared.data(), 32768);
  voice->Init(&allocator);
  first = true;
}

void PlaitsTom::block(const Real* v, Real pitch, Real* L, Real* R)
{
  plaits::Patch patch;
  std::memset(&patch, 0, sizeof(patch));
  plaits::Modulations mod;
  std::memset(&mod, 0, sizeof(mod));
  patch.note = cf(std::abs(pitch), 0.f, 127.f);
  patch.engine = 12;
  patch.harmonics = cf(v[0], 0.f, 1.f);
  patch.timbre = cf(v[1], 0.f, 1.f);
  patch.morph = cf(v[2], 0.f, 1.f);
  patch.decay = cf(v[3], 0.f, 1.f);
  patch.lpg_colour = cf(v[4], 0.f, 1.f);
  // timbre / morph / level are controls of the SynthDef, the trigger an
  // audio signal: all "patched"
  mod.timbre_patched = true;
  mod.morph_patched = true;
  mod.trigger_patched = true;
  mod.level_patched = true;
  mod.frequency_patched = false;
  mod.trigger = first ? 1.f : 0.f; // sum of Impulse.ar(0) over the block
  first = false;
  mod.level = cf(v[5], 0.f, 1.f);
  float out[kScBlock], aux[kScBlock];
  for (int c = 0; c < kScBlock; c += int(plaits::kBlockSize))
    voice->Render(patch, mod, out + c, aux + c, plaits::kBlockSize);
  for (int i = 0; i < kScBlock; ++i) L[i] = R[i] = out[i]; // sig[0]
}

// ===========================================================================
// MiBraids, resamp 2
// ===========================================================================

BraidsTom::BraidsTom() : osc(new braids::MacroOscillator), ws(new braids::SignatureWaveshaper) {}
BraidsTom::~BraidsTom() = default;

void BraidsTom::start()
{
  std::memset(static_cast<void*>(osc.get()), 0, sizeof(braids::MacroOscillator));
  osc->Init(48000.f);
  osc->set_pitch(48 << 7);
  osc->set_shape(braids::MACRO_OSC_SHAPE_VOWEL_FOF);
  ws->Init(123774);
  lastTrig = false;
  blocks = 0;
}

void BraidsTom::block(const Real* v, Real pitch, Real* L, Real* R)
{
  static const uint16_t masks[] = {0xffff, 0xfff0, 0xff00, 0xf800, 0xf000, 0xe000, 0xc000};
  const float voct = cf(pitch, 0.f, 127.f);
  const int pit = int(voct);
  osc->set_pitch(int16_t((pit << 7) + int((voct - float(pit)) * 128.f)));
  osc->set_parameters(int16_t(cf(v[0], 0.f, 1.f) * 32767.f), int16_t(cf(v[1], 0.f, 1.f) * 32767.f));
  osc->set_shape(braids::MACRO_OSC_SHAPE_STRUCK_DRUM);
  // Trig1.kr(gate, 0.003): 1 for the first two control blocks
  const bool trigger = blocks < 2;
  ++blocks;
  if (trigger && !lastTrig) osc->Strike();
  lastTrig = trigger;
  const int decim = std::clamp(int(std::lround(v[3])), 1, 32); // decim.round(1)
  const uint16_t mask = masks[std::clamp(int(std::lround(v[4])), 0, 6)];
  const uint16_t signature = uint16_t(int(cf(v[5], 0.f, 1.f) * 65535.f));
  uint8_t sync[32]{};
  int16_t buffer[32];
  int16_t sample = 0;
  for (int c = 0; c < kScBlock; c += 32)
  {
    osc->Render(sync, buffer, 32);
    for (int i = 0; i < 32; ++i)
    {
      if (i % decim == 0) sample = int16_t(buffer[i] & mask);
      const int16_t warped = ws->Transform(sample);
      buffer[i] = stmlib::Mix(sample, warped, signature);
      L[c + i] = R[c + i] = Real(buffer[i]) * (1.0 / 32756.0);
    }
  }
  liveHz = 440. * std::exp2((Real(voct) - 69.) / 12.);
}

// ===========================================================================
// MembraneCircle
// ===========================================================================

namespace
{
constexpr Real kDelta = 6.0; // distance between junctions (Brook Eaton's roto-drum)
constexpr Real kGamma = 8.0; // wave speed
}

// getShape(0, 1): flood fill of a hexagonal lattice inside a circle of
// diameter 12, half of the links saved
Membrane::Membrane()
{
  struct Pt
  {
    int x, y;
    bool edge = false;
  };
  const int size = 1 * 4 + 8;
  auto inCircle = [size](int x, int y) {
    const double fx = std::abs(x), fy = std::abs(y) * std::sqrt(3.0);
    return std::sqrt(fx * fx + fy * fy) < double(size / 2);
  };
  static const int poss[6][2] = {{1, 1}, {2, 0}, {1, -1}, {-1, -1}, {-2, 0}, {-1, 1}};
  std::vector<Pt> pts{{0, 0}};
  std::vector<std::pair<int, int>> lines;
  std::vector<int> search;
  int look = 0;
  while (look >= 0)
  {
    for (int i = 0; i < 6; ++i)
    {
      const int x = pts[size_t(look)].x + poss[i][0], y = pts[size_t(look)].y + poss[i][1];
      if (!inCircle(x, y))
      {
        pts[size_t(look)].edge = true;
        continue;
      }
      int found = -1;
      for (size_t j = 0; j < pts.size(); ++j)
        if (pts[j].x == x && pts[j].y == y)
        {
          found = int(j);
          break;
        }
      if (found < 0)
      {
        found = int(pts.size());
        pts.push_back({x, y});
        search.push_back(found);
      }
      if (i < 3) lines.emplace_back(look, found);
    }
    if (search.empty()) look = -1;
    else
    {
      look = search.back();
      search.pop_back();
    }
  }
  nPoints = int(pts.size());
  int edges = 0;
  for (auto& p : pts) edges += p.edge ? 1 : 0;
  delays.assign(lines.size() * 2 + size_t(edges) + pts.size(), Delay{});
  junctions.assign(pts.size(), Junction{});
  int d = 0;
  for (auto [a, b] : lines)
  {
    auto& from = junctions[size_t(a)];
    auto& to = junctions[size_t(b)];
    from.out[from.outs++] = d; // leftward delay
    to.in[to.ins++] = d++;
    from.in[from.ins++] = d; // rightward delay
    to.out[to.outs++] = d++;
  }
  for (size_t i = 0; i < pts.size(); ++i)
  {
    auto& j = junctions[i];
    j.self = d++;
    if (pts[i].edge) // rim guide: a self loop that inverts the signal
    {
      delays[size_t(d)].invert = true;
      j.out[j.outs++] = d;
      j.in[j.ins++] = d++;
    }
  }
}

void Membrane::reset()
{
  for (auto& dl : delays) dl.a = dl.b = dl.c = 0.;
}

Real Membrane::cycle(Real input, Real tension, Real loss)
{
  if (tension == 0.) tension = 0.0001;
  const Real yj = 2. * kDelta * kDelta / (tension * tension * kGamma * kGamma);
  const Real yjr = 1. / yj;
  if (loss >= 1.) loss = 0.99999;
  const int middle = nPoints / 2;
  Real result = 0.;
  for (int i = 0; i < nPoints; ++i)
  {
    const auto& j = junctions[size_t(i)];
    Real total = 0.;
    const Real yc = yj - Real(j.ins);
    for (int k = 0; k < j.ins; ++k) total += delays[size_t(j.in[k])].b;
    total = 2. * (total + yc * delays[size_t(j.self)].b) * yjr;
    if (i < middle) total += input / Real(middle);
    total *= loss;
    for (int k = 0; k < j.outs; ++k) delays[size_t(j.out[k])].a = total - delays[size_t(j.in[k])].b;
    delays[size_t(j.self)].a = total - delays[size_t(j.self)].b;
    if (i == 0) result = total;
  }
  for (auto& dl : delays)
  {
    if (dl.invert)
    {
      dl.b = (-dl.a + dl.c) * 0.5; // rim filter
      dl.c = -dl.a;
    }
    else
      dl.b = dl.a;
  }
  return result;
}

} // namespace tom
