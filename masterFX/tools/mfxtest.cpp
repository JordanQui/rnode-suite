// Measurements of the MasterFX circuit models (no JUCE, no host):
//   mfx_test [-v]
// Prints the measured values and checks them against the intended
// behaviour; returns the number of failures.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/Presets.h"

using namespace mfx;

namespace
{
int failures = 0;
bool verbose = false;

void check(bool ok, const std::string& what)
{
  std::printf("  %-72s %s\n", what.c_str(), ok ? "ok" : "FAIL");
  failures += ok ? 0 : 1;
}

std::string f2(const char* fmt, double a, double b = 0.0, double c = 0.0, double d = 0.0)
{
  char buf[256];
  std::snprintf(buf, sizeof(buf), fmt, a, b, c, d);
  return buf;
}

double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

// neutral strip: everything flat / off unless a test turns it on
std::unique_ptr<Engine> makeEngine(double sr, int os, std::initializer_list<std::pair<int, float>> vals)
{
  auto e = std::make_unique<Engine>();
  e->setParam(oversampling, float(os));
  e->setParam(analog, 0.f);
  e->setParam(compIn, 0.f);
  e->setParam(hxIn, 0.f);
  e->setParam(clip, 0.f);
  for (auto [id, v] : vals) e->setParam(id, v);
  e->prepare(sr);
  return e;
}

void run(Engine& e, std::vector<float>& L, std::vector<float>& R)
{
  const int n = int(L.size());
  for (int pos = 0; pos < n; pos += 512)
  {
    const int m = std::min(512, n - pos);
    e.process(L.data() + pos, R.data() + pos, m);
  }
}

std::vector<float> sine(double sr, double hz, double peakDb, int n, int start = 0)
{
  std::vector<float> s(size_t(n), 0.f);
  const double a = std::pow(10.0, peakDb / 20.0);
  for (int i = start; i < n; ++i) s[size_t(i)] = float(a * std::sin(2.0 * M_PI * hz * double(i - start) / sr));
  return s;
}

double rms(const std::vector<float>& x, int from, int to)
{
  double s = 0.0;
  for (int i = from; i < to; ++i) s += double(x[size_t(i)]) * x[size_t(i)];
  return std::sqrt(s / double(std::max(1, to - from)));
}

// amplitude of the k-th harmonic (Goertzel on an integer number of periods)
double harmonic(const std::vector<float>& x, int from, int len, double sr, double hz)
{
  double re = 0.0, im = 0.0;
  for (int i = 0; i < len; ++i)
  {
    const double ph = 2.0 * M_PI * hz * double(i) / sr;
    re += x[size_t(from + i)] * std::cos(ph);
    im += x[size_t(from + i)] * std::sin(ph);
  }
  return 2.0 * std::sqrt(re * re + im * im) / double(len);
}

// THD (%, harmonics 2..9) and H2 / H3 levels (dB re fundamental)
struct Thd
{
  double thd, h2, h3;
};
Thd thdOf(const std::vector<float>& y, double sr, double hz, int from)
{
  const int periods = int(std::floor(0.2 * hz));
  const int len = int(std::lround(double(periods) * sr / hz));
  const double f = harmonic(y, from, len, sr, hz);
  double sum = 0.0;
  double h[10]{};
  for (int k = 2; k <= 9; ++k)
  {
    if (k * hz > 0.45 * sr) break;
    h[k] = harmonic(y, from, len, sr, hz * k);
    sum += h[k] * h[k];
  }
  return {100.0 * std::sqrt(sum) / f, db(h[2] / f), db(h[3] / f)};
}

double peakAbs(const std::vector<float>& x, int from, int to)
{
  double p = 0.0;
  for (int i = from; i < to; ++i) p = std::max(p, double(std::abs(x[size_t(i)])));
  return p;
}
} // namespace

int main(int argc, char** argv)
{
  verbose = argc > 1 && std::strcmp(argv[1], "-v") == 0;
  const double sr = 48000.0;

  // -------------------------------------------------------------------------
  std::printf("\n[device equations]\n");
  {
    double worst = 0.0;
    for (double x = -40.0; x <= 60.0; x += 0.37)
    {
      const double w = wrightOmega(x);
      worst = std::max(worst, std::abs(w + std::log(w) - x) / (1.0 + std::abs(x)));
    }
    check(worst < 1e-9, f2("Wright omega: w + ln w = x, worst relative error %.2e", worst));
    BlackmerVca vca;
    double err = 0.0;
    for (double v = -15.0; v <= 15.0; v += 0.25) err = std::max(err, std::abs(vca.process(float(v), 0.f) - v));
    check(err < 1e-4, f2("Blackmer VCA at 0 dB is exactly unity (max error %.1e V)", err));
    ClassAStage st;
    st.design(1e-3, 220.0, 4700.0, 18.0, 0.002);
    const double g = (st.processNoCoupling(0.01f) - st.processNoCoupling(-0.01f)) / 0.02;
    check(std::abs(g - 1.0) < 1e-3, f2("class A stage normalised to unity small signal gain (%.5f)", g));
    const float pos = st.processNoCoupling(300.f), neg = -st.processNoCoupling(-300.f);
    check(neg < pos, f2("class A stage: cut-off side clips first (+%.0f V / -%.0f V referred to input)", pos, neg));
  }

  // -------------------------------------------------------------------------
  std::printf("\n[oversampling: latency, passband, null test]\n");
  for (int os = 0; os <= 2; ++os)
  {
    auto e = makeEngine(sr, os, {{eqIn, 0.f}});
    const int lat = e->latencySamples();
    std::vector<float> L(4096, 0.f), R(4096, 0.f);
    L[1000] = 0.25f;
    R[1000] = 0.25f;
    run(*e, L, R);
    int at = 0;
    for (int i = 0; i < 4096; ++i)
      if (std::abs(L[size_t(i)]) > std::abs(L[size_t(at)])) at = i;
    check(at - 1000 == lat, f2("%.0fx: impulse peak delayed by %.0f samples, reported latency %.0f", double(1 << os),
                               double(at - 1000), double(lat)));
    // null: -20 dBFS 1 kHz through the neutral strip vs the delayed input
    const int n = 48000;
    auto x = sine(sr, 997.0, -20.0, n);
    std::vector<float> l = x, r = x;
    auto e2 = makeEngine(sr, os, {{eqIn, 0.f}});
    run(*e2, l, r);
    double num = 0.0, den = 0.0;
    for (int i = 24000; i < n; ++i)
    {
      const double d = double(l[size_t(i)]) - x[size_t(i - lat)];
      num += d * d;
      den += double(x[size_t(i - lat)]) * x[size_t(i - lat)];
    }
    const double nul = 10.0 * std::log10(num / den);
    check(nul < -50.0, f2("%.0fx: null of the neutral strip vs delayed input at -20 dBFS: %.1f dB", double(1 << os), nul));
  }
  {
    // 2x at 44.1 kHz: 20 kHz still flat
    const double s44 = 44100.0;
    auto e = makeEngine(s44, 1, {{eqIn, 0.f}});
    auto x = sine(s44, 20000.0, -20.0, 44100);
    std::vector<float> l = x, r = x;
    run(*e, l, r);
    const double g = db(rms(l, 22050, 44100) / rms(x, 22050, 44100));
    check(std::abs(g) < 0.25, f2("2x at 44.1 kHz: 20 kHz passes at %.2f dB", g));
  }

  // -------------------------------------------------------------------------
  std::printf("\n[bus compressor: static curves (82E26 loop, steady state vs measured)]\n");
  const char* ratioName[4] = {"2:1", "4:1", "10:1", "LIMIT"};
  for (int rt = 0; rt < 4; ++rt)
  {
    // slope between 10 and 20 dB over the knee
    const float thrDb = 0.f;
    const float a = Engine::staticGrDb(-15.f + 10.f, thrDb, rt, kRel06, 2);
    const float b = Engine::staticGrDb(-15.f + 20.f, thrDb, rt, kRel06, 2);
    const double slope = (10.0 - double(b - a)) / 10.0; // output dB per input dB
    const double ratio = 1.0 / slope;
    const double want = rt == kRatioLimit ? 40.0 : BusCompDetector::kRatio[rt]; // LIMIT: loop gain 60, ~40:1
    // knee: reduction at the threshold point
    const float atKnee = Engine::staticGrDb(-15.f, thrDb, rt, kRel06, 2);
    std::string curve;
    for (float in = -25.f; in <= 5.f; in += 5.f) curve += f2(" %.1f", Engine::staticGrDb(in, thrDb, rt, kRel06, 2));
    std::printf("    %-5s GR at -25..+5 dBFS:%s\n", ratioName[rt], curve.c_str());
    check(std::abs(ratio - want) / want < 0.12,
          std::string(ratioName[rt]) + f2(": static ratio above the knee %.2f (target %.0f), GR at threshold %.2f dB",
                                          ratio, want, atKnee));
  }
  {
    // measured on audio: 1 kHz sine, 4:1, threshold 0, 1 s settle
    std::string line;
    bool ok = true;
    for (float in = -20.f; in <= 0.f; in += 5.f)
    {
      auto e = makeEngine(sr, 1, {{compIn, 1.f}, {ratio, kRatio4}, {attack, 2}, {release, kRel06}, {eqIn, 0.f}});
      auto x = sine(sr, 1000.0, in, 72000);
      std::vector<float> l = x, r = x;
      run(*e, l, r);
      const double gr = -db(rms(l, 60000, 72000) / rms(x, 60000 - 55, 72000 - 55));
      const double st = Engine::staticGrDb(in, 0.f, kRatio4, kRel06, 2);
      line += f2(" %.1f(%.1f)", gr, st);
      ok = ok && std::abs(gr - st) < 1.0 + 0.15 * st;
    }
    std::printf("    4:1 measured GR at -20..0 dBFS (static):%s\n", line.c_str());
    check(ok, "measured reduction on a 1 kHz sine follows the steady state curve");
  }

  // -------------------------------------------------------------------------
  std::printf("\n[bus compressor: timing (82E27 networks, 4:1, -25 -> -5 dBFS step)]\n");
  const char* attName[6] = {"0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms"};
  const char* relName[5] = {"0.1 s", "0.3 s", "0.6 s", "1.2 s", "AUTO"};
  {
    auto grTrace = [&](int att, int rel, int burstMs, std::vector<float>& trace) {
      auto e = makeEngine(sr, 1, {{compIn, 1.f}, {ratio, kRatio4}, {attack, float(att)}, {release, float(rel)},
                                  {eqIn, 0.f}});
      const int n = int(sr * (2.0 + burstMs / 1000.0 + 3.0));
      std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
      const int on = int(sr * 1.0), off = on + int(sr * burstMs / 1000.0);
      for (int i = 0; i < n; ++i)
      {
        const double a = (i >= on && i < off) ? std::pow(10.0, -5.0 / 20.0) : std::pow(10.0, -25.0 / 20.0);
        l[size_t(i)] = r[size_t(i)] = float(a * std::sin(2.0 * M_PI * 1000.0 * i / sr));
      }
      trace.assign(size_t(n), 0.f);
      for (int pos = 0; pos < n; pos += 32)
      {
        e->process(l.data() + pos, r.data() + pos, 32);
        for (int k = 0; k < 32; ++k) trace[size_t(pos + k)] = e->live.grDb.load();
      }
      return std::make_pair(on, off);
    };
    for (int att = 0; att < 6; ++att)
    {
      std::vector<float> tr;
      auto [on, off] = grTrace(att, kRel06, 600, tr);
      const float fin = tr[size_t(off - 10)];
      int t63 = off;
      for (int i = on; i < off; ++i)
        if (tr[size_t(i)] >= 0.63f * fin)
        {
          t63 = i;
          break;
        }
      const double ms = 1000.0 * (t63 - on) / sr;
      const double tau = 1000.0 * BusCompDetector::kAttackR[att] * BusCompDetector::kCt;
      std::printf("    attack %-7s (Ratt*C = %6.2f ms): 63 %% of %.1f dB GR after %.2f ms\n", attName[att], tau, fin, ms);
    }
    for (int rel = 0; rel < 5; ++rel)
    {
      std::vector<float> tr;
      auto [on, off] = grTrace(2, rel, 600, tr);
      const float top = tr[size_t(off - 10)];
      int t37 = int(tr.size()) - 1;
      for (int i = off; i < int(tr.size()); ++i)
        if (tr[size_t(i)] <= 0.37f * top)
        {
          t37 = i;
          break;
        }
      std::printf("    release %-6s: %.1f dB GR back to 37 %% after %.0f ms\n", relName[rel], top, 1000.0 * (t37 - off) / sr);
    }
    // AUTO: (750K || 470n) + (91K || 6u8): the 6u8 only charges during sustained
    // compression and then lengthens the tail of the release
    std::vector<float> trS, trL;
    auto [onS, offS] = grTrace(2, kRelAuto, 30, trS);
    auto [onL, offL] = grTrace(2, kRelAuto, 2500, trL);
    auto recov = [&](const std::vector<float>& tr, int off) {
      for (int i = off; i < int(tr.size()); ++i)
        if (tr[size_t(i)] <= 0.5f) return 1000.0 * (i - off) / sr;
      return 1e9;
    };
    const double rs = recov(trS, offS), rl = recov(trL, offL);
    check(rl > rs, f2("AUTO: back under 0.5 dB GR after %.0f ms (30 ms burst) / %.0f ms (2.5 s burst)", rs, rl));
  }

  // -------------------------------------------------------------------------
  std::printf("\n[distortion (1 kHz, THD 2..9, H2 / H3 re fundamental)]\n");
  {
    auto measure = [&](std::initializer_list<std::pair<int, float>> vals, double level, int os = 2) {
      auto e = makeEngine(sr, os, vals);
      auto x = sine(sr, 1000.0, level, 48000);
      std::vector<float> l = x, r = x;
      run(*e, l, r);
      return thdOf(l, sr, 1000.0, 24000);
    };
    const auto clean = measure({{eqIn, 0.f}}, -6.0);
    std::printf("    neutral strip, -6 dBFS             THD %.4f %%  H2 %.1f  H3 %.1f\n", clean.thd, clean.h2, clean.h3);
    check(clean.thd < 0.05, "neutral strip (receiver + DRIVE 0 + line amp) stays below 0.05 % THD at -6 dBFS");
    double last = 0.0;
    bool rising = true;
    for (float d : {0.f, 6.f, 12.f, 18.f, 24.f, 30.f, 36.f})
    {
      const auto t = measure({{drive, d}, {eqIn, 0.f}}, -6.0);
      std::printf("    DRIVE %+5.0f dB, -6 dBFS              THD %7.3f %%  H2 %6.1f  H3 %6.1f\n", d, t.thd, t.h2, t.h3);
      rising = rising && t.thd >= last * 0.95;
      last = t.thd;
    }
    check(rising, "transistor DRIVE: distortion grows with the drive");
    const auto d12 = measure({{drive, 18.f}, {eqIn, 0.f}}, -6.0);
    check(d12.h2 > d12.h3, "class A stage: 2nd harmonic dominant (asymmetric clipping)");
    // VCA: distortion with gain reduction (makeup compensates the level)
    for (float thrDb : {20.f, 0.f, -10.f})
    {
      auto e = makeEngine(sr, 2, {{compIn, 1.f}, {threshold, thrDb}, {ratio, kRatio4}, {attack, 5}, {release, kRel12},
                                  {eqIn, 0.f}});
      auto x = sine(sr, 1000.0, -6.0, 96000);
      std::vector<float> l = x, r = x;
      run(*e, l, r);
      const auto t = thdOf(l, sr, 1000.0, 72000);
      std::printf("    VCA, threshold %+3.0f, %4.1f dB GR       THD %7.3f %%  H2 %6.1f  H3 %6.1f\n", thrDb,
                  double(e->live.grDb.load()), t.thd, t.h2, t.h3);
    }
    // harmonics stage modes
    struct M
    {
      const char* name;
      std::initializer_list<std::pair<int, float>> v;
    };
    const M modes[] = {
        {"8755 line amp only (DRIVE 5)", {{hxIn, 1.f}}},
        {"8755 MAS 2, DRIVE 5", {{hxIn, 1.f}, {hxMas, kMas2}}},
        {"8755 MAS 3, DRIVE 5", {{hxIn, 1.f}, {hxMas, kMas3}}},
        {"8755 SAT, DRIVE 5", {{hxIn, 1.f}, {hxSat, 1.f}}},
        {"8755 HEX, DRIVE 5", {{hxIn, 1.f}, {hxHex, 1.f}}},
        {"8755 MAS 2, DRIVE 8", {{hxIn, 1.f}, {hxMas, kMas2}, {hxDrive, 8.f}}},
    };
    Thd mas2{}, mas3{}, satT{}, hexT{};
    for (const auto& m : modes)
    {
      std::vector<std::pair<int, float>> v(m.v);
      v.push_back({eqIn, 0.f});
      auto e = std::make_unique<Engine>();
      e->setParam(oversampling, 2.f);
      e->setParam(analog, 0.f);
      e->setParam(compIn, 0.f);
      e->setParam(hxIn, 0.f);
      e->setParam(clip, 0.f);
      for (auto [id, val] : v) e->setParam(id, val);
      e->prepare(sr);
      auto x = sine(sr, 1000.0, -12.0, 48000);
      std::vector<float> l = x, r = x;
      run(*e, l, r);
      const auto t = thdOf(l, sr, 1000.0, 24000);
      std::printf("    %-34s -12 dBFS THD %7.3f %%  H2 %6.1f  H3 %6.1f\n", m.name, t.thd, t.h2, t.h3);
      if (std::string(m.name) == "8755 MAS 2, DRIVE 5") mas2 = t;
      if (std::string(m.name) == "8755 MAS 3, DRIVE 5") mas3 = t;
      if (std::string(m.name) == "8755 SAT, DRIVE 5") satT = t;
      if (std::string(m.name) == "8755 HEX, DRIVE 5") hexT = t;
    }
    check(mas2.h2 > mas2.h3 && mas3.h3 > mas3.h2, "MAS 2 -> 2nd harmonic, MAS 3 -> 3rd harmonic");
    check(hexT.thd > satT.thd && satT.thd > mas3.thd, "headroom order: MAS > SAT > HEX (HEX distorts most)");
  }

  // -------------------------------------------------------------------------
  std::printf("\n[limiter: LIMIT ratio + transistor output stage at the ceiling]\n");
  {
    // drum-like test signal: decaying 60 Hz kicks + noise hats, peaks at +6 dBFS
    const int n = int(sr * 4.0);
    std::vector<float> x(static_cast<size_t>(n));
    uint32_t s = 1;
    for (int i = 0; i < n; ++i)
    {
      const int ph = i % 24000;
      const double t = ph / sr;
      s = s * 1664525u + 1013904223u;
      const double nz = double(int32_t(s)) / 2147483648.0;
      x[size_t(i)] = float(1.9 * std::exp(-t * 18.0) * std::sin(2.0 * M_PI * 60.0 * t * (1.0 + 2.0 * std::exp(-t * 40.0)))
                           + 0.25 * nz * std::exp(-std::fmod(t, 0.125) * 60.0)
                           + 0.3 * std::sin(2.0 * M_PI * 220.0 * i / sr));
    }
    const double inPk = db(peakAbs(x, 0, n));
    for (int os = 0; os <= 2; ++os)
    {
      auto e = makeEngine(sr, os, {{compIn, 1.f}, {ratio, kRatioLimit}, {attack, 0}, {release, kRelAuto},
                                   {threshold, 12.f}, {drive, 6.f}, {clip, 1.f}, {ceiling, -0.3f}, {eqIn, 0.f}});
      std::vector<float> l = x, r = x;
      run(*e, l, r);
      const double pk = db(peakAbs(l, 0, n));
      check(pk <= -0.3 + 1e-4, f2("%.0fx: input peaks %+.1f dBFS -> output peak %.3f dBFS (ceiling -0.3)", double(1 << os),
                                  inPk, pk));
    }
    // limiter alone (no clip stage): how far above its target the transients go
    auto e = makeEngine(sr, 2, {{compIn, 1.f}, {ratio, kRatioLimit}, {attack, 0}, {release, kRelAuto},
                                {threshold, 0.f}, {eqIn, 0.f}});
    std::vector<float> l = x, r = x;
    run(*e, l, r);
    const double pk = db(peakAbs(l, int(sr), n));
    std::printf("    LIMIT alone, threshold 0 (knee at -15 dBFS): output peaks %.1f dBFS for %+.1f dBFS in\n", pk, inPk);
    check(pk < -15.0 + 4.0, "LIMIT holds the peaks within a few dB of its threshold (feedback, 0.1 ms)");
  }

  // -------------------------------------------------------------------------
  std::printf("\n[robustness: every factory program, loud noise, all rates]\n");
  {
    bool finite = true;
    for (size_t p = 0; p < factoryPrograms().size(); ++p)
      for (int os = 0; os <= 2; ++os)
        for (double rate : {44100.0, 96000.0})
        {
          Engine e;
          const auto vals = programValues(int(p));
          for (int i = 0; i < kNumParams; ++i) e.setParam(i, vals[size_t(i)]);
          e.setParam(oversampling, float(os));
          e.setParam(noise, 1.f);
          e.prepare(rate);
          std::vector<float> l(size_t(rate), 0.f), r(size_t(rate), 0.f);
          uint32_t s = 7;
          for (size_t i = 0; i < l.size(); ++i)
          {
            s = s * 1664525u + 1013904223u;
            l[i] = float(double(int32_t(s)) / 2147483648.0 * 2.0); // +6 dBFS white noise
            r[i] = -l[i] * 0.7f;
          }
          run(e, l, r);
          for (size_t i = 0; i < l.size(); ++i) finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
        }
    check(finite, "all factory programs x 1x/2x/4x x 44.1/96 kHz: output finite on +6 dBFS noise");
  }

  // -------------------------------------------------------------------------
  std::printf("\n[CPU, 48 kHz stereo, everything on (EQ, drive, comp, MAS+SAT+HEX, clip)]\n");
  for (int os = 0; os <= 2; ++os)
  {
    Engine e;
    e.setParam(oversampling, float(os));
    e.prepare(sr);
    std::vector<float> l = sine(sr, 220.0, -3.0, int(sr * 5)), r = l;
    const auto t0 = std::chrono::steady_clock::now();
    run(e, l, r);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("    Init program %dx: %.2f %% of one core\n", 1 << os, 100.0 * secs / 5.0);
  }
  for (int os = 0; os <= 2; ++os)
  {
    Engine e;
    const auto vals = programValues(8);
    for (int i = 0; i < kNumParams; ++i) e.setParam(i, vals[size_t(i)]);
    e.setParam(oversampling, float(os));
    e.setParam(hxSat, 1.f);
    e.setParam(lmfGain, 3.f);
    e.prepare(sr);
    std::vector<float> l = sine(sr, 220.0, -3.0, int(sr * 5)), r = l;
    const auto t0 = std::chrono::steady_clock::now();
    run(e, l, r);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("    %dx: %.2f %% of one core (%.1f ms per second of audio)\n", 1 << os, 100.0 * secs / 5.0,
                1000.0 * secs / 5.0);
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL OK", failures, failures == 1 ? "" : "s");
  return failures;
}
