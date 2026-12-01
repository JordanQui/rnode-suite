// One hit of the kick track, as a Synth of the MDM1 (main.scd noteOn):
//  - engine values = fader positions moved by velocity and mod wheel
//    (~drumModulatedParams / ~modApply: depth +-1 = one full travel),
//  - ~drumGateEnv: Env.asr gate envelope with the aftertouch VCA
//    (touchDepth > 0 holds the sound under the finger after a hit of
//    touchTime, < 0 chokes it), doneAction 2 at the end of the release,
//  - Line.kr(0, 1, life + release): hard end of the hit, maxHold 2 s of the
//    gate,
//  - per hit: the Evolver distortion + gate (after the VCA, like the
//    Evolver voices), then ~drumOut: random position in +-spread, Pan2 x sqrt 2.
//  - the analog character of evoPlugin (Analog.h): each voice of the pool has
//    its own component tolerances, VCO jitter on the pitch, OTA VCA.
#pragma once

#include <array>
#include <cstdint>

#include "Analog.h"
#include "Distortion.h"
#include "Kicks.h"

namespace kck
{

// Per block settings handed to the voices by the engine
struct VoiceControl
{
  int engine = 0;                 // currently selected engine
  const float* slots = nullptr;   // fader positions 0..1 (parameters)
  const float* velDepth = nullptr;
  const float* wheelDepth = nullptr;
  real wheel = 0;                 // CC1 0..1
  real pitchOffset = 0;           // tune + bend, semitones
  real keyTrack = 1;              // 0..1
  const real* tuning = nullptr;   // MIDI note -> fractional note
  real touchDepth = 0, touchTime = real(0.25);
  real dist = 0;                  // 0..99
  real analog = 0;                // analog character 0..2 (1 = nominal)
};

class Voice
{
public:
  static constexpr real kMaxHold = 2; // gate fallback of main.scd (maxHold)

  void setRate(const Ctx& c);
  // component tolerances and noise seeds of this voice (fixed, see Analog.h)
  void setTolerances(uint32_t seed);
  void start(int engine, int note, real velocity, real ampGain, real spreadPos, real touch, uint32_t seed,
             const VoiceControl& vc);
  void gateOff() { gate = false; }
  void steal(); // fast fade (voice reused)
  void setTouch(real t) { touch = t; }

  bool active() const { return isActive; }
  bool fading() const { return isActive && fadeLeft > 0; }
  int note() const { return key; }
  int engine() const { return eng; }
  real level() const { return lastEnv; }
  real hz() const { return kit.liveHz; }
  real distGain() const { return dist.gain(); }
  real distPeak() const { return distIn; }
  uint64_t age() const { return startStamp; }
  uint64_t startStamp = 0;

  // renders n engine samples (n <= kMaxBlock) and adds them to L / R
  void render(const VoiceControl& vc, real* L, real* R, int n);
  // last engine values (live display)
  const std::array<real, 10>& values() const { return v; }

  static constexpr int kMaxBlock = 16;

private:
  void computeValues(const VoiceControl& vc);
  real pitchFor(const VoiceControl& vc) const;

  Ctx ctx;
  Rng rng;
  Kit kit;
  DistortionGate dist;
  AnalogTolerance tol;
  VcoJitter jitter;
  VcaOta vca;
  Asr env, held;
  Perc hitEnv;
  LagUD touchLag;
  std::array<real, 10> v{};
  int eng = 0, key = 60;
  real vel = 1, amp = real(0.8), panL = 1, panR = 1, touch = 0, lastEnv = 0;
  real release = real(0.4), distIn = 0;
  real drift = 0; // analog tuning offset + VCO jitter, semitones
  int lifeLeft = 0, gateLeft = 0;
  int fadeLeft = 0, fadeLen = 1;
  bool gate = false, isActive = false, valuesFrozen = false;
};

} // namespace kck
