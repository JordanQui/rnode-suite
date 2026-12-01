// Real FFT in double precision (juce::dsp::FFT is float only). Same layout
// and scaling as juce::dsp::FFT::performRealOnly*Transform:
//  - forward(d): d[0..N) real in, d[0..N+2) = bins 0..N/2 interleaved
//    (re, im), not scaled;
//  - inverse(d): bins 0..N/2 interleaved in (hermitian), d[0..N) real out,
//    scaled by 1/N.
// vDSP on Apple, a radix-2 fallback elsewhere. d must hold 2N doubles.
// Accelerate stays in FftD.cpp: its Carbon types (Point, Component) clash
// with juce:: names in the UI files that see this header.
#pragma once

#include <complex>
#include <vector>

namespace granu
{

class FftD
{
public:
  explicit FftD(int order);
  ~FftD();
  FftD(const FftD&) = delete;
  FftD& operator=(const FftD&) = delete;

  int size() const { return N; }
  void forward(double* d);
  void inverse(double* d);

private:
  int ord, N, H;
  std::vector<double> re, im;
  void* setup = nullptr; // vDSP FFTSetupD
  std::vector<std::complex<double>> tw, work, work2; // portable path
  void complexFft(std::vector<std::complex<double>>& a, bool inv) const;
};

} // namespace granu
