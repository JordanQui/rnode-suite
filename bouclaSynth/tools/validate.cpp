// Boucla validation suite: C++ models against SPICE references (spice/ref),
// datasheets, and numerical criteria. Writes docs/05-resultats-validation.md.
//
//   ./build/boucla_validate [repo_root]
#include "dsp/Cwg259.h"
#include "dsp/Fg281.h"
#include "dsp/Sou266.h"
#include "dsp/Lpg292C.h"
#include "dsp/Oversampling.h"
#include "dsp/Osc258.h"
#include "dsp/Timbre259.h"
#include "dsp/Vactrol.h"
#include "dsp/Voice.h"

#include <chrono>
#include <complex>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace boucla;

static std::string root = ".";
static std::ostringstream md;
static int nFail = 0, nPass = 0;

static void check(const std::string& name, bool ok, const std::string& detail)
{
  (ok ? nPass : nFail)++;
  std::printf("[%s] %s  %s\n", ok ? "PASS" : "FAIL", name.c_str(), detail.c_str());
  md << "| " << (ok ? "OK" : "**ÉCHEC**") << " | " << name << " | " << detail << " |\n";
}

static std::vector<std::map<std::string, std::string>> readCsv(const std::string& path)
{
  std::vector<std::map<std::string, std::string>> rows;
  std::ifstream f(path);
  if (!f) return rows;
  std::string line;
  std::getline(f, line);
  std::vector<std::string> head;
  {
    std::stringstream ss(line);
    std::string c;
    while (std::getline(ss, c, ',')) head.push_back(c);
  }
  while (std::getline(f, line))
  {
    std::stringstream ss(line);
    std::string c;
    std::map<std::string, std::string> r;
    size_t i = 0;
    while (std::getline(ss, c, ',') && i < head.size()) r[head[i++]] = c;
    if (r.size() == head.size()) rows.push_back(r);
  }
  return rows;
}
static double num(const std::map<std::string, std::string>& r, const char* k) { return std::strtod(r.at(k).c_str(), nullptr); }

static std::string fmt(const char* f, double a, double b = 0, double c = 0, double d = 0)
{
  char buf[512];
  std::snprintf(buf, sizeof buf, f, a, b, c, d);
  return buf;
}

// ---------------------------------------------------------------------------
// Spectrum helpers (Hann window, real DFT via naive O(N log N) radix-2)
static void fft(std::vector<std::complex<double>>& a)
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
    const double ang = -2.0 * kPi / double(len);
    const std::complex<double> wl(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len)
    {
      std::complex<double> w(1.0);
      for (size_t j = 0; j < len / 2; ++j)
      {
        const auto u = a[i + j], v = a[i + j + len / 2] * w;
        a[i + j] = u + v;
        a[i + j + len / 2] = u - v;
        w *= wl;
      }
    }
  }
}
// Signal-to-alias ratio: power in bins near harmonics of f0 vs everything else
// below fmax (DC excluded). f0 chosen so harmonics fall between bins is fine:
// we take +-3 bins around each harmonic.
static double snrHarmonic(const std::vector<double>& x, double fs, double f0, double fmax = 20000.0)
{
  const size_t n = x.size();
  std::vector<std::complex<double>> a(n);
  for (size_t i = 0; i < n; ++i)
  {
    // 4-term Blackman-Harris (-92 dB side lobes): leakage of the harmonics
    // stays below the aliasing being measured
    const double u = 2.0 * kPi * double(i) / double(n);
    const double w = 0.35875 - 0.48829 * std::cos(u) + 0.14128 * std::cos(2 * u) - 0.01168 * std::cos(3 * u);
    a[i] = x[i] * w;
  }
  fft(a);
  const double binHz = fs / double(n);
  double sig = 0.0, noise = 0.0;
  std::vector<char> isH(n / 2, 0);
  for (int h = 1; h * f0 < fs / 2; ++h)
  {
    const int b = int(std::lround(h * f0 / binHz));
    for (int k = b - 6; k <= b + 6; ++k)
      if (k > 0 && size_t(k) < n / 2) isH[size_t(k)] = 1;
  }
  for (size_t k = 8; k < n / 2 && k * binHz < fmax; ++k)
  {
    const double p = std::norm(a[k]);
    (isH[k] ? sig : noise) += p;
  }
  return 10.0 * std::log10(sig / std::max(noise, 1e-300));
}

// test frequency moved onto an FFT bin (2^15 points at 96 kHz): harmonics
// fall exactly on bins, aliases generally do not
static double binCentered(double f) { const double b = 96000.0 / 32768.0; return std::round(f / b) * b; }

// ---------------------------------------------------------------------------
static void testVactrol()
{
  md << "\n## Vactrol VTL5C3/2 (modèle physique)\n\n| | Test | Détail |\n|---|---|---|\n";
  PhotocellParams P;
  Photocell c;
  c.setParams(P);
  // static curve against the datasheet fit (Parker & D'Angelo eq. 39)
  double worst = 0.0;
  std::string pts;
  for (double ma : {0.5, 1.0, 2.0, 5.0, 10.0, 20.0, 40.0})
  {
    c.setSteady(P.k * std::pow(ma, P.gamma));
    const double target = 3.464 / std::pow(ma * 1e-3, 1.4) + 1136.212;
    const double err = 20.0 * std::log10(c.resistance() / target);
    worst = std::max(worst, std::abs(err));
    pts += fmt("%.1fmA:%.0f/%.0f ", ma, c.resistance(), target);
  }
  check("courbe statique R(I_LED) vs fiche (fit Parker)", worst < 1.6, fmt("erreur max %.2f dB ; ", worst) + pts);

  // dynamics: turn-on time constant from dark, 10 and 40 mA
  auto turnOn = [&](double ma) {
    Vactrol v;
    v.setup(P, nullptr);
    v.setSteady(ma * 1e-3);
    const double Gf = 1.0 / v.r1();
    v.reset();
    const double dt = 1.0 / 96000.0;
    double t = 0.0;
    for (int i = 0; i < 96000; ++i)
    {
      v.step(ma * 1e-3, dt);
      t += dt;
      if (1.0 / v.r1() >= 0.63 * Gf) return t;
    }
    return 1.0;
  };
  const double t10 = turnOn(10.0), t40 = turnOn(40.0);
  check("attaque plus rapide à fort courant (63 % de G finale)", t40 < t10,
        fmt("10 mA : %.2f ms ; 40 mA : %.2f ms (fiche VTL5C3 : 2,5 ms typ. ; Parker : ~12 ms pour la /2)", t10 * 1e3,
            t40 * 1e3));
  // release: time to reach 100 kOhm after 10 mA, and memory effect
  auto release = [&](double ma, double holdSec) {
    Vactrol v;
    v.setup(P, nullptr);
    const double dt = 1.0 / 96000.0;
    for (int i = 0; i < int(holdSec / dt); ++i) v.step(ma * 1e-3, dt);
    double t = 0.0;
    for (int i = 0; i < 96000 * 4; ++i)
    {
      v.step(0.0, dt);
      t += dt;
      if (v.r1() >= 100e3) return t;
    }
    return 4.0;
  };
  const double r10 = release(10.0, 1.0), r10short = release(10.0, 0.005), r40 = release(40.0, 1.0);
  check("relâchement jusqu'à 100 kΩ", r10 < 0.2,
        fmt("après 1 s à 10 mA : %.1f ms (fiche VTL5C3 : 35 ms max ; mesures Najnudel /2 : ~50 ms)", r10 * 1e3));
  check("mémoire : relâchement plus lent après forte excitation", r40 > r10 && r10 > r10short,
        fmt("5 ms à 10 mA : %.1f ms ; 1 s à 10 mA : %.1f ms ; 1 s à 40 mA : %.1f ms", r10short * 1e3, r10 * 1e3, r40 * 1e3));

  // isolated hit vs train of hits (same pulse): resistance minimum and decay
  auto hits = [&](int n, double spacing, double& rmin, double& t100k) {
    Vactrol v;
    v.setup(P, nullptr);
    const double dt = 1.0 / 96000.0;
    rmin = 1e12;
    t100k = 0.0;
    const int total = int((n * spacing + 2.0) / dt);
    double lastHit = 0.0;
    for (int i = 0; i < total; ++i)
    {
      const double t = i * dt;
      const int k = int(t / spacing);
      const double ph = t - k * spacing;
      const bool on = k < n && ph < 0.003;
      if (on) lastHit = t;
      v.step(on ? 10e-3 : 0.0, dt);
      rmin = std::min(rmin, v.r1());
      if (!on && t > lastHit && t100k == 0.0 && k >= n - 1 && v.r1() >= 100e3) t100k = t - lastHit;
    }
  };
  double rm1, td1, rm8, td8;
  hits(1, 0.06, rm1, td1);
  hits(8, 0.06, rm8, td8);
  check("frappe isolée vs rafale (8 × 3 ms à 10 mA, 60 ms)", rm8 < rm1 && td8 > td1,
        fmt("R min : %.0f Ω vs %.0f Ω ; retour à 100 kΩ : %.1f ms vs %.1f ms", rm1, rm8, td1 * 1e3, td8 * 1e3));
}

// ---------------------------------------------------------------------------
static void testLpgControl()
{
  md << "\n## 292C : chemin de commande (CV → courant LED) vs SPICE\n\n| | Test | Détail |\n|---|---|---|\n";
  const auto rows = readCsv(root + "/spice/ref/lpg292c_control.csv");
  if (rows.empty())
  {
    check("références SPICE présentes", false, "spice/ref/lpg292c_control.csv absent (python3 spice/run_refs.py)");
    return;
  }
  for (double off : {0.0, 0.5, 1.0})
  {
    Lpg292CControl ctl;
    double worstAbs = 0.0, worstRel = 0.0;
    long iters = 0, calls = 0;
    for (const auto& r : rows)
    {
      if (std::abs(num(r, "offset") - off) > 1e-9) continue;
      const double i = ctl.step(num(r, "vcv"), off, 0.0);
      const double ref = num(r, "iled");
      worstAbs = std::max(worstAbs, std::abs(i - ref));
      if (ref > 1e-5) worstRel = std::max(worstRel, std::abs(i - ref) / ref);
    }
    iters = ctl.newtonIters;
    calls = ctl.newtonCalls;
    check(fmt("I_LED(Vcv), offset %.1f", off), worstAbs < 2e-6 && ctl.newtonFailures == 0,
          fmt("écart max %.3g µA (rel. %.2g %%), Newton %.1f it./appel, %.0f échecs", worstAbs * 1e6, worstRel * 100,
              double(iters) / double(calls), double(ctl.newtonFailures)));
  }
  // saturation current
  Lpg292CControl ctl;
  const double imax = ctl.step(15.0, 1.0, 0.0);
  md << "\nCourant LED maximal (op-amp 9 en butée, charge TL082) : " << fmt("%.2f mA", imax * 1e3)
     << ". Parker & D'Angelo bornent à 40 mA (ampli op idéal).\n";
}

// ---------------------------------------------------------------------------
static void testLpgAudio()
{
  md << "\n## 292C : chemin audio (réponse en fréquence) vs SPICE AC\n\n";
  md << "Résistances des cellules figées, entrée sinus, mesure du gain et de la phase en régime établi. "
        "Erreur max sur 20 Hz – 20 kHz, par facteur de suréchantillonnage (base 96 kHz).\n\n";
  md << "| | Test | Détail |\n|---|---|---|\n";
  const auto rows = readCsv(root + "/spice/ref/lpg292c_ac.csv");
  if (rows.empty())
  {
    check("références SPICE présentes", false, "spice/ref/lpg292c_ac.csv absent");
    return;
  }
  const char* modes[3] = {"gate", "both", "lopass"};
  for (int os : {1, 2, 4})
  {
    const double fs = 96000.0 * os;
    double worstDb = 0.0, worstPh = 0.0;
    std::string worstAt;
    for (int m = 0; m < 3; ++m)
      for (double rf : {2e3, 10e3, 100e3, 1e6})
      {
        for (double f : {20.0, 100.0, 1000.0, 5000.0, 10000.0, 20000.0})
        {
          // reference: nearest SPICE point (40 pts/decade) interpolated in log f
          double bestLo = 0, bestHi = 1e12, mLo = 0, mHi = 0, pLo = 0, pHi = 0;
          for (const auto& r : rows)
          {
            if (r.at("mode") != modes[m] || std::abs(num(r, "rf") / rf - 1.0) > 1e-6) continue;
            const double fr = num(r, "freq");
            if (fr <= f && fr > bestLo)
            {
              bestLo = fr;
              mLo = num(r, "mag");
              pLo = num(r, "phase");
            }
            if (fr >= f && fr < bestHi)
            {
              bestHi = fr;
              mHi = num(r, "mag");
              pHi = num(r, "phase");
            }
          }
          const double u = bestHi > bestLo ? std::log(f / bestLo) / std::log(bestHi / bestLo) : 0.0;
          const double refDb = 20.0 * std::log10(mLo) * (1 - u) + 20.0 * std::log10(mHi) * u;
          const double refPh = pLo * (1 - u) + pHi * u;
          // C++ measurement
          Lpg292CAudio a;
          a.mode = LpgMode(m == 0 ? 0 : m == 1 ? 1 : 2);
          a.reset();
          const double dt = 1.0 / fs;
          const int settle = int(fs * std::max(0.5, 8.0 / f)), meas = int(fs * std::max(0.2, 20.0 / f));
          double si = 0, co = 0;
          for (int i = 0; i < settle + meas; ++i)
          {
            const double x = 0.01 * std::sin(2.0 * kPi * f * i * dt);
            const double y = a.step(x, rf, rf, dt);
            if (i >= settle)
            {
              const double ph = 2.0 * kPi * f * (i - 0.0) * dt;
              si += y * std::sin(ph);
              co += y * std::cos(ph);

            }
          }
          const double amp = 2.0 * std::sqrt(si * si + co * co) / meas;
          const double db = 20.0 * std::log10(amp / 0.01);
          const double ph = std::atan2(co, si);
          double dph = ph - refPh;
          while (dph > kPi) dph -= 2 * kPi;
          while (dph < -kPi) dph += 2 * kPi;
          if (refDb > -80.0 && std::abs(db - refDb) > worstDb)
          {
            worstDb = std::abs(db - refDb);
            worstAt = fmt("%s Rf=%.0fk f=%.0f Hz", 0, rf / 1e3, f);
            worstAt = std::string(modes[m]) + fmt(" Rf=%.0fk f=%.0f Hz", rf / 1e3, f);
          }
          if (refDb > -60.0) worstPh = std::max(worstPh, std::abs(dph));
        }
      }
    check(fmt("réponse fréquentielle x%.0f (seuil %.2f dB)", os, os == 1 ? 3.5 : os == 2 ? 1.0 : 0.25), worstDb < (os == 1 ? 3.5 : os == 2 ? 1.0 : 0.25),
          fmt("|Δgain| max %.3f dB, |Δphase| max %.2f°", worstDb, worstPh * 180.0 / kPi) + " (pire : " + worstAt + ")");
  }
}

// ---------------------------------------------------------------------------
static void testTimbreStatic()
{
  md << "\n## 259 Timbre : fonction de transfert statique vs SPICE DC\n\n| | Test | Détail |\n|---|---|---|\n";
  const auto rows = readCsv(root + "/spice/ref/timbre259_dc.csv");
  if (rows.empty())
  {
    check("références SPICE présentes", false, "spice/ref/timbre259_dc.csv absent");
    return;
  }
  // cell node voltages (memoryless, exact algebra)
  Timbre259 t;
  t.setup(nullptr);
  double worstCell = 0.0;
  for (const auto& r : rows)
  {
    if (r.at("coupled") != "1") continue;
    double v[5];
    t.cellVoltages(num(r, "vin"), v);
    const char* k[5] = {"v1", "v2", "v3", "v4", "v5"};
    for (int i = 0; i < 5; ++i) worstCell = std::max(worstCell, std::abs(v[i] - num(r, k[i])));
  }
  check("tensions des 5 cellules de repli", worstCell < 5e-3, fmt("écart max %.3g mV sur Vin ∈ [-10, 10] V", worstCell * 1e3));

  // full output: DC points held until settled (C84 ~0.12 ms), V7 coupled (10 uF shorted)
  t.C10 = 1e3; // farads: short for the test
  t.setup(nullptr);
  t.C10 = 1e3;
  double worstOut = 0.0, worstAt = 0;
  const double dt = 1.0 / 192000.0;
  int idx = 0;
  for (const auto& r : rows)
  {
    if (r.at("coupled") != "1") continue;
    if ((idx++ % 10) != 0) continue;
    const double vin = num(r, "vin");
    t.adaa = false;
    double y = 0;
    for (int i = 0; i < 400; ++i) y = t.step(vin, 0.0, dt);
    const double e = std::abs(y - num(r, "vout"));
    if (e > worstOut)
    {
      worstOut = e;
      worstAt = vin;
    }
  }
  check("sortie complète (limiteur inclus)", worstOut < 0.01 && t.newtonFailures == 0,
        fmt("écart max %.3g mV (à Vin = %.2f V)", worstOut * 1e3, worstAt));
}

static double interp(const std::vector<double>& tt, const std::vector<double>& yy, double t)
{
  auto it = std::lower_bound(tt.begin(), tt.end(), t);
  if (it == tt.begin()) return yy.front();
  if (it == tt.end()) return yy.back();
  const size_t i = size_t(it - tt.begin());
  const double u = (t - tt[i - 1]) / (tt[i] - tt[i - 1]);
  return yy[i - 1] * (1 - u) + yy[i] * u;
}

static void testTimbreTransient()
{
  md << "\n## 259 Timbre : régime transitoire vs SPICE (amplis op dynamiques)\n\n";
  md << "Sinus d'entrée, 10 périodes d'établissement puis 2 périodes comparées. Erreur RMS relative à la valeur RMS "
        "de la sortie SPICE. Le modèle statique (Studio/Ultra) ignore la bande passante des CA3160 : son écart mesure "
        "cette approximation.\n\n| | Test | Détail |\n|---|---|---|\n";
  const auto rows = readCsv(root + "/spice/ref/timbre259_tran.csv");
  if (rows.empty())
  {
    check("références SPICE présentes", false, "spice/ref/timbre259_tran.csv absent");
    return;
  }
  struct Case
  {
    double f0, amp;
  };
  for (Case c : {Case{100, 5}, Case{1000, 5}, Case{1000, 9}})
  {
    std::vector<double> tt, yy;
    for (const auto& r : rows)
      if (num(r, "f0") == c.f0 && num(r, "amp") == c.amp)
      {
        tt.push_back(num(r, "t"));
        yy.push_back(num(r, "vout"));
      }
    if (tt.empty()) continue;
    double refRms = 0;
    for (double y : yy) refRms += y * y;
    refRms = std::sqrt(refRms / yy.size());
    for (int variant = 0; variant < 3; ++variant)
    {
      const bool dyn = variant == 2;
      const int os = variant == 0 ? 4 : 16;
      const double fs = 96000.0 * os, dt = 1.0 / fs;
      Timbre259 t;
      t.dynamicCells = dyn;
      t.setup(nullptr);
      t.C10 = 1e3; // shorted, as in the reference (see spice/run_refs.py)
      t.adaa = !dyn;
      const double T = 1.0 / c.f0;
      const int n = int(12 * T * fs);
      double err = 0;
      int cnt = 0;
      // ADAA delays the memoryless part by half a sample
      const double shift = (!dyn ? 0.5 * dt : 0.0);
      for (int i = 0; i < n; ++i)
      {
        const double tm = i * dt;
        const double y = t.step(c.amp * std::sin(2 * kPi * c.f0 * tm), 0.0, dt);
        const double tr = tm - 10 * T - shift;
        if (tr >= 0 && tr <= 2 * T)
        {
          const double e = y - interp(tt, yy, tr);
          err += e * e;
          ++cnt;
        }
      }
      err = std::sqrt(err / cnt) / refRms;
      const char* name = variant == 0 ? "statique+ADAA x4" : variant == 1 ? "statique+ADAA x16" : "dynamique x16";
      const double tol = dyn ? 0.03 : 0.10;
      check(fmt("f0 = %.0f Hz, A = %.0f V, ", c.f0, c.amp) + name + fmt(" (seuil %.0f %%)", tol * 100),
            err < tol && t.newtonFailures == 0,
            fmt("erreur RMS %.3f %% de la sortie SPICE (%.1f mV RMS sur ", err * 100, err * refRms * 1e3) +
                fmt("%.0f mV RMS)", refRms * 1e3));
    }
  }
}

// ---------------------------------------------------------------------------
static void testAliasing()
{
  md << "\n## Aliasing du repliement (259 Timbre)\n\n";
  md << "Sinus pur dans le folder (A = 5 V), sortie ramenée à 96 kHz par la cascade de demi-bandes. Rapport signal / "
        "aliasing (puissance des harmoniques vs reste du spectre sous 20 kHz).\n\n";
  md << "| f0 | trivial x1 | ADAA x1 | ADAA x2 | ADAA x4 | ADAA x8 | dynamique x16 | dynamique x32 |\n|---|---|---|---|---|---|---|---|\n";
  for (double fr : {523.25, 1244.5, 2489.0, 4978.0})
  {
    const double f0 = binCentered(fr);
    md << "| " << fmt("%.0f Hz", f0);
    for (int v = 0; v < 7; ++v)
    {
      const int os = v <= 1 ? 1 : v == 2 ? 2 : v == 3 ? 4 : v == 4 ? 8 : v == 5 ? 16 : 32;
      const bool dyn = v >= 5, adaa = v >= 1 && !dyn;
      Timbre259 t;
      t.dynamicCells = dyn;
      t.setup(nullptr);
      t.C10 = 1e3; // no 0.25 s DC settling in the measurement window
      t.adaa = adaa;
      Decimator dec;
      dec.setup(os, true);
      const double fs = 96000.0 * os, dt = 1.0 / fs;
      const int N = 1 << 15, skip = 8192;
      std::vector<double> out;
      std::vector<double> blk(static_cast<size_t>(os), 0.0);
      for (int i = 0; i < (N + skip); ++i)
      {
        for (int k = 0; k < os; ++k)
        {
          const double tm = (double(i) * os + k) * dt;
          blk[size_t(k)] = t.step(5.0 * std::sin(2 * kPi * f0 * tm), 0.0, dt);
        }
        const double y = dec.process(blk.data());
        if (i >= skip) out.push_back(y);
      }
      md << " | " << fmt("%.1f dB", snrHarmonic(out, 96000.0, f0));
    }
    md << " |\n";
  }
}

// ---------------------------------------------------------------------------
static void testOscillator()
{
  md << "\n## 259 : cœur d'oscillateur\n\n| | Test | Détail |\n|---|---|---|\n";
  std::string s;
  bool ok = true;
  for (double f : {27.5, 440.0, 2000.0, 9800.0})
  {
    TriangleCore c;
    c.P.td = 200e-9;
    c.reset(0.0);
    const double fs = 96000.0 * 4, dt = 1.0 / fs;
    double tri, sq;
    // count rising zero crossings of the square over 2 s
    int crossings = 0;
    double last = 0, tFirst = -1, tLast = 0;
    const int n = int(fs * 2.0);
    for (int i = 0; i < n; ++i)
    {
      c.step(f, dt, 0.0, tri, sq);
      if (last < 0 && sq >= 0)
      {
        const double tc = (i - 1 + (-last) / (sq - last)) * dt;
        if (tFirst < 0) tFirst = tc;
        tLast = tc;
        ++crossings;
      }
      last = sq;
    }
    const double fm = (crossings - 1) / (tLast - tFirst);
    const double expect = 1.0 / (1.0 / f + 4.0 * c.P.td);
    const double cents = 1200.0 * std::log2(fm / f);
    s += fmt("%.1f Hz → %.3f Hz (%+.2f cents ; théorie td : %.3f) ; ", f, fm, cents, expect);
    ok = ok && std::abs(fm / expect - 1.0) < 2e-4;
  }
  check("fréquence vs demande (retard comparateur 200 ns)", ok, s);

  // aliasing of the naive vs band-limited outputs
  md << "\nRapport signal / aliasing sous 20 kHz (méthode du paragraphe précédent).\n\n"
        "| f0 | triangle polyBLAMP x1 | carré polyBLEP x1 | carré polyBLEP x4 |\n|---|---|---|---|\n";
  for (double fr : {1244.5, 4978.0})
  {
    const double f0 = binCentered(fr);
    md << "| " << fmt("%.0f Hz", f0);
    for (int v = 0; v < 3; ++v)
    {
      const int os = v == 2 ? 4 : 1;
      TriangleCore c;
      c.P.td = 0.0;
      c.reset(0.0);
      Decimator dec;
      dec.setup(os, true);
      const double fs = 96000.0 * os, dt = 1.0 / fs;
      std::vector<double> out, blk(static_cast<size_t>(os), 0.0);
      const int N = 1 << 15;
      for (int i = 0; i < N + 4096; ++i)
      {
        for (int k = 0; k < os; ++k)
        {
          double tri, sq;
          c.step(f0, dt, 0.0, tri, sq);
          blk[size_t(k)] = v == 0 ? tri : sq;
        }
        const double y = dec.process(blk.data());
        if (i >= 4096) out.push_back(y);
      }
      md << " | " << fmt("%.1f dB", snrHarmonic(out, 96000.0, f0));
    }
    md << " |\n";
  }
}

// ---------------------------------------------------------------------------
static void testLpgStrikes()
{
  md << "\n## 292C complet : frappes isolées vs rapprochées\n\n";
  md << "Impulsion de 1 ms à 10 V sur l'entrée CV, offset 0, mode Both, sinus 220 Hz à 5 V crête en entrée. "
        "Enveloppe RMS sur fenêtres de 10 ms ; temps mesurés depuis la dernière frappe jusqu'à -20 / -40 dB "
        "de la crête de l'enveloppe.\n\n| | Test | Détail |\n|---|---|---|\n";
  struct Res
  {
    double peak = 0, t20 = -1, t40 = -1;
  };
  auto run = [&](int n, double spacing) {
    Res r;
    Lpg292C lpg;
    lpg.setup(PhotocellParams{}, nullptr);
    lpg.setMode(LpgMode::Both);
    lpg.setOffset(0.0);
    const double fs = 192000.0, dt = 1.0 / fs;
    const double lastHit = (n - 1) * spacing;
    const int total = int((lastHit + 4.0) * fs), win = int(0.01 * fs);
    double acc = 0;
    int cnt = 0;
    for (int i = 0; i < total; ++i)
    {
      const double t = i * dt;
      const int k = int(t / spacing);
      const double cv = (k < n && t - k * spacing < 0.001) ? 10.0 : 0.0;
      lpg.controlStep(cv, dt);
      const double y = lpg.audioStep(5.0 * std::sin(2 * kPi * 220 * t), dt);
      acc += y * y;
      if (++cnt == win)
      {
        const double rms = std::sqrt(acc / win), tc = t - 0.005;
        acc = 0;
        cnt = 0;
        if (tc >= lastHit)
        {
          r.peak = std::max(r.peak, rms);
          if (tc > lastHit + 0.01)
          {
            if (r.t20 < 0 && rms < 0.1 * r.peak) r.t20 = tc - lastHit;
            if (r.t40 < 0 && rms < 0.01 * r.peak) r.t40 = tc - lastHit;
          }
        }
      }
    }
    return r;
  };
  const Res a = run(1, 0.08), b = run(8, 0.08);
  auto ms = [](double t) { return t < 0 ? std::string("> 4 s") : fmt("%.0f ms", t * 1e3); };
  check("rafale de 8 frappes (80 ms) vs frappe isolée : décroissance plus longue (mémoire du vactrol)",
        a.t20 > 0 && b.t20 > a.t20,
        fmt("RMS crête %.2f V vs %.2f V ; ", a.peak, b.peak) + "-20 dB : " + ms(a.t20) + " vs " + ms(b.t20) +
            " ; -40 dB : " + ms(a.t40) + " vs " + ms(b.t40));
}

// ---------------------------------------------------------------------------
static void testFg281()
{
  md << "\n## 281 : générateur de fonctions\n\n| | Test | Détail |\n|---|---|---|\n";
  // 1) analogue core against SPICE (fixed OTA current, L = 10 V then 0 V)
  {
    const auto rows = readCsv(root + "/spice/ref/fg281_core.csv");
    if (rows.empty())
      check("références SPICE présentes", false, "spice/ref/fg281_core.csv absent");
    for (const char* cs : {"slow", "fast"})
    {
      const bool slow = std::string(cs) == "slow";
      const double I = slow ? 100e-6 : 1e-3, tsw = slow ? 0.03 : 0.003;
      std::vector<double> tt, yy;
      for (const auto& r : rows)
        if (r.at("case") == cs)
        {
          tt.push_back(num(r, "t"));
          yy.push_back(num(r, "vint"));
        }
      if (tt.empty()) continue;
      Fg281 fg;
      fg.setup(nullptr);
      const double fs = 96000.0, dt = 1.0 / fs;
      double err = 0, mx = 0;
      int n = 0;
      for (int i = 1; i * dt < tt.back(); ++i)
      {
        const double t = i * dt;
        fg.integrate(I, t <= tsw ? 10.0 : 0.0, dt);
        const double e = fg.output() - interp(tt, yy, t);
        err += e * e;
        mx = std::max(mx, std::abs(e));
        ++n;
      }
      err = std::sqrt(err / n);
      check(std::string("cœur intégrateur CA3080 + IC1a vs SPICE, ") + (slow ? "100 µA, 96 kHz" : "1 mA, 96 kHz"),
            err < 0.02 && mx < 0.25, fmt("erreur RMS %.1f mV, max %.0f mV (sommet SPICE 10,2128 V)", err * 1e3, mx * 1e3));
    }
  }
  // 2) time law
  {
    Fg281 fg;
    fg.setup(nullptr);
    auto rampTime = [&](double pot, double cv) {
      Fg281 f;
      f.setup(nullptr);
      Fg281Params p;
      p.mode = FgMode::Sustain;
      p.attack = pot;
      p.attackCv = cv;
      const double dt = 1.0 / 48000.0;
      for (int i = 0; i < 48000 * 30; ++i)
      {
        f.step(p, 10.0, dt);
        if (f.output() >= 9.0) return i * dt / 0.9; // 0 -> 10 V equivalent
      }
      return 30.0;
    };
    const double tMax = rampTime(1.0, 0.0), tMid = rampTime(0.5, 0.0), tMin = rampTime(0.0, 0.0), tCv = rampTime(0.5, 1.0);
    check("loi de temps : réglage 10 s en butée (étalonnage du trimmer)", std::abs(tMax / 10.0 - 1.0) < 0.02,
          fmt("bouton max : %.2f s ; mi-course : %.1f ms ; min : %.2f ms ; mi-course + 1 V CV : ×%.2f", tMax, tMid * 1e3, tMin * 1e3,
              tCv / tMid));
  }
  // 3) transient, end pulse
  {
    Fg281 fg;
    fg.setup(nullptr);
    Fg281Params p;
    p.mode = FgMode::Transient;
    p.attack = 0.25;
    p.decay = 0.3;
    const double fs = 192000.0, dt = 1.0 / fs;
    double peak = 0, pmax = 0;
    int above = 0;
    std::vector<double> pl;
    for (int i = 0; i < int(fs * 2.0); ++i)
    {
      const double t = i * dt;
      const double vin = t < 0.001 ? 10.0 : 0.0; // 10/0 V trigger
      fg.step(p, vin, dt);
      peak = std::max(peak, fg.output());
      pl.push_back(fg.pulseOut());
      pmax = std::max(pmax, fg.pulseOut());
    }
    for (double v : pl)
      if (v > 0.5 * pmax) ++above;
    const double w = above / fs;
    check("transient : attaque, décroissance, impulsion de fin", peak > 10.0 && peak < 10.3 && pmax > 14.0 && w > 100e-6 && w < 200e-6,
          fmt("sommet %.3f V ; impulsion %.1f V, %.0f µs à mi-hauteur (mesure sur module réel : +15 V, ~150 µs)", peak, pmax, w * 1e6));
  }
  // 4) sustain holds at 48*10/47
  {
    Fg281 fg;
    fg.setup(nullptr);
    Fg281Params p;
    p.mode = FgMode::Sustain;
    p.attack = 0.1;
    p.decay = 0.1;
    const double dt = 1.0 / 48000.0;
    double held = 0;
    for (int i = 0; i < 48000; ++i)
    {
      fg.step(p, i < 24000 ? 7.5 : 0.0, dt);
      if (i == 23999) held = fg.output();
    }
    check("sustain : maintien au sommet tant que le gate est haut, puis décroissance", std::abs(held - 480.0 / 47.0) < 0.01 && fg.output() < 0.1,
          fmt("maintien %.4f V (théorie 10,2128 V), fin %.3f V", held, fg.output()));
  }
  // 5) the documented input flaw: TRANSIENT with a 15/7.5 V trigger/gate stays sustained
  {
    auto top = [&](double trig, double gate) {
      Fg281 fg;
      fg.setup(nullptr);
      Fg281Params p;
      p.mode = FgMode::Transient;
      p.attack = 0.1;
      p.decay = 0.1;
      const double dt = 1.0 / 48000.0;
      for (int i = 0; i < 24000; ++i) fg.step(p, i < 48 ? trig : gate, dt);
      return fg.output(); // still at the top after 0.5 s of gate?
    };
    const double a = top(15.0, 7.5), b = top(10.0, 5.0);
    check("transient : impulsions 15/7,5 V maintenues (défaut connu, seuil 7,27 V), 10/5 V correctes", a > 10.0 && b < 1.0,
          fmt("après 0,5 s de gate : %.2f V (15/7,5) ; %.2f V (10/5)", a, b));
  }
  // 6) cycle
  {
    auto freq = [&](double pot) {
      Fg281 fg;
      fg.setup(nullptr);
      Fg281Params p;
      p.mode = FgMode::Cycle;
      p.attack = pot;
      p.decay = pot;
      const double fs = 192000.0, dt = 1.0 / fs;
      int edges = 0;
      double first = -1, last = 0;
      bool prev = false;
      for (int i = 0; i < int(fs * 3.0); ++i)
      {
        fg.step(p, 0.0, dt);
        const bool a = fg.attacking();
        if (a && !prev)
        {
          if (first < 0) first = i * dt;
          last = i * dt;
          ++edges;
        }
        prev = a;
      }
      return edges > 2 ? (edges - 1) / (last - first) : 0.0;
    };
    const double f0 = freq(0.0), f1 = freq(0.2);
    check("cycle : auto-oscillation", f0 > 1.0 && f1 > 0.1,
          fmt("boutons au minimum : %.0f Hz (un module V2 mesuré : ~160 Hz) ; à 20 %% : %.2f Hz", f0, f1));
  }
}

// ---------------------------------------------------------------------------
static std::vector<double> csvCol(const std::vector<std::map<std::string, std::string>>& rows, const char* k)
{
  std::vector<double> v;
  v.reserve(rows.size());
  for (const auto& r : rows) v.push_back(num(r, k));
  return v;
}

static void testSou266()
{
  md << "\n## 266 : source d'incertitude\n\n| | Test | Détail |\n|---|---|---|\n";
  // 1) noise network: response to one step of the MM5837 output, against SPICE
  {
    const auto rows = readCsv(root + "/spice/ref/sou_noise_step.csv");
    if (rows.empty()) check("références SPICE du 266 présentes", false, "spice/ref/sou_noise_step.csv absent");
    else
    {
      const auto tt = csvCol(rows, "t"), w = csvCol(rows, "white"), b = csvCol(rows, "brown"), p = csvCol(rows, "pink");
      Noise266 n;
      n.setup(nullptr);
      n.setInput(0);
      double x[Noise266::N] = {4.0, 0, 0, 0, 0, 0, 0, 0, 0};
      n.setState(x);
      n.setInput(1); // 13.5 V from the first clock edge
      double err[3] = {0, 0, 0}, ref[3] = {0, 0, 0};
      const double t0 = 10e-6; // SPICE step time
      for (int k = 1; k * n.clockPeriod() < 0.019; ++k)
      {
        n.clockStep();
        const double t = t0 + k * n.clockPeriod();
        const double m[3] = {n.state(3), n.state(5), n.state(8)};
        const double r[3] = {interp(tt, w, t), interp(tt, b, t), interp(tt, p, t)};
        for (int c = 0; c < 3; ++c)
        {
          err[c] = std::max(err[c], std::abs(m[c] - r[c]));
          ref[c] = std::max(ref[c], std::abs(r[c]));
        }
      }
      const double rel = std::max({err[0] / ref[0], err[1] / ref[1], err[2] / ref[2]});
      check("bruit : réseau spectral (IC1A–C) vs SPICE, réponse à un front de la MM5837", rel < 1e-3,
            fmt("écart max / crête : blanc %.1e, -3 dB/oct %.1e, plat %.1e (discrétisation exacte à l'horloge)", err[0] / ref[0],
                err[1] / ref[1], err[2] / ref[2]));
    }
  }
  // 2) LFSR period and octave-band slopes of the three outputs
  {
    Noise266 n;
    n.setup(nullptr);
    // period of the MM5837 sequence (17-bit, taps 14 / 17)
    uint32_t sr = 0x1ffff, s0 = sr;
    long period = 0;
    do
    {
      const uint32_t t14 = (sr >> 13) & 1u, t17 = (sr >> 16) & 1u;
      sr = ((sr << 1) | (t14 ^ t17)) & 0x1ffffu;
      ++period;
    } while (sr != s0 && period < 300000);
    const double fs = 96000.0;
    const int L = 8192;
    std::vector<double> acc[3];
    for (auto& a : acc) a.assign(L / 2, 0.0);
    std::vector<double> buf[3];
    for (auto& b : buf) b.resize(L);
    for (int i = 0; i < int(fs); ++i) n.advance(1.0 / fs); // settle
    const int segs = 60;
    for (int sgi = 0; sgi < segs; ++sgi)
    {
      for (int i = 0; i < L; ++i)
      {
        n.advance(1.0 / fs);
        buf[0][size_t(i)] = n.white();
        buf[1][size_t(i)] = n.pink();
        buf[2][size_t(i)] = n.brown();
      }
      for (int c = 0; c < 3; ++c)
      {
        std::vector<std::complex<double>> a(static_cast<size_t>(L));
        for (int i = 0; i < L; ++i) a[size_t(i)] = buf[c][size_t(i)] * (0.5 - 0.5 * std::cos(kTwoPi * i / L));
        fft(a);
        for (int k = 0; k < L / 2; ++k) acc[c][size_t(k)] += std::norm(a[size_t(k)]);
      }
    }
    // band power per octave, 125 Hz .. 8 kHz; least-squares slope in dB/octave
    double slope[3];
    for (int c = 0; c < 3; ++c)
    {
      double sx = 0, sy = 0, sxx = 0, sxy = 0;
      int m = 0;
      for (double fc = 125.0; fc <= 8000.0; fc *= 2.0)
      {
        double pw = 0;
        for (int k = 1; k < L / 2; ++k)
        {
          const double f = k * fs / L;
          if (f >= fc / std::sqrt(2.0) && f < fc * std::sqrt(2.0)) pw += acc[c][size_t(k)];
        }
        const double xo = std::log2(fc / 125.0), yo = 10.0 * std::log10(pw);
        sx += xo;
        sy += yo;
        sxx += xo * xo;
        sxy += xo * yo;
        ++m;
      }
      slope[c] = (m * sxy - sx * sy) / (m * sxx - sx * sx);
    }
    check("bruit : séquence MM5837 de 2^17 - 1 pas (0,66 s à 198,8 kHz)", period == 131071,
          fmt("période %.0f pas = %.3f s", double(period), period / 198.8e3));
    check("bruit : pentes du circuit d'origine (sortie « flat » divergente du panneau)",
          std::abs(slope[0] - 3.0) < 1.5 && std::abs(slope[1] + 3.0) < 1.5 && std::abs(slope[2] + 3.0) < 1.5,
          fmt("« +3 dB/oct » %+.2f dB/oct ; « flat » %+.2f (annoncé 0) ; « -3 dB/oct » %+.2f", slope[0], slope[1], slope[2]));
  }
  // 3) noisy-triangle core without noise, against SPICE
  {
    const auto rows = readCsv(root + "/spice/ref/sou_triangle.csv");
    if (!rows.empty())
    {
      const auto tt = csvCol(rows, "t"), tv = csvCol(rows, "tri");
      auto periodOf = [&](const std::vector<double>& t, const std::vector<double>& v, double& lo, double& hi) {
        std::vector<double> ups;
        lo = 1e9;
        hi = -1e9;
        for (size_t i = 1; i < v.size(); ++i)
        {
          if (t[i] > 0.008) lo = std::min(lo, v[i]), hi = std::max(hi, v[i]);
          if (v[i - 1] < 4.5 && v[i] >= 4.5 && t[i] > 0.008) ups.push_back(t[i - 1] + (4.5 - v[i - 1]) / (v[i] - v[i - 1]) * (t[i] - t[i - 1]));
        }
        return ups.size() > 1 ? (ups.back() - ups.front()) / double(ups.size() - 1) : 0.0;
      };
      double slo, shi, mlo, mhi;
      const double ps = periodOf(tt, tv, slo, shi);
      Noise266 n;
      n.setup(nullptr);
      n.setInput(0);
      double x[Noise266::N] = {4.0, 0, 0, 0, 0, 0, 0, 0, 0};
      n.setState(x);
      n.setTriangle(4.5, -14.0);
      std::vector<double> mt, mv;
      for (int k = 0; k * n.clockPeriod() < 0.03; ++k)
      {
        n.clockStep();
        mt.push_back((k + 1) * n.clockPeriod());
        mv.push_back(n.triangle());
        n.advance(0.0);
        mv.back() = n.triangle();
      }
      const double pm = periodOf(mt, mv, mlo, mhi);
      check("triangle bruité (IC3C / IC3D) sans bruit vs SPICE", std::abs(pm / ps - 1.0) < 0.01 && std::abs(mlo - slo) < 0.05 && std::abs(mhi - shi) < 0.05,
            fmt("période %.3f ms (SPICE %.3f) ; excursion %.2f – %.2f V", pm * 1e3, ps * 1e3, mlo, mhi) +
                fmt(" (SPICE %.2f – %.2f V)", slo, shi));
    }
  }
  // 4) FRV smoothing filter (fixed cells) against SPICE
  {
    const auto rows = readCsv(root + "/spice/ref/sou_frv_filter.csv");
    if (!rows.empty())
    {
      const auto tt = csvCol(rows, "t"), vv = csvCol(rows, "out");
      Frv266 f;
      f.setup(nullptr);
      const double dt = 1.0 / 48000.0, ga = 1.0 / 20e3 + 1.0 / 10e6, gb = 1.0 / 30e3 + 1.0 / 10e6;
      double e = 0, pk = 0;
      for (int i = 1; i * dt < 2.9; ++i)
      {
        const double t = i * dt;
        const double y = f.filterStep(t > 1.0005e-3 ? 10.0 : 0.0, ga, gb, dt);
        e = std::max(e, std::abs(y - interp(tt, vv, t)));
        pk = std::max(pk, interp(tt, vv, t));
      }
      check("FRV : filtre de lissage (Sallen-Key à cellules, C31 + C32 amorcés) vs SPICE", e < 0.02,
            fmt("écart max %.1f mV sur un échelon de 10 V (dépassement SPICE %.2f V)", e * 1e3, pk));
    }
  }
  // 5) FRV clock range (panel: 0.05 .. 50 per second)
  {
    auto rate = [&](double vpot) {
      Frv266 f;
      f.setup(nullptr);
      const double dt = 1.0 / 4000.0;
      for (int i = 0; i < 4000 * 5; ++i) f.step(vpot, 0.0, 4.5, dt);
      const long c0 = f.clockCount();
      const double T = vpot < 1.0 ? 120.0 : 20.0;
      for (int i = 0; i < int(4000 * T); ++i) f.step(vpot, 0.0, 4.5, dt);
      return double(f.clockCount() - c0) / T;
    };
    Frv266 f0;
    const double r0 = rate(0.0), rMid = rate(7.5), rMax = rate(15.0);
    check("FRV : cadence du NE556 avec les valeurs d'origine", r0 > 0.1 && r0 < 0.15 && rMid > 3.0 && rMid < 6.0 && rMax > 10.0 && rMax < 15.0,
          fmt("bouton à 0 : %.3f /s ; à mi-course : %.2f /s ; au maximum : %.1f /s (LED %.2f mA ; panneau : 0,05–50/s)", r0, rMid, rMax,
              f0.ledCurrent(15.0, 0.0) * 1e3));
  }
  // 6) QRV: register period, levels per quantization setting
  {
    Qrv266 q;
    q.setup(nullptr);
    long period = 0;
    const uint32_t s0 = q.registerState();
    // only the 17 stages of the loop matter (the D2+5 branch duplicates stage 14)
    auto key = [](uint32_t r) { return r & 0x1ffffu; };
    do
    {
      q.shift();
      ++period;
    } while (key(q.registerState()) != key(s0) && period < 300000);
    std::string lv;
    bool ok = period == 131071;
    for (int nb = 1; nb <= 6; ++nb)
    {
      Qrv266 r;
      r.setup(nullptr);
      // pot voltage putting the control between two thresholds
      double vq = nb == 1 ? 0.0 : 0.5 * (r.threshold(nb - 2) + (nb - 1 < 5 ? r.threshold(nb - 1) : -14.0));
      const double vpot = std::min(15.0, -vq * r.R54 / r.R59);
      const double vcv = (-vq / r.R59 - vpot / r.R54) * r.R57;
      std::vector<double> a, b;
      bool hi = false;
      for (int i = 0; i < 20000; ++i)
      {
        hi = !hi;
        r.step(hi ? 10.0 : 0.0, vpot, vcv);
        a.push_back(r.out2n());
        b.push_back(r.outN1());
      }
      std::sort(a.begin(), a.end());
      std::sort(b.begin(), b.end());
      auto levels = [](const std::vector<double>& v) {
        long n = 0;
        double last = -1e9;
        for (double x : v)
          if (x - last > 0.05) { ++n; last = x; }
        return n;
      };
      const long na = levels(a), nn = levels(b);
      ok = ok && r.bits() == nb && na == (1L << nb) && nn == nb + 1;
      lv += fmt("n=%.0f : %.0f / %.0f niveaux", nb, double(na), double(nn)) + (nb < 6 ? " ; " : "");
    }
    Qrv266 r;
    r.setup(nullptr);
    check("QRV : registre CD4006 (2^17 - 1), 2^n et n + 1 niveaux pour n = 1..6", ok,
          fmt("période %.0f ; seuils de quantification %.2f / %.2f / %.2f", double(period), r.threshold(0), r.threshold(1),
              r.threshold(2)) +
              fmt(" / %.2f / %.2f V ; ", r.threshold(3), r.threshold(4)) + lv);
  }
  // 7) SRV: register period, folding stage against SPICE, probability
  {
    Srv266 sv;
    sv.setup(nullptr);
    long period = 0;
    const uint16_t s0 = sv.registerState();
    auto key = [](uint16_t r) { return r & 0x7fffu; };
    do
    {
      sv.shift();
      ++period;
    } while (key(sv.registerState()) != key(s0) && period < 100000);
    check("SRV : registre CD4015 bouclé sur 15 étages (2^15 - 1)", period == 32767, fmt("période %.0f", double(period)));
    const auto rows = readCsv(root + "/spice/ref/sou_srv_fold.csv");
    if (!rows.empty())
    {
      double e = 0;
      Srv266 f;
      f.setup(nullptr);
      for (const auto& r : rows)
      {
        const double v = num(r, "v13a"), j = num(r, "jack");
        e = std::max(e, std::abs(f.fold(v) - j));
      }
      check("SRV2 : repliement (pont de diodes IC13B, somme IC13C, D6/D7) vs SPICE", e < 0.005,
            fmt("écart max %.2f mV sur -14..+14 V ; sortie %.3f V pour 0 V", e * 1e3, f.fold(0.0)));
    }
    auto meanFor = [&](double vpot, double& m1) {
      Srv266 r;
      r.setup(nullptr);
      double s = 0, s1 = 0;
      bool hi = false;
      for (int i = 0; i < 20000; ++i)
      {
        hi = !hi;
        r.step(hi ? 10.0 : 0.0, vpot, 0.0);
        s += r.out2();
        s1 += r.out1();
      }
      m1 = s1 / 20000.0;
      return s / 20000.0;
    };
    double m1a, m1b, m1c;
    const double lo = meanFor(0.0, m1a), mid = meanFor(7.5, m1b), hi = meanFor(15.0, m1c);
    check("SRV2 : la probabilité déplace la moyenne (bas → haut), SRV1 indépendant", lo < mid && mid < hi,
          fmt("moyenne SRV2 : %.2f V (bouton 0) ; %.2f V (mi-course) ; %.2f V (max) ; moyenne SRV1 %.2f V", lo, mid, hi, m1b));
  }
  // 8) S&H: alternate track & hold
  {
    SampleHold266 sh;
    sh.reset();
    const double fs = 48000.0, dt = 1.0 / fs;
    double vin = 0.0, track = 0;
    bool alt = true;
    double last1 = 0, last2 = 0;
    for (int i = 0; i < int(fs * 1.0); ++i)
    {
      const double t = i * dt;
      vin = 10.0 * t; // ramp
      const double ph = std::fmod(t, 0.1);
      sh.step(ph < 0.001 ? 10.0 : 0.0, vin, dt);
      if (sh.tracking()) track += dt;
      if (ph < dt && i > 0)
      {
        // just after a pulse start one output moves, the other holds
        (void)0;
      }
      if (std::abs(ph - 0.05) < 0.5 * dt)
      {
        const double a = sh.out1(), b = sh.out2();
        if (i > int(0.15 * fs)) alt = alt && ((std::abs(a - last1) > 0.5) != (std::abs(b - last2) > 0.5));
        last1 = a;
        last2 = b;
      }
    }
    check("S&H : deux LF398 échantillonnés à tour de rôle, suivi pendant le monostable", alt && std::abs(track / 10.0 - 6.93e-3) < 0.3e-3,
          fmt("durée de suivi %.2f ms par impulsion (R4 1M · C1 10 nF · ln 2 = 6,93 ms)", track / 10.0 * 1e3));
  }
  // 9) integrator: core vs SPICE, rate law
  {
    const auto rows = readCsv(root + "/spice/ref/sou_integrator.csv");
    if (!rows.empty())
    {
      const auto tt = csvCol(rows, "t"), vv = csvCol(rows, "out");
      Integrator266 g;
      g.setup(nullptr);
      const double dt = 1.0 / 48000.0;
      double e = 0;
      for (int i = 1; i * dt < 1.19; ++i)
      {
        const double t = i * dt;
        const double vin = (t > 1.0005e-3 && t < 0.6005) ? 5.0 : 0.0;
        const double y = g.stepI(vin, 10e-6, dt);
        e = std::max(e, std::abs(y - interp(tt, vv, t)));
      }
      check("intégrateur : CA3080 + LF356 / C19 vs SPICE (Iabc 10 µA)", e < 0.01, fmt("écart max %.1f mV (pente 10 V/s, approche finale exponentielle)", e * 1e3));
    }
    Integrator266 g;
    g.setup(nullptr);
    const double sMax = g.iabc(15.0, 0.0) / g.C19, sMin = g.iabc(0.0, 0.0) / g.C19;
    check("intégrateur : pente étalonnée 1 V/s bouton au maximum (procédure documentée)", std::abs(sMax - 1.0) < 1e-6,
          fmt("bouton max : %.3f V/s (10 V en %.1f s) ; bouton à 0 : %.0f V/s (10 V en %.1f ms) — panneau « .01 … 10 »", sMax, 10.0 / sMax, sMin,
              10.0 / sMin * 1e3));
  }
}

// ---------------------------------------------------------------------------
static void testOsc258()
{
  md << "\n## 258C : double oscillateur (cœur et formes provisoires)\n\n| | Test | Détail |\n|---|---|---|\n";
  const double fs = 192000.0;
  Osc258 o;
  o.setup(fs, Shape258::SineSaw, nullptr);
  Osc258Params p;
  p.baseHz = 110.0;
  for (int i = 0; i < int(fs); ++i) o.step(p);
  const long c1 = o.core.cycles();
  p.pitchCv = 1.2;
  for (int i = 0; i < int(fs); ++i) o.step(p);
  const long c2 = o.core.cycles() - c1;
  check("258C : convertisseur exponentiel, +1,2 V donne une octave", std::abs(c1 - 110) <= 1 && std::abs(c2 - 220) <= 2,
        fmt("%.0f → %.0f cycles/s", double(c1), double(c2)));

  o.reset();
  p.pitchCv = 0.0;
  p.fmDepth = 1.0;
  p.fmIn = 5.0;
  for (int i = 0; i < int(fs); ++i) o.step(p);
  check("258C : entrée FM couplée en alternatif, retour après un palier continu", std::abs(o.fmState()) < 0.02,
        fmt("résidu après 1 s à +5 V : %.4f V", o.fmState()));

  Osc258 sq;
  sq.setup(fs, Shape258::SineSquare, nullptr);
  Osc258Params q;
  q.baseHz = 220.0;
  q.shape = 1.0;
  double lo = 1e9, hi = -1e9;
  for (int i = 0; i < int(fs / 2); ++i)
  {
    const double y = sq.step(q);
    lo = std::min(lo, y);
    hi = std::max(hi, y);
  }
  check("258C : deux voies indépendantes et sortie sine→square bornée", hi > 4.0 && lo < -4.0 && std::isfinite(hi + lo),
        fmt("excursion %.2f à %.2f V", lo, hi));
}

// ---------------------------------------------------------------------------
static void testMatrix()
{
  md << "\n## Matrice de modulation et voix\n\n| | Test | Détail |\n|---|---|---|\n";
  // 1) MIDI breath / foot, 14 bits
  {
    MidiControllers mc;
    mc.controller(2, 64);
    mc.controller(34, 64);
    mc.controller(4, 127);
    check("CC2 breath (MSB + LSB CC34) et CC4 foot", std::abs(mc.breath - (64 * 128 + 64) / 16383.0) < 1e-12 && mc.foot > 0.99,
          fmt("breath = %.6f, foot = %.6f", mc.breath, mc.foot));
  }
  // 2) fixed routings breath -> timbre, foot -> symmetry; ramps without steps
  {
    ModMatrix m;
    m.fixed[frBreath] = {0.5, Dst::Timbre};
    m.fixed[frFoot] = {-1.0, Dst::Symmetry};
    m.reset();
    double src[kNumSrc] = {};
    const int steps = ModMatrix::kBlock * 4;
    m.block(src, steps);
    src[int(Src::Breath)] = 1.0;
    src[int(Src::Foot)] = 0.5;
    m.block(src, steps);
    double prev = m.ctl(Dst::Timbre), maxStep = 0.0;
    for (int i = 0; i < steps; ++i)
    {
      m.tick();
      maxStep = std::max(maxStep, std::abs(m.ctl(Dst::Timbre) - prev));
      prev = m.ctl(Dst::Timbre);
    }
    const bool ok = std::abs(m.ctl(Dst::Timbre) - 5.0) < 1e-9 && std::abs(m.ctl(Dst::Symmetry) + 2.5) < 1e-9 &&
                    maxStep <= 5.0 / steps + 1e-12;
    check("breath → timbre, foot → symmetry, rampe par échantillon", ok,
          fmt("timbre %.3f V (attendu 5), symmetry %.3f V (attendu -2,5), pas max %.4f V par échantillon", m.ctl(Dst::Timbre),
              m.ctl(Dst::Symmetry), maxStep));
  }
  // 3) audio rate: an oscillator source on an audio destination varies inside
  //    a block; on a control-only destination it is held/ramped
  {
    ModMatrix m;
    m.slots[0] = {Src::MoTri, 1.0, Dst::PoLinFm};
    m.slots[1] = {Src::MoTri, 1.0, Dst::LpgOffset};
    m.reset();
    double src[kNumSrc] = {}, au[kNumSrc] = {};
    m.block(src, 64);
    double minA = 1e9, maxA = -1e9;
    for (int i = 0; i < 64; ++i)
    {
      m.tick();
      au[int(Src::MoTri)] = std::sin(2 * kPi * i / 16.0);
      const double v = m.value(Dst::PoLinFm, au);
      minA = std::min(minA, v);
      maxA = std::max(maxA, v);
    }
    check("slot audio-rate (MO → PO lin FM) vs slot à cadence de contrôle (MO → 292 offset)",
          m.audioSlotCount() == 1 && maxA - minA > 1.9 && !m.hasAudio(Dst::LpgOffset),
          fmt("excursion dans un bloc : %.3f ; slots audio : %.0f", maxA - minA, double(m.audioSlotCount())));
  }
  // 4) modulation of slot amounts: earlier slot -> later amount acts now,
  //    later slot -> earlier amount one block late
  {
    ModMatrix m;
    m.slots[0] = {Src::ModWheel, 1.0, Dst::Slot2Amt};
    m.slots[1] = {Src::ModWheel, 0.0, Dst::Timbre};
    m.reset();
    double src[kNumSrc] = {};
    src[int(Src::ModWheel)] = 1.0;
    m.block(src, 1);
    m.tick();
    const double t1 = m.ctl(Dst::Timbre);
    check("modulation de la quantité d'un slot (slot 1 → quantité du slot 2)", std::abs(t1 - 10.0) < 1e-9,
          fmt("timbre = %.3f V (attendu 10)", t1));
  }
  // 5) voice: note, render, release
  {
    Voice v;
    v.setup(48000.0, Quality::Studio, 7);
    v.defaultPatch();
    v.matrix.fixed[frBreath] = {0.6, Dst::Timbre};
    v.matrix.slots[1] = {Src::MoTri, 0.3, Dst::PoLinFm};
    v.reset();
    MidiControllers mc;
    mc.controller(2, 100);
    std::vector<double> out(48000 * 3, 0.0);
    v.noteOn(48, 0.8);
    v.render(mc, out.data(), 4800);
    v.noteOff();
    v.render(mc, out.data() + 4800, int(out.size()) - 4800);
    double peak = 0;
    bool finite = true;
    for (double y : out)
    {
      peak = std::max(peak, std::abs(y));
      finite = finite && std::isfinite(y);
    }
    check("voix complète (gate → 292C, breath → timbre, MO → FM linéaire audio-rate)", finite && peak > 0.5,
          fmt("crête %.2f V, latence du décimateur %.1f échantillons, voix ", peak, v.latency()) +
              (v.isActive() ? "encore active après 2,9 s" : "libérée"));
  }
  // 6) the 266 is live in a voice: keyboard clock and the audio patch into 292C
  {
    Voice a, b;
    a.setup(48000.0, Quality::Studio, 266);
    b.setup(48000.0, Quality::Studio, 266);
    a.defaultPatch();
    b.defaultPatch();
    a.matrix.base[int(Dst::SouSampleIn)] = 5.0;
    b.matrix.base[int(Dst::SouSampleIn)] = 5.0;
    a.matrix.slots[2] = {Src::SouQuant1, 0.1, Dst::Timbre};
    b.matrix.slots[2] = {Src::SouNoise, 0.6, Dst::LpgAudioIn};
    const uint32_t initial = a.sou().qrv.registerState();
    const uint16_t srvInitial = a.sou().srv.registerState();
    a.noteOn(48, 0.8);
    b.noteOn(48, 0.8);
    MidiControllers mc;
    std::vector<double> x(4096, 0.0), y(4096, 0.0);
    a.render(mc, x.data(), int(x.size()));
    b.render(mc, y.data(), int(y.size()));
    double diff = 0.0;
    for (size_t i = 0; i < x.size(); ++i) diff += std::abs(y[i] - x[i]);
    check("266 branché : horloge clavier QRV/SRV/S&H et bruit vers l'entrée audio du 292C",
          a.sou().qrv.registerState() != initial && a.sou().srv.registerState() != srvInitial &&
              std::max(a.sou().sh.out1(), a.sou().sh.out2()) > 4.0 && diff > 0.01 && std::isfinite(diff),
          fmt("QRV %.0f → %.0f ; écart audio cumulé %.3f V", double(initial), double(a.sou().qrv.registerState()), diff));
  }
  {
    Voice a, b;
    a.setup(48000.0, Quality::Studio, 267);
    b.setup(48000.0, Quality::Studio, 267);
    a.panel.sou.frvRate[0] = b.panel.sou.frvRate[0] = 15.0;
    a.panel.sou.quantClock = SouClock::Frv1;
    b.panel.sou.quantClock = SouClock::Off;
    a.matrix.slots[0] = {Src::SouQuant1, 0.1, Dst::Timbre};
    b.matrix.slots[0] = {Src::SouQuant1, 0.1, Dst::Timbre};
    const uint32_t initial = a.sou().qrv.registerState();
    MidiControllers mc;
    std::vector<double> x(24000, 0.0), y(24000, 0.0);
    a.render(mc, x.data(), int(x.size()));
    b.render(mc, y.data(), int(y.size()));
    check("266 : horloge FRV 1 vers QRV, choix Off coupe l'horloge",
          a.sou().qrv.registerState() != initial && b.sou().qrv.registerState() == initial,
          fmt("QRV sur FRV 1 : %.0f ; QRV sur Off : %.0f", double(a.sou().qrv.registerState()), double(b.sou().qrv.registerState())));
  }
  {
    Voice v;
    v.setup(48000.0, Quality::Eco, 268);
    const uint32_t initial = v.sou().qrv.registerState();
    MidiControllers mc;
    std::vector<double> out(4096, 0.0);
    v.noteOn(60, 0.8);
    v.render(mc, out.data(), int(out.size()));
    check("266 déconnecté : le réseau aléatoire et les registres sont bypassés",
          v.sou().qrv.registerState() == initial,
          fmt("registre QRV %.0f → %.0f", double(initial), double(v.sou().qrv.registerState())));
  }
}

// ---------------------------------------------------------------------------
static void testCpu()
{
  md << "\n## Coût CPU du banc 259 + 292C seul (96 kHz, sans bypass de voix)\n\n"
        "| Mode | Suréch. | Cellules | µs par seconde audio | % d'un cœur à 96 kHz |\n|---|---|---|---|---|\n";
  for (Quality q : {Quality::Studio, Quality::Ultra, Quality::Reference})
  {
    const QualitySpec qs = qualitySpec(q);
    const int os = qs.oversampling;
    const double fs = 96000.0 * os, dt = 1.0 / fs;
    Cwg259 cwg;
    Rng rng(1234);
    cwg.setup(fs, qs, &rng);
    Lpg292C lpg;
    lpg.setup(PhotocellParams{}, &rng);
    Decimator dec;
    dec.setup(os, qs.longDecimator);
    Cwg259Params p;
    p.poHz = 110;
    p.moHz = 173;
    p.fmIndex = 0.3;
    p.timbre = 0.6;
    p.order = 1.0;
    std::vector<double> blk(static_cast<size_t>(os), 0.0);
    const auto t0 = std::chrono::steady_clock::now();
    double acc = 0;
    const double seconds = q == Quality::Reference ? 0.5 : 2.0;
    for (int i = 0; i < int(96000 * seconds); ++i)
    {
      const double cv = (i % 9600) < 96 ? 10.0 : 0.0;
      cwg.control(p, 1.0 / 96000.0);
      lpg.controlStep(cv, 1.0 / 96000.0);
      for (int k = 0; k < os; ++k) blk[size_t(k)] = lpg.audioStep(cwg.step(p), dt);
      acc += dec.process(blk.data());
    }
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
    md << "| " << qualityName(q) << " | x" << os << " | " << (qs.dynamicCells ? "dynamiques" : "statiques + ADAA")
       << " | " << fmt("%.0f", us / seconds) << " | " << fmt("%.1f %%", us / seconds / 1e6 * 100.0) << " |\n";
    if (!std::isfinite(acc)) check("sortie finie", false, qualityName(q));
  }
}

int main(int argc, char** argv)
{
  if (argc > 1) root = argv[1];
  md << "# Résultats de validation (généré par `boucla_validate`)\n\n"
        "Ne pas éditer à la main : relancer `./build/boucla_validate` après chaque changement de modèle.\n";
  testVactrol();
  testLpgControl();
  testLpgAudio();
  testTimbreStatic();
  testTimbreTransient();
  testAliasing();
  testOscillator();
  testOsc258();
  testLpgStrikes();
  testMatrix();
  testFg281();
  testSou266();
  testCpu();
  md << "\n---\n" << nPass << " tests réussis, " << nFail << " échecs.\n";
  std::ofstream(root + "/docs/05-resultats-validation.md") << md.str();
  std::printf("\n%d passed, %d failed\n", nPass, nFail);
  return nFail ? 1 : 0;
}
