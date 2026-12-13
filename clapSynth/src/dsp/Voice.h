// One hit of an engine: like a Synth of the MDM1 (one per note), it owns the
// engine state and the VCA / gate envelope, then the OTA VCA's own curve, the
// Evolver's distortion + gate (per voice, as on the Evolver) and the random
// stereo position of the hit (MDM1 Spread). Runs at the oversampled engine rate.
#pragma once

#include <array>
#include <memory>

#include "AnalogCharacter.h"
#include "ClapModels.h"
#include "Distortion.h"
#include "MiModels.h"

namespace clp
{

// what the engine shares with every voice for a block
struct SharedParams
{
  int engine = 0;
  double pos[kNumSlots]{};   // fader positions
  double vel[kNumSlots]{};   // velocity depths
  double wheel[kNumSlots]{}; // wheel depths
  double wheelValue = 0.;
  double tune = 0., keyTrack = 1., bend = 0.; // semitones / ratio
  double touchDepth = 0., touchTime = 0.25;
  double distortion = 0.;
  BodyParams body; // hz: harmonic 1 at the reference key, TUNE 0
  const double* tuningTable = nullptr; // MIDI note -> fractional MIDI pitch
};

// component values of a hit (factors, 1 = ideal)
struct HitTolerance
{
  double tune[8]{1, 1, 1, 1, 1, 1, 1, 1}, cut[8]{1, 1, 1, 1, 1, 1, 1, 1}, time[4]{1, 1, 1, 1};
  double analog = 0.; // OTA VCA: 0 = ideal, 2 = the suite's Analog Character 100
};

class Voice
{
public:
  Voice();
  void allocate(double maxRate) // message thread
  {
    for (auto& m : models) m->allocate(maxRate);
  }
  // engine: the rate the engines run at (48 kHz MDM1, or the oversampled
  // rate in HD), outRate: the oversampled back end
  void setRate(const Rate& engine, double outRate);

  bool active() const { return on; }
  bool gated() const { return on && gate && !released; }
  int note() const { return key; }
  int engine() const { return eng; }
  long long age() const { return started; }

  // strike: velocity 0..1, amp the MDM1 amp (0.8 x velocity curve), pan -1..1
  void start(const SharedParams& sp, int note, double velocity, double amp, double pan, const HitTolerance& tol,
             double pressure, long long stamp, uint64_t seed);
  // the key is up. The VCA opens first (2 ms at least): a note-off in the same
  // block as its note-on (short sequencer notes) must not swallow the hit
  void release() { released = true; }
  // a hit without a key (TRIGGER): it lets go by itself after this, s
  void oneShot(double seconds)
  {
    released = true;
    minGate = seconds * core.r.sr;
  }
  void stop() { on = false; }
  void setPressure(double p) { pressure = p; }

  // adds n samples to L / R
  void render(const SharedParams& sp, double* L, double* R, int n);

  // live values (editor)
  double liveEnv() const { return core.env; }
  double liveDistIn = 0.;
  double distGain() const { return dist.gain(); }
  double pitchHz() const { return hp.hz; }

private:
  static constexpr int kBlock = 16; // engine samples per parameter update
  void compute(const SharedParams& sp);
  void renderBlock();
  double pull()
  {
    if (ePos >= kBlock) renderBlock();
    return ebuf[ePos++];
  }

  VoiceCore core;
  std::array<std::unique_ptr<ModelBase>, kNumEngines> models;
  DistortionGate dist;
  HitParams hp;
  bool on = false, gate = false, released = false, frozen = false;
  int key = 60, eng = 0;
  double velocity = 1., amp = 0.8, pressure = 0.;
  double gainL = 1., gainR = 1.;
  // analog character of evoPlugin on this hit: OTA VCA (at the engine rate,
  // like the VCA it belongs to) and the A/D in front
  // of the distortion (2 = evoPlugin's Analog Character 100)
  ac::AsymStage acVca;
  double acGain = 1., acAmount = 0.;
  long long started = 0;
  double lifeLeft = 0.0, holdLeft = 0.0, minGate = 0.0;
  double fade = 1., fadeStep = 0.;
  bool fading = false;
  Resampler48 up; // MDM1: 48 kHz engine -> oversampled back end
  bool resample = false;
  const SharedParams* cur = nullptr;
  double ebuf[kBlock]{};
  int ePos = kBlock;
  double blockPeak = 0.;
};

} // namespace clp
