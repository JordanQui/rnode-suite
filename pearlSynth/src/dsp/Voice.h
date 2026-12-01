// One channel of the Pearl Syncussion SY-1: two CMOS VCOs, noise, the mode
// logic (A..F), the pole-spreading VCF, the VCA, EG1 (sweep), EG2 (dynamic),
// LFO and S&H. Mono, runs at the oversampled engine rate.
#pragma once

#include <cstdint>

#include "Circuits.h"
#include "Params.h"

namespace prl
{

// What the OSC MODE rotary switch wires together. The switch also moves the
// tuning of VCO 2 and the filter, like the hardware presets.
struct ModeSpec
{
  const char* name;
  bool osc1, osc2, noise; // sources fed to the VCF
  bool fm;                // VCO 1 modulates the frequency of VCO 2
  bool pseudoSaw;         // VCO 2 rising half runs very fast (mode E)
  bool eg2Pitch;          // the pitch sweep comes from EG2 / hit strength (mode D)
  float osc2Semis;        // VCO 2 tuning above VCO 1
  float filterOct;        // VCF offset
  float level;            // mix level into the VCF
  const char* hint;
};

const ModeSpec& modeSpec(int mode);
constexpr int kNumModes = 6;

class Voice
{
public:
  void prepare(uint32_t seed);
  void setRate(float sampleRate);
  void reset();

  // a hit: velocity 0..1
  void trigger(const float* p, float velocity);
  void setGate(bool held) { eg2.gate = held; }

  // kbdSemis: keyboard CV (tracked, glided) in semitones from C4.
  // bendSemis: pitch bend. wheel: mod wheel 0..1. Writes n samples.
  void render(const float* p, float kbdSemis, float bendSemis, float wheel, float* out, int n);

  // mean Newton iterations per sample of the VCF solver (tests)
  double vcfIterations() const { return vcf.samples ? double(vcf.iterations) / double(vcf.samples) : 0.0; }

  // live values for the editor (last block)
  float liveEg1 = 0.f, liveEg2 = 0.f, liveLfo = 0.f, liveCut1 = 0.f, liveCut2 = 0.f, livePitchHz = kRefHz;
  float liveRes = 0.f;

private:
  static constexpr int kSub = 16; // coefficient update period (engine samples)
  void renderSub(const float* p, float kbdSemis, float bendSemis, float wheel, float* out, int n);
  float random(); // -1..1

  float sr = 48000.f;
  bool idle = true;

  TriCore vco1, vco2;
  ExpoConverter expo1, expo2;
  PoleSpreadVcf vcf;
  DynamicEnvelope eg2;
  SweepEnvelope eg1;
  Lfo lfo;
  NoiseSource noise;
  Drift thermal;
  SupplySag sag;
  CvLag modLag; // LFO / S&H CV into the expo converters (audible lag near 50 Hz)

  float shHeld = 0.f;
  float s1Last = 0.f;   // shaped VCO 1 output (FM source)
  float e2Slow = 0.f;   // VCA CV feedthrough
  float hissGain = 2e-4f, noiseGain = 1.f;
  uint32_t rng = 0x12345u;

  // smoothed panel CVs (faders are RC filtered on the board)
  bool smInit = false;
  float tuneSm = 0.f, widthSm = 0.f, fmSm = 0.f, spreadSm = 0.5f, resSm = 0.f, driveSm = 1.f,
        blendSm = 0.f, offsetSm = 0.f;
};

} // namespace prl
