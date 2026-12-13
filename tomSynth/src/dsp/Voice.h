// One hit of the tom track, as a Synth of the MDM1 (main.scd noteOn):
//  - engine values = fader positions moved by velocity and mod wheel
//    (~drumModulatedParams / ~modApply: depth +-1 = one full travel),
//  - ~drumGateEnv: Env.asr gate envelope with the aftertouch VCA
//    (touchDepth > 0 holds the sound under the finger after a hit of
//    touchTime, < 0 chokes it), doneAction 2 at the end of the release,
//  - Line.kr(0, 1, life + release): hard end of the hit, maxHold 2 s of the
//    gate,
//  - per hit: the Evolver distortion + gate (after the VCA, like the
//    Evolver voices), then ~drumOut: random position in +-spread, Pan2 x sqrt 2
//    (a stereo hit: one Pan2 per side).
#pragma once

#include <array>
#include <cstdint>

#include "AnalogCharacter.h"
#include "Distortion.h"
#include "Toms.h"

namespace tom
{

// Per block settings handed to the voices by the engine
struct VoiceControl
{
  int engine = 0;              // currently selected engine
  const Real* slots = nullptr;  // fader positions 0..1
  const Real* velDepth = nullptr;
  const Real* wheelDepth = nullptr;
  Real wheel = 0.;           // CC1 0..1
  Real pitchOffset = 0.;     // tune + bend, semitones
  Real keyTrack = 1.;        // 0..1
  const Real* tuning = nullptr; // MIDI note -> fractional note
  Real touchDepth = 0., touchTime = 0.25;
  Real dist = 0.;            // 0..99
  Real analog = 0.;          // analog character 0..2 (1 = nominal)
};

class Voice
{
public:
  static constexpr Real kMaxHold = 2.; // gate fallback of main.scd (maxHold)

  void setRate(const Ctx& c);
  // component tolerances of this voice of the pool (analog character)
  void setTolerances(uint32_t seed);
  void start(int engine, int note, Real velocity, Real ampGain, Real spreadPos, Real touch, uint32_t seed,
             const VoiceControl& vc);
  void gateOff() { gate = false; }
  void steal(); // fast fade (voice reused)
  void setTouch(Real t) { touch = t; }

  bool active() const { return isActive; }
  bool fading() const { return isActive && fadeLeft > 0; }
  int note() const { return key; }
  int engine() const { return eng; }
  Real level() const { return lastEnv; }
  Real hz() const { return kit.liveHz; }
  Real distGain() const { return dist.gain(); }
  Real distPeak() const { return distIn; }
  uint64_t age() const { return startStamp; }
  uint64_t startStamp = 0;

  // renders n engine samples (n <= kMaxBlock) and adds them to L / R
  void render(const VoiceControl& vc, Real* L, Real* R, int n);
  // last engine values (live display)
  const std::array<Real, 10>& values() const { return v; }

  static constexpr int kMaxBlock = 16;

private:
  void computeValues(const VoiceControl& vc);
  Real semisFor(const VoiceControl& vc) const; // offset from the reference note
  Real pitchFor(const VoiceControl& vc) const;

  Ctx ctx;
  Rng rng;
  Kit kit;
  DistortionGate dist;
  Asr env, held;
  Perc hitEnv;
  LagUD touchLag;
  std::array<Real, 10> v{};
  int eng = 0, key = 60;
  Real vel = 1., amp = 0.8, touch = 0., lastEnv = 0.;
  Real panLL = 1., panLR = 1., panRL = 0., panRR = 0.; // ~drumOut: (L, R) of the hit -> (L, R) out
  Real release = 0.4, distIn = 0.;
  int lifeLeft = 0, gateLeft = 0, strikeLeft = 0;
  int fadeLeft = 0, fadeLen = 1;
  bool gate = false, isActive = false, valuesFrozen = false;
  // analog character (AnalogCharacter.h): fixed tolerances of this voice
  ac::Tolerances tol;
  ac::VcoJitter jitter;
  ac::AsymStage vca;
  Real drift = 0.; // analog tuning offset + VCO jitter, semitones
};

} // namespace tom
