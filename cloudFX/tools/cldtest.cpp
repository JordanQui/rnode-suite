// CloudFX engine tests (no JUCE):
//  - latency: constant delay of the 32 kHz path whatever the block phase,
//    dry null test against the reported latency, host rates 44.1 .. 192 kHz,
//  - level of the converters (sine through the path at 0 dB),
//  - every mode x quality: output alive, finite, bounded, no underrun,
//  - FREEZE holds the buffer, TRIGGER fires a grain when DENSITY is at noon,
//  - CPU per mode.
//   cld_test
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "dsp/Engine.h"

using namespace cld;

static int failures = 0;
#define CHECK(cond, ...)                 \
  do                                     \
  {                                      \
    if (!(cond))                         \
    {                                    \
      std::printf("  FAIL: " __VA_ARGS__); \
      std::printf("\n");                 \
      ++failures;                        \
    }                                    \
  } while (0)

// test material: notes with a decay, a little noise, in stereo
struct Source
{
  double sr;
  long t = 0;
  unsigned seed = 1;
  explicit Source(double s) : sr(s) {}
  void next(float& l, float& r)
  {
    const double tt = double(t) / sr;
    const double beat = std::fmod(tt, 0.5);
    const double f = 220.0 * std::pow(2.0, double((t / long(sr * 0.5)) % 5) / 4.0);
    const double env = std::exp(-beat * 6.0);
    seed = seed * 1664525u + 1013904223u;
    const double noise = (double(seed >> 9) / double(1u << 23) - 0.5) * 0.05;
    l = float(0.45 * env * std::sin(2.0 * M_PI * f * tt) + noise);
    r = float(0.45 * env * std::sin(2.0 * M_PI * f * 1.003 * tt) + noise);
    ++t;
  }
};

static void setDefaults(Engine& e)
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) e.setParam(int(i), defs[i].def);
}

// runs `seconds` of the source (or silence) and returns the RMS of the last
// half, the peak and whether everything was finite
struct RunStats
{
  double rms = 0, peak = 0;
  bool finite = true;
};

static RunStats run(Engine& e, double sr, double seconds, bool silence, Source* src = nullptr)
{
  constexpr int kBlockHost = 256;
  const long total = long(seconds * sr);
  std::vector<float> l(kBlockHost), r(kBlockHost);
  RunStats st;
  double sum = 0;
  long count = 0;
  Source local(sr);
  Source& s = src ? *src : local;
  for (long done = 0; done < total; done += kBlockHost)
  {
    for (int i = 0; i < kBlockHost; ++i)
    {
      if (silence)
        l[size_t(i)] = r[size_t(i)] = 0.f;
      else
        s.next(l[size_t(i)], r[size_t(i)]);
    }
    e.process(l.data(), r.data(), l.data(), r.data(), kBlockHost);
    for (int i = 0; i < kBlockHost; ++i)
    {
      const float a = l[size_t(i)], b = r[size_t(i)];
      if (!std::isfinite(a) || !std::isfinite(b)) st.finite = false;
      st.peak = std::max(st.peak, double(std::max(std::abs(a), std::abs(b))));
      if (done > total / 2)
      {
        sum += double(a) * a + double(b) * b;
        count += 2;
      }
    }
  }
  st.rms = count ? std::sqrt(sum / double(count)) : 0.0;
  return st;
}

static double db(double v) { return 20.0 * std::log10(std::max(v, 1e-12)); }

int main()
{
  std::printf("CloudFX engine tests\n\n");

  // --- latency ------------------------------------------------------------
  std::printf("latency (impulse through the converters, identity block)\n");
  for (double sr : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0})
  {
    auto e = std::make_unique<Engine>();
    e->prepare(sr);
    const int lat = e->latencySamples();
    int minD = 1 << 30, maxD = -1;
    for (int off = 0; off < 200; off += 7)
    {
      const int d = e->measureChainDelay(off);
      minD = std::min(minD, d);
      maxD = std::max(maxD, d);
    }
    std::printf("  %6.0f Hz: %3d samples (%.2f ms), over 29 block phases %d .. %d\n", sr, lat, 1000.0 * lat / sr,
                minD, maxD);
    CHECK(maxD - minD <= 1, "delay depends on the block phase at %.0f Hz", sr);
    e->prepare(sr);
    // dry null test: mix 0 = the input delayed by the latency
    setDefaults(*e);
    e->setParam(dryWet, 0.f);
    e->reset();
    Source s(sr);
    std::vector<float> in(4096), il(4096), ir(4096), ol(4096), orr(4096);
    for (int i = 0; i < 4096; ++i) s.next(il[size_t(i)], ir[size_t(i)]);
    e->process(il.data(), ir.data(), ol.data(), orr.data(), 4096);
    double err = 0;
    for (int i = lat; i < 4096; ++i) err = std::max(err, double(std::abs(ol[size_t(i)] - il[size_t(i - lat)])));
    std::printf("            dry null test: max error %.2e\n", err);
    CHECK(err < 1e-6, "dry path is not the input delayed by the latency (%.0f Hz)", sr);
    CHECK(e->underruns() == 0, "underruns at %.0f Hz", sr);
  }

  // --- level of the converters -------------------------------------------
  // Looping delay, pitch 0, texture noon (filters open), density 0 (no
  // diffusion), no reverb: Clouds is a plain delay. Reference = the
  // processor alone at 32 kHz with 16-bit frames (no converter): -7.48 dB at
  // 100 Hz / 1 kHz, -8.4 dB at 10 kHz (its own filters). The converters must
  // not move the level in the band, nor with the host rate.
  std::printf("\nlevel: sine at -12 dBFS, looping delay as a plain delay (Clouds alone: -7.48 dB, -8.4 dB at 10 kHz)\n");
  for (double sr : {44100.0, 48000.0, 96000.0})
    for (double hz : {100.0, 1000.0, 10000.0})
    {
      auto e = std::make_unique<Engine>();
      e->prepare(sr);
      setDefaults(*e);
      e->setParam(mode, float(kLooping));
      e->setParam(dryWet, 100.f);
      e->setParam(density, 0.f);
      e->setParam(texture, 50.f);
      e->setParam(position, 10.f);
      e->reset();
      const int n = int(sr * 2.0);
      std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
      for (int i = 0; i < n; ++i) l[size_t(i)] = r[size_t(i)] = float(0.25 * std::sin(2.0 * M_PI * hz * i / sr));
      e->process(l.data(), r.data(), l.data(), r.data(), n);
      double sum = 0;
      for (int i = n / 2; i < n; ++i) sum += double(l[size_t(i)]) * l[size_t(i)];
      const double gain = db(std::sqrt(sum / double(n - n / 2)) / (0.25 / std::sqrt(2.0)));
      std::printf("  %6.0f Hz host, %5.0f Hz sine: %+.2f dB\n", sr, hz, gain);
      const double ref = hz > 5000.0 ? -8.4 : -7.48, tol = hz > 5000.0 ? 1.0 : 0.25;
      CHECK(std::abs(gain - ref) < tol, "wet level %.2f dB (%.0f Hz host, %.0f Hz)", gain, sr, hz);
    }

  // --- modes x qualities ------------------------------------------------
  std::printf("\nmodes x qualities at 48 kHz (6 s of notes, 100 %% wet)\n");
  for (int m = 0; m < kNumModes; ++m)
    for (int q = 0; q < kNumQualities; ++q)
    {
      auto e = std::make_unique<Engine>();
      e->prepare(48000.0);
      setDefaults(*e);
      e->setParam(mode, float(m));
      e->setParam(quality, float(q));
      e->setParam(dryWet, 100.f);
      if (m == kLooping) e->setParam(position, 20.f);
      e->reset();
      const auto st = run(*e, 48000.0, 6.0, false);
      std::printf("  %-14s %-14s rms %6.1f dB  peak %6.1f dB  buffer %.2f s%s\n", modeName(m), qualityName(q),
                  db(st.rms), db(st.peak), Engine::bufferSeconds(q), st.finite ? "" : "  NaN!");
      CHECK(st.finite, "non finite output (%s, %s)", modeName(m), qualityName(q));
      CHECK(st.rms > 0.003, "silent output (%s, %s)", modeName(m), qualityName(q));
      CHECK(st.peak < 2.0, "output too hot (%s, %s)", modeName(m), qualityName(q));
      CHECK(e->underruns() == 0, "underruns (%s, %s)", modeName(m), qualityName(q));
    }

  // --- mode / quality switches while running ------------------------------
  {
    auto e = std::make_unique<Engine>();
    e->prepare(48000.0);
    setDefaults(*e);
    e->setParam(dryWet, 100.f);
    bool ok = true;
    Source s(48000.0);
    for (int k = 0; k < 16; ++k)
    {
      e->setParam(mode, float(k % kNumModes));
      e->setParam(quality, float((k / 3) % kNumQualities));
      ok = ok && run(*e, 48000.0, 0.4, false, &s).finite;
    }
    std::printf("\nmode / quality switched 16 times while running: %s\n", ok ? "finite" : "NaN!");
    CHECK(ok, "non finite output after switching");
    CHECK(e->underruns() == 0, "underruns after switching");
  }

  // --- freeze --------------------------------------------------------------
  {
    auto e = std::make_unique<Engine>();
    e->prepare(48000.0);
    setDefaults(*e);
    e->setParam(dryWet, 100.f);
    e->reset();
    run(*e, 48000.0, 3.0, false);
    const auto open = run(*e, 48000.0, 3.0, true); // input stops: the cloud empties
    e->reset();
    run(*e, 48000.0, 3.0, false);
    e->setParam(freeze, 1.f);
    const auto frozen = run(*e, 48000.0, 3.0, true); // frozen: the buffer keeps playing
    std::printf("\nfreeze: input stopped, rms of the wet output %.1f dB open, %.1f dB frozen\n", db(open.rms),
                db(frozen.rms));
    CHECK(open.rms < 1e-4, "the cloud does not empty when the input stops");
    CHECK(frozen.rms > 0.003, "FREEZE does not hold the buffer");
  }

  // --- trigger ---------------------------------------------------------------
  {
    auto e = std::make_unique<Engine>();
    e->prepare(48000.0);
    setDefaults(*e);
    e->setParam(dryWet, 100.f);
    e->setParam(density, 50.f); // noon: no grain on its own
    e->setParam(size, 80.f);
    e->reset();
    Source s(48000.0);
    run(*e, 48000.0, 2.0, false, &s);
    const auto idle = run(*e, 48000.0, 0.5, false, &s);
    e->trigger();
    const auto fired = run(*e, 48000.0, 0.3, false, &s);
    std::printf("trigger at DENSITY noon: rms %.1f dB idle, %.1f dB after a trigger\n", db(idle.rms), db(fired.rms));
    CHECK(idle.rms < 1e-3, "grains without trigger at DENSITY noon");
    CHECK(fired.rms > 3.0 * idle.rms + 1e-3, "TRIGGER does not fire a grain");
  }

  // --- CPU -----------------------------------------------------------------
  std::printf("\nCPU at 48 kHz, 10 s of audio, %% of one core\n");
  for (int m = 0; m < kNumModes; ++m)
  {
    auto e = std::make_unique<Engine>();
    e->prepare(48000.0);
    setDefaults(*e);
    e->setParam(mode, float(m));
    e->setParam(dryWet, 100.f);
    e->setParam(density, 90.f);
    e->setParam(reverb, 50.f);
    e->setParam(feedback, 30.f);
    e->reset();
    const auto t0 = std::chrono::steady_clock::now();
    run(*e, 48000.0, 10.0, false);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  %-14s %5.2f %%\n", modeName(m), 100.0 * s / 10.0);
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
