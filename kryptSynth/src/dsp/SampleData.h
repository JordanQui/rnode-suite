// A loaded pad sample, ready for the audio thread (from granuSynth): float
// channels at the file's own rate, two extra mip levels (/2, /4, halfband
// filtered) so that grains pitched up read band limited data, an overview for
// the waveform display and a normalisation gain. Immutable once built (shared
// read only between the audio thread and the editor).
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../../../common/dsp/SincReader.h"

namespace krypt
{

struct SampleData
{
  static constexpr int kLevels = 6;
  static constexpr int kPad = 8;          // zeros before / after every level
  static constexpr int kOverview = 2048;  // display buckets

  uint64_t seq = 0;      // load order (set by the owner)
  std::string path, name;
  double sampleRate = 44100.0;
  int channels = 1;      // 1 or 2 (mono: channel 1 reads channel 0)
  int64_t length = 0;    // frames (level 0)
  float peak = 0.f;
  float normGain = 1.f;  // peak -> -1 dBFS
  bool truncated = false; // longer than the load limit: only the beginning is kept

  std::array<float, kOverview> ovMin{}, ovMax{}, ovRms{}; // mono mix

  const float* data(int level, int ch) const
  {
    const auto& v = lv[level][channels > 1 ? ch : 0];
    return v.data() + kPad;
  }
  int64_t levelLength(int level) const { return len[level]; }
  double seconds() const { return double(length) / sampleRate; }

  // band limited read at a fractional position (in samples of the level),
  // zero outside the sample
  inline void read(int level, double pos, float& l, float& r) const
  {
    const int64_t n = len[level];
    if (!(pos > -2.0 && pos < double(n + 1)))
    {
      l = r = 0;
      return;
    }
    const double fl = std::floor(pos);
    const int64_t i = int64_t(fl);
    if (channels > 1)
    {
      float a, b;
      rnode::SincReader::read2(data(level, 0) + i, data(level, 1) + i, pos - fl, a, b);
      l = a;
      r = b;
    }
    else l = r = rnode::SincReader::read(data(level, 0) + i, pos - fl);
  }

  // level to read at |ratio| samples of level 0 per output sample: the first one
  // whose own ratio stays under 1.25
  static int levelFor(double ratio)
  {
    int l = 0;
    for (double lim = 1.25; l < kLevels - 1 && ratio > lim; lim *= 2.0) ++l;
    return l;
  }

  // raw sample of level 0 (integer index, zero outside)
  inline float at(int ch, int64_t i) const { return (i >= 0 && i < length) ? data(0, ch)[i] : 0.f; }

  // builds levels, overview and gain from deinterleaved channels (R ignored
  // when channels == 1). Allocates: never on the audio thread.
  static std::unique_ptr<SampleData> build(std::vector<float> left, std::vector<float> right, int channels,
                                           double sampleRate, std::string path, std::string name);

  std::vector<float> lv[kLevels][2];
  int64_t len[kLevels]{};
};

} // namespace krypt
