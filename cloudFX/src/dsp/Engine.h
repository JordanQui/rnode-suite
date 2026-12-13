// CloudFX engine: the Clouds GranularProcessor of Mutable Instruments, run
// like on the module:
//  - at 32 kHz (the codec rate of the module), in blocks of 32 frames, with
//    16-bit input / output frames and the module's two memories (118784 and
//    65408 bytes): buffer lengths, grain counts, reverb, filters and the
//    8-bit / 16 kHz "lo-fi" qualities are those of the hardware;
//  - pots smoothed per block with the coefficients of the module's
//    CvScaler (the feel of the knobs);
//  - host rate <-> 32 kHz through windowed-sinc converters.
// Only the dry / wet mix leaves the module: the dry signal stays at the host
// rate, full band, delayed by the latency of the 32 kHz path, and the wet
// one comes from Clouds at 100 % wet (same equal-power law as the module,
// normalised so 0 % = the dry signal at unity).
// JUCE-independent (offline tools).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "Params.h"
#include "LineAmp.h"
#include "Resampler.h"

namespace clouds
{
class GranularProcessor;
}

namespace cld
{

// what the editor shows (written by the audio thread, relaxed atomics)
struct LiveState
{
  std::atomic<float> peakIn{0.f}, peakOut{0.f};
  std::atomic<int> clips{0};    // input frames that hit the 16-bit ceiling
  std::atomic<int> triggers{0}; // incremented on every trigger (LED)
  std::atomic<int> frozen{0};
  std::atomic<int> mode{0}, quality{0};
  std::atomic<float> bufferSeconds{1.f}; // length of the recording buffer
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
  // recording buffer, kView columns over its whole length: peak of what was
  // written (frozen = nothing is written), column `head` = the most recent
  static constexpr int kView = 256;
  std::array<std::atomic<float>, kView> view{};
  std::atomic<int> viewHead{0};
  // smoothed pots as Clouds sees them (0..1, pitch in semitones)
  std::atomic<float> position{0.f}, size{0.f}, pitch{0.f}, density{0.f}, texture{0.f};
};

class Engine
{
public:
  static constexpr double kCloudsRate = 32000.0;
  static constexpr int kBlock = 32; // clouds::kMaxBlockSize

  Engine();
  ~Engine();

  void prepare(double hostSampleRate);
  void reset(); // clears the buffers (memories, converters, delay line)

  void setParam(int id, float value) { p[size_t(id)] = value; }
  float getParam(int id) const { return p[size_t(id)]; }
  void setAll(const float* values);

  // TRIGGER / gate of the module (a note on / the pad): a trigger fires a
  // grain (granular), restarts the window (stretch) or the loop (looping
  // delay); a held gate glitches the spectral mode
  void trigger() { ++pendingTriggers; }
  void setGate(bool g) { gate = g; }

  // in place allowed (inL == outL, inR == outR)
  void process(const float* inL, const float* inR, float* outL, float* outR, int n);
  // the dry signal delayed by the latency (host bypass, no comb filtering)
  void processBypassed(const float* inL, const float* inR, float* outL, float* outR, int n);

  int latencySamples() const { return latency; }
  // delay of the converters for an impulse entering at host sample
  // `impulseAt` after a reset (identity in place of Clouds). Constant
  // whatever the phase of the 32-frame blocks: that is the latency. Resets
  // the converters: not while processing.
  int measureChainDelay(int impulseAt);
  int underruns() const { return underrunCount; }
  // seconds of audio the buffer holds in a quality (module memories)
  static double bufferSeconds(int quality);

  LiveState live;

private:
  struct Frame { float l, r; };
  void runBlock();
  void applyModeQuality();
  template <class Block>
  void chain(float inL, float inR, float& outL, float& outR, Block&& block);
  void resetChain();

  std::unique_ptr<clouds::GranularProcessor> proc;
  std::vector<uint8_t> memLarge, memSmall;
  std::array<float, kNumParams> p{};

  double hostSr = 48000.0;
  Resampler down, up;
  static constexpr int kPrefill = 80; // 32 kHz frames of headroom in the output converter
  std::array<Frame, kBlock> fifo{};
  int fifoFill = 0;
  int latency = 0, underrunCount = 0;

  // line amplifier of the wet path (always on), and the per-chunk buffers
  // that let it run on a block of host samples
  LineAmp lineAmp;
  float ampCap[2]{}, ampCapW = 0.f; // its output capacitor (charge, 5 Hz one-pole)
  static constexpr int kChunk = 64;
  float chWl[kChunk]{}, chWr[kChunk]{}, chDl[kChunk]{}, chDr[kChunk]{};
  float chDryG[kChunk]{}, chWetG[kChunk]{}, chOutG[kChunk]{};

  // dry delay line (latency)
  std::vector<float> dryL, dryR;
  int dryPos = 0;

  // pots, smoothed per block like the module's CvScaler
  float sPos = 0.f, sSize = 0.f, sPitch = 0.f, sDensity = 0.f, sTexture = 0.f;
  float sSpread = 0.f, sFeedback = 0.f, sReverb = 0.f;
  bool smoothInit = false;
  float mixAt = -1.f, mixDryG = 1.f, mixWetG = 0.f; // dry / wet gains of the last mixState
  float mixState = 0.f, inGainState = 1.f, outGainState = 1.f;

  int appliedMode = -1, appliedQuality = -1;
  std::atomic<int> pendingTriggers{0};
  bool gate = false;

  // buffer view
  double viewAcc = 0.0;
  float viewPeak = 0.f;
  float peakIn = 0.f, peakOut = 0.f;
  int clipCount = 0;
};

} // namespace cld
