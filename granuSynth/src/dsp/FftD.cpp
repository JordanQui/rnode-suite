#include "FftD.h"

#include <cmath>

#if defined(__APPLE__) && !defined(GRANU_FFT_PORTABLE)
  #define GRANU_FFT_VDSP 1
  #include <Accelerate/Accelerate.h>
#else
  #define GRANU_FFT_VDSP 0
#endif

namespace granu
{


FftD::FftD(int order) : ord(order), N(1 << order), H(N / 2)
{
  re.assign(size_t(H), 0.0);
  im.assign(size_t(H), 0.0);
#if GRANU_FFT_VDSP
  setup = vDSP_create_fftsetupD(vDSP_Length(ord), FFT_RADIX2);
#else
  tw.resize(size_t(H));
  for (int k = 0; k < H; ++k) tw[size_t(k)] = std::polar(1.0, -2.0 * 3.141592653589793238 * double(k) / double(N));
#endif
}

FftD::~FftD()
{
#if GRANU_FFT_VDSP
  if (setup != nullptr) vDSP_destroy_fftsetupD(static_cast<FFTSetupD>(setup));
#endif
}

void FftD::forward(double* d)
{
#if GRANU_FFT_VDSP
  DSPDoubleSplitComplex z{re.data(), im.data()};
  vDSP_ctozD(reinterpret_cast<const DSPDoubleComplex*>(d), 2, &z, 1, vDSP_Length(H));
  vDSP_fft_zripD(static_cast<FFTSetupD>(setup), &z, 1, vDSP_Length(ord), FFT_FORWARD);
  // vDSP: 2 x DFT, DC real in re[0], Nyquist real in im[0]
  d[0] = 0.5 * re[0];
  d[1] = 0.0;
  d[N] = 0.5 * im[0];
  d[N + 1] = 0.0;
  for (int k = 1; k < H; ++k)
  {
    d[2 * k] = 0.5 * re[size_t(k)];
    d[2 * k + 1] = 0.5 * im[size_t(k)];
  }
#else
  // N/2 point complex FFT of z[n] = x[2n] + i x[2n+1], then split
  std::vector<std::complex<double>>& z = work;
  z.resize(size_t(H));
  for (int n = 0; n < H; ++n) z[size_t(n)] = {d[2 * n], d[2 * n + 1]};
  complexFft(z, false);
  std::vector<std::complex<double>>& X = work2;
  X.resize(size_t(H + 1));
  for (int k = 0; k <= H; ++k)
  {
    const std::complex<double> a = z[size_t(k % H)], b = std::conj(z[size_t((H - k) % H)]);
    const std::complex<double> e = 0.5 * (a + b), o = std::complex<double>(0.0, -0.5) * (a - b);
    X[size_t(k)] = e + (k < H ? tw[size_t(k)] : std::complex<double>(-1.0, 0.0)) * o;
  }
  for (int k = 0; k <= H; ++k)
  {
    d[2 * k] = X[size_t(k)].real();
    d[2 * k + 1] = X[size_t(k)].imag();
  }
#endif
}

void FftD::inverse(double* d)
{
#if GRANU_FFT_VDSP
  re[0] = d[0];
  im[0] = d[N];
  for (int k = 1; k < H; ++k)
  {
    re[size_t(k)] = d[2 * k];
    im[size_t(k)] = d[2 * k + 1];
  }
  DSPDoubleSplitComplex z{re.data(), im.data()};
  vDSP_fft_zripD(static_cast<FFTSetupD>(setup), &z, 1, vDSP_Length(ord), FFT_INVERSE);
  vDSP_ztocD(&z, 1, reinterpret_cast<DSPDoubleComplex*>(d), 2, vDSP_Length(H));
  // vDSP inverse of the (true) bins gives N x
  const double s = 1.0 / double(N);
  for (int i = 0; i < N; ++i) d[i] *= s;
#else
  std::vector<std::complex<double>>& z = work;
  z.resize(size_t(H));
  for (int k = 0; k < H; ++k)
  {
    const std::complex<double> a(d[2 * k], d[2 * k + 1]);
    const std::complex<double> b(d[2 * (H - k)], -d[2 * (H - k) + 1]);
    const std::complex<double> e = a + b, o = (a - b) * std::conj(tw[size_t(k)]);
    z[size_t(k)] = e + std::complex<double>(0.0, 1.0) * o;
  }
  complexFft(z, true);
  const double s = 0.5 / double(H);
  for (int n = 0; n < H; ++n)
  {
    d[2 * n] = z[size_t(n)].real() * s;
    d[2 * n + 1] = z[size_t(n)].imag() * s;
  }
#endif
}

// in place radix-2, size H (power of two), inverse not scaled
void FftD::complexFft(std::vector<std::complex<double>>& a, bool inv) const
{
const int n = int(a.size());
for (int i = 1, j = 0; i < n; ++i)
{
  int bit = n >> 1;
  for (; j & bit; bit >>= 1) j ^= bit;
  j ^= bit;
  if (i < j) std::swap(a[size_t(i)], a[size_t(j)]);
}
for (int len = 2; len <= n; len <<= 1)
{
  const int step = N / len; // twiddles of the N point table: exp(-2 pi i k / len)
  for (int i = 0; i < n; i += len)
    for (int k = 0; k < len / 2; ++k)
    {
      std::complex<double> w = tw[size_t(k * step)];
      if (inv) w = std::conj(w);
      const std::complex<double> u = a[size_t(i + k)], v = a[size_t(i + k + len / 2)] * w;
      a[size_t(i + k)] = u + v;
      a[size_t(i + k + len / 2)] = u - v;
    }
}
}

} // namespace granu
