// halfband_test: the shared halfband filters against the direct form, their
// response, latency and speed.   c++ -std=c++20 -O3 halfband_test.cpp
#include "../dsp/Halfband.h"
#include <chrono>
#include <cstdio>
#include <random>

int fails = 0;
void expect(bool ok, const char* what, double v)
{
  std::printf("%s  %-58s %g\n", ok ? "PASS" : "FAIL", what, v);
  fails += !ok;
}

// full symmetric impulse response
std::vector<double> full(int M, double beta)
{
  const auto s = rnode::halfbandSideTaps(M, beta);
  std::vector<double> h(size_t(2 * M + 1), 0.0);
  for (size_t i = 0; i < s.size(); ++i) h[2 * i] = s[i];
  h[size_t(M)] = 0.5;
  return h;
}

template <class T>
void run(const char* name, double tol)
{
  std::mt19937 g(1);
  std::uniform_real_distribution<double> u(-1, 1);
  for (int M : {47, 11, 5, 3})
  {
    const double beta = M == 47 ? 9. : 8.;
    const auto h = full(M, beta);
    std::vector<T> x(4096), y(2048), up(8192);
    for (auto& v : x) v = T(u(g));
    rnode::HalfbandDecimator<T> d;
    d.design(M, beta);
    d.process(x.data(), y.data(), 2048);
    double err = 0;
    for (int i = 0; i < 2048; ++i)
    {
      double r = 0;
      for (int j = 0; j < int(h.size()); ++j)
        if (2 * i + 1 - j >= 0) r += h[size_t(j)] * double(x[size_t(2 * i + 1 - j)]);
      err = std::max(err, std::abs(r - double(y[size_t(i)])));
    }
    expect(err < tol, (std::string(name) + " decimator = direct form, M " + std::to_string(M)).c_str(), err);
    rnode::HalfbandInterpolator<T> p;
    p.design(M, beta);
    p.process(x.data(), up.data(), 4096);
    err = 0;
    for (int i = 0; i < 8192; ++i)
    {
      double r = 0;
      for (int j = i % 2; j < int(h.size()); j += 2)
        if ((i - j) / 2 >= 0 && i >= j) r += 2 * h[size_t(j)] * double(x[size_t((i - j) / 2)]);
      err = std::max(err, std::abs(r - double(up[size_t(i)])));
    }
    expect(err < 2 * tol, (std::string(name) + " interpolator = direct form, M " + std::to_string(M)).c_str(), err);
    // impulse: the peak says the delay
    d.reset();
    std::vector<T> imp(256, T(0)), out(128);
    imp[0] = imp[1] = T(1);
    d.process(imp.data(), out.data(), 128);
    double c = 0, s = 0;
    for (int i = 0; i < 128; ++i) { c += i * double(out[size_t(i)]); s += double(out[size_t(i)]); }
    expect(std::abs(s - 1) < 1e-6, "  DC gain 1", s);
    expect(std::abs(c / s - d.delay()) < 0.3, "  delay()", c / s - d.delay());
  }
}

int main()
{
  run<double>("double", 1e-12);
  run<float>("float", 1e-6);
  // response of the long filter at 96 -> 48 kHz
  const auto h = full(47, 9.);
  auto mag = [&](double f) {
    double re = 0, im = 0;
    for (size_t j = 0; j < h.size(); ++j) { re += h[j] * std::cos(2 * M_PI * f * double(j)); im += h[j] * std::sin(2 * M_PI * f * double(j)); }
    return 20 * std::log10(std::sqrt(re * re + im * im));
  };
  expect(mag(20000. / 96000) > -0.3, "20 kHz at 48 kHz, dB", mag(20000. / 96000));
  double worst = -300;
  for (double f = 27000; f < 48000; f += 10) worst = std::max(worst, mag(f / 96000));
  expect(worst < -88, "folds back below 21 kHz, dB", worst);
  expect(rnode::oversamplingFactor(48000, 2) == 4 && rnode::oversamplingFactor(96000, 2) == 2 && rnode::oversamplingFactor(192000, 2) == 1
           && rnode::oversamplingFactor(44100, 1) == 2 && rnode::oversamplingFactor(88200, 1) == 1 && rnode::oversamplingFactor(48000, 3) == 8 && rnode::oversamplingFactor(192000, 1) == 1,
         "factor follows the host rate", 0);
  expect(rnode::oversamplingLatency(48000, 2) == 26 && rnode::oversamplingLatency(192000, 2) == 0, "latency 4x", rnode::decimationDelay(4));
  std::vector<double> x(4096, 0.1), y(2048);
  rnode::HalfbandDecimator<double> d;
  d.design(47, 9.);
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 4000; ++i) d.process(x.data(), y.data(), 2048);
  std::printf("long stage, double: %.2f ns per output sample\n",
              1e9 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (4000. * 2048) + 0 * y[7]);
  return fails;
}
