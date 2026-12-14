// The 28 hi-hat / cymbal engines of the MDM1, one class each, ported from the
// SynthDefs of studio/modules/drums.scd with the SC building blocks of
// ScUgens.h. Every engine renders one hit (its own VCA envelope through the
// MDM1 gate envelope, its hat filter at the end, like the SynthDefs).
#pragma once

#include <array>
#include <memory>

#include "Catalog.h"
#include "Params.h"
#include "ScUgens.h"

namespace hht
{

// what a hit is played with, refreshed every sub-block by the voice
struct HitParams
{
  double s[kNumSlots]{}; // slot values (engine slots, then HPF, Res, LPF, FEnv, FDec)
  double hz = 440.;     // fundamental, Hz engines (pitch reference x keyboard / tune / bend)
  double midi = 60.;    // pitch, MIDI engines (Plaits, Braids)
  double amp = 0.8;     // MDM1 amp: 0.8 x velocity
  double velocity = 1.;
  double touch = 0.;    // aftertouch 0..1
  double touchDepth = 0., touchTime = 0.25;
  bool gate = true;
  bool choked = false;  // a new hit took over (one-shot engines: key up is not a choke)
};

// The hat filter (~drumHatFilter): RHPF then RLPF with a shared resonance, an
// envelope (no attack, decay FDec) shifting both cutoffs by up to +-6 octaves.
struct HatFilter
{
  ScEnv env;
  EnvSpec spec;
  Svf hp, lp;        // HD: the analog prototype (trapezoidal SVF)
  ScRhpf scHp;       // MDM1: the SC formulas at 48 kHz
  ScRlpf scLp;
  bool sc = true;
  double lastH = -1.0, lastL = -1.0, lastRq = -1.0, maxF = 21600.0;
  double liveH = 20., liveL = 20000.; // for the editor
  void strike(const HitParams& p, const Rate& r);
  double process(double x, const HitParams& p, const Rate& r);
};

// per-voice resources shared by the engines
struct VoiceCore
{
  Rate r;
  Rng rng;
  GateEnv gate;
  EnvSpec gateSpec;
  HatFilter filter;
  // analog tolerance of the oscillators of this hit: frequency multipliers and
  // duty cycles (Schmitt trigger asymmetry), set by the voice at every hit
  double tol[8]{1, 1, 1, 1, 1, 1, 1, 1};
  double duty[8]{0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5};
  double analog = 0.;     // ANALOG 0..1 (resonator engines: strike variation)
  int impulseLeft = 0;    // Impulse.ar(0)
  double env = 0.;        // last VCA envelope value (editor)

  double white() { return rng.bi() * r.noise; }
  // Impulse.ar(0) as the MDM1 resonators get it: SC filters pre-roll their
  // first input sample, the impulse is seen twice (2 samples at 48 kHz)
  double impulse()
  {
    if (impulseLeft <= 0) return 0.;
    --impulseLeft;
    return 1.;
  }
  double vca(const HitParams& p) { return env = gate.next(gateSpec, p.gate, p.touch, p.touchDepth); }
  double hatFilter(double x, const HitParams& p) { return filter.process(x, p, r); }
};

class ModelBase
{
public:
  virtual ~ModelBase() = default;
  virtual void prepare(const Rate&) {}
  // a new hit: resets the state, starts the envelopes
  virtual void strike(VoiceCore&, const HitParams&) = 0;
  // n samples (mono, before the distortion)
  virtual void render(VoiceCore&, const HitParams&, double* out, int n) = 0;
  virtual void renderStereo(VoiceCore& c, const HitParams& p, double* left, double* right, int n)
  {
    render(c, p, left, n);
    std::copy_n(left, n, right);
  }
  // a new hit on a voice still sounding: true if the engine is one physical
  // object that takes the hit itself (Crucible), choke: damp it first
  virtual bool restrike(VoiceCore&, const HitParams&, bool /*choke*/) { return false; }
  // the MDM1 Line.kr safety: the hit is freed after this, s
  virtual double life(const HitParams&) const = 0;
  // the VCA envelope for these settings (editor graph)
  virtual EnvSpec envelope(const HitParams&) const = 0;
};

std::unique_ptr<ModelBase> makeAdditiveRide();
std::unique_ptr<ModelBase> makeAdditiveHat(bool tr808); // 808 HH, else 909 HH
std::unique_ptr<ModelBase> makeModel(int engineIndex);

} // namespace hht
