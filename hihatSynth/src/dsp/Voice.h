// One hit of an engine: like a Synth of the MDM1 (one per note), it owns the
// engine state, the VCA / gate envelope, the hat filter, then the Evolver's
// distortion + gate (per voice, as on the Evolver) and the random stereo
// position of the hit (MDM1 Spread). Runs at the oversampled engine rate.
#pragma once

#include <array>
#include <memory>

#include "AnalogCharacter.h"
#include "Distortion.h"
#include "HatModels.h"
#include "MiModels.h"

namespace hht
{

// what the engine shares with every voice for a block
struct SharedParams
{
  int engine = 0;
  double pos[kNumSlots]{};   // fader positions (filter slots too)
  double vel[kNumSlots]{};   // velocity depths
  double wheel[kNumSlots]{}; // wheel depths
  double wheelValue = 0.;
  double tune = 0., keyTrack = 1., bend = 0.; // semitones / ratio
  double touchDepth = 0., touchTime = 0.25;
  double distortion = 0.;
  const double* tuningTable = nullptr; // MIDI note -> fractional MIDI pitch
};

class Voice
{
public:
  static constexpr double kTrim = 0.5; // MDM1 levels (peaks up to +6 dBFS at amp 0.8) -> plug-in

  Voice();
  // engine: the rate the engines run at (48 kHz MDM1, or the oversampled
  // rate in HD), outRate: the oversampled back end
  void setRate(const Rate& engine, double outRate, bool hd);

  bool active() const { return on; }
  bool gated() const { return on && gate && !released; }
  int note() const { return key; }
  int engine() const { return eng; }
  long long age() const { return started; }

  // strike: velocity 0..1, amp the MDM1 amp (0.8 x velocity curve), pan -1..1
  void start(const SharedParams& sp, int note, double velocity, double amp, double pan, const double* tol,
             const double* duty, double analog, double pressure, long long stamp, uint64_t seed);
  // a new hit on this voice's engine object (Crucible: one plate); false if
  // the engine takes one voice per hit
  bool restrike(const SharedParams& sp, int note, double velocity, double amp, double pressure, long long stamp,
                bool choke);
  // the gate stays open for at least 2 ms: a trigger pad sends note on and note
  // off at the same instant, and such a hit made no sound at all
  void release() { released = true; }
  // a new hit takes over: one-shot engines, which ignore the key, stop too
  void choke() { released = choked = true; }
  bool ringing() const { return on && (gated() || (isOneShot(eng) && !choked)); }
  void stop() { on = false; }
  void setPressure(double p) { pressure = p; }

  // adds n samples to L / R
  void render(const SharedParams& sp, double* L, double* R, int n);

  // live values (editor)
  double liveEnv() const { return core.env; }
  double liveHpf() const { return core.filter.liveH; }
  double liveLpf() const { return core.filter.liveL; }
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
  Rate normalRate;
  double outputRate = 48000.;
  bool stereo = false, legacyFilter = true;
  double rightBuffer[kBlock]{};
  DistortionGate dist, rightDist;
  HitParams hp;
  bool on = false, gate = false, frozen = false;
  int key = 60, eng = 0;
  double velocity = 1., amp = 0.8, pressure = 0.;
  double gainL = 1., gainR = 1.;
  // analog character of evoPlugin on this hit: OTA VCA and the A/D in front
  // of the distortion (amount = ANALOG / 50: 1 = evoPlugin's nominal)
  ac::AsymStage acVca;
  double acGain = 1., acAmount = 0.;
  long long started = 0;
  double lifeLeft = 0.0, holdLeft = 0.0, minGate = 0.0;
  bool released = false, choked = false;
  double fade = 1., fadeStep = 0.;
  bool fading = false;
  Resampler48 up; // MDM1: 48 kHz engine -> oversampled back end
  bool resample = false;
  const SharedParams* cur = nullptr;
  double ebuf[kBlock]{};
  int ePos = kBlock;
  double blockPeak = 0.;
};

} // namespace hht
