// The snare voice: stick, batter head (one of six models), resonant head,
// snares (one of three models), shell, hoop, contact click, drive, and the
// MDM1 gate VCA (aftertouch hold / choke, gate release). Mono, runs at the
// oversampled engine rate. A new hit strikes the same drum again: the heads
// keep ringing and are excited once more (rolls and flams build up like on a
// real drum instead of restarting).
#pragma once

#include <cstdint>

#include "Circuits.h"
#include "Params.h"

namespace snr
{

class Voice
{
public:
  void prepare(uint32_t seed);
  void setRate(real sampleRate);
  void reset();

  // a hit: velocity 0..1. flamSeconds > 0: a soft grace note now, the hit
  // itself that much later.
  void hit(const real* p, real velocity, real flamSeconds);
  // open for at least 2 ms: a pad sends note on and note off at the same
  // instant, and in Gate mode that hit was silent
  void setGate(bool held)
  {
    if (held) gateMin = int(0.002 * sr);
    gate = held;
  }
  void setTouch(real t) { touch = clip(t, 0.0, 1.0); }

  // kbdSemis: key (tracked) + pitch bend, semitones from the reference key
  void render(const real* p, real kbdSemis, real* out, int n);

  bool idle() const { return isIdle; }
  // stereo position of the last hit (MDM1 hit spread), -1..1
  real hitPan() const { return pan; }

  // live values for the editor (last block)
  static constexpr int kMaxPartials = 16;
  int livePartials = 0;        // batter head partials first, then the resonant head
  int livePartialsBatter = 0;
  real livePartialHz[kMaxPartials]{}, livePartialAmp[kMaxPartials]{};
  real liveBody = 0.0, liveWires = 0.0, liveGate = 0.0, liveBend = 0.0, livePitchHz = 226.0, liveRattle = 0.0;

private:
  static constexpr int kSub = 16; // coefficient update period (engine samples)
  static constexpr int kHeadModes = 2 * kMembraneModes;
  void strike(const real* p, real velocity);
  void renderSub(const real* p, real kbdSemis, real* out, int n);
  void updateCoefficients(const real* p, real kbdSemis);

  real sr = 48000.0;
  bool isIdle = true;
  Rng rng;

  // --- the hit ------------------------------------------------------------
  real hitAmp = 0.0;     // strength of the last hit
  real hard = 0.5;      // stick hardness 0..1 of the last hit
  real bendSt = 0.0;     // pitch bend at the hit, semitones
  real snappyHit = 1.0;  // wire level of the last hit (velocity offset)
  real radius = 0.5;    // strike radius (MODAL), 0 centre .. 1 edge
  real pitchJit = 1.0, decayJit = 1.0;
  real pan = 0.0;
  int pulsePos = 0, pulseLen = 1;
  real pulseNorm = 1.0;
  int chargeLeft = 0;     // oscillator / noise envelopes charge during the contact
  real chargeCoef = 1.0;
  int pendingLeft = 0;    // flam: samples before the main hit
  real pendingVel = 0.0;

  // --- envelopes ----------------------------------------------------------
  real penv = 0.0;              // bend (relaxation of the head)
  real oscEnv1 = 0.0, oscEnv2 = 0.0, idxEnv = 0.0; // 909 / FM
  real noiseEnv = 0.0;          // NOISE / SPRING snares
  real snapEnv = 0.0;
  real rattle = 0.0;            // WIRES follower
  real resoEnv = 0.0;           // WIRES: swing of the resonant head
  real crackEnv = 0.0;          // dense high modes of the batter head
  bool gate = false;
  int gateMin = 0;
  real touch = 0.0, touchSm = 0.0;
  real gateEnv = 0.0, heldEnv = 0.0, hitEnv = 0.0;

  // --- resonators and oscillators -----------------------------------------
  Mode head[kHeadModes];
  real headW[kHeadModes]{}, headHz[kHeadModes]{};
  int headCount = 0;
  Mode reso[3];  // resonant (snare side) head
  real resoHz[3]{};
  Mode shellM[2];
  real shellHz[2]{};
  Mode hoop[3];
  TriCore vco1, vco2;
  real fmPhaseC = 0.0, fmPhaseM = 0.0;
  real f0Now = 226.0;

  // --- snares -------------------------------------------------------------
  Svf noiseBp, wireHp, wireLp, springHp, springLp, snapHp, crackBp;
  DelayLine<8192> comb;
  DelayLine<4096> springLine;
  SmoothRandom springMod[6];
  real combDelay = 1.0, combFb = 0.4;
  real springBase[6]{}, springDepth = 0.0, springRate = 0.0;

  // --- drift ---------------------------------------------------------------
  SmoothRandom thermal;

  // --- per sub-block coefficients ----------------------------------------
  int model = kHeadModal, wireModel = kWireWires;
  real f0 = 226.0;
  real oscDec1 = 0.0, oscDec2 = 0.0, idxDec = 0.0;
  real noiseDec = 0.0, snapDec = 0.0;
  real penvDec = 0.0;
  real ratAtk = 0.0, ratRel = 0.0, rattleInv = 10.0, resoEnvRel = 0.0, chop = 0.5;
  real crackDec = 0.0, crackGain = 0.0;
  real ringMix = 0.0, vco2Gain = 0.5, fmIndex = 0.0;
  real f1Hz = 0.0, f2Hz = 0.0;
  real resoAudible = 0.0, resoCouple = 0.0;
  real bodyGain = 1.0, wireTarget = 1.0, wireGainSm = -1.0, snapGain = 0.0, shellGain = 0.0, rimGain = 0.0;
  real shellCouple = 0.0;
  real driveG = 1.0, driveMakeup = 1.0;
  real noiseGain = 1.0, noiseBpGain = 1.0;
  real gateRel = 0.0, hitEnvDec = 0.0, touchUp = 0.0, touchDown = 0.0, gateAtk = 0.0;
  real touchOpen = 0.0, touchChoke = 0.0;
};

} // namespace snr
