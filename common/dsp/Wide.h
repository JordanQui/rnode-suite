// WIDE: stereo width from a mono source, the way of the Orban stereo
// synthesizers. The sound itself is not touched and stays in the centre; a
// delayed copy of its mid goes in the side only:
//
//   side = amount * highpass(allpass(delay(mid)))      L += side, R -= side
//
// Left and right get complementary combs (a peak on one side is a dip on the
// other), so the image opens without leaning, and L + R gives back the dry
// sound: nothing is lost or coloured in mono. The stereo already in the signal
// (spread, pan, chorus) stays as it is.
//
// The allpass breaks the regular teeth of the comb: with the delay alone, a note
// whose harmonics all fall on peaks leans up to 10 dB to one side at 100 % (7 dB
// with it, 0.4 dB on noise: a hat stays centred), and a hit has a less distinct
// second attack.
//
// One control. The delay is short enough to fuse with the sound on a hit; under
// the highpass the lows stay in the centre.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace rnode
{

template <typename T>
class Wide
{
public:
  static constexpr double kDelay = 0.00732;   // s
  static constexpr double kDiffuse = 0.00263; // s, the allpass
  static constexpr double kDiffusion = 0.44;
  static constexpr double kLowCut = 300.0; // Hz, 12 dB / octave

  // the delay line for the highest rate (not on the audio thread)
  void allocate(double maxRate)
  {
    line.assign(size_t(kDelay * maxRate) + 4, T(0));
    allpass.assign(size_t(kDiffuse * maxRate) + 4, 0.0);
  }

  // no allocation: may run on the audio thread (oversampling change)
  void setRate(double sampleRate)
  {
    length = std::clamp(int(std::lround(kDelay * sampleRate)), 1, int(line.size()));
    apLength = std::clamp(int(std::lround(kDiffuse * sampleRate)), 1, int(allpass.size()));
    smooth = 1.0 - std::exp(-1.0 / (0.03 * sampleRate));
    const double w = std::tan(3.14159265358979323846 * kLowCut / sampleRate), r = 1.4142135623730951;
    const double norm = 1.0 / (1.0 + r * w + w * w);
    b0 = norm;
    a1 = 2.0 * (w * w - 1.0) * norm;
    a2 = (1.0 - r * w + w * w) * norm;
    reset();
  }

  void reset()
  {
    std::fill(line.begin(), line.end(), T(0));
    pos = 0;
    clearSide();
    started = false;
  }

  // amount 0..1, in place. 0 = the input, bit for bit
  void process(double amount, T* L, T* R, int n)
  {
    const double target = std::clamp(amount, 0.0, 1.0);
    if (!started)
    {
      current = target;
      started = true;
    }
    const bool off = target == 0.0 && current < 1e-5;
    if (off)
    {
      current = 0.0;
      if (running) clearSide();
    }
    running = !off;
    for (int i = 0; i < n; ++i)
    {
      // the line always runs: opening Wide on a held sound does not click
      const double late = double(line[size_t(pos)]);
      line[size_t(pos)] = T(0.5 * (double(L[i]) + double(R[i])));
      if (++pos >= length) pos = 0;
      if (off) continue;
      current += smooth * (target - current);
      double& cell = allpass[size_t(apPos)];
      const double x = cell - kDiffusion * late;
      cell = late + kDiffusion * x;
      if (++apPos >= apLength) apPos = 0;
      const double y = b0 * x + z1;
      z1 = -2.0 * b0 * x - a1 * y + z2;
      z2 = b0 * x - a2 * y;
      const T side = T(current * y);
      L[i] += side;
      R[i] -= side;
    }
  }

private:
  void clearSide()
  {
    std::fill(allpass.begin(), allpass.end(), 0.0);
    apPos = 0;
    z1 = z2 = 0.0;
    running = false;
  }

  std::vector<T> line = std::vector<T>(1, T(0));
  std::vector<double> allpass = std::vector<double>(1, 0.0);
  int length = 1, pos = 0, apLength = 1, apPos = 0;
  double smooth = 0.01, b0 = 1.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0, current = 0.0;
  bool started = false, running = false;
};

} // namespace rnode
