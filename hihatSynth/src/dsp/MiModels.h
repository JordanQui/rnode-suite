// The three Mutable Instruments engines of the MDM1, with the original code:
//  - Plaits analog hi-hat (MiPlaits engine 15): plaits::HiHatEngine,
//  - Plaits modal resonator (MiPlaits engine 12, the Plaits Ride):
//    plaits::ModalEngine, through its limiter (out gain -1),
//  - Braids CYMBAL (MiBraids model 35): DigitalOscillator::RenderCymbal
//    ported as is (integer path, braids SVFs and tables), with MiBraids'
//    resamp 2 options: sample rate decimation, bit reduction, signature
//    waveshaper.
// Like in the MDM1 they run at 48 kHz (Plaits' rate; MiBraids with resamp 2
// runs Braids at the server rate, 48 kHz, so its pitch sits an octave below
// the Braids module, as heard in the studio). A windowed-sinc resampler
// brings them to the engine rate.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cmath>
#include <complex>
#include <cstdint>

#include "plaits/dsp/drums/hi_hat.h"
#include "plaits/dsp/engine/engine.h"
#include "plaits/dsp/engine/modal_engine.h"
#include "stmlib/dsp/limiter.h"
#include "stmlib/utils/buffer_allocator.h"

namespace hht
{

// 48 kHz -> engine rate, polyphase windowed sinc (16 taps, 256 phases), in
// 64-bit float like the rest of the engine
class Resampler48
{
public:
  static constexpr int kHalf = 8;
  static constexpr int kTaps = 2 * kHalf;
  static constexpr int kPhases = 256;

  void prepare(double outRate);
  void reset();

  template <class Src>
  double next(Src&& src)
  {
    return interpolate(src, ring);
  }

  template <class Src>
  std::complex<double> nextStereo(Src&& src)
  {
    return interpolate(src, stereoRing);
  }

  using Table = double[kPhases + 1][kTaps];

private:
  template <class Src, class Sample>
  Sample interpolate(Src& src, Sample (&history)[64])
  {
    if (bypass) return src();
    const int64_t i0 = int64_t(t);
    while (pushed <= i0 + kHalf)
    {
      history[size_t(pushed & 63)] = src();
      ++pushed;
    }
    const double frac = t - double(i0);
    const double fp = frac * kPhases;
    const int p = std::min(int(fp), kPhases - 1);
    const double a = fp - double(p);
    const double* h0 = tab[p];
    const double* h1 = tab[p + 1];
    Sample y{};
    for (int k = 0; k < kTaps; ++k)
    {
      const int64_t j = i0 - kHalf + 1 + k;
      const Sample x = j >= 0 ? history[size_t(j & 63)] : Sample{};
      y += x * (h0[k] + a * (h1[k] - h0[k]));
    }
    t += step;
    return y;
  }

  static void design(Table& t, double fc);
  Table own{};                // only for an output below 48 kHz
  const double (*tab)[kTaps] = own;
  double ring[64]{};
  std::complex<double> stereoRing[64]{};
  double t = 0.0, step = 1.0;
  int64_t pushed = 0;
  bool bypass = true;
};

// The 808 VCA model of Plaits 1.0 (MiPlaits): a harder swing than in 1.2
// (x10 / +1 instead of x4 / +0.1). Found by measuring scsynth: the click of
// the onset and the top octaves (+4 dB at 8 kHz) only match with it.
struct SwingVca10
{
  float operator()(float s, float gain) const
  {
    s *= s > 0.f ? 10.f : 0.1f;
    s = s / (1.f + std::fabs(s));
    return (s + 1.f) * gain;
  }
};

// Plaits hi-hat engine as MiPlaits drives it (trigger patched)
class PlaitsHat
{
public:
  void strike();
  // note: MIDI, accentLevel: the MiPlaits level input (amp clipped 0..1)
  void set(double note, double harmonics, double timbre, double morph, double accentLevel);
  double next48();

private:
  void render();
  // the "out" hat of plaits::HiHatEngine as MiPlaits (Plaits 1.0) plays it:
  // 808 square noise, swing VCA, resonant colouration, and the two-stage
  // envelope (measured in scsynth; Plaits 1.2 left it to the aux hat only)
  plaits::HiHat<plaits::SquareNoise, SwingVca10, true, true> hat;
  float out[plaits::kMaxBlockSize]{}, t1[plaits::kMaxBlockSize]{}, t2[plaits::kMaxBlockSize]{};
  int pos = 0, len = 0;
  bool trig = false;
  plaits::EngineParameters prm{};
};

// Plaits modal resonator (Plaits Ride)
class PlaitsModal
{
public:
  void strike();
  void set(double note, double harmonics, double timbre, double morph, double accentLevel);
  double next48();

private:
  void render();
  plaits::ModalEngine engine;
  stmlib::BufferAllocator alloc;
  stmlib::Limiter limiter;
  char ram[512];
  float out[plaits::kMaxBlockSize]{}, aux[plaits::kMaxBlockSize]{};
  int pos = 0, len = 0;
  bool trig = false;
  plaits::EngineParameters prm{};
};

// Braids CYMBAL + MiBraids decimation / bits / waveshaper
class BraidsCymbal
{
public:
  BraidsCymbal();
  void strike();
  // note: MIDI, timbre / color 0..1, decim 1..32, bits 0..6, ws 0..1
  void set(double note, double timbre, double color, int decim, int bits, double ws);
  double next48();

private:
  struct Svf
  {
    int32_t lp = 0, bp = 0, f = 0, damp = 0;
    int16_t frequency = 33 << 7, resonance = 16384;
    bool dirty = true;
    int mode = 0; // 0 LP, 1 BP, 2 HP
    void init(int m, int16_t res);
    void setFrequency(int16_t fr);
    int32_t process(int32_t in);
  };
  static uint32_t phaseIncrement(int16_t midiPitch);

  Svf svf0, svf1;
  uint32_t phase[6]{}, rngState = 0, clockPhase = 0;
  int16_t pitch = 60 << 7;
  int32_t param0 = 0, param1 = 0;
  int decimation = 1, decimCount = 0;
  uint16_t bitMask = 0xffff, signature = 0;
  int16_t held = 0;
  int32_t transfer[257]{};
};

} // namespace hht
