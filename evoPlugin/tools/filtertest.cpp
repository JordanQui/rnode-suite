// Measures the lowpass passband / bass response vs resonance and drive.
#include <cmath>
#include <cstdio>
#include "dsp/Modules.h"

static float measure(float hz, float cutoff, float res, bool fourPole, float amp, float sr = 48000.f)
{
  evo::EvoLowpass f;
  f.reset(0.0);
  float ph = 0.f, peak = 0.f;
  const int n = int(sr * 1.0f);
  for (int i = 0; i < n; ++i)
  {
    ph += hz / sr; ph -= std::floor(ph);
    const float y = f.process(amp * std::sin(6.2831853f * ph), cutoff, res, fourPole, sr);
    if (i > n / 2) peak = std::max(peak, std::abs(y));
  }
  return 20.f * std::log10(peak / amp + 1e-9f);
}

int main()
{
  const float cut = 1000.f;
  std::printf("gain (dB) of a 60 Hz sine through the lowpass @ %g Hz\n", cut);
  std::printf("res    4P amp0.1  4P amp0.6  2P amp0.1  2P amp0.6\n");
  for (float r : {0.f, 0.25f, 0.5f, 0.75f, 0.9f})
    std::printf("%.2f   %8.2f  %8.2f  %8.2f  %8.2f\n", r, measure(60, cut, r, true, 0.1f), measure(60, cut, r, true, 0.6f),
                measure(60, cut, r, false, 0.1f), measure(60, cut, r, false, 0.6f));
  std::printf("\nres 0, amp 0.3, response 4P: ");
  for (float hz : {30.f, 60.f, 250.f, 500.f, 1000.f, 2000.f, 4000.f}) std::printf("%g:%.1f ", hz, measure(hz, cut, 0.f, true, 0.3f));
  std::printf("\n");
}
