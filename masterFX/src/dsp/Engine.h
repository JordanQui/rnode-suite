// MasterFX engine: the whole strip, oversampled (1x / 2x / 4x, linear phase
// halfband FIR, integer latency reported to the host). JUCE independent.
//
// Per channel, at the oversampled rate (see Circuits.h for the models):
//   converter -> line receiver (TRIM) -> HPF -> EQ -> class A DRIVE
//   -> dbx 202 VCA (bus compressor / limiter, parallel MIX) -> 5532 line amp
//   -> HARMONICS (8755) -> OUTPUT -> output stage clipping at the CEILING
// The compressor sidechain is stereo linked (diode OR at the timing node).
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "Circuits.h"
#include "Params.h"

namespace mfx
{

// values published by the audio thread for the editor
struct LiveState
{
  std::atomic<float> inPeak[2]{}, outPeak[2]{}; // linear, max since last read (exchange(0) to read)
  std::atomic<float> grDb{0.f};                 // compressor gain reduction
  std::atomic<float> levelDb{-60.f};            // detector input level re threshold 0 (dB)
  std::atomic<float> driveHeat{0.f}, hxHeat{0.f};
  std::atomic<float> clipDb{0.f};               // max reduction by the ceiling stage since last read
};

class Engine
{
public:
  static constexpr int kChunk = 32; // base samples per control block
  static constexpr int kMaxOs = 4;

  Engine();
  void prepare(double sampleRate);
  void reset();

  void setParam(int id, float v) { target[size_t(id)] = v; }
  float getParam(int id) const { return target[size_t(id)]; }

  // in place, any block size
  void process(float* L, float* R, int n);

  int osFactorNow() const { return osFactor; }
  int latencySamples() const { return latencyFor(osFactor == 1 ? 0 : (osFactor == 2 ? 1 : 2)); }
  static int latencyFor(int osIdx);

  LiveState live;

  // steady state transfer of the compressor (for the editor / tests):
  // input sine peak (dBFS, at the VCA) -> gain reduction (dB)
  static float staticGrDb(float peakDbfs, float thresholdDb, int ratio, int release, int attack);

private:
  void configure(bool force);
  void processChunk(float* L, float* R, int n);
  void updateEq(bool force);

  struct Smooth
  {
    float cur = 0.f, tgt = 0.f;
    void snap(float v) { cur = tgt = v; }
    float step(float a) { return cur += a * (tgt - cur); }
  };

  struct Channel
  {
    LineReceiver receiver;
    OnePole hpf1;
    ml::Hipass<float> hpf2;
    ml::Hipass<float> scHpf;
    ml::LoShelf<float> lfShelf;
    ml::HiShelf<float> hfShelf;
    ml::Bell<float> lfBell, lmf, hmf, hfBell;
    ClassAStage drive;
    BlackmerVca vca;
    OpAmp lineAmp;
    HarmonicsStage hx;
    ml::NoiseGen<float> noise;
    OnePole noiseColour;
    float tolGr = 0.f, tolMakeup = 0.f;
    float driveHeat = 0.f;
    // oversampled buffers
    std::array<float, kChunk * kMaxOs> os{};
    std::array<float, kChunk * 2> os2{};
    HalfbandUp upA, upB;
    HalfbandDown downA, downB;
    std::array<float, 2> delay4{}; // integer latency at 4x
  };

  std::array<float, kNumParams> target{};
  std::array<float, kNumParams> applied{};
  double baseRate = 48000.0;
  int osIndex = 1, osFactor = 2;
  float osRate = 96000.f;
  bool prepared = false;

  std::array<Channel, 2> ch;
  BusCompDetector det;
  OnePole cvFilter; // 100R / 100n on the VCA control
  float smoothA = 0.001f;
  Smooth trimG, driveG, thr, makeup, mix, hxDriveG, satFeed, dryFeed, outG, ceilV;

  // equaliser (smoothed per chunk)
  struct EqState
  {
    float hfG, hfF, hmfG, hmfF, hmfQ, lmfG, lmfF, lmfQ, lfG, lfF, hpf;
  } eqCur{}, eqShown{};
  float eqSmoothA = 0.1f;
  bool eqDirty = true;
  ml::Hipass<float>::Coeffs hpfC{}, scHpfC{};
  ml::LoShelf<float>::Coeffs lfShelfC{};
  ml::HiShelf<float>::Coeffs hfShelfC{};
  ml::Bell<float>::Coeffs lfBellC{}, lmfC{}, hmfC{}, hfBellC{};

  // discrete settings currently applied
  int ratioIdx = 1, attackIdx = 5, releaseIdx = 4, scHpfIdx = 0, masIdx = 1, eqTypeIdx = 0;
  bool compOn = true, eqOn = true, hxOn = true, curveOn = true, satOn = false, hexOn = false, clipOn = true,
       analogOn = true, noiseOn = false, hpfOn = false;
  float noiseAmp = 0.f;
};

} // namespace mfx
