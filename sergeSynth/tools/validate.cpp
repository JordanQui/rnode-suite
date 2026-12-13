// serge_validate: module tests and comparison with the ngspice references.
//   serge_validate <spice/ref folder> [report.md]
// Every line is a measurement with its limit; the exit code is the number of failures.
#include "dsp/Engine.h"

#include <chrono>
#include <complex>
#include <cstdio>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>

using namespace serge;
using Table = std::vector<std::vector<double>>;

static std::string refDir;
static std::ostringstream md;
static int fails = 0, tests = 0;

static void check(const std::string& name, double value, double lo, double hi, const char* unit)
{
  const bool ok = value >= lo && value <= hi;   // NaN fails
  ++tests;
  if (!ok) ++fails;
  char b[400];
  std::snprintf(b, sizeof b, "| %s | %.4g %s | %.4g .. %.4g | %s |\n", name.c_str(), value, unit, lo, hi, ok ? "ok" : "**ECHEC**");
  md << b;
  std::printf("%s %-66s %10.4g %-5s [%g .. %g]\n", ok ? "  ok  " : " FAIL ", name.c_str(), value, unit, lo, hi);
}
static void section(const std::string& t)
{
  md << "\n## " << t << "\n\n| Mesure | Valeur | Limites | |\n|---|---|---|---|\n";
  std::printf("\n== %s\n", t.c_str());
}
static Table load(const std::string& n)
{
  Table t;
  std::ifstream f(refDir + "/" + n + ".txt");
  if (!f) { std::printf("missing reference %s\n", n.c_str()); ++fails; }
  std::string l;
  while (std::getline(f, l))
  {
    if (l.empty() || l[0] == '#') continue;
    std::istringstream s(l);
    std::vector<double> r;
    double v;
    while (s >> v) r.push_back(v);
    t.push_back(r);
  }
  return t;
}
static Rng nominal() { Rng r(1); r.nominal = true; return r; }

// windowed amplitude of one frequency
static double tone(const std::vector<double>& x, double f, double fs)
{
  std::complex<double> s = 0;
  double w = 0;
  const size_t n = x.size();
  for (size_t i = 0; i < n; ++i)
  {
    const double t = kTwoPi * double(i) / double(n), g = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t);
    s += x[i] * g * std::polar(1.0, -kTwoPi * f * double(i) / fs);
    w += g;
  }
  return 2.0 * std::abs(s) / w;
}
static double db(double x) { return 20.0 * std::log10(std::max(x, 1e-15)); }

// ------------------------------------------------------------------- helpers
struct Cab { const char *a, *b; float g; };
static Patch patchOf(std::initializer_list<Cab> l)
{
  Patch p;
  for (const auto& c : l)
  {
    const int s = findJack(true, c.a), d = findJack(false, c.b);
    if (s < 0 || d < 0) { std::printf("unknown jack %s / %s\n", c.a, c.b); ++fails; }
    p.add(s, d, c.g);
  }
  return p;
}
static void setKnob(Engine& e, const std::string& module, const char* id, float v)
{
  for (int m = 0; m < kModules; ++m)
    if (module == rack()[size_t(m)].id)
    {
      const auto& k = typeDef(rack()[size_t(m)].type).knobs;
      for (size_t i = 0; i < k.size(); ++i)
        if (std::string(k[i].id) == id) { e.knob[size_t(ports().firstKnob[m]) + i] = v; return; }
    }
  std::printf("unknown knob %s %s\n", module.c_str(), id);
  ++fails;
}

static void slope()
{
  section("DSG / DTG (carte 114)");
  const double fs = 192000;
  for (const auto& r : load("dusg_rates"))
  {
    if (r[0] > 8) continue;       // 10: checked below with a longer run
    auto rate = [&](bool up) {
      SlopeCore c;
      Rng g = nominal();
      c.setup(fs, g);
      c.ng.s = 0;
      const double vb = r[0] * SlopeCore::kKnob;
      if (up) c.peak = c.thr = 6.0; else c.o = 5.5;
      double t = 0, t1 = -1, t2 = -1, pr = c.o;
      for (int i = 0; i < int(fs * 4) && t2 < 0; ++i)
      {
        c.step(0, up && i >= 2 ? 5 : 0, vb, vb, 0, kVt);
        t = i / fs;
        auto cross = [&](double l) { return up ? pr < l && c.o >= l : pr > l && c.o <= l; };
        const double fr = std::abs(c.o - pr) > 1e-15 ? 1.0 : 0.0;
        if (t1 < 0 && cross(up ? 1 : 4)) t1 = t - fr * std::abs((c.o - (up ? 1 : 4)) / (c.o - pr)) / fs;
        if (t1 >= 0 && cross(up ? 4 : 1)) t2 = t - fr * std::abs((c.o - (up ? 4 : 1)) / (c.o - pr)) / fs;
        pr = c.o;
      }
      return 3.0 / (t2 - t1);
    };
    char n[80];
    std::snprintf(n, sizeof n, "pente de montee, potard %g V : modele / SPICE", r[0]);
    check(n, rate(true) / r[1], 0.94, 1.06, "");
    std::snprintf(n, sizeof n, "pente de descente, potard %g V : modele / SPICE", r[0]);
    check(n, rate(false) / r[2], 0.94, 1.06, "");
  }
  auto follow = [&](const char* name, double vr, double vf, std::function<double(double)> in, double lim) {
    SlopeCore c;
    Rng g = nominal();
    c.setup(fs, g);
    const auto ref = load(name);
    double e = 0;
    size_t k = 0;
    for (int i = 0; k < ref.size(); ++i)
    {
      const double t = i / fs;
      c.step(in(t), 0, vr * SlopeCore::kKnob, vf * SlopeCore::kKnob, 0, kVt);
      while (k < ref.size() && ref[k][0] <= t) { e += (c.o - ref[k][1]) * (c.o - ref[k][1]); ++k; }
    }
    check(std::string("suiveur, ") + name + " : erreur efficace", std::sqrt(e / double(ref.size())) * 1e3, 0, lim, "mV");
  };
  follow("dusg_step", 2, 3, [](double t) { return t > 1e-3 && t < 9e-3 ? 4.0 : 0.0; }, 60);
  follow("dusg_sine", 0, 0, [](double t) { return 3 * std::sin(kTwoPi * 1000 * t); }, 60);

  // cycling (END patched to TRIG): frequency does not depend on the internal rate
  auto cyc = [](double rate, double knob) {
    SlopeCore c;
    Rng g = nominal();
    c.setup(rate, g);
    int n = 0;
    double first = 0, last = 0, prev = 0, e = 0;
    std::vector<double> per;
    for (int i = 0; i < int(rate * 0.8); ++i)
    {
      c.step(0, e, knob * SlopeCore::kKnob, knob * SlopeCore::kKnob, 0, kVt);
      if (i > rate * 0.1 && prev < 2.5 && c.o >= 2.5)
      {
        const double t = (i - (c.o - 2.5) / (c.o - prev)) / rate;
        if (n == 0) first = t;
        else per.push_back(t - last);
        last = t;
        ++n;
      }
      prev = c.o;
      e = c.end;
    }
    double m = (last - first) / (n - 1), s = 0;
    for (double p : per) s += (p - m) * (p - m);
    return std::pair(1.0 / m, std::sqrt(s / double(per.size())) / m);
  };
  for (double k : {0.0, 3.0, 5.0})
  {
    const auto a = cyc(96000, k), b = cyc(192000, k), c = cyc(1536000, k);
    char n[90];
    std::snprintf(n, sizeof n, "auto-oscillation, potard %g V : %.1f Hz ; 96 k / 1,5 M", k, c.first);
    check(n, a.first / c.first, 0.965, 1.035, "");
    std::snprintf(n, sizeof n, "auto-oscillation, potard %g V : 192 k / 1,5 M", k);
    check(n, b.first / c.first, 0.98, 1.02, "");
    std::snprintf(n, sizeof n, "gigue de periode a 192 k, potard %g V", k);
    check(n, b.second * 1e6, 0, 3000, "ppm");
  }
}

static void vcm()
{
  section("Wave Multipliers (carte 113)");
  {
    VcmMid m;
    Rng g = nominal();
    m.setup(192000, g);
    double e = 0, mx = 0;
    const auto ref = load("vcm_mid");
    for (const auto& r : ref)
    {
      if (std::abs(r[0]) > 10) continue;
      const double d = m.fold.eval(r[0]) - r[3];
      e += d * d;
      mx = std::max(mx, std::abs(d));
    }
    check("section impaire, six cellules, fonction de transfert : erreur efficace", std::sqrt(e / double(ref.size())) * 1e3, 0, 40, "mV");
    check("section impaire : erreur maximale", mx * 1e3, 0, 120, "mV");
  }
  {
    VcmTop m;
    Rng g = nominal();
    m.setup(1e2, g);      // static: the 47 pF conducts nothing
    double mx = 0;
    for (const auto& r : load("vcm_top_hi")) mx = std::max(mx, std::abs(m.lim.eval(-r[1 - 1]) - r[1]));
    check("section haute (HI), limiteur a diodes : erreur maximale", mx * 1e3, 0, 60, "mV");
  }
  // even section: harmonics at each control setting
  const double fs = 192000;
  for (int knob : {0, 5, 7, 9, 12})
  {
    VcmBot m;
    Rng g = nominal();
    m.setup(fs, g);
    Env env;
    env.patched = 0xff;      // the deck grounds VC
    double k[1] = {knob / 1.2};
    m.update(k, env);
    std::vector<double> y;
    double in[3] = {}, out[2];
    for (int i = 0; i < int(fs * 20); ++i) { if (i % 64 == 0) m.update(k, env); m.step(in, out); }    // ngspice starts from the operating point
    for (int i = 0; i < int(fs * 1.5); ++i)
    {
      in[0] = 3 * std::sin(kTwoPi * 200 * i / fs);
      if (i % 64 == 0) m.update(k, env);
      m.step(in, out);
      if (i >= int(fs * 1.46)) y.push_back(m.s[2].y);
    }
    const auto ref = load("vcm_bot_" + std::to_string(knob));
    std::vector<double> rr;
    for (size_t i = 0; i + 1 < ref.size(); ++i) rr.push_back(ref[i][3]);
    double e = 0, n = 0;
    for (int h = 1; h <= 10; ++h)
    {
      const double a = tone(y, 200 * h, fs), b = tone(rr, 200 * h, 50000);
      e += (a - b) * (a - b);
      n += b * b;
    }
    char nm[100];
    std::snprintf(nm, sizeof nm, "section paire, commande %d V : ecart des harmoniques 1..10", knob);
    check(nm, 100 * std::sqrt(e / n), 0, 12, "%");
  }
  {
    // aliasing of the folder, worst non harmonic component: everything at its
    // maximum (the signal crosses several folds per internal sample), and an ordinary setting
    for (bool full : {true, false})
    for (int os : {2, 4, 8})
    {
      const int bin = full ? 715 : 179;
      const double f = 48000.0 * os;
      VcmMid m;
      Rng g = nominal();
      m.setup(f, g);
      m.nz = 0;
      m.ota.en = 0;
      Env env;
      double k[1] = {full ? 10.0 : 3.0};
      m.update(k, env);
      Decimator d;
      d.setup(os, os == 8);
      const int N = 16384;
      const double f0 = 48000.0 / N * bin;
      std::vector<double> y;
      for (int i = 0; i < N + 4096; ++i)
      {
        double t[8];
        for (int o = 0; o < os; ++o)
        {
          double in[3] = {(full ? 4.0 : 2.3) * std::sin(kTwoPi * f0 * (i * os + o) / f), 0, 0}, out[1];
          m.step(in, out);
          t[o] = out[0];
        }
        const double v = d.process(t);
        if (i >= 4096) y.push_back(v);
      }
      double worst = 0, fund = 0;
      for (int b = 3; b < N / 2 - 1400; b += 1)
      {
        const int r = b % bin;
        if (r < 5 || r > bin - 5) { if (b % bin == 0) fund = std::max(fund, tone(y, 48000.0 / N * b, 48000)); continue; }
        if (b % 13 == 0 || (b * bin) % N == 0)
          worst = std::max(worst, tone(y, 48000.0 / N * b, 48000));
      }
      // folded images fall on multiples of f0 modulo fs
      for (int h = 8; h < 400; ++h)
      {
        double fa = std::fmod(h * double(bin), double(N));
        if (fa > N / 2) fa = N - fa;
        const int r = int(fa) % bin;
        if (fa > 20 && fa < N / 2 - 1400 && r > 5 && r < bin - 5) worst = std::max(worst, tone(y, 48000.0 / N * fa, 48000));
      }
      char nm[100];
      std::snprintf(nm, sizeof nm, full ? "replieur, pire cas (sinus 4 V a 2095 Hz, FOLD 10) : repliement spectral, x%d" : "replieur, reglage courant (NTO a 524 Hz, FOLD 3) : repliement spectral, x%d", os);
      check(nm, db(worst / fund), -200, full ? (os == 2 ? -35 : (os == 4 ? -50 : -65)) : (os == 2 ? -60 : -70), "dB");
    }
  }
}

static void filter()
{
  section("VCFQ (carte 112)");
  const double fs = 384000;
  for (auto [name, fcv, qcv, ex] : {std::tuple("vcfq_a", -0.072, -0.06, -0.31), std::tuple("vcfq_b", -0.108, -0.11, -0.2)})
  {
    const auto ref = load(name);
    auto f0 = [](const std::vector<double>& t, const std::vector<double>& b) {
      double first = -1, last = 0;
      int n = 0;
      for (size_t i = 1; i < b.size(); ++i)
        if (t[i] > 0.0012 && b[i - 1] < 0 && b[i] >= 0)
        {
          last = t[i - 1] + (t[i] - t[i - 1]) * (-b[i - 1]) / (b[i] - b[i - 1]);
          if (first < 0) first = last;
          else ++n;
        }
      return n > 0 ? n / (last - first) : 0.0;
    };
    Vcfq m;
    Rng g = nominal();
    m.setup(fs, g);
    Env env;
    double k[5] = {0, 10, 0, 0, 0};
    k[0] = 10.0 + fcv / (kVt * kLn2);
    k[3] = -qcv / 0.02153 / 1.2;
    m.update(k, env);
    m.qFloor = 0;
    m.excess = ex;
    m.nz = 0;
    std::vector<double> t1, b1, t2, b2;
    for (int i = 0; i < int(fs * 0.02); ++i)
    {
      const double t = i / fs;
      double in[6] = {t > 1e-4 && t < 1.5e-4 ? -1.0 : 0.0}, out[4];
      m.step(in, out);
      t1.push_back(t);
      b1.push_back(out[1]);
    }
    for (const auto& r : ref) { t2.push_back(r[0]); b2.push_back(r[1]); }
    check(std::string(name) + " : frequence modele / SPICE", f0(t1, b1) / f0(t2, b2), 0.97, 1.03, "");
  }
  // frequency and Q on the instrument: ping through the trigger input
  for (double dial : {3.0, 5.0, 7.0, 9.0})
    for (double f : {96000.0, 192000.0})
    {
      Vcfq m;
      Rng g = nominal();
      m.setup(f, g);
      m.nz = 0;
      Env env;
      double k[5] = {dial, 0, 0, 3.5, 0};
      m.update(k, env);
      const double want = 1.0 / (kTwoPi * 47e3 * 220e-12) * std::pow(2.0, dial - 10);
      double first = -1, last = 0, prev = 0, pk = 0;
      int n = 0;
      for (int i = 0; i < int(f * 0.4); ++i)
      {
        double in[6] = {0, 0, i > 10 && i < 10 + int(f * 1e-3) ? 5.0 : 0.0, 0, 0, 0}, out[4];
        m.step(in, out);
        pk = std::max(pk, std::abs(out[1]));
        if (i > f * 0.02 && prev < 0 && out[1] >= 0 && n < 400)
        {
          last = i - out[1] / (out[1] - prev);
          if (first < 0) first = last;
          else ++n;
        }
        prev = out[1];
      }
      char nm[100];
      std::snprintf(nm, sizeof nm, "accord du ping, cadran %g (%.0f Hz), %.0f kHz", dial, want, f / 1000);
      check(nm, 1200 * std::log2(n * f / (last - first) / want), -25, 25, "cents");
      std::snprintf(nm, sizeof nm, "amplitude du ping, cadran %g, %.0f kHz", dial, f / 1000);
      check(nm, pk, 3.2, dial < 6 ? 6.5 : 10.5, "V");      // above ~1.2 kHz the pulse outlasts the half period
    }
  // self oscillation only when patched BAND -> IN, and bounded
  {
    Vcfq m;
    Rng g = nominal();
    m.setup(192000, g);
    Env env;
    double k[5] = {6, 3, 0, 8, 0}, out[4] = {};
    m.update(k, env);
    double pk = 0, quiet = 0;
    for (int i = 0; i < 192000 * 2; ++i)
    {
      double in[6] = {out[1]};
      m.step(in, out);
      if (i > 192000) pk = std::max(pk, std::abs(out[1]));
    }
    m.reset();
    for (int i = 0; i < 192000 * 2; ++i)
    {
      double in[6] = {};
      m.step(in, out);
      if (i > 192000) quiet = std::max(quiet, std::abs(out[1]));
    }
    check("BAND vers IN : auto-oscillation partie du bruit", pk, 5, 10.6, "V");
    check("sans cable, Q a 8 : pas d'oscillation", quiet, 0, 0.05, "V");
  }
}

static void eq()
{
  section("Resonant Equalizer (carte 202, filtres hauts corriges)");
  const double fs = 192000;
  const std::vector<std::pair<std::string, std::vector<double>>> sets = {
      {"flat", std::vector<double>(10, 0.5)}, {"reso", {1, .5, .5, .5, 1, .5, .5, .5, .5, .5}}, {"comb", {.8, .2, .8, .2, .8, .2, .8, .2, .8, .2}}, {"high", {.5, .5, .5, .5, .5, .5, .5, 1, .9, 1}}};
  for (const auto& [name, a] : sets)
  {
    const auto ref = load("eq_" + name);
    double e = 0, mx = 0;
    int n = 0;
    ResEq m;
    Rng g = nominal();
    m.setup(fs, g);
    m.nz = 0;
    Env env;
    double k[11];
    for (int i = 0; i < 10; ++i) k[i] = (a[size_t(i)] - 0.5) * 20;
    k[10] = 10;
    m.update(k, env);
    // impulse response, then the transform at the reference frequencies
    std::vector<double> h(size_t(fs * 1.0));
    for (size_t i = 0; i < h.size(); ++i)
    {
      double in[1] = {i == 0 ? 1e-3 : 0.0}, out[3];
      m.step(in, out);
      h[i] = out[0] * 1e3;
    }
    for (size_t r = 0; r < ref.size(); r += 4)
    {
      const double f = ref[r][0];
      if (f < 24 || f > 14000) continue;
      const std::complex<double> w = std::polar(1.0, -kTwoPi * f / fs);
      std::complex<double> z = 0;
      for (size_t i = h.size(); i-- > 0;) z = z * w + h[i];
      const double d = db(std::abs(z)) - ref[r][1];
      e += d * d;
      mx = std::max(mx, std::abs(d));
      ++n;
    }
    check("reponse " + name + " (24 Hz - 14 kHz) : ecart efficace a SPICE", std::sqrt(e / n), 0, 0.8, "dB");
    check("reponse " + name + " : ecart maximal", mx, 0, 2.5, "dB");
  }
}

static void cells()
{
  section("Cellule de gain, oscillateur, anneau, SSG");
  {
    // the matched cell is linear: compare the gains, then the distortion of a mismatched one
    const auto ref = load("cell_dc");
    const double cv[5] = {0, -0.018, -0.06, -0.12, -0.18};
    double mx = 0;
    for (const auto& r : ref)
      if (std::abs(std::abs(r[0]) - 5) < 0.01)
        for (int c = 0; c < 5; ++c) mx = std::max(mx, std::abs(db(std::abs(r[size_t(c + 1)]) / (5 * std::exp(cv[c] / kVt)))));
    check("cellule log / antilog : ecart de loi exponentielle (SPICE)", mx, 0, 0.5, "dB");
  }
  {
    Nto m;
    Rng g = nominal();
    m.setup(192000, g);
    double e = 0;
    const auto ref = load("nto_tri");
    for (const auto& r : ref) e = std::max(e, std::abs(m.triOf(r[0]) - r[1]));
    check("NTO, minimum a diodes (triangle) : erreur maximale", e * 1e3, 0, 60, "mV");
  }
  for (double fs : {96000.0, 192000.0, 384000.0})
  {
    Nto m;
    Rng g = nominal();
    m.setup(fs, g);
    Env env;
    double k[7] = {}, worst = 0;
    m.update(k, env);
    for (int oct = -5; oct <= 6; ++oct)
    {
      double in[8] = {double(oct)}, out[4], prev = 0, first = -1, last = 0;
      int n = 0;
      for (int i = 0; i < int(fs * (oct < 0 ? 3 : 0.5)); ++i)
      {
        m.step(in, out);
        if (i > 1000 && prev < 2 && out[2] >= 2) { last = i - (out[2] - 2) / std::max(1e-9, out[2] - prev); if (first < 0) first = last; else ++n; }
        prev = out[2];
      }
      const double f = n * fs / (last - first);
      if (oct <= 5) worst = std::max(worst, std::abs(1200 * std::log2(f / (Nto::kBase * std::pow(2.0, oct)))));
    }
    char nm[90];
    std::snprintf(nm, sizeof nm, "NTO : suivi 1 V/oct de 4 Hz a 4,2 kHz, %.0f kHz, pire ecart", fs / 1000);
    check(nm, worst, 0, 12, "cents");
  }
  {
    const double fs = 192000;
    Nto m;
    Rng g = nominal();
    m.setup(fs, g);
    m.nzSine = 0;
    Env env;
    double k[7] = {}, out[4], in[8] = {};
    m.update(k, env);
    std::vector<double> y;
    for (int i = 0; i < int(fs); ++i)
    {
      m.step(in, out);
      if (i > fs / 2) y.push_back(out[0]);
    }
    const double a1 = tone(y, Nto::kBase, fs);
    double h = 0;
    for (int n = 2; n < 12; ++n) h += std::pow(tone(y, n * Nto::kBase, fs), 2);
    check("NTO, sinus : amplitude (mesure publiee : +-2 V)", a1, 1.9, 2.5, "V");
    check("NTO, sinus : distorsion harmonique (valeurs du schema, pas de mesure publiee)", 100 * std::sqrt(h) / a1, 0.2, 8, "%");
  }
  {
    // saw alias at 4186 Hz after decimation
    for (int os : {2, 4})
    {
      const double fs = 48000.0 * os;
      Nto m;
      Rng g = nominal();
      m.setup(fs, g);
      Env env;
      double k[7] = {}, out[4], in[8] = {std::log2(48000.0 / 16384 * 1429 / Nto::kBase)};
      m.update(k, env);
      Decimator d;
      d.setup(os, false);
      std::vector<double> y;
      for (int i = 0; i < 16384 + 4096; ++i)
      {
        double t[8];
        for (int o = 0; o < os; ++o) { m.thr = m.ref; m.step(in, out); t[o] = out[2]; }
        const double v = d.process(t);
        if (i >= 4096) y.push_back(v);
      }
      // the reset time shifts the pitch by a few cents: find the fundamental
      double best = 0, f0 = 0;
      for (double f = 4150; f < 4220; f += 0.5)
        if (const double a = tone(y, f, 48000); a > best) { best = a; f0 = f; }
      double worst = 0;
      for (double f = 100; f < 18000; f += 11.0)
      {
        const double r = std::fmod(f, f0);
        if (r > 60 && r < f0 - 60) worst = std::max(worst, tone(y, f, 48000));
      }
      char nm[90];
      std::snprintf(nm, sizeof nm, "NTO, dent de scie a 4,2 kHz : pire raie repliee, x%d", os);
      check(nm, db(worst / best), -200, os == 2 ? -50 : -60, "dB");
    }
  }
  {
    // ring modulator: carrier rejection and sidebands
    const double fs = 192000;
    Ring m;
    Rng g = nominal();
    m.setup(fs, g);
    Env env;
    double k[1] = {10}, out[1];
    m.update(k, env);
    std::vector<double> y;
    for (int i = 0; i < int(fs * 1.5); ++i)
    {
      double in[4] = {2 * std::sin(kTwoPi * 1000 * i / fs), 2 * std::sin(kTwoPi * 300 * i / fs), 0, 0};
      m.step(in, out);
      if (i >= int(fs * 0.5)) y.push_back(out[0]);
    }
    const double sb = tone(y, 1300, fs);
    check("anneau : bande laterale (X = Y = 2 V)", sb, 0.3, 1.2, "V");
    check("anneau : rejet de X, limite par la compression de la paire (2 V)", db(tone(y, 1000, fs) / sb), -200, -28, "dB");
    check("anneau : rejet de Y", db(tone(y, 300, fs) / sb), -200, -35, "dB");
  }
  {
    // SSG: CYCLE -> IN makes a triangle between -0.43 and 4.32 V
    Ssg m;
    Rng g = nominal();
    m.setup(192000, g);
    Env env;
    double k[4] = {7, 0, 10, 0}, out[6] = {}, lo = 99, hi = -99;
    m.update(k, env);
    for (int i = 0; i < 192000 * 2; ++i)
    {
      double in[6] = {out[1], 0, 0, 2.0, 0, 0};
      m.step(in, out);
      if (i > 192000) { lo = std::min(lo, out[0]); hi = std::max(hi, out[0]); }
    }
    check("SSG en cycle : sommet du triangle", hi, 4.1, 4.6, "V");
    check("SSG en cycle : creux du triangle", lo, -0.7, -0.2, "V");
    double in[6] = {0, 0, 0, 2.0, 0, 5};
    for (int i = 0; i < 2000; ++i) m.step(in, out);
    check("SSG, echantillonneur : tension saisie (2 V)", out[2], 1.97, 2.03, "V");
    in[3] = -3;
    for (int i = 0; i < 192000; ++i) m.step(in, out);
    check("SSG, maintien une seconde sans impulsion", out[2], 1.9, 2.1, "V");
  }
  {
    // VCA law: 12 dB per volt, closed at 0 V, unity at 5 V
    check("VCA : gain a 5 V", db(vcaGain(5, kVt)), -0.2, 0.2, "dB");
    check("VCA : pente entre 2 et 4 V", (db(vcaGain(4, kVt)) - db(vcaGain(2.2, kVt))) / 1.8, 11.5, 12.5, "dB/V");
    check("VCA : fuite a 0 V", db(vcaGain(0, kVt)), -200, -75, "dB");
  }
}

// ---------------------------------------------------------------- whole engine
static std::vector<double> render(Engine& e, double secs, double fs, const std::vector<std::pair<double, int>>& notes, double* peak = nullptr, bool* finite = nullptr)
{
  std::vector<double> y;
  float l[64], r[64];
  size_t k = 0;
  for (int i = 0; i < int(secs * fs); i += 64)
  {
    while (k < notes.size() && notes[k].first * fs <= i)
    {
      if (notes[k].second > 0) e.noteOn(notes[k].second, 0.8f);
      else e.noteOff(-notes[k].second);
      ++k;
    }
    e.process(nullptr, nullptr, l, r, 64);
    for (int s = 0; s < 64; ++s)
    {
      y.push_back(l[s]);
      if (peak) *peak = std::max(*peak, double(std::abs(l[s])));
      if (finite && !std::isfinite(l[s])) *finite = false;
    }
  }
  return y;
}

static void chaos()
{
  section("Boucles de retroaction, chaos, stabilite");
  // VCFQ <-> DSG as FM pair and a folder in the loop: from a fixed point to
  // broadband. Measured as the spectral flatness against the loop gain.
  auto flat = [](float g, int q, double* pk, bool* fin) {
    Engine e;
    e.quality = q;
    setKnob(e, "ntoA", "Fm", 10);
    setKnob(e, "ntoB", "Fm", 10);
    setKnob(e, "ntoB", "Freq", 0.63f);
    e.setPatch(patchOf({{"ntoA.SINE", "ntoB.FM", g}, {"ntoB.SINE", "ntoA.FM", g}, {"ntoA.SINE", "ntoA.VC F", 0}, {"ntoA.SINE", "out.BOTH", 1}}));
    e.prepare(48000, 0);
    render(e, 0.3, 48000, {});
    auto y = render(e, 1.4, 48000, {}, pk, fin);
    double ln = 0, li = 0;
    int n = 0;
    for (double f = 60; f < 9000; f *= 1.012) { const double a = std::pow(tone(y, f, 48000), 2) + 1e-18; ln += std::log(a); li += a; ++n; }
    return std::exp(ln / n) / (li / n);
  };
  double pk = 0;
  bool fin = true;
  const double f0 = flat(0.f, 1, &pk, &fin), f1 = flat(1.f, 1, &pk, &fin);
  check("FM croisee NTO A / B, boucle ouverte : planeite spectrale", f0, 0, 0.02, "");
  check("FM croisee NTO A / B, boucle fermee : planeite spectrale x", f1 / std::max(f0, 1e-9), 8, 1e12, "");
  // period doubling / chaos are deterministic: same unit, same render
  {
    auto once = [] {
      Engine e;
      setKnob(e, "ntoA", "Fm", 10);
      setKnob(e, "vcmM", "Fold", 7);
      e.setPatch(patchOf({{"ntoA.SINE", "vcmM.IN 1", 1}, {"vcmM.OUT", "ntoA.FM", 1}, {"vcmM.OUT", "out.BOTH", 1}}));
      e.prepare(48000, 7);
      return render(e, 0.5, 48000, {});
    };
    const auto a = once(), b = once();
    double d = 0;
    for (size_t i = 0; i < a.size(); ++i) d = std::max(d, std::abs(a[i] - b[i]));
    check("chaos deterministe : deux rendus de la meme unite, difference", d, 0, 0, "");
  }
  // sensitivity to a 1e-6 change of one cable: the same loop is periodic at low
  // gain and forgets its initial state at high gain
  for (float g : {0.02f, 0.1f, 0.5f, 1.0f})
  {
    auto run = [&](float eps) {
      Engine e;
      setKnob(e, "ntoA", "Fm", 9);
      setKnob(e, "ntoA", "Freq", 0.5f);
      setKnob(e, "ntoB", "Fm", 9);
      setKnob(e, "vcfA", "Freq", 6);
      setKnob(e, "vcfA", "Q", 5);
      e.setPatch(patchOf({{"ntoA.SINE", "vcmM.IN 1", 1}, {"vcmM.OUT", "vcfA.IN", 1}, {"vcfA.BAND", "ntoA.FM", g + eps}, {"vcfA.BAND", "out.BOTH", 1}}));
      e.prepare(48000, 0);
      return render(e, 1.0, 48000, {});
    };
    const auto a = run(0), b = run(1e-6f);
    double d = 0, n = 0;
    for (size_t i = a.size() * 3 / 4; i < a.size(); ++i) { d += (a[i] - b[i]) * (a[i] - b[i]); n += a[i] * a[i]; }
    char nm[110];
    std::snprintf(nm, sizeof nm, "NTO > replieur > VCFQ > FM, gain %.2f : divergence apres 1 s d'un ecart de 1e-6", double(g));
    check(nm, std::sqrt(d / n), g < 0.05f ? 0 : (g > 0.4f ? 0.05 : 0), g < 0.05f ? 0.01 : 3, "");
  }
  // torture: 400 random patches with random knobs, dense feedback, all qualities
  int bad = 0;
  double worst = 0;
  Rng r(42);
  for (int t = 0; t < 400; ++t)
  {
    Engine e;
    e.quality = t % 3;
    for (int i = 0; i < numKnobs(); ++i)
    {
      const auto& k = ports().knobs[size_t(i)];
      const double u = r.uniform();
      double v = k.lo + (k.hi - k.lo) * (u < 0.15 ? 0.0 : (u > 0.85 ? 1.0 : r.uniform()));
      if (k.choices) v = std::floor(v + 0.5);
      e.knob[size_t(i)] = float(v);
    }
    Patch p;
    const int n = 20 + int(r.uniform() * 70);
    for (int i = 0; i < n; ++i) p.add(int(r.uniform() * numOut()), int(r.uniform() * numIn()), float(2 * r.uniform() - 1));
    p.add(int(r.uniform() * numOut()), findJack(false, "out.BOTH"), 1.f);
    e.setPatch(p);
    const double fs = t % 2 ? 96000 : 44100;
    e.prepare(fs, uint64_t(t));
    bool ok = true;
    double pkk = 0;
    render(e, 0.25, fs, {{0.02, 40}, {0.1, 64}}, &pkk, &ok);
    worst = std::max(worst, pkk);
    if (!ok) ++bad;
    for (int o = 0; o < numOut(); ++o)
      if (const float v = e.jackLevel[size_t(o)].load(); !(std::abs(v) < 16.f)) { ++bad; std::printf("patch %d: %s = %g\n", t, jackId(true, o).c_str(), double(v)); }
  }
  check("400 patchs aleatoires (jusqu'a 90 cables) : valeurs non finies ou hors rails", bad, 0, 0, "");
  check("400 patchs aleatoires : crete de sortie", worst, 0, 1, "");
}

static void units()
{
  section("Unites : tolerances et derive");
  auto rise = [](uint64_t unit) {
    Engine e;
    e.setPatch(patchOf({{"dsg1.END", "dsg1.TRIG", 1}, {"dsg1.+/-", "out.BOTH", 1}}));
    setKnob(e, "dsg1", "Rise", 2.5f);
    setKnob(e, "dsg1", "Fall", 2.5f);
    e.prepare(48000, unit);
    const auto y = render(e, 1.0, 48000, {});
    int z = 0;
    for (size_t i = 24001; i < y.size(); ++i) z += y[i - 1] < 0 && y[i] >= 0;
    return 2.0 * z;
  };
  const double a = rise(1), b = rise(2), a2 = rise(1);
  check("DSG en cycle : l'unite 1 se reproduit", std::abs(a - a2), 0, 0, "Hz");
  check("DSG en cycle : unite 1 / unite 2", a / b, 0.6, 1.7, "");
  check("DSG en cycle : les deux unites different", std::abs(a / b - 1) * 100, 0.2, 70, "%");
}

static void phrases()
{
  section("Notes repetees");
  // an envelope of about 2 s struck every 100 ms: every strike at the level of the first
  for (const char* env : {"dsg1", "dtg1"})
  {
    Engine e;
    const std::string t = std::string(env) + ".TRIG", o = std::string(env) + ".OUT";
    e.setPatch(patchOf({{"key.TRIG", t.c_str(), 1}, {o.c_str(), "vca1.VC", 1}, {"ntoA.SINE", "vca1.IN", 1}, {"vca1.OUT", "out.BOTH", 1}}));
    setKnob(e, env, "Rise", 0.f);
    setKnob(e, env, "Fall", 8.8f);
    setKnob(e, "ntoA", "Freq", 3.f);
    e.prepare(48000, 0);
    std::vector<std::pair<double, int>> notes;
    for (int i = 0; i < 16; ++i) { notes.push_back({0.1 + 0.1 * i, 48}); notes.push_back({0.15 + 0.1 * i, -48}); }
    const auto y = render(e, 1.8, 48000, notes);
    double first = 0, worst = 0;
    for (int i = 0; i < 16; ++i)
    {
      double p = 0;
      for (int k = 0; k < 1440; ++k) p = std::max(p, std::abs(y[size_t((0.1 + 0.1 * i) * 48000) + size_t(k)]));
      if (i == 0) first = p;
      worst = std::min(worst, db(p / first));
    }
    check(std::string(env) + " de 2 s frappe toutes les 100 ms : frappe la plus faible contre la premiere", worst, -1.0, 0.01, "dB");
  }
  {
    // any other trigger is still ignored during the fall: the slope divides the oscillator
    Engine e;
    e.setPatch(patchOf({{"ntoA.SAW", "com1.+ IN", 1}, {"com1.OUT", "dsg1.TRIG", 1}, {"dsg1.+/-", "out.BOTH", 1}}));
    setKnob(e, "ntoA", "Freq", 2.f);
    setKnob(e, "dsg1", "Rise", 2.f);
    setKnob(e, "dsg1", "Fall", 4.5f);
    e.prepare(48000, 0);
    const auto y = render(e, 2.0, 48000, {});
    int n = 0;
    for (size_t i = 48001; i < y.size(); ++i) n += y[i - 1] < 0 && y[i] >= 0;
    const double ratio = 523.25 / std::max(1, n);
    check("diviseur : rapport entre l'oscillateur et la pente", ratio, 1.9, 40, "");
    check("diviseur : ecart a un rapport entier", std::abs(ratio - std::round(ratio)), 0, 0.12, "");
  }
}

static void slow()
{
  section("Derive thermique et entree externe");
  for (const char* what : {"dsg", "nto"})
  {
    Engine e;
    e.quality = 0;
    const bool d = std::string(what) == "dsg";
    if (d) e.setPatch(patchOf({{"dsg1.END", "dsg1.TRIG", 1}, {"dsg1.+/-", "out.BOTH", 1}}));
    else e.setPatch(patchOf({{"ntoA.SINE", "out.BOTH", 1}}));
    setKnob(e, "dsg1", "Rise", 3.0f);
    setKnob(e, "dsg1", "Fall", 3.0f);
    e.prepare(48000, 3);
    std::vector<double> f;
    render(e, 0.5, 48000, {});
    for (int w = 0; w < 60; ++w)       // one minute, a measure per second
    {
      const auto y = render(e, 1.0, 48000, {});
      double first = -1, last = 0;
      int n = 0;
      for (size_t i = 1; i < y.size(); ++i)
        if (y[i - 1] < 0 && y[i] >= 0)
        {
          last = double(i) - y[i] / (y[i] - y[i - 1]);
          if (first < 0) first = last;
          else ++n;
        }
      f.push_back(1200 * std::log2(n * 48000.0 / (last - first)));
    }
    const auto [a, b] = std::minmax_element(f.begin(), f.end());
    double jump = 0;
    for (size_t i = 1; i < f.size(); ++i) jump = std::max(jump, std::abs(f[i] - f[i - 1]));
    check(d ? "DSG en cycle : excursion de hauteur en une minute" : "NTO (four thermostate) : excursion de hauteur en une minute", *b - *a, d ? 0.3 : 0.0, d ? 60 : 4, "cents");
    check(d ? "DSG en cycle : plus grand ecart d'une seconde a l'autre" : "NTO : plus grand ecart d'une seconde a l'autre", jump, 0, d ? 15 : 3, "cents");
  }
  {
    Engine e;
    e.setPatch(patchOf({{"ext.IN L", "out.LEFT", 1}, {"ext.IN R", "out.RIGHT", 1}}));
    e.prepare(48000, 0);
    std::vector<float> in(48000), l(48000), r(48000);
    for (size_t i = 0; i < in.size(); ++i) in[i] = 0.2f * float(std::sin(kTwoPi * 1000 * double(i) / 48000));
    e.process(in.data(), in.data(), l.data(), r.data(), 48000);
    std::vector<double> y(l.begin() + 24000, l.end());
    check("entree externe vers la sortie, 1 kHz : gain", db(tone(y, 1000, 48000) / 0.2), -1.5, -0.8, "dB");
    check("entree externe : image a 47 kHz repliee", db(tone(y, 3000, 48000) / tone(y, 1000, 48000)), -300, -80, "dB");
  }
}

static void perModule()
{
  section("Cout de chaque circuit (ns par echantillon interne, entrees audio sur tous les jacks)");
  Bank b;
  b.setup(48000, 4, 5);
  const int N = 64, blocks = 3000;
  std::vector<std::vector<double>> in(kMaxIn, std::vector<double>(N)), out(kMaxOut, std::vector<double>(N));
  for (int m = 0; m < kModules; ++m)
  {
    Slot& s = b.slot[size_t(m)];
    if (!s.obj || (m > 0 && rack()[size_t(m)].type == rack()[size_t(m - 1)].type)) continue;
    const double* ip[kMaxIn];
    double* op[kMaxOut];
    for (int i = 0; i < kMaxIn; ++i) ip[i] = in[size_t(i)].data();
    for (int i = 0; i < kMaxOut; ++i) op[i] = out[size_t(i)].data();
    double k[kMaxKnobs] = {};
    const auto& t = typeDef(rack()[size_t(m)].type);
    for (size_t i = 0; i < t.knobs.size(); ++i) k[i] = t.knobs[i].def;
    Env e;
    e.patched = 0xff;
    double best = 1e9, ph = 0;
    for (int r = 0; r < 5; ++r)
    {
      double tt = 0;
      for (int bl = 0; bl < blocks / 5; ++bl)
      {
        for (int i = 0; i < N; ++i)
          for (int j = 0; j < kMaxIn; ++j) in[size_t(j)][size_t(i)] = 3.0 * std::sin(ph * (j + 1) * 0.7 + 0.01 * (j + 1) * (bl * N + i));
        const auto t0 = std::chrono::steady_clock::now();
        s.update(s.obj, k, e);
        s.block(s.obj, ip, op, N);
        tt += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      }
      best = std::min(best, tt / (blocks / 5 * N) * 1e9);
    }
    check(std::string(rack()[size_t(m)].title), best, 0, 200, "ns");
  }
}

static void cpu()
{
  section("Processeur (un coeur de cette machine)");
  auto build = [](Engine& e, int kind) {
    if (kind == 0)          // typical percussion voice
      e.setPatch(patchOf({{"key.PITCH", "ntoA.1V/OCT", 1}, {"key.TRIG", "dsg1.TRIG", 1}, {"key.TRIG", "dtg1.TRIG", 1}, {"ntoA.SINE", "vcmM.IN 1", 1}, {"dsg1.OUT", "vcmM.VC", .5f},
                          {"ntoB.SINE", "ntoA.FM", 1}, {"dtg1.OUT", "ntoA.VC FM", 1}, {"vcmM.OUT", "vcfA.IN", 1}, {"vcfA.LOW", "vca1.IN", 1}, {"dsg1.OUT", "vca1.VC", 1}, {"vca1.OUT", "out.BOTH", 1}}));
    else                    // every module
      e.setPatch(patchOf({{"key.TRIG", "dsg1.TRIG", 1}, {"dsg1.END", "dsg2.TRIG", 1}, {"key.TRIG", "dtg1.TRIG", 1}, {"dtg1.END", "dtg2.TRIG", 1}, {"ntoA.SINE", "ntoB.FM", 1}, {"ntoB.SINE", "ntoA.FM", 1},
                          {"ntoA.VAR", "vcmT.IN", 1}, {"vcmT.OUT", "vcmM.IN 1", 1}, {"vcmM.OUT", "vcmB.IN 1", 1}, {"vcmB.OUT", "vcfA.IN", 1}, {"rnd.WHITE", "vcfB.IN", 1}, {"vcfA.BAND", "ring.X", 1},
                          {"vcfB.BAND", "ring.Y", 1}, {"ring.OUT", "req.IN", 1}, {"req.OUT", "vca1.IN", 1}, {"dsg1.OUT", "vca1.VC", 1}, {"vca1.OUT", "uap.IN 1", 1}, {"req.COMB UP", "vca2.IN", 1},
                          {"dtg2.OUT", "vca2.VC", 1}, {"vca2.OUT", "mix1.1", 1}, {"mix1.OUT", "uap.IN 2", 1}, {"dsg2.OUT", "uap.VC 1", 1}, {"ssg.SMOOTH", "uap.PAN", 1}, {"rnd.STEPPED", "ssg.SM IN", 1},
                          {"ssg.COUPLER", "com1.+ IN", 1}, {"com1.OUT", "smt.IN", 1}, {"smt.OUT", "ntoA.SYNC", 1}, {"com2.OUT", "ntoB.SYNC", 1}, {"ntoA.SAW", "com2.+ IN", 1}, {"ssg.STEPPED", "prc1.A", 1},
                          {"prc1.OUT", "prc2.A", 1}, {"prc2.OUT", "prc3.A", 1}, {"prc3.OUT", "pkt.A", 1}, {"pkt.PEAK", "vcfA.VC F", .2f}, {"uap.OUT 1", "mix2.1", 1}, {"uap.OUT 2", "out.RIGHT", 1},
                          {"mix2.OUT", "out.LEFT", 1}, {"vcfA.LOW", "ntoA.VC F", .1f}}));
  };
  const char* qn[3] = {"Eco", "Studio", "High Fidelity"};
  const char* kn[2] = {"percussion (9 modules)", "tout le rack en boucle"};
  for (double fs : {48000.0, 96000.0})
    for (int kind = 0; kind < 2; ++kind)
      for (int q = 0; q < 3; ++q)
      {
        Engine e;
        e.quality = q;
        build(e, kind);
        e.prepare(fs, 3);
        render(e, 0.2, fs, {{0, 48}});
        const auto t0 = std::chrono::steady_clock::now();
        render(e, 2.0, fs, {{0, 48}, {0.5, 50}, {1.0, 52}, {1.5, 55}});
        const double c = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 2.0 * 100;
        char nm[130];
        std::snprintf(nm, sizeof nm, "%s, %s, %.0f kHz (x%d, %d modules)", kn[kind], qn[q], fs / 1000, e.oversampling(), e.activeModules());
        check(nm, c, 0, kind == 0 ? 25 : 60, "%");
      }
}

int main(int argc, char** argv)
{
  if (argc < 2) { std::printf("usage: serge_validate <spice/ref> [report.md]\n"); return 1; }
#if defined(__aarch64__)
  uint64_t fpcr;
  asm volatile("mrs %0, fpcr" : "=r"(fpcr));
  asm volatile("msr fpcr, %0" : : "r"(fpcr | (1ull << 24)));     // flush to zero, as in the plug-in
#endif
  refDir = argv[1];
  md << "# 4. Resultats de validation\n\nFichier genere par `serge_validate` (ne pas modifier a la main). Les references sont les simulations ngspice de `spice/run_refs.py`.\n";
  slope();
  vcm();
  filter();
  eq();
  cells();
  chaos();
  units();
  phrases();
  slow();
  perModule();
  cpu();
  md << "\n" << tests << " mesures, " << fails << " echec(s).\n";
  std::printf("\n%d checks, %d failures\n", tests, fails);
  if (argc > 2) std::ofstream(argv[2]) << md.str();
  return fails;
}
