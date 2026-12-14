// ClapSynth engine: the hits of the additive clap (a new one chokes the
// previous one, like the 909), the level, live state for the editor. Mono
// sound, like the reference. No oversampling: a sum of sines does not alias.
#pragma once

#include <array>
#include <atomic>

#include "Additive.h"
#include "Params.h"

namespace clp
{

// Written by the audio thread, read by the editor
struct LiveState
{
  std::atomic<double> env{0.}, peak{0.};
  std::atomic<int> triggers{0};  // incremented on every hit (trigger LED)
  std::atomic<double> since{-1.}; // s since the onset of the sounding hit, -1 = silence
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<double>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

class Engine
{
public:
  static constexpr int kVoices = 4; // one sounding, the others fading out

  Engine();
  void prepare(double sampleRate);
  void reset();

  void setParam(int id, double value) { p[size_t(id)] = value; }
  double getParam(int id) const { return p[size_t(id)]; }
  void loadDefaults();
  static Settings settingsOf(const std::array<double, kNumParams>& values);

  void hit(double velocity); // 0..1, velocity > level

  void process(double* outL, double* outR, int n);
  void process(float* outL, float* outR, int n);

  LiveState live;

private:
  static constexpr int kChunk = 64;
  std::array<double, kNumParams> p{};
  double sr = 48000.;
  std::array<Hit, kVoices> voices;
  long long stamp = 0, sincePos = -1;
  double gain = 1., gainCoef = 1.;
  bool gainInit = false;
  int scopeDecim = 0;
};

} // namespace clp
