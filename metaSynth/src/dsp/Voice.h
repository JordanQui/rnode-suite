// One MetaSynth voice: section A and section B (3 sines in an FM chain,
// triangle, bipolar pulse, noise, drive, analog filter, level/pan), A/B
// crossfade, ring modulation, amp envelope, the Evolver distortion stage,
// and the drawn curves of the section faders.
#pragma once

#include <array>
#include <cstdint>

#include "Analog.h"
#include "AnalogCharacter.h"
#include "Curve.h"
#include "Params.h"
#include "Oscillators.h"

namespace meta
{

constexpr int kMaxBlock = 512;                       // control block at the engine rate
constexpr int kVoiceFaders = 2 * kSectionFaders;     // faders evaluated per voice

// Everything a voice needs from the engine for one control block.
struct VoiceCtx
{
  const float* p = nullptr;
  const CurveTables* curves = nullptr;
  const double* freePhase = nullptr; // engine phase of every curve ("Free" trigger)
  float sr = 48000.f;
  int filterOvs = 2;
  bool wideBlep = true; // 4 point polyBLEP (oversampled engine)
  float beatsPerSec = 2.f;
  float bendSemis = 0.f;
  float abMix = 50.f, ring = 0.f; // global faders, after their curves
  float dist = 0.f;               // Evolver distortion amount
  float dronePitch = 36.f;        // Drone Note, tuned
  float analog = 0.f;             // analog character, 0 ideal .. 1 nominal .. 2
};

// value of a fader after its curve. phase: curve phase. Returns the
// normalised value (0..1 of the fader range), writes the native value.
float applyCurve(const float* p, const CurveTables* curves, int fader, float phase, float& native);
// cycles per second of a curve rate
float curveHz(float rate, float beatsPerSec);
// faders whose curve output is de-clicked (smoothed over a few ms): all but
// pitches (a jump stays crisp, the phase is continuous anyway) and stepped faders
bool deClicked(int fader);
constexpr float kDeClickSeconds = 0.005f;

class Voice
{
public:
  void prepare(float sampleRate, uint32_t seed);
  void setRate(float sampleRate);
  void reset();

  // gate on, curves restarted (Retrig / One-shot)
  void noteOn(float notePitch, float vel, bool glideFrom, float fromPitch);
  void setPitch(float p) { targetPitch = p; }
  void retrigCurves();
  void gateOff() { gate = false; }

  bool isFree() const { return !gate && env < 1e-4f && envTarget == 0.f; }
  void render(const VoiceCtx& c, float* outL, float* outR, int n);

  // state visible to the engine / UI
  bool gate = false;
  bool keyHeld = false;
  int note = 60;
  uint64_t age = 0;
  float targetPitch = 60.f;
  std::array<float, kVoiceFaders> norm{};  // effective fader positions 0..1
  std::array<double, kVoiceFaders> phase{}; // curve phases (Retrig / One-shot)
  std::array<float, kVoiceFaders> shownPhase{};

private:
  struct Section
  {
    double sp[3]{};                  // sine phases
    float inc[3]{};                  // phase increments at the end of the last block
    BlepOscillator tri, pls;
    float triBuf[kMaxBlock]{}, plsBuf[kMaxBlock]{};
    Rng noise;
    AdaaClipper clip;
    OtaLowpass ota;
    SvfFilter svf;
    CvPath cvCut, cvLvl;
    Drift drift[5];
    // previous block values, for per sample ramps
    float l[6]{}, fm = 0.f, drive = 0.f, res = 0.f, panL = 0.7071f, panR = 0.7071f;
    float oct = -100.f, lvl = 0.f; // cutoff (octaves) and level CV targets
    float driveGain = 1.f;
    float tol = 1.f; // component tolerance of the filter
    ac::VcoJitter jitter[5];
    ac::AsymStage mixer, vca;
    float mixCap = 0.f; // charge of the coupling capacitor in front of the filter
    bool active = false;
  };

  void computeControls(const VoiceCtx& c, float dt);
  // renders one section into out (mono), returns false if silent
  bool renderSection(const VoiceCtx& c, int s, float* out, int n, float dt);

  float sr = 48000.f;
  float velocity = 0.8f;
  float pitch = 60.f;
  float env = 0.f, envTarget = 0.f;
  std::array<float, kVoiceFaders> val{}; // native values after the curves
  std::array<Smooth2, kVoiceFaders> valSm{};
  bool snapControls = true; // a voice starting from silence takes its values at once
  Section sec[2];
  float bufA[kMaxBlock]{}, bufB[kMaxBlock]{};
  float lastMixA = 0.7071f, lastMixB = 0.7071f, lastRing = 0.f;
  EvoDistortion dist; // after the amp envelope, like on the Evolver
  ac::Tolerances tol; // analog character of this voice
  Rng rng;
};

} // namespace meta
