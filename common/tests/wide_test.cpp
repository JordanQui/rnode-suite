// c++ -std=c++20 -O3 common/tests/wide_test.cpp -o /tmp/t && /tmp/t
#include "../dsp/Wide.h"

#include <cstdio>
#include <random>

static int fails = 0;
static void check(bool ok, const char* what)
{
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  fails += ok ? 0 : 1;
}

int main()
{
  for (double sr : {44100., 48000., 192000.})
  {
    std::printf("%g Hz\n", sr);
    std::mt19937 rng(1);
    std::normal_distribution<double> g(0., 0.1);
    const int n = int(sr);
    std::vector<double> l(size_t(n), 0.), r(l);
    for (int i = 0; i < n; ++i)
    {
      const double m = g(rng);
      l[size_t(i)] = m + 0.1 * g(rng);
      r[size_t(i)] = m;
    }
    auto run = [&](double amount) {
      rnode::Wide<double> w;
      w.allocate(sr);
      w.setRate(sr);
      auto out = std::pair(l, r);
      for (int i = 0; i + 64 <= n; i += 64) w.process(amount, out.first.data() + i, out.second.data() + i, 64);
      return out;
    };
    const auto off = run(0.), on = run(1.);
    check(off.first == l && off.second == r, "0 % = the input, bit for bit");
    double mono = 0., pl = 0., pr = 0., side = 0.;
    for (size_t i = 0; i < l.size(); ++i)
    {
      mono = std::max(mono, std::abs(on.first[i] + on.second[i] - l[i] - r[i]));
      pl += on.first[i] * on.first[i];
      pr += on.second[i] * on.second[i];
      side += std::pow(on.first[i] - on.second[i], 2.);
    }
    check(mono < 1e-14, "L + R = the dry sound");
    check(std::abs(10. * std::log10(pl / pr)) < 0.2 && side > 0.5 * pl, "wide, and level on both sides");

    auto tone = [&](double hz) { // side level of a steady sine, dB under the mid
      rnode::Wide<double> w;
      w.allocate(sr);
      w.setRate(sr);
      double s = 0., m = 0.;
      for (int i = 0; i < n; ++i)
      {
        double a = std::sin(2. * 3.14159265358979 * hz * i / sr), b = a;
        w.process(1., &a, &b, 1);
        if (i > n / 2) s += (a - b) * (a - b), m += (a + b) * (a + b);
      }
      return 10. * std::log10(s / m);
    };
    double worst = 0.; // a saw on every note: how far it leans to one side
    for (int note = 36; note <= 96; ++note)
    {
      rnode::Wide<double> w;
      w.allocate(sr);
      w.setRate(sr);
      const double f0 = 440. * std::pow(2., (note - 69) / 12.);
      double a2 = 0., b2 = 0.;
      for (int i = 0; i < int(sr / 4); ++i)
      {
        double a = 0.;
        for (int h = 1; h * f0 < 12000. && h < 60; ++h) a += std::sin(2. * 3.14159265358979 * h * f0 * i / sr) / h;
        double b = a;
        w.process(1., &a, &b, 1);
        if (i > int(sr / 10)) a2 += a * a, b2 += b * b;
      }
      worst = std::max(worst, std::abs(10. * std::log10(a2 / b2)));
    }
    std::printf("      held saw, 100 %%: leans by %.1f dB at worst\n", worst);
    check(worst < 7.5, "no note falls on one side");
    check(tone(50.) < -28. && std::abs(tone(5000.)) < 0.1, "the lows stay in the centre");
  }
  return fails;
}
