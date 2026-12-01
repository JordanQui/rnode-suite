// One complete Evolver voice (like one voice of a PolyEvolver): 2 analog +
// 2 digital oscillators, stereo analog filters/VCAs with their CV paths,
// tuned feedback, per-voice distortion/gate and highpass, 3 envelopes,
// 4 LFOs and the modulation routing.
#pragma once

#include <array>
#include <cstdint>

#include "MacroOsc.h"
#include "Modules.h"
#include "Params.h"

namespace evo
{

// Everything a voice needs from the engine for one control block.
struct GlobalCtx
{
  const float* p = nullptr;
  float sr = 48000.f;
  float seqValue[4]{};
  bool seqRunning = false;
  float stepSeconds = 0.125f;
  float clockMul = 1.f;
  float bendNorm = 0.f;   // -1..1 (master / non-MPE bend)
  float bendSemis = 0.f;  // in semitones
  float modWheel = 0.f, breath = 0.f, foot = 0.f, expression = 1.f, pressure = 0.f, timbre = 0.f;
  bool mpe = false;
  const float* chBendSemis = nullptr; // per MIDI channel (MPE)
  const float* chPressure = nullptr;
  const float* chTimbre = nullptr;
  const float* fb2 = nullptr;          // delay feedback 2 into the filter input, per sample
  const float* tuning = nullptr;       // MIDI note -> fractional pitch (128 entries)
  float lfoRefPhase[4]{};
};

class Voice
{
public:
  // allocates for maxRate (oversampled engine), then runs at sampleRate
  void prepare(float sampleRate, uint32_t seed, float maxRate = 0.f);
  // engine rate change without allocation. filterOvs: extra oversampling of
  // the analog filters (1 or 2)
  void setRate(float sampleRate, int filterOvs);
  void reset();

  // key events. triggerEnvs=false: key held but envelopes left to the sequencer
  void noteOn(const GlobalCtx& g, int note, float vel, int channel, bool triggerEnvs, bool glide);
  void legato(const GlobalCtx& g, int note, bool glide);
  void keyOff(bool releaseEnvs);
  void trigger(const GlobalCtx& g); // envelope retrigger (sequencer)
  void untrigger();

  bool isFree() const { return !keyHeld && !seqOwned && envA.stage == Envelope::kIdle; }

  // adds the voice output into outL/outR
  void render(const GlobalCtx& g, float* outL, float* outR, int n);

  // state visible to the engine / UI
  int note = 60;
  int channel = 0;
  float velocity = 0.8f;
  bool keyHeld = false;
  bool seqOwned = false;
  uint64_t age = 0;
  float polyPressure = 0.f;
  std::array<float, kNumDests> off{};
  float filtEnv = 0.f, ampEnv = 0.f, env3 = 0.f;
  float lfoOut[4]{};

private:
  void computeModulation(const GlobalCtx& g, int n);
  void updateGlide(const GlobalCtx& g, float dt);
  void startEnvs(const GlobalCtx& g);
  int pi(const GlobalCtx& g, int id) const
  {
    const float v = g.p[id];
    return int(v + (v >= 0 ? 0.5f : -0.5f));
  }

  bool sourceUsed(const GlobalCtx& g, int s) const;

  float sr = 48000.f;
  int filterOvs = 2;
  std::array<float, kNumSources> src{};

  // glide (per oscillator, in semitones)
  float pitchCur[4]{60, 60, 60, 60};
  float glideRate[4]{};
  bool hasPlayed = false;

  Envelope envF, envA, env3g;
  Lfo lfo[4];
  AnalogOsc osc1, osc2;
  DigitalOsc osc3, osc4;
  MacroOsc macro3, macro4; // Plaits engines (Osc3/4 model > 0)
  // digital oscillators run on the Evolver's 48 kHz DSP clock when the engine
  // is oversampled, then go through the DAC model
  static constexpr float kDspRate = 48000.f;
  bool dspClock = false;
  DacUpsampler<3> dac; // osc 3, osc 4, noise
  float dig[3][1024]{};
  float tolCut = 1.f, tolRes = 0.f; // component tolerances of this voice

  // Analog character: fixed random values of this voice in -1..1 (unit
  // tolerances), scaled by the Analog Character parameter at render time.
  struct Tolerances
  {
    float cut = 0.f, res = 0.f;            // filter cutoff / resonance
    float tune[2]{};                       // osc 1/2 base tuning
    float curve[2]{};                      // osc 1/2 core asymmetry
    float env[3]{};                        // envelope time constants
    float vcaGain = 0.f, vcaBias[2]{};     // VCA gain and OTA offsets
    float mixBias = 0.f;                   // mixer stage offset
    double stageBias[5][2]{};              // filter stage offsets (L, R)
    double stageG[4][2]{};                 // filter integrator cutoffs (L, R)
  } tol;
  float appliedAnalog = -1.f; // analog amount the filter character was set for
  VcoCharacter vco[2];
  VcoJitter jitter[2];
  MixerStage mixer;
  VcaOta vca[2];
  float last3 = 0.f, last4 = 0.f;
  LadderZdf<2> lpf; // left and right analog filters
  TunedFeedback tfb[2];
  float fbSample[2]{};
  Highpass4 hpf[2];
  DistortionGate dist;
  ml::NoiseGen<float> noise;
  CvPath cvVca[2], cvCut[2];
  float slop[4]{}, slopTarget[4]{};
  float slotLate[4]{}; // mod-slot amount modulation coming from a later slot
  uint32_t rng = 0xA5A5A5u;
};

} // namespace evo
