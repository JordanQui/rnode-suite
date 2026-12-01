// PPG style wavetables.
//
// A wavetable holds 64 waves of 128 points (8 bit on the PPG). Positions 0..59
// are scanned by the modulations; the factory tables are made of a few key
// waves and the positions in between are computed by linear interpolation of
// the samples, as the PPG did when a table was selected. Positions 60..63 are
// the "upper waves" (triangle, pulse, square, sawtooth), the same in every
// table.
//
// Playback model: the PPG reads each 128 point wave with a clock that follows
// the pitch (128 steps per cycle), through an 8 bit DAC: the output is a
// staircase. Its Fourier series is exact:
//     c_k = X[k mod 128] / 128 * sinc(k / 128)          (k = 1, 2, 3 ...)
// (X = DFT of the 128 points): the wave's own harmonics (k < 64), the sinc
// droop of the hold, and the images above the 64th harmonic that give the
// PPG its grit on low notes. The bank stores this spectrum as band limited
// mip-maps (2048 points, level j = harmonics up to 512 >> j), so it plays
// without aliasing at any pitch. "Clean" mode: no 8 bit rounding, no hold,
// harmonics below 64 only.
//
// The tables here are generated (spectral sweeps, sync, formants, folding,
// bit reduction...), in the spirit of the PPG tables - no ROM data. A user
// table can be imported from an audio file (single cycles, Serum style).
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ppg
{

constexpr int kWavePoints = 128;
constexpr int kWavesPerTable = 64;
constexpr int kScanWaves = 60; // positions 0..59 (60..63: upper waves)
constexpr int kNumFactoryTables = 30;
constexpr int kTableUser = kNumFactoryTables; // imported table
constexpr int kNumTables = kNumFactoryTables + 1;
constexpr int kTableLen = 2048;
constexpr int kMipLevels = 10; // level j: harmonics up to 512 >> j
constexpr int kNumDacModes = 2;

using Wave = std::array<double, kWavePoints>;

struct RawTable
{
  std::string name;
  std::array<Wave, kWavesPerTable> waves{};
};

const char* tableName(int index);
RawTable factoryTable(int index);
void addUpperWaves(RawTable& t);
Wave quantize8(const Wave& w); // 8 bit DAC values (-128..127) / 127

// User table from audio (mono, any length): cut into cycles of 2048 / 1024 /
// 512 / 256 / 128 samples (or one cycle for a short file), each resampled to
// 128 points (band limited), then spread over positions 0..59 (fewer cycles:
// key waves with interpolated positions in between). Message thread.
bool tableFromAudio(const double* x, size_t n, const std::string& name, RawTable& out, std::string& error);

// Band limited tables, built on the message thread (allocates ~10 MB), handed
// to the audio thread through a pointer.
struct WaveBank
{
  uint64_t seq = 0;       // set by the owner
  int tableIndex = 0;
  int userVersion = 0;
  std::string name;
  std::array<Wave, kWavesPerTable> shown{}; // waves as played by the 8 bit DAC (display)
  std::vector<double> data;                  // [dac][wave][level][kTableLen + 1]

  const double* table(int dac, int wave, int level) const
  {
    return data.data() + ((size_t(dac) * kWavesPerTable + size_t(wave)) * kMipLevels + size_t(level)) * (kTableLen + 1);
  }
};

std::unique_ptr<WaveBank> buildBank(const RawTable& t);

// mip level for a fundamental f0 (Hz) rendered at sr: every harmonic stays
// below 0.48 sr
inline int mipLevel(double f0, double sr)
{
  const double lim = 0.48 * sr / (f0 > 1e-3 ? f0 : 1e-3);
  int j = 0, h = 512;
  while (j < kMipLevels - 1 && double(h) > lim)
  {
    h >>= 1;
    ++j;
  }
  return j;
}

// linear interpolation in a table, phase 0..1
inline double readTable(const double* t, double phase)
{
  const double p = phase * double(kTableLen);
  int i = int(p);
  if (i >= kTableLen) i = kTableLen - 1;
  const double f = p - double(i);
  return t[i] + f * (t[i + 1] - t[i]);
}

} // namespace ppg
