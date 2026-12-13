// One voice: the cloud, the second oscillator that plays into its FM, sync and
// phase, the loop from the end of the voice back to the phases, and the analog
// chain (docs/01 has the drawing).
//
//   second osc --(FM, linear FM, phase, sync)--> CLOUD > decimator > Bessel --+
//        ^                                        | ^                         |
//        +---------------- Cloud > Mod -----------+ |   + second osc, x ring  |
//                                                   |   > shifter > folder    |
//   loop tone, saturation <-- FEEDBACK -------------+   > op-amp, capacitor   |
//        ^                                              > low pass gate <-----+
//        +--------------------------- body <-- + strike <--+
#pragma once

#include <array>

#include "Analog.h"
#include "Cloud.h"
#include "Params.h"

namespace e340
{

// Function generator: attack (RC towards 1.25), decay and release (RC, time =
// five time constants). Loop: starts again when the decay is over.
struct Envelope
{
  enum Stage { kIdle, kAttack, kDecay, kRelease };
  Stage stage = kIdle;
  float v = 0.f, kA = 1.f, kD = 1.f, kR = 1.f, sus = 1.f;
  bool loop = false;

  void set(double a, double d, double s, double r, bool cyc, double sr)
  {
    kA = float(1. - std::exp(-1.6094379 / (std::max(a, 1e-5) * sr)));
    kD = float(1. - std::exp(-5. / (std::max(d, 1e-5) * sr)));
    kR = float(1. - std::exp(-5. / (std::max(r, 1e-5) * sr)));
    sus = float(s);
    loop = cyc;
  }
  void on() { stage = kAttack; }
  void off() { if (stage != kIdle) stage = kRelease; }
  void reset() { stage = kIdle; v = 0.f; }
  E340_INLINE float tick()
  {
    switch (stage)
    {
      case kAttack:
        v += kA * (1.25f - v);
        if (v >= 1.f) { v = 1.f; stage = kDecay; }
        break;
      case kDecay:
        v += kD * (sus - v);
        if (loop && v - sus < 0.02f * (1.f - sus) + 1e-4f) stage = kAttack;
        break;
      case kRelease:
        v -= kR * v;
        if (v < 2e-5f) { v = 0.f; stage = kIdle; }
        break;
      case kIdle: break;
    }
    return v;
  }
};

// what the engine gives to every voice for a control block
struct BlockContext
{
  const double* p = nullptr;        // parameters, native units
  double hostSr = 48000.;
  int os = 2, n = 16;               // oversampling, host samples of the block
  struct Cell { int src, dst; float amt; };
  const Cell* cells = nullptr;      // crossings of the matrix in use
  int numCells = 0;
  float lfo[2]{};                   // -1 .. 1
  uint32_t shCount[2]{};            // sample & hold: index of the current step
  bool lfoSh[2]{};
  float breath = -1.f, foot = -1.f; // -1 = never received
  float globalTouch = 0.f, globalSlide = 0.f, globalWheel = 0.f;
  double bendSemis = 0.;            // bend of the plain keyboard
};

class Voice
{
public:
  void init(int index);
  void setRate(double hostSr, int os);
  void reset();

  // restart false: legato, the envelopes go on
  void noteOn(const BlockContext&, double pitch, float velocity, bool restart, bool glideFrom, double fromPitch);
  void noteOff();
  void kill(); // a few ms
  bool active() const { return on; }
  bool releasing() const { return !held; }
  float loudness() const { return heard; }

  // adds os * n samples to the bus
  void render(const BlockContext&, d2* bus);

  // --- keyboard and controllers (engine) ---
  int note = -1, channel = 0;
  bool key = false, sustained = false;
  uint32_t age = 0;
  double tuned = 60.;
  float bend = 0.f, touch = 0.f, slide = 0.f, wheel = 0.f;

  // --- display ---
  const Cloud& cloudRef() const { return cloud; }
  float src(int i) const { return source[size_t(i)]; }
  double hz() const { return shownHz; }
  float envelope() const { return env1.v; }
  float gateLevel() const { return gate.level(); }
  float loopLevel() const { return loopPeak; }
  double order() const; // 0 .. 1, how much the phases agree
  int count() const { return shownCount; }

private:
  struct Ramp
  {
    float v = 0.f, d = 0.f;
    E340_INLINE void to(double t, float k, bool snap) { if (snap) v = float(t); d = (float(t) - v) * k; }
    E340_INLINE float next() { const float y = v; v += d; return y; }
  };
  void modOscBlock(const BlockContext&, double hz, double sr);
  E340_INLINE float modOsc(float freqMul);

  Cloud cloud;
  Bessel bessel;
  Coupled warm;
  Gate gate;
  Body body;
  Shifter shifter;
  Folder folder;
  Envelope env1, env2;
  Orbit orbit, lorenz;
  Rng rng;

  // tolerances of this voice (-1 .. 1), slow drift of its pitch CV
  float tolTune = 0.f, tolScale = 0.f, tolCell = 0.f, tolGain = 0.f;
  double drift = 0., jitter = 0.;

  // note
  bool offPending = false; // note off not applied yet
  double sinceOn = 0.;     // s
  bool on = false, held = false, snap = true, dying = false;
  float vel = 0.f, random = 0.f, dieGain = 1.f, heard = 0.f;
  double pitchNow = 60., pitchTarget = 60.;
  std::array<float, kNumSources> source{};
  float sTouch = 0.f, sSlide = 0.f, sWheel = 0.f;
  double sBend = 0.;
  uint32_t lastSh[2]{};
  float shValue[2]{};

  // strike
  float stEnv = 0.f, stSlow = 0.f, stX = 0.37f, stHold = 0.f, stS1 = 0.f, stS2 = 0.f, stPh = 0.f;
  float rel = 1.f; // release of Hold

  // second oscillator
  double mPh = 0.;
  float mInc = 0.f, dMInc = 0.f, mLast = 0.f, mHeld = 0.f;
  int mWaveNow = 0;

  // loop
  float dcX = 0.f, dcM = 0.f, lpFb = 0.f, dcFb = 0.f, cloudMono = 0.f, loopOut = 0.f, loopPeak = 0.f;

  // decimator
  float crPh = 0.f;
  f2 crHold{};

  Ramp rPm, rFm, rLin, rRing, rXm, rFb, rFold, rFoldW, rBias, rOpen, rAmp, rHold, rMod, rDry, rWet, rShift;
  bool shiftOn = false, foldOn = false, bodyOn = false;
  float bodyEnergy = 0.f;
  double sr = 96000., shownHz = 0.;
  int shownCount = 8, bodyTick = 0;
};

} // namespace e340
