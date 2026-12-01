// The tom engines of the MDM1 that run inside a UGen with its own sample
// clock: the four Mutable Instruments wrappers of mi-UGens (Volker Böhm) and
// MembraneCircle (sc3-plugins). Their sound depends on the rate they run at
// (waveguide mesh, firmware constants), so, like in the studio, they run at
// 48 kHz, one SuperCollider block (64 samples) at a time, with the
// parameters read once per block like the UGens do. An Island renders those
// blocks and reads them at the engine rate (4-point Hermite).
//
//  ElementsTom  MiElements.cpp  : elements::Part, modal resonator, strike
//                                 exciter, soft limit of the outputs (stereo)
//  RingsTom     MiRings.cpp     : rings::Part + Strummer, internal exciter,
//                                 trigger on the first block (stereo)
//  PlaitsTom    MiPlaits.cpp    : plaits::Voice, engine 12 (modal resonator)
//  BraidsTom    MiBraids.cpp    : MacroOscillator STRUCK_DRUM (model 33) at
//                                 48 kHz, "resamp 2" output stage (decimation
//                                 per block, bit mask, signature waveshaper)
//  Membrane     Membrane.cpp    : the circular waveguide mesh of
//                                 MembraneCircle (size 1), rim guides and
//                                 rim filter, self loops for the tension
//
// The Mutable sources are the mi-UGens copy of the eurorack repository
// (libs/mi-eurorack), with the settable sample rate of Volker Böhm.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "Ugens.h"

namespace elements { class Part; }
namespace rings { class Part; class Strummer; }
namespace plaits { class Voice; }
namespace braids { class MacroOscillator; class SignatureWaveshaper; }

namespace tom
{

constexpr int kScBlock = 64;          // block of the studio server
constexpr Real kIslandRate = 48000.;  // rate of the studio server

// ---------------------------------------------------------------------------
// 48 kHz blocks read at the engine rate
class Island
{
public:
  void setRate(Real engineRate) { step = kIslandRate / engineRate; }
  void reset()
  {
    frac = 0.0;
    readPos = kScBlock;
    for (auto& h : hist) h.fill(0.);
  }
  // render(L, R) fills one 64 sample block at 48 kHz
  template <class F>
  void next(F&& render, Real& l, Real& r)
  {
    if (step == 1.0) // the engine runs at 48 kHz: no interpolation
    {
      if (readPos >= kScBlock) pull(render);
      l = blk[0][size_t(readPos)];
      r = blk[1][size_t(readPos)];
      ++readPos;
      return;
    }
    frac += step;
    while (frac >= 1.0)
    {
      frac -= 1.0;
      if (readPos >= kScBlock) pull(render);
      for (int c = 0; c < 2; ++c)
      {
        auto& h = hist[size_t(c)];
        h[0] = h[1];
        h[1] = h[2];
        h[2] = h[3];
        h[3] = blk[size_t(c)][size_t(readPos)];
      }
      ++readPos;
    }
    const Real t = frac;
    Real out[2];
    for (int c = 0; c < 2; ++c)
    {
      const auto& h = hist[size_t(c)];
      const Real c0 = h[1], c1 = 0.5 * (h[2] - h[0]), c2 = h[0] - 2.5 * h[1] + 2. * h[2] - 0.5 * h[3],
                 c3 = 0.5 * (h[3] - h[0]) + 1.5 * (h[1] - h[2]);
      out[c] = ((c3 * t + c2) * t + c1) * t + c0;
    }
    l = out[0];
    r = out[1];
  }

private:
  template <class F>
  void pull(F& render)
  {
    render(blk[0].data(), blk[1].data());
    readPos = 0;
  }
  Real step = 0.25;
  double frac = 0.0;
  int readPos = kScBlock;
  std::array<std::array<Real, 4>, 2> hist{};
  std::array<std::array<Real, kScBlock>, 2> blk{};
};

// ---------------------------------------------------------------------------
// One Synth of the MDM1 = a new UGen: start() rebuilds the module from
// scratch, as its constructor does.
class ElementsTom
{
public:
  ElementsTom();
  ~ElementsTom();
  void start();
  // v: decay, strength, geom, bright, damp, pos, mallet; pit: MIDI note
  void block(const Real* v, Real pit, bool gate, Real* L, Real* R);

private:
  std::unique_ptr<elements::Part> part;
  std::vector<uint16_t> reverb;
};

class RingsTom
{
public:
  RingsTom();
  ~RingsTom();
  void start();
  // v: decay, struct, bright, damp, pos, model; pit: MIDI note
  void block(const Real* v, Real pit, Real* L, Real* R);

private:
  std::unique_ptr<rings::Part> part;
  std::unique_ptr<rings::Strummer> strummer;
  std::vector<uint16_t> reverb;
  bool prevTrig = false, first = true;
  int prevPoly = 0;
  struct State;
  std::unique_ptr<State> st;
};

class PlaitsTom
{
public:
  PlaitsTom();
  ~PlaitsTom();
  void start();
  // v: harm, timbre, morph, decay, lpgColour, level; pitch: MIDI note
  void block(const Real* v, Real pitch, Real* L, Real* R);

private:
  std::unique_ptr<plaits::Voice> voice;
  std::vector<char> shared;
  bool first = true;
};

class BraidsTom
{
public:
  BraidsTom();
  ~BraidsTom();
  void start();
  // v: timbre, color, release, decim, bits, ws; pitch: MIDI note
  void block(const Real* v, Real pitch, Real* L, Real* R);
  Real liveHz = 0.;

private:
  std::unique_ptr<braids::MacroOscillator> osc;
  std::unique_ptr<braids::SignatureWaveshaper> ws;
  bool lastTrig = false;
  int blocks = 0;
};

// ---------------------------------------------------------------------------
// MembraneCircle: hexagonal waveguide mesh inside a circle
class Membrane
{
public:
  Membrane();
  void reset();
  // one sample: input -> output of junction 0 (tension 0..0.5, loss < 1)
  Real cycle(Real input, Real tension, Real loss);
  int points() const { return nPoints; }

private:
  struct Delay
  {
    Real a = 0., b = 0., c = 0.;
    bool invert = false;
  };
  struct Junction
  {
    int ins = 0, outs = 0;
    int in[7]{}, out[7]{};
    int self = 0;
  };
  std::vector<Delay> delays;
  std::vector<Junction> junctions;
  int nPoints = 0;
};

} // namespace tom
