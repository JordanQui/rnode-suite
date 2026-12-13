// DSP tests of the E340 engine, without JUCE: the module (spread, chaos,
// density, sync, converters), the extensions (ring, lock, loop, folder, gate,
// body), the analog stages, aliasing, stability, CPU.
//   e340_validate          the tests, exit code = failures
//   e340_validate cpu      cost of a voice, of eight, of several instances
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <vector>

#include "dsp/Engine.h"

using namespace e340;

static int failures = 0;
template <class... A>
static void check(bool ok, const char* f, A... a)
{
  std::printf("%s  ", ok ? "PASS" : "FAIL");
  if constexpr (sizeof...(a) == 0) std::printf("%s", f);
  else std::printf(f, a...);
  std::printf("\n");
  failures += ok ? 0 : 1;
}
static double db(double x) { return 20. * std::log10(std::abs(x) + 1e-15); }

// --- spectrum ---------------------------------------------------------------
using cd = std::complex<double>;
static void fft(std::vector<cd>& a)
{
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; ++i)
  {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1)
  {
    const cd w = std::polar(1., -2. * kPi / double(len));
    for (size_t i = 0; i < n; i += len)
    {
      cd u = 1.;
      for (size_t k = 0; k < len / 2; ++k)
      {
        const cd x = a[i + k], y = a[i + k + len / 2] * u;
        a[i + k] = x + y;
        a[i + k + len / 2] = x - y;
        u *= w;
      }
    }
  }
}
// amplitude spectrum, 4-term Blackman-Harris (a sine of amplitude 1 reads 1)
static std::vector<double> spectrum(const std::vector<double>& x, size_t from, size_t n)
{
  std::vector<cd> a(n);
  for (size_t i = 0; i < n; ++i)
  {
    const double t = 2. * kPi * double(i) / double(n);
    a[i] = x[from + i] * (0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t));
  }
  fft(a);
  std::vector<double> m(n / 2);
  for (size_t i = 0; i < n / 2; ++i) m[i] = std::abs(a[i]) * 2. / (0.35875 * double(n));
  return m;
}
static double line(const std::vector<double>& m, double f, double sr) // peak near f
{
  const double b = f / sr * double(2 * m.size());
  double v = 0.;
  for (int k = int(b) - 3; k <= int(b) + 4; ++k)
    if (k >= 0 && k < int(m.size())) v = std::max(v, m[size_t(k)]);
  return v;
}
static double rms(const std::vector<double>& x, size_t a, size_t b)
{
  double s = 0.;
  for (size_t i = a; i < b; ++i) s += x[i] * x[i];
  return std::sqrt(s / double(std::max<size_t>(b - a, 1)));
}

// --- the cloud alone, at the engine rate ------------------------------------------
static constexpr double kSr = 96000.;
static std::vector<double> cloudRun(Cloud& c, const Cloud::Target& t, size_t n, std::vector<std::vector<double>>* freqs = nullptr)
{
  std::vector<double> y(n);
  if (freqs) freqs->assign(8, std::vector<double>(n));
  double last[8];
  for (int i = 0; i < 8; ++i) last[i] = c.phase(i);
  for (size_t k = 0; k < n; ++k)
  {
    if (k % 32 == 0) c.block(t, kSr, 32);
    y[k] = double(c.tick(1.f, 0.f, -1.f).x);
    if (freqs)
      for (int i = 0; i < 8; ++i)
      {
        double d = c.phase(i) - last[i];
        d -= std::round(d);
        last[i] = c.phase(i);
        (*freqs)[size_t(i)][k] = d * kSr;
      }
  }
  return y;
}

// --- the instrument ------------------------------------------------------------------
struct Rig
{
  std::unique_ptr<Engine> e = std::make_unique<Engine>();
  double sr;
  explicit Rig(double rate = 48000.) : sr(rate) { e->prepare(sr); }
  Rig& set(int id, double v) { e->setParam(id, v); return *this; }
  std::vector<double> run(double s, std::vector<double>* right = nullptr)
  {
    std::vector<double> l(size_t(s * sr)), r(l.size());
    for (size_t i = 0; i < l.size(); i += 128) e->process(l.data() + i, r.data() + i, int(std::min<size_t>(128, l.size() - i)));
    if (right) *right = r;
    return l;
  }
  void plain() // the module alone: no detuning, gate fully open
  {
    for (auto [id, v] : {std::pair{spread, 0.}, {chaos, 0.}, {width, 0.}, {gOpen, 100.}, {gVac, 0.}, {drive, 0.}, {e1s, 100.}, {velAmp, 0.}, {gMode, double(kGateVca)}}) set(id, v);
  }
};

// ===========================================================================
static void moduleTests()
{
  std::printf("--- the module\n");
  { // spread: frequencies of the eight oscillators, read in the spectrum of the sine output
    double worst = 0.;
    for (double dial : {6., 8., 10.})
    {
      Cloud c;
      c.seed(1);
      Cloud::Target t;
      t.inc = 1000. / kSr;
      t.spread01 = dial / 10.;
      t.saw = 0.;
      t.sine = 1.;
      const auto y = cloudRun(c, t, 1 << 18);
      const auto m = spectrum(y, 1 << 17, 1 << 17);
      for (int i = 0; i < 8; ++i)
      {
        const double f = 1000. * spreadRatio(kLawE340, i, dial / 10.);
        const double b = f / kSr * double(1 << 17);
        int best = int(b);
        for (int k = int(b) - 4; k <= int(b) + 5; ++k) if (k > 0 && m[size_t(k)] > m[size_t(best)]) best = k;
        worst = std::max(worst, std::abs(double(best) * kSr / double(1 << 17) - f));
      }
    }
    check(worst < 0.8, "Spread 6, 8, 10: the 8 lines are where the law puts them (worst %.2f Hz at 1 kHz, bin 0.73 Hz)", worst);
    double maxHz = 0.;
    for (int i = 0; i < 8; ++i) maxHz = std::max(maxHz, 440. * std::abs(spreadRatio(kLawE340, i, 0.1) - 1.));
    check(maxHz < 1., "Spread 1: detuning under 1 Hz at A4 (%.2f Hz), as the manual says", maxHz);
    double lo = 9., hi = 0.;
    int up = 0, down = 0, stay = 0;
    for (int i = 0; i < 8; ++i)
    {
      const double r = spreadRatio(kLawE340, i, 1.);
      lo = std::min(lo, r);
      hi = std::max(hi, r);
      if (r > 1.) ++up; else if (r < 1.) ++down; else ++stay;
    }
    check(lo >= 0. && hi <= 2. && hi > 1.99 && up >= 3 && down >= 3 && stay == 1, "Spread 10: %.0f to %.0f %% of the pitch, %d up, %d down, one stays", 100 * lo, 100 * hi, up, down);
  }
  { // beats between two oscillators
    Cloud c;
    c.seed(2);
    Cloud::Target t;
    t.inc = 400. / kSr;
    t.spread01 = 0.4;
    t.count = 2;
    t.saw = 0.;
    t.sine = 1.;
    const double beat = 400. * (spreadRatio(0, 1, 0.4) - spreadRatio(0, 0, 0.4));
    const auto y = cloudRun(c, t, size_t(kSr * 4));
    // envelope: rms over 2 ms windows, count its dips
    std::vector<double> e;
    for (size_t i = 0; i + 480 < y.size(); i += 480) e.push_back(rms(y, i, i + 480));
    double lo = 1e9, hi = 0.;
    int dips = 0;
    for (double v : e) { lo = std::min(lo, v); hi = std::max(hi, v); }
    bool below = false;
    for (double v : e) { const bool b = v < 0.35 * hi; if (b && !below) ++dips; below = b; }
    check(std::abs(double(dips) - 4. * beat) <= 1.5 && lo < 0.1 * hi, "density 2 beats at the difference (%.2f Hz: %d dips in 4 s), down to %.0f dB", beat, dips, db(lo / hi));
  }
  { // density
    double pk[3], rm[3];
    for (int d = 0; d < 3; ++d)
    {
      Cloud c;
      c.seed(3);
      c.setPhases(false);
      Cloud::Target t;
      t.inc = 110. / kSr;
      t.spread01 = 0.55;
      t.count = 2 << d;
      const auto y = cloudRun(c, t, size_t(kSr * 8));
      pk[d] = 0.;
      for (double v : y) pk[d] = std::max(pk[d], std::abs(v));
      rm[d] = rms(y, size_t(kSr), y.size());
    }
    check(pk[0] < 1.02 && pk[1] < 1.02 && pk[2] < 1.02 && pk[0] > 0.9, "never over 10 Vpp when the oscillators align (peaks %.2f %.2f %.2f)", pk[0], pk[1], pk[2]);
    check(rm[0] > rm[1] * 1.2 && rm[1] > rm[2] * 1.2, "density 2 is louder than 4 and 8 (%.1f, %.1f, %.1f dB)", db(rm[0]), db(rm[1]), db(rm[2]));
  }
  { // chaos: depth, speed in six steps, independence
    double worst = 0., corrMax = 0.;
    for (double dial : {3., 5., 7.})
    {
      Cloud c;
      c.seed(4);
      Cloud::Target t;
      t.inc = 500. / kSr;
      t.spread01 = 0.;
      t.chaos01 = dial / 10.;
      t.bw01 = 0.7;
      std::vector<std::vector<double>> f;
      cloudRun(c, t, size_t(kSr * 6), &f);
      const double want = chaosTable(dial / 10.) * 500.;
      for (int i = 0; i < 8; ++i)
      {
        double s = 0., mean = 0.;
        for (double v : f[size_t(i)]) mean += v / double(f[0].size());
        for (double v : f[size_t(i)]) s += (v - mean) * (v - mean);
        worst = std::max(worst, std::abs(std::sqrt(s / double(f[0].size())) / want - 1.));
      }
      for (int i = 1; i < 8; ++i)
      {
        double xy = 0., xx = 0., yy = 0.;
        for (size_t k = 0; k < f[0].size(); ++k)
        {
          const double a = f[0][k] - 500., b = f[size_t(i)][k] - 500.;
          xy += a * b; xx += a * a; yy += b * b;
        }
        corrMax = std::max(corrMax, std::abs(xy / std::sqrt(xx * yy)));
      }
    }
    check(worst < 0.12, "Chaos: the frequency wanders by what its table says (worst %.0f %%)", 100. * worst);
    check(corrMax < 0.1, "each oscillator in its own way (correlation < %.3f)", corrMax);
    // speed: the correlation time of a one-pole noise is 1 / (2 pi f)
    double worstBw = 0.;
    std::vector<double> steps;
    for (int b = 0; b <= 60; ++b)
    {
      const double h = chaosHz(b / 60., false);
      if (steps.empty() || std::abs(h - steps.back()) > 1e-6) steps.push_back(h);
    }
    for (double h : {steps[2], steps[3], steps[4]})
    {
      Cloud c;
      c.seed(5);
      Cloud::Target t;
      t.inc = 500. / kSr;
      t.chaos01 = 0.5;
      double x = 0.;
      while (std::abs(chaosHz(x, false) - h) > 1e-6) x += 0.01;
      t.bw01 = x;
      std::vector<std::vector<double>> f;
      cloudRun(c, t, size_t(kSr * 20), &f);
      const size_t lag = size_t(kSr / (2. * kPi * h));
      double r0 = 0., r1 = 0.;
      for (int i = 0; i < 8; ++i)
        for (size_t k = 0; k + lag < f[0].size(); k += 3)
        {
          const double a = f[size_t(i)][k] - 500.;
          r0 += a * a;
          r1 += a * (f[size_t(i)][k + lag] - 500.);
        }
      worstBw = std::max(worstBw, std::abs(r1 / r0 - std::exp(-1.)));
    }
    check(steps.size() == 6 && worstBw < 0.07, "Chaos BW: %d steps, %.1f to %.0f Hz, speed as set (correlation off by %.3f at most)", int(steps.size()), steps.front(), steps.back(), worstBw);
  }
  { // sync: both outputs go to their lowest point
    for (int w = 0; w < 2; ++w)
    {
      Cloud c;
      c.seed(6);
      Cloud::Target t;
      t.inc = 200. / kSr;
      t.spread01 = 0.6;
      t.saw = w == 0;
      t.sine = w == 1;
      cloudRun(c, t, 4096);
      c.block(t, kSr, 8);
      c.tick(1.f, 0.f, 0.3f);
      c.tick(1.f, 0.f, -1.f);
      c.tick(1.f, 0.f, -1.f);
      const double y = double(c.tick(1.f, 0.f, -1.f).x);
      check(y < -0.97 && y > -1.02, "sync: the %s output restarts from -5 V (%.2f V)", w ? "sine" : "saw", 5. * y);
    }
  }
  { // converters: Bessel response and step
    Bessel b;
    b.setRate(kSr, 0.);
    auto gain = [&](double f) {
      b.reset();
      double s = 0., c = 0.;
      const int n = 9600;
      for (int i = 0; i < 2 * n; ++i)
      {
        const double a = 2. * kPi * f * double(i) / kSr;
        const double y = double(b.process((f2)float(std::sin(a))).x);
        if (i >= n) { s += y * std::sin(a); c += y * std::cos(a); }
      }
      return 2. * std::sqrt(s * s + c * c) / double(n);
    };
    b.reset();
    double top = 0.;
    for (int i = 0; i < 400; ++i) top = std::max(top, double(b.process((f2)1.f).x));
    check(std::abs(db(gain(10000.)) + 3.) < 0.25 && db(gain(1000.)) > -0.06 && top < 1.02,
          "Bessel: %.2f dB at 1 kHz, %.2f at 5 k, %.2f at 10 k, %.1f at 20 k, overshoot %.1f %%", db(gain(1000.)), db(gain(5000.)), db(gain(10000.)), db(gain(20000.)), 100. * (top - 1.));
  }
  { // purity of the sine, cloud and converters (spec: under 0.3 %)
    Cloud c;
    c.seed(7);
    c.setPhases(false);
    Cloud::Target t;
    const size_t n = 1 << 16;
    t.inc = std::round(440. / kSr * double(n)) / double(n);
    t.saw = 0.;
    t.sine = 1.;
    const auto m = spectrum(cloudRun(c, t, 2 * n), n, n);
    double h = 0.;
    for (int k = 2; k < 20; ++k) h += std::pow(line(m, 440. * k, kSr), 2.);
    const double thd = std::sqrt(h) / line(m, 440., kSr);
    Rig r;
    r.plain();
    r.set(outputRoute, 1.).set(sawLevel, 60.).set(sineLevel, 60.).set(phaseMode, 1.);
    r.e->noteOn(0, 69, 1.);
    std::vector<double> sineOut;
    const auto sawOut = r.run(2., &sineOut);
    const auto sawSpectrum = spectrum(sawOut, 24000, n);
    check(line(sawSpectrum, 880., 48000.) > 0.4 * line(sawSpectrum, 440., 48000.), "direct left jack carries the saw harmonics");
    const auto m2 = spectrum(sineOut, 24000, n);
    double h2 = 0.;
    for (int k = 2; k < 20; ++k) h2 += std::pow(line(m2, 440. * k, 48000.), 2.);
    const double directThd = std::sqrt(h2) / line(m2, 440., 48000.);
    check(thd < 0.003 && directThd < 0.003 && line(m2, 440., 48000.) > 0.01, "sine THD: core %.5f %%, right jack %.5f %% (spec < 0.3 %%)", 100. * thd, 100. * directThd);
  }
}

static void aliasTests()
{
  std::printf("--- aliasing\n");
  const size_t n = 1 << 16;
  auto measure = [n](const std::vector<double>& x, double f0, double sr, size_t from, double top) {
    auto m = spectrum(x, from, n);
    double good = 0., bad = 0.;
    for (size_t i = 8; i < size_t(top / sr * double(n)); ++i)
    {
      const double f = double(i) * sr / double(n), k = std::round(f / f0);
      if (k >= 1. && std::abs(f - k * f0) < 5. * sr / double(n)) good += m[i] * m[i];
      else bad += m[i] * m[i];
    }
    return 10. * std::log10(bad / good);
  };
  for (double f : {440., 1760., 3520.})
  {
    const double f0 = std::round(f / 48000. * double(n)) * 48000. / double(n);
    Cloud c;
    c.seed(8);
    c.setPhases(false);
    Cloud::Target t;
    t.inc = f0 / kSr;
    const auto y = cloudRun(c, t, 4 * n);
    Halfband h;
    h.design(47, 9.);
    std::vector<d2> in(y.size()), out(y.size() / 2);
    for (size_t i = 0; i < y.size(); ++i) in[i] = (d2)y[i];
    h.process(in.data(), out.data(), int(out.size()));
    std::vector<double> z(out.size());
    for (size_t i = 0; i < z.size(); ++i) z[i] = out[i].x;
    const double a = measure(z, f0, 48000., n / 2, 20000.);
    check(a < (f < 2000. ? -78. : -62.), "saw at %.0f Hz, 2x: aliases %.0f dB under the harmonics (to 20 kHz)", f, a);
  }
  // reference: the same saw by adding its harmonics, level of each line
  {
    const double f0 = std::round(440. / kSr * double(n)) * kSr / double(n);
    Cloud c;
    c.seed(9);
    c.setPhases(false);
    Cloud::Target t;
    t.inc = f0 / kSr;
    const auto m = spectrum(cloudRun(c, t, 3 * n), n, 2 * n / 2);
    double worst = 0.;
    for (int k = 1; double(k) * f0 < 10000.; ++k) worst = std::max(worst, std::abs(db(line(m, f0 * k, kSr)) - db(2. / (kPi * k))));
    check(worst < 1., "saw against its Fourier series: lines within %.2f dB up to 10 kHz (the B-spline loses a little at the top)", worst);
  }
  // folder
  for (double drive_ : {8., 15.})
  {
    Folder f;
    const double f0 = std::round(700. / kSr * double(n)) * kSr / double(n);
    std::vector<double> y(2 * n);
    for (size_t i = 0; i < y.size(); ++i) y[i] = double(f.process((f2)float(std::sin(2. * kPi * f0 * double(i) / kSr)), float(drive_), 0.4f).x);
    const double a = measure(y, f0, kSr, n, 20000.);
    check(a < -85., "folder at %.0f radians, sine 700 Hz: aliases %.0f dB", drive_, a);
  }
  { // sync in the instrument
    Cloud c;
    c.seed(10);
    c.setPhases(false);
    Cloud::Target t;
    const double master = std::round(300. / kSr * double(n)) * kSr / double(n);
    t.inc = 1130. / kSr;
    std::vector<double> y(2 * n);
    double ph = 0.;
    for (size_t k = 0; k < y.size(); ++k)
    {
      if (k % 32 == 0) c.block(t, kSr, 32);
      ph += master / kSr;
      float at = -1.f;
      if (ph >= 1.) { ph -= 1.; at = float(ph / (master / kSr)); }
      y[k] = double(c.tick(1.f, 0.f, at).x);
    }
    const double a = measure(y, master, kSr, n, 16000.);
    check(a < -42., "hard sync 300 Hz > 1130 Hz saw: aliases %.0f dB (to 16 kHz)", a);
  }
}

static void chaosTests()
{
  std::printf("--- deterministic chaos, phases\n");
  { // ring: rest, then movement; sensitivity to the initial state
    auto spreadOf = [](double knob, double seconds, double bump) {
      Ring96 r;
      r.seed(12);
      r.a.x += float(bump);
      f4 a, b;
      const float F = float(Ring96::forceOf(knob));
      std::vector<float> out;
      for (int i = 0; i < int(seconds * kSr); ++i)
      {
        r.tick(float(2.5 * 44. / kSr), F, a, b);
        out.push_back(a.y);
      }
      return out;
    };
    auto rmsOf = [](const std::vector<float>& x) {
      double s = 0., m = 0.;
      const size_t from = x.size() / 2;
      for (size_t i = from; i < x.size(); ++i) m += double(x[i]) / double(x.size() - from);
      for (size_t i = from; i < x.size(); ++i) s += (double(x[i]) - m) * (double(x[i]) - m);
      return std::sqrt(s / double(x.size() - from));
    };
    const double still = rmsOf(spreadOf(0.02, 2., 0.)), wave = rmsOf(spreadOf(0.3, 2., 0.)), mid = rmsOf(spreadOf(0.6, 2., 0.)), full = rmsOf(spreadOf(1., 2., 0.));
    check(still < 1e-3 && wave > 0.1 && mid > wave && full > mid && full < 2.2, "ring: still at Force 2 %% (%.4f), then %.2f, %.2f, %.2f", still, wave, mid, full);
    auto diverge = [&](double knob) {
      const auto a = spreadOf(knob, 2., 0.), b = spreadOf(knob, 2., 1e-4);
      double d = 0.;
      for (size_t i = a.size() * 3 / 4; i < a.size(); ++i) d = std::max(d, std::abs(double(a[i]) - double(b[i])));
      return d;
    };
    const double calm = diverge(0.12), wild = diverge(0.8);
    check(calm < 0.02 && wild > 0.5, "a difference of 1e-4 dies at Force 12 %% (%.4f) and takes over at 80 %% (%.2f)", calm, wild);
    check(spreadOf(0.8, 0.5, 0.) == spreadOf(0.8, 0.5, 0.), "the same start gives the same movement");
  }
  { // lock: order of the phases against the spread
    auto order = [](double lock_, double spread_) {
      Cloud c;
      c.seed(13);
      Cloud::Target t;
      t.inc = 220. / kSr;
      t.spread01 = spread_;
      t.lock = lock_;
      t.saw = 0.;
      t.sine = 1.;
      double sum = 0.;
      int n = 0;
      for (int k = 0; k < int(kSr * 6); ++k)
      {
        if (k % 32 == 0) c.block(t, kSr, 32);
        c.tick(1.f, 0.f, -1.f);
        if (k > int(kSr * 3) && k % 64 == 0)
        {
          cd z = 0.;
          for (int i = 0; i < 8; ++i) z += std::polar(0.125, 2. * kPi * c.phase(i));
          sum += std::abs(z);
          ++n;
        }
      }
      return sum / n;
    };
    const double off = order(0., 0.5), edge = order(0.45, 0.5), on_ = order(0.65, 0.5), anti = order(-0.6, 0.3);
    check(off < 0.5 && on_ > 0.9 && edge > off + 0.05 && edge < on_ - 0.03, "Lock at Spread 5: order %.2f free, %.2f at 45 %%, %.2f at 65 %% (one wave)", off, edge, on_);
    check(anti < 0.12, "negative Lock pushes the phases apart: order %.2f", anti);
  }
  { // Swarm
    Cloud c;
    c.seed(14);
    Cloud::Target t;
    t.inc = 500. / kSr;
    t.chaos01 = 0.5;
    t.bw01 = 0.5;
    t.corr = 1.;
    std::vector<std::vector<double>> f;
    cloudRun(c, t, 48000, &f);
    double d = 0.;
    for (size_t k = 0; k < f[0].size(); ++k) d = std::max(d, std::abs(f[0][k] - f[7][k]));
    check(d < 0.05, "Swarm 100: the eight oscillators move as one");
  }
  { // orbit
    Orbit a;
    a.strike(0.f);
    for (int i = 0; i < 60000; ++i) a.advance(0.003f, Orbit::rhoOf(0.2));
    const float x = a.x;
    for (int i = 0; i < 400; ++i) a.advance(0.003f, Orbit::rhoOf(0.2));
    Orbit b;
    b.strike(0.f);
    float lo = 0.f, hi = 0.f;
    for (int i = 0; i < 60000; ++i) { b.advance(0.003f, Orbit::rhoOf(0.7)); lo = std::min(lo, b.outX()); hi = std::max(hi, b.outX()); }
    check(std::abs(a.x - x) < 1e-3f && lo < -0.6f && hi > 0.6f && hi < 1.4f, "orbit: comes to rest at Regime 20 %%, both wings at 70 %% (%.2f .. %.2f)", double(lo), double(hi));
  }
}

static void analogTests()
{
  std::printf("--- circuits\n");
  const size_t n = 1 << 15;
  const double f0 = std::round(220. / kSr * double(n)) * kSr / double(n);
  { // harmonics that follow the level
    Coupled w;
    w.setRate(kSr);
    w.setTolerance(0., 0.);
    double last2 = -200., last3 = -200.;
    bool grows = true;
    std::printf("      warm stage, 220 Hz:");
    for (double a : {0.1, 0.3, 1., 2.})
    {
      w.reset();
      std::vector<double> y(6 * n);
      for (size_t i = 0; i < y.size(); ++i) y[i] = double(w.process((f2)float(a * std::sin(2. * kPi * f0 * double(i) / kSr)), 1.f, 1.f).x);
      const auto m = spectrum(y, 5 * n, n);
      const double h1 = line(m, f0, kSr), h2 = db(line(m, 2 * f0, kSr) / h1), h3 = db(line(m, 3 * f0, kSr) / h1);
      std::printf("  %.1f: gain %.1f H2 %.0f H3 %.0f dB", a, db(h1 / a), h2, h3);
      grows = grows && h2 > last2 && h3 > last3;
      last2 = h2;
      last3 = h3;
    }
    std::printf("\n");
    check(grows && last2 > -40. && last3 > -30., "even and odd harmonics grow with the level");
  }
  { // memory of the line amplifier: a burst moves the bias, 47 ms to come back
    LineAmp a;
    a.setRate(kSr);
    std::vector<d2> x(size_t(kSr * 0.6), (d2)0.);
    const size_t burst = size_t(kSr * 0.2);
    for (size_t i = 0; i < x.size(); ++i) x[i] = (d2)((i < burst ? 2.6 : 0.02) * std::sin(2. * kPi * 220. * double(i) / kSr));
    double after = 0., late = 0., later = 0.;
    for (size_t i = 0; i + 16 <= x.size(); i += 16)
    {
      a.process(x.data() + i, 16);
      if (i <= burst) after = a.bias().x;
      if (i <= burst + size_t(0.047 * kSr)) late = a.bias().x;
      later = a.bias().x;
    }
    check(std::abs(after) > 0.02 && std::abs(late / after - std::exp(-1.)) < 0.12 && std::abs(later) < 0.1 * std::abs(after),
          "line amplifier: a burst shifts the bias by %.0f mV, %.0f %% left after 47 ms", 1000. * after, 100. * late / after);
  }
  { // the voices meet in it
    auto imd = [&](double lvl) {
      LineAmp a;
      a.setRate(kSr);
      std::vector<d2> x(4 * n);
      const double f1 = std::round(300. / kSr * double(n)) * kSr / double(n), f2_ = std::round(710. / kSr * double(n)) * kSr / double(n);
      for (size_t i = 0; i < x.size(); ++i) x[i] = (d2)(lvl * (std::sin(2. * kPi * f1 * double(i) / kSr) + std::sin(2. * kPi * f2_ * double(i) / kSr)));
      a.process(x.data(), int(x.size()));
      std::vector<double> y(x.size());
      for (size_t i = 0; i < y.size(); ++i) y[i] = x[i].x;
      const auto m = spectrum(y, 3 * n, n);
      return db(line(m, f2_ - f1, kSr) / line(m, f1, kSr));
    };
    const double q = imd(0.1), l = imd(0.8);
    check(l > q + 12. && l < -20., "two notes: difference tone %.0f dB quiet, %.0f dB loud", q, l);
  }
  { // gate: fast up, slow down, slower in the dark
    Gate g;
    g.setRate(kSr);
    auto times = [&](double v) {
      g.reset();
      g.setVactrol(v, 0.);
      int up = 0, dn = 0, dn2 = 0;
      while (g.level() < 0.9f && up < 96000) { g.process((f2)0.f, 1.f, 8000.f, 0); ++up; }
      g.open(1.f);
      while (g.level() > 0.5f && dn < 960000) { g.process((f2)0.f, 0.f, 8000.f, 0); ++dn; }
      while (g.level() > 0.25f && dn2 < 960000) { g.process((f2)0.f, 0.f, 8000.f, 0); ++dn2; }
      return std::array<double, 3>{1000. * up / kSr, 1000. * dn / kSr, 1000. * dn2 / kSr};
    };
    const auto a = times(0.), b = times(0.3), c = times(1.);
    check(a[0] < 0.2 && a[1] < 0.05 && c[0] < 25. && c[1] > 60. && c[2] > 1.2 * c[1],
          "vactrol 0 / 30 / 100 %%: opens in %.2f / %.1f / %.1f ms, halves in %.2f / %.0f / %.0f ms, again in %.0f ms at 100", a[0], b[0], c[0], a[1], b[1], c[1], c[2]);
  }
  { // body: modes where they should be, decay as set
    Rig r;
    r.plain();
    r.set(sawLevel, 0.).set(bMix, 100.).set(bShape, kBodyPlate).set(bDecay, 2.).set(bDamp, 0.).set(stLevel, 60.).set(stDecay, 0.001);
    r.e->noteOn(0, 57, 1.);
    const auto y = r.run(2.5);
    const auto m = spectrum(y, 2400, 1 << 16);
    double worst = 0.;
    for (int i = 0; i < 6; ++i)
    {
      const double f = 220. * Body::ratio(kBodyPlate, i), b = f / 48000. * 65536.;
      int best = int(b);
      for (int k = int(b) - 12; k < int(b) + 13; ++k) if (m[size_t(k)] > m[size_t(best)]) best = k;
      worst = std::max(worst, std::abs(1200. * std::log2(best * 48000. / 65536. / f)));
    }
    const double drop = db(rms(y, 4800, 9600) / rms(y, 52800, 57600)); // 1 s apart
    check(worst < 8. && std::abs(drop - 30.) < 5., "body: plate modes within %.1f cents, %.0f dB lost per second for 2 s of decay", worst, drop);
  }
  { // frequency shifter: one side band
    Shifter s;
    s.set(0., kSr);
    std::vector<double> y(4 * n);
    const double fi = std::round(1000. / kSr * double(n)) * kSr / double(n), fs = std::round(237. / kSr * double(n)) * kSr / double(n);
    for (size_t i = 0; i < y.size(); ++i)
    {
      if (i % 32 == 0) s.set(fs, kSr);
      y[i] = double(s.process((f2)float(std::sin(2. * kPi * fi * double(i) / kSr))).x);
    }
    const auto m = spectrum(y, 2 * n, n);
    check(db(line(m, fi - fs, kSr) / line(m, fi + fs, kSr)) < -38., "shifter: 1000 > %.0f Hz, the other side band at %.0f dB", fi + fs, db(line(m, fi - fs, kSr) / line(m, fi + fs, kSr)));
  }
}

static void playTests()
{
  std::printf("--- playing\n");
  { // tuning of the whole instrument
    double worst = 0.;
    for (int note : {33, 45, 57, 69, 81})
    {
      Rig r;
      r.plain();
      r.set(sawLevel, 0.).set(sineLevel, 60.);
      r.e->noteOn(0, note, 1.);
      const auto y = r.run(3.5);
      const auto m = spectrum(y, 24000, 1 << 17);
      size_t best = 10;
      for (size_t i = 10; i < m.size(); ++i) if (m[i] > m[best]) best = i;
      const double a = std::log(m[best - 1]), b = std::log(m[best]), c = std::log(m[best + 1]);
      const double f = (double(best) + 0.5 * (a - c) / (a - 2. * b + c)) * 48000. / double(1 << 17);
      worst = std::max(worst, std::abs(1200. * std::log2(f / (440. * std::exp2((note - 69) / 12.)))));
    }
    check(worst < 7., "in tune, A1 to A5, drift of the CV included (worst %.1f cents)", worst);
  }
  { // transients: from the note to the sound
    Rig r;
    r.plain();
    r.set(phaseMode, 1.).set(e1a, 0.0002).set(gMode, kGateBoth);
    r.run(0.1);
    r.e->noteOn(0, 48, 1.);
    const auto y = r.run(0.2);
    size_t first = 0, full = 0;
    double pk = 0.;
    for (size_t i = 0; i < 2400; ++i) pk = std::max(pk, std::abs(y[i]));
    for (size_t i = 0; i < y.size(); ++i) if (std::abs(y[i]) > 0.02 * pk) { first = i; break; }
    for (size_t i = 0; i < y.size(); ++i) if (std::abs(y[i]) > 0.7 * pk) { full = i; break; }
    check(double(full) / 48. < 1.6, "Align, attack 0.2 ms: first sound after %.2f ms, 70 %% after %.2f ms (latency %.2f ms)", double(first) / 48., double(full) / 48., r.e->latency() / 48.);
  }
  { // repeated notes keep their level; sleeping voices
    Rig r;
    r.set(e1s, 0.).set(e1d, 0.15).set(stLevel, 50.).set(phaseMode, 1.).set(spread, 1.).set(chaos, 0.);
    std::vector<double> lv;
    for (int i = 0; i < 12; ++i)
    {
      r.e->noteOn(0, 45, 0.9);
      const auto a = r.run(0.12);
      r.e->noteOff(0, 45);
      lv.push_back(db(rms(a, 0, a.size())));
    }
    double lo = 0., hi = -200.;
    for (double v : lv) { lo = std::min(lo, v); hi = std::max(hi, v); }
    r.run(3.);
    check(hi - lo < 2.5, "12 fast strikes of the same key within %.1f dB", hi - lo);
    check(r.e->live.voices.load() == 0, "then every voice sleeps");
    const auto z = r.run(0.2);
    check(rms(z, 0, z.size()) == 0., "and the output is digital silence");
  }
  { // touch
    Rig r;
    r.set(modParam(kSrcTouch, kDstVca), 100.).set(chaos, 0.).set(spread, 0.).set(phaseMode, 1.);
    r.e->noteOn(0, 50, 0.9);
    const auto a = r.run(0.5);
    r.e->channelPressure(0, 1.);
    const auto b = r.run(0.5);
    check(db(rms(a, 12000, 24000)) < -80. && db(rms(b, 12000, 24000)) > -30., "Touch > VCA 100 %%: silent, then open (%.0f, %.0f dB)", db(rms(a, 12000, 24000)), db(rms(b, 12000, 24000)));
    Rig h;
    h.set(modParam(kSrcTouch, kDstHold), 60.).set(e1s, 0.).set(e1d, 0.1).set(chaos, 0.);
    h.e->noteOn(0, 50, 0.9);
    h.e->channelPressure(0, 1.);
    const auto c = h.run(2.);
    h.e->noteOff(0, 50);
    h.run(2.);
    check(db(rms(c, 48000, 96000)) > -40. && h.e->live.voices.load() == 0, "Touch > Hold keeps a struck note alive (%.0f dB), the release ends it", db(rms(c, 48000, 96000)));
  }
  { // MPE: two notes, one bends
    Rig r;
    r.plain();
    r.set(sawLevel, 0.).set(sineLevel, 50.).set(mpeBendRange, 48.);
    r.e->noteOn(1, 57, 1.);
    r.e->noteOn(2, 69, 1.);
    r.e->pitchBend(2, 7. / 48.);
    r.run(0.5);
    const auto m = spectrum(r.run(1.5), 100, 1 << 16);
    check(line(m, 220., 48000.) > 0.02 && line(m, 659.3, 48000.) > 0.02 && line(m, 440., 48000.) < 0.004, "MPE: the bend of one finger leaves the other alone");
  }
  { // mono, legato, back to the held key
    Rig r;
    r.plain();
    r.set(sawLevel, 0.).set(sineLevel, 50.).set(keyMode, 2.);
    r.run(0.05);
    r.e->noteOn(0, 57, 1.);
    r.run(0.2);
    r.e->noteOn(0, 69, 1.);
    r.run(0.2);
    const int v = r.e->live.voices.load();
    r.e->noteOff(0, 69);
    r.run(0.3);
    const auto m = spectrum(r.run(1.5), 100, 1 << 16);
    r.e->noteOff(0, 57);
    r.run(3.);
    check(v == 1 && line(m, 220., 48000.) > 0.02 && line(m, 440., 48000.) < 0.01 && r.e->live.voices.load() == 0, "Legato: one voice, back to the key still down, then rest");
  }
}

static void stressTests()
{
  std::printf("--- stability\n");
  Rng rng;
  rng.seed(99);
  const auto& defs = paramDefs();
  double worstPk = 0.;
  int bad = 0, stuck = 0;
  const int patches = 1500;
  for (int k = 0; k < patches; ++k)
  {
    Rig r(k % 5 == 0 ? 96000. : (k % 5 == 1 ? 44100. : 48000.));
    for (int i = 0; i < int(defs.size()); ++i)
    {
      const auto& d = defs[size_t(i)];
      if (i == oversampling) { r.set(i, double(k % 3 == 0 ? 0 : 1 + (k % 7 == 0))); continue; }
      if (i >= kMatrix && rng.uni() > 0.06f) continue;
      float pos = rng.uni();
      if (rng.uni() < 0.2f) pos = pos > 0.5f ? 1.f : 0.f; // corners
      r.set(i, d.isChoice() ? double(d.min + std::floor(pos * (d.max - d.min + 0.99f))) : double(fromPos(d, pos)));
    }
    for (int id : {bDecay, e1r, e1d, e2r}) if (r.e->getParam(id) > 0.3) r.set(id, 0.3);
    r.set(gVac, std::min(r.e->getParam(gVac), 40.));
    for (int i = 0; i < 4; ++i) r.e->noteOn(i, 12 + int(rng.uni() * 110.f), double(rng.uni()));
    r.e->controller(0, 1, double(rng.uni()));
    r.e->channelPressure(0, double(rng.uni()));
    std::vector<double> right;
    auto y = r.run(0.25, &right);
    for (size_t i = 0; i < y.size(); ++i)
    {
      if (!std::isfinite(y[i]) || !std::isfinite(right[i])) { ++bad; break; }
      worstPk = std::max(worstPk, std::max(std::abs(y[i]), std::abs(right[i])));
    }
    r.e->allNotesOff();
    r.run(0.1);
    r.e->controller(0, 64, 0.);
    r.run(3.4);
    if (r.e->live.voices.load() != 0) ++stuck;
  }
  check(bad == 0 && worstPk <= 1., "%d random patches, corners included: finite, peak %.3f", patches, worstPk);
  check(stuck == 0, "and every note ends (%d do not)", stuck);
  // the loop at its worst, for a minute
  Rig r;
  r.set(fb, 100.).set(fold, 100.).set(bMix, 100.).set(bDecay, 20.).set(fbTone, 12000.).set(pm, 100.).set(xmod, 100.).set(fmLin, 100.).set(drive, 24.).set(e1s, 100.);
  r.e->noteOn(0, 36, 1.);
  const auto y = r.run(60.);
  double lo = 1e9, pk = 0.;
  for (size_t i = 48000; i + 48000 <= y.size(); i += 48000) lo = std::min(lo, rms(y, i, i + 48000));
  for (double v : y) pk = std::max(pk, std::abs(v));
  check(std::isfinite(pk) && pk <= 1. && lo > 0.005, "every loop at 100 %% for a minute: bounded (%.2f), never dies (%.0f dB)", pk, db(lo));
}

// ===========================================================================
static double cpuTime()
{
  timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return double(t.tv_sec) + 1e-9 * double(t.tv_nsec);
}

static void cpuTable()
{
  struct Patch { const char* name; std::vector<std::pair<int, double>> v; };
  const std::vector<Patch> patches = {
      {"the module (8 saws)", {}},
      {"both outputs", {{sineLevel, 60.}}},
      {"+ ring, lock", {{sineLevel, 60.}, {chaosSrc, 1.}, {lock, 40.}}},
      {"+ mod osc, loop", {{sineLevel, 60.}, {chaosSrc, 1.}, {lock, 40.}, {pm, 30.}, {fb, 30.}}},
      {"everything", {{sineLevel, 60.}, {chaosSrc, 1.}, {lock, 40.}, {pm, 30.}, {fb, 30.}, {fold, 30.}, {shift, 30.}, {shiftMix, 50.}, {bMix, 40.}, {distortion, 20.}, {crush, 10.}}}};
  std::printf("%% of real time on one core, 48 kHz, blocks of 128\n%-22s %8s %8s %8s %8s %8s\n", "", "silent", "1 voice", "4", "8", "8 at 1x");
  for (const auto& pt : patches)
  {
    std::printf("%-22s", pt.name);
    for (int col = 0; col < 5; ++col)
    {
      const int nv[] = {0, 1, 4, 8, 8};
      double best = 1e9;
      for (int rep = 0; rep < 5; ++rep)
      {
        Rig r;
        for (auto [id, v] : pt.v) r.set(id, v);
        if (col == 4) r.set(oversampling, 0.);
        r.run(0.01);
        for (int i = 0; i < nv[col]; ++i) r.e->noteOn(0, 36 + 5 * i, 0.8);
        r.run(0.2);
        const double t = cpuTime();
        r.run(1.);
        best = std::min(best, cpuTime() - t);
      }
      std::printf(" %7.2f%%", 100. * best);
    }
    std::printf("\n");
  }
  for (int inst : {4, 8, 16})
  {
    std::vector<std::unique_ptr<Engine>> e;
    for (int i = 0; i < inst; ++i)
    {
      e.push_back(std::make_unique<Engine>());
      for (auto [id, v] : patches[size_t(3)].v) e.back()->setParam(id, v);
      e.back()->prepare(48000.);
      for (int k = 0; k < 4; ++k) e.back()->noteOn(0, 36 + 7 * k + i, 0.8);
    }
    double l[128], r[128], worst = 0., sum = 0.;
    const int blocks = 48000 * 4 / 128;
    for (int b = 0; b < blocks; ++b)
    {
      const double t = cpuTime();
      for (auto& x : e) x->process(l, r, 128);
      const double d = cpuTime() - t;
      if (b > 20) worst = std::max(worst, d);
      sum += d;
    }
    std::printf("%2d instances, 4 voices each, '+ mod osc, loop': %.1f %% of one core, worst block %.1f %%\n", inst, 100. * sum / 4., 100. * worst / (128. / 48000.));
  }
}

int main(int argc, char** argv)
{
  if (argc > 1 && std::strcmp(argv[1], "cpu") == 0) { cpuTable(); return 0; }
  moduleTests();
  aliasTests();
  chaosTests();
  analogTests();
  playTests();
  stressTests();
  std::printf("%d failure(s)\n", failures);
  return failures;
}
