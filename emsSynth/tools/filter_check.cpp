// Checks the real-time filter (src/dsp/Filter.h) against the ngspice data of
// spice/data/filter_ref.json (spice/extract_filter.py): self-oscillation
// frequency and amplitude across F, the Response threshold, overdrive
// harmonics. Printed table; reference numbers are given on the command line
// by tools/fit_filter.py --check (or read from the json by hand).
//
//   filter_check [fs] [key=value ...]   keys: N P delta outDc jVto
#include "dsp/Filter.h"

#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace ems;

static void apply(Filter& f, int argc, char** argv)
{
  for (int i = 2; i < argc; ++i)
  {
    const char* a = argv[i];
    const char* eq = std::strchr(a, '=');
    if (!eq) continue;
    const std::string k(a, eq);
    const double v = std::atof(eq + 1);
    if (k == "N") f.p.N = v;
    else if (k == "P") f.p.P = v;
    else if (k == "delta") f.p.delta = v;
    else if (k == "c2") f.p.c2 = v;
    else if (k == "m") f.p.m = v;
    else if (k == "outDc") f.p.outDc = v;
    else if (k == "jVto") f.p.jVto = v;
  }
}

struct Osc { double hz, vpp; };

static Osc runOsc(Filter& f, double fs, double F, double R, double secs = 0.6)
{
  f.prepare(fs);
  const int n = int(secs * fs);
  std::vector<double> y(static_cast<size_t>(n));
  double row;
  for (int i = 0; i < n; ++i) y[size_t(i)] = f.process(i < int(0.0002 * fs) ? 0.2 : 0.0, F, R, row);
  const int a = int(0.7 * n);
  double lo = 1e9, hi = -1e9, mean = 0;
  for (int i = a; i < n; ++i) { lo = std::min(lo, y[size_t(i)]); hi = std::max(hi, y[size_t(i)]); mean += y[size_t(i)]; }
  mean /= (n - a);
  std::vector<double> e;
  for (int i = a + 1; i < n; ++i)
    if (y[size_t(i - 1)] < mean && y[size_t(i)] >= mean)
      e.push_back((i - 1) + (mean - y[size_t(i - 1)]) / (y[size_t(i)] - y[size_t(i - 1)]));
  const double hz = e.size() > 2 ? (e.size() - 1) * fs / (e.back() - e.front()) : 0.0;
  return {hz, hi - lo};
}

int main(int argc, char** argv)
{
  const double fs = argc > 1 ? std::atof(argv[1]) : 192000.0;
  Filter f;
  apply(f, argc, argv);
  std::printf("self-oscillation, Response 10 (model / table)\n");
  for (double F = 0; F <= 10.01; F += 1.0)
  {
    const Osc o = runOsc(f, fs, F, 10.0, F < 2 ? 1.5 : 0.6);
    const double tf = dialTableLog(tables::kFltOscHz, tables::kFltDials, F);
    const double tv = dialTableLin(tables::kFltOscVpp, tables::kFltDials, F);
    std::printf("  F %4.1f  %9.2f Hz / %9.2f (%+5.1f cents)   %.3f / %.3f V p-p\n", F, o.hz, tf,
                1200 * std::log2(std::max(o.hz, 1e-9) / tf), o.vpp, tv);
  }
  std::printf("threshold at F 5:");
  for (double R = 6.0; R <= 6.81; R += 0.1)
  {
    const Osc o = runOsc(f, fs, 5.0, R, 1.0);
    std::printf("  %.1f:%.3f", R, o.vpp);
  }
  std::printf("  (V p-p after 1 s; ngspice: rings below ~6.25, 1.89 above)\n");
  std::printf("overdrive, F 8.5, Response 0, 1 kHz (H1 V, H2 dB, H3 dB)\n");
  for (double vpp : {0.5, 1.0, 2.0, 4.0, 8.0})
  {
    f.prepare(fs);
    const int n = int(0.3 * fs), a = int(0.2 * fs);
    std::complex<double> H[4] = {};
    double row;
    for (int i = 0; i < n; ++i)
    {
      const double t = i / fs;
      const double y = f.process(0.5 * vpp * std::sin(kTwoPi * 1000 * t), 8.5, 0.0, row);
      if (i >= a)
        for (int k = 1; k <= 3; ++k) H[k] += y * std::exp(std::complex<double>(0, -kTwoPi * 1000 * k * t));
    }
    double m[4];
    for (int k = 1; k <= 3; ++k) m[k] = 2 * std::abs(H[k]) / (n - a);
    std::printf("  %4.1f V p-p: H1 %.3f  H2 %6.1f  H3 %6.1f\n", vpp, m[1], 20 * std::log10(m[2] / m[1] + 1e-12),
                20 * std::log10(m[3] / m[1] + 1e-12));
  }
  return 0;
}
