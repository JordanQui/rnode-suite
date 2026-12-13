// Compares the real-time electronics (src/dsp/Electronics.h) with the ngspice
// references of spice/ref. usage: mlt_validate <spice/ref folder>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "dsp/Electronics.h"

using namespace mlt;
using Table = std::vector<std::vector<double>>;

static Table load(const std::string& path)
{
  Table t;
  std::ifstream f(path);
  std::string line;
  while (std::getline(f, line))
  {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream s(line);
    std::vector<double> r;
    double v;
    while (s >> v) r.push_back(v);
    if (!r.empty()) t.push_back(r);
  }
  if (t.empty()) std::printf("missing: %s\n", path.c_str());
  return t;
}

static int failures = 0;
static void check(const char* what, double value, double limit)
{
  const bool ok = value <= limit;
  failures += !ok;
  std::printf("%-58s %8.3f  (limit %.3f) %s\n", what, value, limit, ok ? "ok" : "FAIL");
}

template <class F>
static double gainDb(F&& step, double hz, double sr, double amp)
{
  std::complex<double> acc = 0.;
  const int warm = int(sr * 2.0), n = int(std::lround(std::round(hz * 0.5) / hz * sr));
  for (int i = 0; i < warm + n; ++i)
  {
    const double ph = 2. * kPi * hz * i / sr, y = step(amp * std::sin(ph));
    if (i >= warm) acc += y * std::polar(1., -ph);
  }
  return 20. * std::log10(2. * std::abs(acc) / n / amp);
}

int main(int argc, char** argv)
{
  const std::string ref = argc > 1 ? argv[1] : "spice/ref";
  const double sr = 96000.;

  // --- small signal: pre-amplifier, then tone + line amplifier -----------------------
  for (int tone : {25000, 2000, 500, 80, 1})
  {
    const auto t = load(ref + "/ac_" + std::to_string(tone) + ".txt");
    double worstPre = 0., worstLine = 0.;
    for (const auto& r : t)
    {
      if (r[0] < 40. || r[0] > 15000.) continue;
      if (tone == 25000) worstPre = std::max(worstPre, std::abs(20. * std::log10(Preamp::magnitude(r[0])) - r[1]));
      worstLine = std::max(worstLine, std::abs(20. * std::log10(VolumeToneLine::magnitude(r[0], tone + 1.)) - (r[3] - r[1])));
    }
    if (tone == 25000) check("pre-amplifier 40 Hz - 15 kHz, formula vs SPICE (dB)", worstPre, 1.0);
    check(("volume + tone + line amp, tone " + std::to_string(tone) + " ohm, vs SPICE (dB)").c_str(), worstLine, 1.0);
  }
  // the running models against their formulas
  double wp = 0., wl = 0., we = 0.;
  for (double hz : {60., 120., 400., 1000., 3000., 6000., 10000., 14000.})
  {
    Preamp p;
    p.setRate(sr);
    wp = std::max(wp, std::abs(gainDb([&](double x) { return p.process(x); }, hz, sr, 1e-4) - 20. * std::log10(Preamp::magnitude(hz))));
    VolumeToneLine v;
    v.setRate(sr);
    v.setTone(300.);
    wl = std::max(wl, std::abs(gainDb([&](double x) { return v.process(x, 1.); }, hz, sr, 0.1) - 20. * std::log10(VolumeToneLine::magnitude(hz, 300.))));
    HeadEmf e;
    e.set(1., sr);
    we = std::max(we, std::abs(gainDb([&](double x) { return e.process(x); }, hz, sr, 1.) - 20. * std::log10(HeadEmf::magnitude(hz, 1.))));
  }
  check("running pre-amplifier at 96 kHz vs formula (dB)", wp, 1.0);
  check("running tone + line amp at 96 kHz vs formula (dB)", wl, 1.0);
  check("running head filter at 96 kHz vs formula (dB)", we, 1.0);

  // --- large signal, 1 kHz -------------------------------------------------------------
  const auto harmonics = [&](auto&& step, double amp, double* out) {
    std::complex<double> h[6]{};
    double mx = -1e9, mn = 1e9;
    const int warm = int(sr), n = int(sr * 0.1);
    for (int i = 0; i < warm + n; ++i)
    {
      const double ph = 2. * kPi * 1000. * i / sr, y = step(amp * std::sin(ph));
      if (i < warm) continue;
      for (int k = 1; k < 4; ++k) h[k] += y * std::polar(2. / n, -k * ph);
      mx = std::max(mx, y);
      mn = std::min(mn, y);
    }
    out[0] = std::abs(h[1]);
    out[1] = std::abs(h[2]) / std::abs(h[1]);
    out[2] = std::abs(h[3]) / std::abs(h[1]);
    out[3] = mx;
    out[4] = mn;
  };
  double worst1 = 0., worst2 = 0.;
  std::printf("\npre-amplifier, 1 kHz: in mV | H1, H2 %%, H3 %%, max, min  SPICE / model\n");
  for (const auto& r : load(ref + "/preamp_1k.txt"))
  {
    Preamp p;
    p.setRate(sr);
    double m[5];
    harmonics([&](double x) { return p.process(x); }, r[0], m);
    std::printf("%5.1f | %6.2f %5.1f %5.1f %6.2f %6.2f / %6.2f %5.1f %5.1f %6.2f %6.2f\n", r[0] * 1e3, r[1], 100 * r[2], 100 * r[3], r[5],
                r[6], m[0], 100 * m[1], 100 * m[2], m[3], m[4]);
    worst1 = std::max(worst1, std::abs(20. * std::log10(m[0] / r[1])));
  }
  check("pre-amplifier H1 up to 25 mV (dB)", worst1, 1.5);
  std::printf("\nline amplifier, 1 kHz: in V | same columns\n");
  for (const auto& r : load(ref + "/lineamp_1k.txt"))
  {
    double m[5];
    harmonics([&](double x) { return VolumeToneLine::clip(-VolumeToneLine::kGain * x); }, r[0], m);
    std::printf("%5.1f | %6.2f %5.1f %5.1f %6.2f %6.2f / %6.2f %5.1f %5.1f %6.2f %6.2f\n", r[0], r[1], 100 * r[2], 100 * r[3], r[5], r[6],
                m[0], 100 * m[1], 100 * m[2], m[3], m[4]);
    worst2 = std::max(worst2, std::abs(20. * std::log10(m[0] / r[1])));
  }
  check("line amplifier H1 up to 7 V (dB)", worst2, 1.0);

  // --- memory: 0.3 s of 25 mV on top of 1 mV -----------------------------------------------
  std::printf("\nblocking after 0.3 s of overload: mean and RMS of the output (10 ms)  SPICE / model\n");
  const auto b = load(ref + "/preamp_burst.txt");
  Preamp p;
  p.setRate(sr);
  std::vector<double> y;
  for (int i = 0; i < int(2.5 * sr); ++i)
  {
    const double t = i / sr, s = std::sin(2. * kPi * 1000. * t);
    y.push_back(p.process(1e-3 * s + (t > 0.5 && t < 0.8 ? 25e-3 * s : 0.)));
  }
  for (double t : {0.45, 0.6, 0.79, 0.81, 0.85, 0.9, 0.95, 1.0, 1.1, 1.3, 1.6, 2.0, 2.4})
  {
    double m1 = 0., m2 = 0., s1 = 0., s2 = 0.;
    int n1 = 0, n2 = 0;
    for (const auto& r : b)
      if (std::abs(r[0] - t) < 0.005) { m1 += r[1]; s1 += r[1] * r[1]; ++n1; }
    for (size_t i = size_t((t - 0.005) * sr); i < size_t((t + 0.005) * sr) && i < y.size(); ++i) { m2 += y[i]; s2 += y[i] * y[i]; ++n2; }
    m1 /= std::max(n1, 1);
    m2 /= n2;
    std::printf("t %.2f  %7.2f %6.2f / %7.2f %6.2f\n", t, m1, std::sqrt(std::max(0., s1 / std::max(n1, 1) - m1 * m1)), m2,
                std::sqrt(std::max(0., s2 / n2 - m2 * m2)));
  }
  std::printf("\n%d failure(s)\n", failures);
  return failures;
}
