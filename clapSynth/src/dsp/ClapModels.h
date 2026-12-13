// The 14 engines of the MDM1 Clap track, one class each, ported from the
// SynthDefs of studio/modules/drums.scd with the SC building blocks of
// ScUgens.h. Every engine renders one hit, with its own VCA envelope (the MDM1
// gate envelope).
#pragma once

#include <array>
#include <memory>

#include "Body.h"
#include "Catalog.h"
#include "Params.h"
#include "ScUgens.h"

namespace clp
{

// what a hit is played with, refreshed every sub-block by the voice
struct HitParams
{
  double s[kNumSlots]{}; // slot values
  double hz = 440.;      // fundamental, Hz engines (pitch reference x keyboard / tune / bend)
  double midi = 60.;     // pitch, MIDI engines (Plaits, Braids)
  double ratio = 1.;     // noise claps: TUNE and the bend move the colour (1 = MDM1)
  double amp = 0.8;      // MDM1 amp: 0.8 x velocity
  double touch = 0.;     // aftertouch 0..1
  double touchDepth = 0., touchTime = 0.25;
  bool gate = true;
  BodyParams body; // the two sines of the hands
};

// per-voice resources shared by the engines
struct VoiceCore
{
  Rate r;
  Rng rng;
  GateEnv gate;
  EnvSpec gateSpec;
  // analog tolerances of this voice (factors, 1 = ideal), set at every hit:
  // oscillators and resonators, filters of the hands, RC times (spacing of the
  // hands, length of a hand, tail, LFO)
  double tune[8]{1, 1, 1, 1, 1, 1, 1, 1};
  double cut[8]{1, 1, 1, 1, 1, 1, 1, 1};
  double time[4]{1, 1, 1, 1};
  // When scsynth creates a Synth, every UGen computes its first sample once
  // before the first block: the filters see sample 0 twice (envelopes and
  // oscillators do not move). Engines that start on an impulse ring by it:
  // they run this pre-roll (one 48 kHz sample, discarded).
  bool preroll = false;
  int impulseLeft = 0; // Impulse.ar(0)
  double env = 0.;     // last VCA envelope value (editor)
  Body body;           // claps: the two sines struck by every hand

  double white() { return rng.bi() * r.noise; }
  // Impulse.ar(0): one 48 kHz sample (plus the pre-roll)
  double impulse()
  {
    if (impulseLeft <= 0) return 0.;
    --impulseLeft;
    return 1.;
  }
  double vca(const HitParams& p) { return preroll ? 0. : env = gate.next(gateSpec, p.gate, p.touch, p.touchDepth); }
};

class ModelBase
{
public:
  virtual ~ModelBase() = default;
  // delay lines, for the highest engine rate (message thread)
  virtual void allocate(double /*maxRate*/) {}
  virtual void prepare(const Rate&) {}
  // a new hit: resets the state, starts the envelopes
  virtual void strike(VoiceCore&, const HitParams&) = 0;
  // n samples (mono, before the distortion)
  virtual void render(VoiceCore&, const HitParams&, double* out, int n) = 0;
  // the MDM1 Line.kr safety: the hit is freed after this, s
  virtual double life(const HitParams&) const = 0;
  // the VCA envelope for these settings (editor graph)
  virtual EnvSpec envelope(const HitParams&) const = 0;
  // the envelope inside the engine (hands and tail) at t seconds, without
  // its random part (editor graph); length: when it has died out
  virtual double contour(const HitParams&, double /*t*/) const { return 1.; }
  virtual double contourLength(const HitParams&) const { return 0.; }
};

std::unique_ptr<ModelBase> makeModel(int engineIndex);

} // namespace clp
