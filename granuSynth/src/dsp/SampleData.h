// A loaded sample, ready for the audio thread: float channels (lossless for the files, read in double) at the file's
// own rate, two extra mip levels (/2, /4, halfband filtered) so that grains
// pitched up read band limited data, an overview for the waveform display and
// a normalisation gain. Immutable once built (shared read only between the
// audio thread and the editor).
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace granu
{

struct SampleData
{
  static constexpr int kLevels = 3;
  static constexpr int kPad = 4;          // zeros before / after every level
  static constexpr int kOverview = 2048;  // display buckets

  uint64_t seq = 0;      // load order (set by the owner)
  std::string path, name;
  double sampleRate = 44100.0;
  int channels = 1;      // 1 or 2 (mono: channel 1 reads channel 0)
  int64_t length = 0;    // frames (level 0)
  double peak = 0.0;
  double normGain = 1.0;  // peak -> -1 dBFS

  std::array<float, kOverview> ovMin{}, ovMax{}, ovRms{}; // mono mix

  const float* data(int level, int ch) const
  {
    const auto& v = lv[level][channels > 1 ? ch : 0];
    return v.data() + kPad;
  }
  int64_t levelLength(int level) const { return len[level]; }
  double seconds() const { return double(length) / sampleRate; }

  // 4 point Hermite read at a fractional position (in samples of the level),
  // zero outside the sample
  inline void read(int level, double pos, double& l, double& r) const
  {
    const int64_t n = len[level];
    if (!(pos > -2.0 && pos < double(n + 1)))
    {
      l = r = 0.0;
      return;
    }
    const double fl = std::floor(pos);
    const int64_t i = int64_t(fl);
    const double f = double(pos - fl);
    auto herm = [&](const float* d) {
      const double y0 = d[i - 1], y1 = d[i], y2 = d[i + 1], y3 = d[i + 2];
      const double c1 = 0.5 * (y2 - y0);
      const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
      const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
      return ((c3 * f + c2) * f + c1) * f + y1;
    };
    l = herm(data(level, 0));
    r = channels > 1 ? herm(data(level, 1)) : l;
  }

  // raw sample of level 0 (integer index, zero outside)
  inline double at(int ch, int64_t i) const { return (i >= 0 && i < length) ? data(0, ch)[i] : 0.0; }

  // builds levels, overview and gain from deinterleaved channels (R ignored
  // when channels == 1). Allocates: never on the audio thread.
  static std::unique_ptr<SampleData> build(std::vector<float> left, std::vector<float> right, int channels,
                                           double sampleRate, std::string path, std::string name);

  std::vector<float> lv[kLevels][2];
  int64_t len[kLevels]{};
};

} // namespace granu
