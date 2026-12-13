// Spectral engine: phase vocoder in the spirit of the GR-2 "Spectral" sound
// engine. No grains: FFT blocks are read at the playhead (position + scan,
// spray inside one block), and the spectrum is manipulated before being
// resynthesised by overlap-add (hop N/4).
//
// Per block and per channel: two analysis FFTs a quarter block apart give the
// true frequency of every bin; spectral peaks are moved to their new pitch
// with their whole region of influence (Laroche-Dolson, phases locked to the
// peak and tracked from block to block), then one inverse FFT.
//
// Manipulations (GR-2 names): amp threshold (only the strongest partials
// remain), amp smear (+ blur across frequency, - sharpen / contrast), freeze
// (peak hold with a decay that grows to infinite, new louder input
// overrides), phase smear (random phase -> slush), bend (exponential warp of
// the bins around 1 kHz), fold (frequency shift folding back at 0 / Nyquist),
// formant shift with formant lock (spectral envelope kept while the pitch
// moves), spectral window (the grain window shape applied across the
// spectrum, log frequency).
#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

#include "Analog.h"
#include "FftD.h"
#include "SampleData.h"

namespace granu
{

constexpr int kMinFftOrder = 9;  // 512
constexpr int kMaxFftOrder = 13; // 8192
constexpr int kMaxFft = 1 << kMaxFftOrder;
constexpr int kSpecBands = 96;   // display bands (log, 20 Hz .. 20 kHz)
constexpr int kWinSize = 1024;   // grain window table (+1 guard point)

inline double windowAt(const double* w, double x)
{
  const double p = clampf(x, 0.0, 1.0) * double(kWinSize);
  const int i = std::min(int(p), kWinSize - 1);
  return w[i] + (p - double(i)) * (w[i + 1] - w[i]);
}

// grain window table (kWinSize + 1 points) from the GR-2 style controls:
// tilt -1..1 moves the peak left / right, curve -1..1 goes from hollow
// (pointy) through the raised cosine to bulging / square
void fillGrainWindow(double tilt, double curve, double* out);

// FFT engines, windows and scratch shared by all voices (voices render one
// after the other on the audio thread)
class SpectralShared
{
public:
  SpectralShared();
  ~SpectralShared();
  void prepare(); // allocates (message thread / prepareToPlay)
  FftD& fft(int order) const;
  const double* hann(int order) const { return hannTables[size_t(order - kMinFftOrder)].data(); }

  // Blocks of the notes of a chord: they would all fall on the same sample, and
  // on it again every hop, for the whole chord (8 voices at 8192: 100 % of a
  // 128 sample buffer, 18 % on average). Voices starting together are spread
  // over half a hop, 1/16 apart (voices 9 to 16 in between), inside the fade in
  // of their first window. A note on its own starts at once.
  int64_t clock = 0; // samples, start of the current chunk (advanced by the engine)
  int64_t chordStart = -(int64_t(1) << 40);
  int chordVoice = 0;
  int startDelay(int hop)
  {
    if (clock - chordStart >= hop)
    {
      chordStart = clock;
      chordVoice = 0;
    }
    const int k = chordVoice++ & 15;
    const int64_t at = chordStart + (k & 7) * (hop / 16) + (k >> 3) * (hop / 32);
    return int(std::max<int64_t>(0, at - clock));
  }

  std::vector<double> bufA, bufB;
  std::vector<double> mag, freq, phIn, env, tmp, outMag, outRel;
  std::vector<int> outPeak, peaks;

private:
  std::vector<std::unique_ptr<FftD>> ffts;
  std::vector<std::vector<double>> hannTables;
};

struct SpectralParams
{
  int order = 11;
  double ratio = 1.0;     // output bins per source bin (pitch x sample rate conversion)
  double rateRatio = 1.0; // fsSrc / fsHost (formant lock reference)
  double hostSr = 48000.0;
  double threshold = 0.0; // 0..1
  double phaseSmear = 0.0;
  double ampSmear = 0.0;  // -1..1
  double freeze = 0.0;    // 0..1
  double bendExp = 0.0;   // warp exponent offset
  double foldBins = 0.0;  // in output bins
  double formantRatio = 1.0;
  bool formantLock = false;
  double specDepth = 0.0;
  const double* window = nullptr; // grain window table (kWinSize + 1)
  double gain = 1.0;
};

class SpectralVoice
{
public:
  void prepare(uint32_t seed); // allocates for the largest FFT
  void reset(int order);
  int order() const { return ord; }

  // renders n samples (overwrites). centre: playhead (level 0 samples),
  // jitter: spray range in samples (random frame offset)
  void render(const SampleData& s, SpectralShared& sh, const SpectralParams& p, double centre, double jitter,
              double* outL, double* outR, int n);

  // display: magnitude of the last output block (channel 0), log bands, dB
  double band(int b) const { return shown[size_t(b)]; }
  double lastFrameCentre = 0.0;

private:
  struct Chan
  {
    std::vector<double> ola, held, heldFreq;
    std::vector<double> prevPhase, prevFreq, curPhase, curFreq;
    std::vector<uint8_t> prevValid, curValid;
    Rng rng;
  };
  void frame(const SampleData& s, SpectralShared& sh, const SpectralParams& p, int c, double centre, bool display);

  Chan ch[2];
  int ord = 11, N = 2048, K = 1025, hop = 512;
  int olaPos = 0, untilFrame = 0;
  bool first = true; // the next block is the first one since the reset
  Rng rng;
  std::vector<double> shown = std::vector<double>(size_t(kSpecBands), -120.0);
};

} // namespace granu
