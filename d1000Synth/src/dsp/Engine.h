// D-1K engine: the four voices of the D-1000 played as MIDI pads, sharing one
// plate supply, summed by the level pots into the tube preamp of the mix
// output. Direct (per voice) outputs like the hardware's separate jacks.
// Runs oversampled, decimated by halfband FIRs.
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "Distortion.h"
#include "Oversampling.h"
#include "Params.h"
#include "Voices.h"

namespace d1k
{

// Written by the audio thread, read by the editor.
struct LiveState
{
  std::array<std::atomic<float>, kNumVoices> level{};   // voice output peak (volts, decaying)
  std::array<std::atomic<float>, kNumVoices> current{}; // tube current (mA)
  std::array<std::atomic<float>, kNumVoices> ringHz{};  // frequency set by the LDRs now
  std::array<std::atomic<int>, kNumVoices> hits{};      // incremented on every hit (pad LEDs)
  std::atomic<float> supply{45.f};  // B+ rail (V)
  std::atomic<float> preampIn{0.f}; // peak grid drive of the preamp (V)
  std::atomic<float> preampI{0.f};  // preamp plate current (mA)
  std::atomic<float> peak{0.f};
  std::atomic<float> distIn{0.f}, distGate{0.f};
  std::atomic<float> cpu{0.f};      // Newton iterations per sample (stats)
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

// One ringing voice (DRUM 1, DRUM 2, SNARE): trigger shaper -> transistor ->
// pentode / follower / LDR twin-T, the sweep envelope on the LDR CV, output
// coupling capacitor. Skipped when silent (state kept).
struct RingVoice
{
  DrumCircuit circuit;
  float baseHz = 60.f, t60 = 0.5f;
  float sweepEnv = 0.f, sweepCoef = 0.999f, sweepOctaves = 0.f;
  float baseVolts = 0.f, baseCoef = 0.99f; // trigger base pulse
  float out = 0.f, hpState = 0.f, hpPrev = 0.f, hpCoef = 0.9999f;
  float peak = 0.f;
  int quiet = 0;
  bool active = false;
  double ringNow = 60.0;
  double lastTarget = -1.0, lastT60 = -1.0, f0 = 60.0, rho = 1.0; // calibration cache
};

class Engine
{
public:
  Engine();

  void prepare(double sampleRate);
  void reset();

  void setParam(int id, float value) { p[size_t(id)] = value; }
  float getParam(int id) const { return p[size_t(id)]; }
  void loadDefaults();

  void noteOn(int note, float velocity);
  void noteOff(int) {}
  void allNotesOff() {}
  void hit(int voice, float velocity); // pad click

  // main: mono mix output (preamp). direct: optional per voice outputs
  // (nullptr = not wanted), each mono.
  void process(float* outL, float* outR, int n, float* const* direct = nullptr);

  LiveState live;
  double newtonIterations() const;
  double preampIterations() const { return preamp.samples > 0 ? preamp.iterations / preamp.samples : 0.0; }

private:
  static constexpr int kHostChunk = 64;
  static constexpr int kMaxOversampling = 4;
  void applyOversampling(int index);
  void syncRate()
  {
    if (pi(oversampling) != osIndex) applyOversampling(pi(oversampling));
  }
  void updateControls(int nEngine); // once per sub-block
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }
  float trigVolts(float velocity) const;

  std::array<float, kNumParams> p{};
  float hostSr = 48000.f, sr = 96000.f;
  int osFactor = 2, osIndex = -1;

  RingVoice ring[3];
  NoiseGate cymbal, snap;
  float cymTrig = 0.f, snapTrig = 0.f; // trigger pulses (V), decaying
  float cymTrigCoef = 0.99f;
  float cymHp = 0.f, cymHpPrev = 0.f, cymHpCoef = 0.9f, cymLp = 0.f, cymLpCoef = 0.5f;
  float snapHp = 0.f, snapHpPrev = 0.f, snapHpCoef = 0.9f;
  float cymOut = 0.f, snapOut = 0.f;
  float cymDc = 0.f, snapDc = 0.f;
  bool cymDcInit = false, snapDcInit = false;
  bool cymActive = false, snapActive = false;
  AvalancheNoise noise;
  PlateSupply supply;
  Preamp preamp;
  float preHp = 0.f, preHpPrev = 0.f, preHpCoef = 0.9999f;
  float humPhase = 0.f;
  double loadCurrent = 0.0;

  // smoothed controls
  float levelSm[kNumVoices]{}, levelTarget[kNumVoices]{}, levelCoef = 0.001f;
  float driveSm = 1.f;

  // pending hits (velocity), applied at the next engine sample
  std::array<float, kNumVoices> pendingVel{};
  std::array<bool, kNumVoices> pending{};

  float buf[kHostChunk * kMaxOversampling]{};
  float dbuf[kNumVoices][kHostChunk * kMaxOversampling]{};
  float tmp[kHostChunk * 2]{};
  HalfbandDecimator decLong, decShort;
  HalfbandDecimator dLong[kNumVoices], dShort[kNumVoices];
  DistortionGate dist;
  float level = 0.f, levelOutCoef = 1.f;
  bool levelInit = false;
  float outDcState = 0.f, outDcPrev = 0.f, outDcCoef = 0.9995f;
  int scopeDecim = 0;
};

} // namespace d1k
