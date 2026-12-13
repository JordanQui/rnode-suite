// The two Mutable Instruments engines of the MDM1 Clap track, with the
// original code:
//  - Plaits modal resonator (MiPlaits engine 12): plaits::ModalVoice, through
//    its limiter (out gain -1),
//  - Braids STRUCK BELL (MiBraids model 32): DigitalOscillator::RenderStruckBell
//    ported as is (integer path, braids tables), with MiBraids' resamp 2
//    options: sample rate decimation, bit reduction, signature waveshaper.
// Like in the MDM1 they run at 48 kHz (Plaits' rate; MiBraids with resamp 2
// runs Braids at the server rate, 48 kHz, so its pitch sits an octave below
// the Braids module, as heard in the studio). A windowed-sinc resampler
// brings them to the engine rate in HD.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cmath>
#include <cstdint>

#include "plaits/dsp/engine/engine.h"
#include "plaits/dsp/physical_modelling/modal_voice.h"
#include "stmlib/dsp/limiter.h"

namespace clp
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
    if (bypass) return src();
    const int64_t i0 = int64_t(t);
    while (pushed <= i0 + kHalf)
    {
      // written twice: the taps are always read in one piece
      const size_t w = size_t(pushed & 63);
      ring[w] = ring[w + 64] = double(src());
      ++pushed;
    }
    const double frac = t - double(i0);
    const double fp = frac * kPhases;
    const int p = std::min(int(fp), kPhases - 1);
    const double a = fp - double(p);
    const double* h0 = tab[p];
    const double* x = ring + size_t((i0 - kHalf + 1) & 63); // (before the start: still zero)
    double s[4]{}; // four sums side by side: no tap waits for the previous one
    if (a == 0.0)  // whole ratios (2x, 4x of 48 kHz) fall on the phases of the table
      for (int k = 0; k < kTaps; k += 4)
        for (int q = 0; q < 4; ++q) s[q] += x[k + q] * h0[k + q];
    else
    {
      const double* h1 = tab[p + 1];
      for (int k = 0; k < kTaps; k += 4)
        for (int q = 0; q < 4; ++q) s[q] += x[k + q] * (h0[k + q] + a * (h1[k + q] - h0[k + q]));
    }
    const double y = (s[0] + s[1]) + (s[2] + s[3]);
    t += step;
    return y;
  }

  using Table = double[kPhases + 1][kTaps];

private:
  static void design(Table& t, double fc);
  Table own{};                // only for an output below 48 kHz
  const double (*tab)[kTaps] = own;
  double ring[128]{};
  double t = 0.0, step = 1.0;
  int64_t pushed = 0;
  bool bypass = true;
};

// Plaits modal resonator
class PlaitsModal
{
public:
  void strike();
  void set(double note, double harmonics, double timbre, double morph, double accentLevel);
  double next48();

private:
  void render();
  // measured in scsynth (residual -32 dB against the offline render)
  static constexpr int kBlock = 16;                  // MiPlaits' render block
  static constexpr float kHarmonicsLag = 0.2f;       // per block, from 0 at every hit
  static constexpr double kTuneOffset = -0.046220;   // Plaits' tables are for 47872 Hz, MiPlaits corrects them
  plaits::ModalVoice voice;
  float harmonicsLp = 0.f;
  stmlib::Limiter limiter;
  float temp[plaits::kMaxBlockSize]{}, out[plaits::kMaxBlockSize]{}, aux[plaits::kMaxBlockSize]{};
  int pos = 0, len = 0;
  bool trig = false;
  plaits::EngineParameters prm{};
};

// Braids STRUCK BELL + MiBraids decimation / bits / waveshaper
class BraidsBell
{
public:
  BraidsBell();
  void strike();
  // note: MIDI, timbre / color 0..1, decim 1..32, bits 0..6, ws 0..1
  void set(double note, double timbre, double color, int decim, int bits, double ws);
  double next48();

private:
  static constexpr int kPartials = 11;
  static constexpr int kBlock = 32; // MiBraids' render block: the partials decay once per block
  static uint32_t phaseIncrement(int32_t midiPitch);
  void render();

  uint32_t phase[kPartials]{}, inc[kPartials]{};
  int32_t amplitude[kPartials]{};
  int current = 0, pos = kBlock;
  int16_t previous = 0, buffer[kBlock]{};
  bool hit = false;
  int32_t pitch = 60 << 7, param0 = 0, param1 = 0;
  int decimation = 1, decimCount = 0;
  uint16_t bitMask = 0xffff, signature = 0;
  int16_t held = 0;
  int32_t transfer[257]{};
};

} // namespace clp
