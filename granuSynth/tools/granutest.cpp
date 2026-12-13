// GranuSynth self test: DSP blocks, granular and spectral engines, modulation
// matrix, MPE, sample database, loading, presets, DAW state, CPU.
//   granu_test
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "PluginProcessor.h"
#include "dsp/Engine.h"

using namespace granu;

static int failures = 0;
static void check(bool ok, const juce::String& what)
{
  std::printf("%-70s %s\n", what.toRawUTF8(), ok ? "ok" : "FAIL");
  failures += ok ? 0 : 1;
}

static std::unique_ptr<SampleData> sines(std::vector<std::pair<double, float>> partials, double sr, double secs)
{
  const size_t n = size_t(sr * secs);
  std::vector<float> l(n, 0.f);
  for (size_t i = 0; i < n; ++i)
    for (auto [hz, a] : partials) l[i] += a * float(std::sin(6.283185307179586 * hz * double(i) / sr));
  auto s = SampleData::build(std::move(l), {}, 1, sr, "test", "test");
  s->seq = 1;
  return s;
}

// amplitude of one frequency (Goertzel)
static double amplitudeAt(const std::vector<double>& x, double hz, double sr)
{
  const double w = 6.283185307179586 * hz / sr, c = 2.0 * std::cos(w);
  double s1 = 0.0, s2 = 0.0;
  for (float v : x)
  {
    const double s0 = double(v) + c * s1 - s2;
    s2 = s1;
    s1 = s0;
  }
  const double re = s1 - s2 * std::cos(w), im = s2 * std::sin(w);
  return 2.0 * std::sqrt(re * re + im * im) / double(x.size());
}

static double rms(const std::vector<double>& x)
{
  double s = 0.0;
  for (float v : x) s += double(v) * v;
  return std::sqrt(s / double(std::max<size_t>(1, x.size())));
}

static double dominant(const std::vector<double>& x, double sr)
{
  double best = 0.0, bestHz = 0.0;
  for (double hz = 100.0; hz < 4000.0; hz *= 1.003)
    if (const double a = amplitudeAt(x, hz, sr); a > best)
    {
      best = a;
      bestHz = hz;
    }
  return bestHz;
}

struct Rig
{
  std::unique_ptr<Engine> eng = std::make_unique<Engine>();
  float sr = 48000.f;
  bool finite = true;
  Rig()
  {
    eng->prepare(sr);
    eng->setParam(revMix, 0.f);
    eng->setParam(dlyMix, 0.f);
    eng->setParam(drift, 0.f);
    eng->setParam(cvNoise, 0.f);
    eng->setParam(cutoff, 100.f);
    eng->setParam(reso, 0.f);
    eng->setParam(drive, 0.f);
    eng->setParam(pitchSpray, 0.f);
    for (int s = 0; s < kNumSources; ++s)
      for (int d = 0; d < kNumDests; ++d) eng->setParam(modParam(s, d), 0.f);
  }
  std::vector<double> run(float seconds, std::vector<double>* right = nullptr)
  {
    const int n = int(seconds * sr);
    std::vector<double> L(static_cast<size_t>(n)), R(static_cast<size_t>(n));
    for (int pos = 0; pos < n; pos += 256)
    {
      const int len = std::min(256, n - pos);
      eng->process(L.data() + pos, R.data() + pos, len);
    }
    for (size_t i = 0; i < L.size(); ++i) finite = finite && std::isfinite(L[i]) && std::isfinite(R[i]);
    if (right) *right = R;
    return L;
  }
};

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;

  // --------------------------------------------------------------------------
  std::printf("-- DSP blocks\n");
  {
    HalfbandInterpolator up;
    HalfbandDecimator down;
    up.design(47, 9.0);
    down.design(47, 9.0);
    std::vector<double> x(4800), y(9600), z(4800);
    for (size_t i = 0; i < x.size(); ++i) x[i] = std::sin(6.283185307179586 * 1000.0 * double(i) / 48000.0);
    up.process(x.data(), y.data(), int(x.size()));
    down.process(y.data(), z.data(), int(x.size()));
    // the chain delays by a fractional number of samples: compare with the
    // analytic sine at every half sample delay
    double best = 1e9;
    for (int d2 = 0; d2 < 160; ++d2)
    {
      const double d = 0.5 * d2;
      double e = 0.0;
      for (size_t i = 200; i < 4000; ++i)
        e += std::pow(double(z[i]) - std::sin(6.283185307179586 * 1000.0 * (double(i) - d) / 48000.0), 2.0);
      best = std::min(best, e);
    }
    const double errDb = 10.0 * std::log10(best / 3800.0 / 0.5);
    check(errDb < -60.0, "x2 interpolator + decimator round trip (error " + juce::String(errDb, 1) + " dB)");
  }
  {
    auto lo = sines({{1000.0, 0.8f}}, 44100.0, 1.0);
    auto hi = sines({{18000.0, 0.8f}}, 44100.0, 1.0);
    auto peakOf = [](const SampleData& s, int level) {
      float m = 0.f;
      for (int64_t i = 1000; i < s.levelLength(level) - 1000; ++i) m = std::max(m, std::abs(s.data(level, 0)[i]));
      return m;
    };
    check(std::abs(peakOf(*lo, 1) - 0.8f) < 0.02f && std::abs(peakOf(*lo, 2) - 0.8f) < 0.03f,
          "mip levels keep a 1 kHz sine (" + juce::String(peakOf(*lo, 1), 3) + ", " + juce::String(peakOf(*lo, 2), 3) + ")");
    check(peakOf(*hi, 1) < 0.8f * 0.01f, "mip level 1 removes 18 kHz (alias-free pitched grains): "
                                           + juce::String(20.0 * std::log10(peakOf(*hi, 1) / 0.8 + 1e-9), 1) + " dB");
    check(std::abs(lo->normGain * 0.8f - 0.891f) < 0.01f, "normalisation to -1 dBFS");
  }
  {
    double w[kWinSize + 1];
    fillGrainWindow(0.0, 0.0, w);
    check(w[0] == 0.0 && w[kWinSize] == 0.0 && std::abs(windowAt(w, 0.5) - 1.0) < 1e-6, "raised cosine window");
    fillGrainWindow(-1.0, 0.0, w);
    int peak = 0;
    for (int i = 0; i <= kWinSize; ++i)
      if (w[i] > w[peak]) peak = i;
    check(peak < kWinSize / 8, "window tilt left: percussive grain");
    fillGrainWindow(0.0, 1.0, w);
    check(windowAt(w, 0.2) > 0.95, "window curve +100: square-ish");
  }

  // --------------------------------------------------------------------------
  std::printf("-- granular engine\n");
  auto a440 = sines({{440.0, 0.5f}}, 44100.0, 4.0);
  {
    Rig r;
    r.eng->setSample(a440.get());
    r.eng->setParam(rootKey, 69.f);
    auto silent = r.run(0.5f);
    check(rms(silent) < 1e-7, "silent without a MIDI note");
    r.eng->noteOn(0, 69, 0.9f);
    auto x = r.run(1.f);
    std::vector<double> tail(x.begin() + 24000, x.end());
    check(rms(tail) > 0.02, "sounds with a note (rms " + juce::String(rms(tail), 3) + ")");
    check(std::abs(dominant(tail, 48000.0) - 440.0) < 4.0,
          "root key A4 plays the sample pitch (" + juce::String(dominant(tail, 48000.0), 1) + " Hz, 44.1 kHz file)");
    const int grains = r.eng->live.activeGrains.load();
    const float density = grainHz(r.eng->getParam(grainRate)) * grainSeconds(r.eng->getParam(grainSize));
    check(std::abs(float(grains) - density) <= std::max(2.f, density * 0.5f),
          "grains playing ~ density = rate x size (" + juce::String(grains) + " vs " + juce::String(density, 1) + ")");
    r.eng->noteOff(0, 69);
    r.eng->noteOn(0, 81, 0.9f);
    auto y = r.run(1.f);
    std::vector<double> t2(y.begin() + 24000, y.end());
    check(std::abs(dominant(t2, 48000.0) - 880.0) < 8.0, "an octave up (" + juce::String(dominant(t2, 48000.0), 1) + " Hz)");
    r.eng->allNotesOff();
    r.eng->setParam(revMix, 0.f);
    r.run(6.f);
    auto after = r.run(0.5f);
    check(rms(after) < 1e-5, "silent again after the release");
    check(r.finite, "audio finite");
  }
  {
    // direction: all grains reversed still give the pitch
    Rig r;
    r.eng->setSample(a440.get());
    r.eng->setParam(rootKey, 69.f);
    r.eng->setParam(direction, 0.f);
    r.eng->noteOn(0, 69, 0.9f);
    auto x = r.run(1.f);
    std::vector<double> tail(x.begin() + 24000, x.end());
    check(std::abs(dominant(tail, 48000.0) - 440.0) < 4.0 && rms(tail) > 0.02, "reverse grains");
  }

  // --------------------------------------------------------------------------
  std::printf("-- tempo synced grains\n");
  {
    auto synced = [&](double bpm, int div, double startBeat, bool playing, float seconds, double& phaseErr) {
      Rig r;
      r.eng->setSample(a440.get());
      r.eng->setParam(grainSync, 1.f);
      r.eng->setParam(grainDiv, float(div));
      r.eng->setTransport(playing, bpm, startBeat);
      r.run(0.1f);
      r.eng->noteOn(0, 60, 0.8f); // off the grid: the first grain comes with the note
      r.run(0.37f);
      r.eng->noteOn(0, 67, 0.8f); // a second voice, later
      const uint64_t before0 = r.eng->voice(0).spawnCount, before1 = r.eng->voice(1).spawnCount;
      r.run(seconds);
      phaseErr = 0.0;
      const double d = grainDivBeats(div);
      for (int v = 0; v < 2; ++v)
      {
        const double b = r.eng->voice(v).lastSpawnBeat / d;
        phaseErr = std::max(phaseErr, std::abs(b - std::round(b)) * d);
      }
      return std::make_pair(r.eng->voice(0).spawnCount - before0, r.eng->voice(1).spawnCount - before1);
    };
    double err = 0.0;
    const double beatSample = 120.0 / 60.0 / 48000.0;
    auto [a, b] = synced(120.0, 10, 0.0, true, 2.f, err); // 1/16 at 120 BPM: 8 grains / s
    check(std::abs(double(a) - 16.0) <= 1.0 && std::abs(double(b) - 16.0) <= 1.0,
          "1/16 at 120 BPM: " + juce::String(int(a)) + " and " + juce::String(int(b)) + " grains in 2 s (16)");
    check(err <= 1.5 * beatSample, "grains on the song grid, both voices (error " + juce::String(err / beatSample, 2) + " sample)");
    auto [c, d2] = synced(93.0, 6, 13.37, true, 3.f, err); // 1/4T at 93 BPM from bar 4
    const double expect = 3.0 * 93.0 / 60.0 / (2.0 / 3.0);
    check(std::abs(double(c) - expect) <= 1.0, "1/4T at 93 BPM: " + juce::String(int(c)) + " grains (" + juce::String(expect, 1) + ")");
    check(err <= 1.5 * 93.0 / 60.0 / 48000.0, "triplets on the grid from a song position");
    auto [e, f] = synced(140.0, 7, 0.0, false, 2.f, err); // transport stopped: free running at the host tempo
    check(std::abs(double(e) - 2.0 * 140.0 / 60.0 / 0.5) <= 1.0, "transport stopped: still at the tempo (" + juce::String(int(e)) + " grains)");
    (void)b;
    (void)d2;
    (void)f;
    // the RATE column steps through the divisions
    Rig r;
    r.eng->setSample(a440.get());
    r.eng->setParam(grainSync, 1.f);
    r.eng->setParam(grainDiv, 7.f); // 1/8
    r.eng->setParam(modParam(kSrcModWheel, kDstRate), 100.f);
    r.eng->setParam(modParam(kSrcModWheel, kDstPosition), 0.f);
    r.eng->setTransport(true, 120.0, 0.0);
    r.eng->controller(0, 1, 3.f / 17.f); // + 3 divisions: 1/16
    r.eng->noteOn(0, 60, 0.8f);
    r.run(0.2f);
    const auto s0 = r.eng->voice(0).spawnCount;
    r.run(2.f);
    check(std::abs(double(r.eng->voice(0).spawnCount - s0) - 16.0) <= 1.0,
          "mod wheel > rate steps 1/8 -> 1/16 (" + juce::String(int(r.eng->voice(0).spawnCount - s0)) + " grains in 2 s)");
  }

  // --------------------------------------------------------------------------
  std::printf("-- tempo synced LFOs and scan\n");
  {
    const double bps = 2.0 / 48000.0; // 120 BPM, beats per sample
    {
      // LFO without KEY: locked to the song position (saw: value = 2 phase - 1)
      Rig r;
      r.eng->setSample(a440.get());
      r.eng->setParam(lfo1Shape, float(kLfoSaw));
      r.eng->setParam(lfo1Sync, 1.f);
      r.eng->setParam(lfo1Div, 4.f); // 1 bar
      r.eng->setTransport(true, 120.0, 2.0);
      r.eng->noteOn(0, 60, 0.8f);
      r.run(0.8f);
      const double beat = 2.0 + (38400.0 - 32.0) * bps;
      const double expect = 2.0 * (beat / 4.0 - std::floor(beat / 4.0)) - 1.0;
      const float got = r.eng->voice(0).src[kSrcLfo1];
      check(std::abs(got - expect) < 0.005, "LFO 1 bar locked to the song position (" + juce::String(got, 3) + " / "
                                                + juce::String(expect, 3) + ")");
    }
    {
      // LFO with KEY: restarts at the note, 1/4 at 120 BPM = 2 Hz
      Rig r;
      r.eng->setSample(a440.get());
      r.eng->setParam(lfo1Shape, float(kLfoSaw));
      r.eng->setParam(lfo1Sync, 1.f);
      r.eng->setParam(lfo1Div, 9.f); // 1/4
      r.eng->setParam(lfo1Key, 1.f);
      r.eng->setTransport(true, 120.0, 0.77);
      r.run(0.1f);
      r.eng->noteOn(0, 60, 0.8f);
      r.run(6144.f / 48000.f);
      const float got = r.eng->voice(0).src[kSrcLfo1];
      const double expect = 2.0 * (6144.0 * bps) - 1.0;
      check(std::abs(got - expect) < 0.005, "LFO 1/4 restarted by the note at the tempo (" + juce::String(got, 3) + " / "
                                                + juce::String(expect, 3) + ")");
    }
    auto scanRig = [&](int keyMode, float scanKnob, double& playhead) {
      Rig r;
      r.eng->setSample(a440.get());
      r.eng->setParam(position, 0.f);
      r.eng->setParam(spray, 0.f);
      r.eng->setParam(scan, scanKnob);
      r.eng->setParam(scanTempo, 1.f);
      r.eng->setParam(scanDiv, 9.f); // the whole sample in 1 bar
      r.eng->setParam(scanSync, float(keyMode));
      r.eng->setTransport(true, 120.0, 1.0);
      r.run(0.25f);
      r.eng->noteOn(0, 60, 0.8f);
      r.run(0.5f);
      playhead = r.eng->voice(0).playhead;
    };
    double ph = 0.0;
    const double last = 1.0 + (36000.0 - 32.0) * bps; // song position of the last block
    scanRig(kScanFree, 0.f, ph);
    check(std::abs(ph - (last / 4.0 - std::floor(last / 4.0))) < 1e-3,
          "scan 1 bar locked to the song position (" + juce::String(ph, 4) + ")");
    scanRig(kScanFree, -10.f, ph);
    check(std::abs(ph - (1.0 - (last / 4.0 - std::floor(last / 4.0)))) < 1e-3,
          "scan synced backwards with SCAN < 0 (" + juce::String(ph, 4) + ")");
    scanRig(kScanKey, 0.f, ph);
    check(std::abs(ph - (last - 1.5) / 4.0) < 1e-3, "scan synced, restarted by the note (" + juce::String(ph, 4) + ")");
  }

  // --------------------------------------------------------------------------
  std::printf("-- modulation matrix / MPE\n");
  {
    Rig r;
    r.eng->setSample(a440.get());
    r.eng->setParam(position, 20.f);
    r.eng->setParam(spray, 0.f);
    r.eng->setParam(modParam(kSrcModWheel, kDstPosition), 50.f);
    r.eng->noteOn(0, 60, 0.8f);
    r.run(0.3f);
    const float before = r.eng->live.dst[kDstPosition].load();
    r.eng->controller(0, 1, 1.f); // mod wheel up
    r.run(0.5f);
    const float after = r.eng->live.dst[kDstPosition].load();
    double mean = 0.0;
    const int n = r.eng->live.grainCount.load();
    for (int i = 0; i < n; ++i) mean += r.eng->live.grainPos[size_t(i)].load();
    mean /= std::max(1, n);
    check(std::abs(before - 0.2f) < 0.01f && std::abs(after - 0.7f) < 0.01f,
          "mod wheel > position +50: 20% -> " + juce::String(after * 100.f, 1) + "%");
    check(std::abs(mean - 0.7) < 0.05, "grains play around the modulated position (" + juce::String(mean * 100.0, 1) + "%)");
  }
  {
    Rig r;
    r.eng->setSample(a440.get());
    r.eng->setParam(playMode, float(kPlayMpe));
    r.eng->setParam(rootKey, 69.f);
    r.run(0.05f);
    r.eng->noteOn(1, 69, 0.8f); // MPE channel 2
    r.eng->noteOn(2, 69, 0.8f); // MPE channel 3, same key
    r.eng->channelPressure(1, 1.f);
    r.eng->controller(2, 74, 0.75f);
    r.eng->pitchBend(2, 12.f / 48.f); // +12 st on channel 3 only
    r.run(0.4f);
    const Voice* va = nullptr;
    const Voice* vb = nullptr;
    for (int i = 0; i < Engine::kMaxVoices; ++i)
    {
      const auto& v = r.eng->voice(i);
      if (v.isFree()) continue;
      if (v.channel == 1) va = &v;
      if (v.channel == 2) vb = &v;
    }
    check(va != nullptr && vb != nullptr, "MPE: same key on two channels = two voices");
    if (va && vb)
    {
      check(va->src[kSrcPressure] > 0.95f && vb->src[kSrcPressure] < 0.05f, "MPE pressure (Z) is per note");
      check(vb->src[kSrcTimbre] > 0.7f && va->src[kSrcTimbre] < 0.05f, "MPE timbre (Y, CC74) is per note");
      check(std::abs(vb->src[kSrcBend] - 0.25f) < 0.01f && std::abs(va->src[kSrcBend]) < 0.01f, "MPE bend (X) is per note");
    }
    r.eng->noteOff(1, 69);
    r.run(0.2f);
    int held = 0;
    for (int i = 0; i < Engine::kMaxVoices; ++i) held += r.eng->voice(i).keyHeld ? 1 : 0;
    check(held == 1, "MPE note off releases only its channel");
    // the bent voice plays an octave up
    r.eng->allNotesOff();
    r.run(5.f);
    r.eng->pitchBend(3, 12.f / 48.f);
    r.eng->noteOn(3, 69, 0.8f);
    auto x = r.run(1.f);
    std::vector<double> tail(x.begin() + 24000, x.end());
    check(std::abs(dominant(tail, 48000.0) - 880.0) < 8.0,
          "MPE bend +12 st on its channel (" + juce::String(dominant(tail, 48000.0), 1) + " Hz)");
  }

  // --------------------------------------------------------------------------
  std::printf("-- spectral engine\n");
  {
    Rig r;
    r.eng->setSample(a440.get());
    r.eng->setParam(engine, float(kEngineSpectral));
    r.eng->setParam(rootKey, 69.f);
    r.eng->setParam(spray, 0.f);
    r.eng->noteOn(0, 69, 0.9f);
    auto x = r.run(1.f);
    std::vector<double> tail(x.begin() + 24000, x.end());
    const double f0 = dominant(tail, 48000.0);
    check(std::abs(f0 - 440.0) < 4.0 && rms(tail) > 0.02,
          "phase vocoder keeps the pitch (" + juce::String(f0, 1) + " Hz, rms " + juce::String(rms(tail), 3) + ")");
    // the sine level is kept (0.5 normalised to 0.891, through the voice)
    r.eng->allNotesOff();
    r.run(5.f);
    r.eng->noteOn(0, 76, 0.9f); // + a fifth, time kept
    auto y = r.run(1.f);
    std::vector<double> t2(y.begin() + 24000, y.end());
    const double f1 = dominant(t2, 48000.0);
    check(std::abs(f1 - 659.3) < 6.0, "spectral pitch shift a fifth up (" + juce::String(f1, 1) + " Hz)");
    const double ratio = 20.0 * std::log10(rms(t2) / rms(tail));
    check(std::abs(ratio) < 3.0, "level kept when shifting (" + juce::String(ratio, 1) + " dB)");
    check(r.finite, "audio finite");
  }
  {
    auto two = sines({{440.0, 0.6f}, {1100.0, 0.06f}}, 44100.0, 4.0); // 1100 Hz: not a harmonic the analog stage makes
    auto measure = [&](float thr) {
      Rig r;
      r.eng->setSample(two.get());
      r.eng->setParam(engine, float(kEngineSpectral));
      r.eng->setParam(rootKey, 69.f);
      r.eng->setParam(spray, 0.f);
      r.eng->setParam(threshold, thr);
      r.eng->noteOn(0, 69, 0.9f);
      auto x = r.run(1.f);
      std::vector<double> tail(x.begin() + 24000, x.end());
      return amplitudeAt(tail, 1100.0, 48000.0) / std::max(1e-9, amplitudeAt(tail, 440.0, 48000.0));
    };
    const double open = measure(0.f), closed = measure(90.f);
    check(20.0 * std::log10(closed / open) < -20.0,
          "amp threshold removes the weak partial (" + juce::String(20.0 * std::log10(closed / open), 1) + " dB)");
  }
  {
    bool ok = true;
    for (int o = 0; o < 5; ++o)
    {
      Rig r;
      r.eng->setSample(a440.get());
      r.eng->setParam(engine, float(kEngineSpectral));
      r.eng->setParam(fftSize, float(o));
      r.eng->setParam(freeze, 80.f);
      r.eng->setParam(phaseSmear, 40.f);
      r.eng->setParam(ampSmear, 40.f);
      r.eng->setParam(specBend, 30.f);
      r.eng->setParam(fold, 20.f);
      r.eng->setParam(formantLock, 1.f);
      r.eng->setParam(formant, 5.f);
      r.eng->setParam(specDepth, 60.f);
      r.eng->noteOn(0, 64, 0.9f);
      r.eng->noteOn(0, 67, 0.9f);
      auto x = r.run(0.6f);
      ok = ok && r.finite && rms(x) > 1e-4;
    }
    check(ok, "every FFT size with all spectral processes: finite, sounding");
  }
  {
    // sample swap while playing
    Rig r;
    auto other = sines({{220.0, 0.4f}}, 48000.0, 0.5);
    r.eng->setSample(a440.get());
    for (int n = 60; n < 68; ++n) r.eng->noteOn(0, n, 0.8f);
    r.run(0.3f);
    r.eng->setSample(other.get());
    r.run(0.3f);
    r.eng->setParam(engine, float(kEngineSpectral));
    r.run(0.3f);
    r.eng->setSample(nullptr);
    r.run(0.1f);
    r.eng->setSample(a440.get());
    auto x = r.run(0.3f);
    check(r.finite && rms(x) > 1e-3, "sample swaps / engine change while playing");
  }

  // --------------------------------------------------------------------------
  std::printf("-- CPU (8 voices, analog stage 2x)\n");
  {
    auto cpu = [&](int eng, int ord, const char* what) {
      Rig r;
      r.eng->setSample(a440.get());
      r.eng->setParam(engine, float(eng));
      r.eng->setParam(fftSize, float(ord));
      r.eng->setParam(grainRate, 80.f); // ~100 Hz
      r.eng->setParam(grainSize, 50.f); // ~160 ms -> 16 grains / voice
      r.eng->setParam(revMix, 30.f);
      for (int n = 0; n < 8; ++n) r.eng->noteOn(0, 55 + n * 3, 0.8f);
      const auto t0 = std::chrono::steady_clock::now();
      r.run(4.f);
      const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      check(secs / 4.0 < 0.5, juce::String(what) + ": " + juce::String(secs / 4.0 * 100.0, 1) + " % of real time");
    };
    cpu(kEngineGranular, 2, "granular, 16 grains per voice");
    cpu(kEngineSpectral, 2, "spectral FFT 2048");
    cpu(kEngineSpectral, 4, "spectral FFT 8192");
  }

  // --------------------------------------------------------------------------
  std::printf("-- sample database / processor\n");
  const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("granusynth_test_presets");
  tmp.deleteRecursively();
  setenv("GRANUSYNTH_PRESET_DIR", tmp.getFullPathName().toRawUTF8(), 1);
  setenv("GRANUSYNTH_SAMPLE_DIR", GRANU_DEFAULT_SAMPLE_DIR, 1);
  {
    GranuProcessor proc;
    for (int i = 0; i < 400 && proc.library.isScanning(); ++i) juce::Thread::sleep(50);
    int ok = 0, bad = 0;
    juce::File first, empty;
    for (int i = 0; i < proc.library.size(); ++i)
    {
      SampleLibrary::Entry e;
      proc.library.entry(i, e);
      if (e.ok)
      {
        ++ok;
        if (first == juce::File() && e.seconds > 2.0) first = e.file;
      }
      else
      {
        ++bad;
        empty = e.file;
      }
    }
    std::printf("  database: %d files, %d readable, %d unreadable (%s)\n", proc.library.size(), ok, bad,
                empty.getFileName().toRawUTF8());
    check(proc.library.size() > 0 && ok > 0, "sample database scanned");
    if (empty != juce::File()) check(!proc.loadSampleNow(empty) && proc.sampleError().isNotEmpty(),
                                     "an unreadable file is refused: " + proc.sampleError());

    check(proc.loadSampleNow(first), "loads " + first.getFileName());
    const auto* s = proc.currentSample();
    check(s != nullptr && s->length > 0 && s->peak > 0.f, "sample data built (" + juce::String(s ? s->seconds() : 0.0, 2) + " s)");

    proc.setPlayConfigDetails(0, 2, 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buf(2, 512);
    double sum = 0.0;
    bool finite = true;
    for (int b = 0; b < 200; ++b)
    {
      juce::MidiBuffer midi;
      if (b == 2) midi.addEvent(juce::MidiMessage::noteOn(2, 60, 0.9f), 0);
      if (b == 40) midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
      buf.clear();
      proc.processBlock(buf, midi);
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
        {
          finite = finite && std::isfinite(buf.getSample(c, i));
          sum += double(buf.getSample(c, i)) * buf.getSample(c, i);
        }
    }
    check(finite && sum > 1.0, "processor plays the loaded sample (MPE note + mod wheel)");

    // 64 bit host buffers: two fresh processors given the same history render
    // the same signal, float = the 64 bit render rounded
    {
      auto renderFresh = [&](auto& out) {
        using T = typename std::remove_reference_t<decltype(out)>::value_type;
        GranuProcessor p2;
        p2.loadSampleNow(first);
        p2.setPlayConfigDetails(0, 2, 48000.0, 512);
        p2.prepareToPlay(48000.0, 512);
        juce::AudioBuffer<T> b2(2, 512);
        for (int b = 0; b < 60; ++b)
        {
          juce::MidiBuffer midi;
          if (b == 2) midi.addEvent(juce::MidiMessage::noteOn(2, 60, 0.9f), 0);
          b2.clear();
          p2.processBlock(b2, midi);
          for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i) out.push_back(b2.getSample(c, i));
        }
        return p2.supportsDoublePrecisionProcessing();
      };
      std::vector<float> f32;
      std::vector<double> f64;
      renderFresh(f32);
      const bool dbl = renderFresh(f64);
      double e = 0.0, energy = 0.0;
      bool fin = true;
      for (size_t i = 0; i < f64.size(); ++i)
      {
        fin = fin && std::isfinite(f64[i]);
        e = std::max(e, std::abs(double(f32[i]) - f64[i]));
        energy += f64[i] * f64[i];
      }
      check(dbl && fin && energy > 0.1, "processor renders 64 bit host buffers");
      check(e < 1e-6, "float host path = 64 bit render rounded (max diff " + juce::String(e, 9) + ")");
      // a host block larger than announced: the float scratch grows
      juce::AudioBuffer<float> big(2, 2048);
      juce::MidiBuffer none;
      big.clear();
      proc.processBlock(big, none);
      bool bigFinite = true;
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 2048; ++i) bigFinite = bigFinite && std::isfinite(big.getSample(c, i));
      check(bigFinite, "float block larger than announced");
    }

    // async loading of the next readable file, garbage collection of old samples
    juce::File second;
    for (int i = proc.library.size() - 1; i >= 0 && second == juce::File(); --i)
    {
      SampleLibrary::Entry e;
      proc.library.entry(i, e);
      if (e.ok && e.file != first && e.seconds < 30.0) second = e.file;
    }
    proc.loadSampleAsync(second);
    for (int i = 0; i < 400 && (proc.sampleLoading() || proc.sampleFile() != second); ++i)
    {
      juce::Thread::sleep(20);
      proc.pumpLoader();
    }
    check(proc.sampleFile() == second, "background loading: " + second.getFileName());
    for (int k = 0; k < 3; ++k)
    {
      juce::MidiBuffer midi;
      proc.processBlock(buf, midi);
      proc.loadSampleNow(k % 2 ? first : second);
      proc.processBlock(buf, midi);
    }
    proc.processBlock(buf, *std::make_unique<juce::MidiBuffer>());
    proc.loadSampleNow(second);
    juce::MidiBuffer none;
    proc.processBlock(buf, none);
    proc.loadSampleNow(first);
    check(proc.poolSize() <= 2, "old samples are freed (pool " + juce::String(proc.poolSize()) + ")");

    // presets carry the sample
    proc.set(position, 42.f);
    proc.set(modParam(kSrcPressure, kDstFreeze), -33.f);
    const int idx = proc.savePreset("Test Grains");
    check(idx >= 0 && tmp.getChildFile("Test Grains.granupreset").existsAsFile(), "preset saved");
    proc.loadSampleNow(second);
    proc.initSound();
    check(std::abs(proc.get(position) - 30.f) < 0.01f, "INIT resets the parameters");
    proc.loadProgram(idx);
    check(std::abs(proc.get(position) - 42.f) < 0.01f && std::abs(proc.get(modParam(kSrcPressure, kDstFreeze)) + 33.f) < 0.01f,
          "preset brings back parameters and matrix");
    check(proc.sampleFile() == first, "preset brings back its sample");
    check(!proc.isPresetModified(), "not modified after loading");
    check(!proc.replacePreset(0) && !proc.deletePreset(0), "factory programs protected");

    juce::MemoryBlock state;
    proc.getStateInformation(state);
    {
      GranuProcessor restored;
      restored.setStateInformation(state.getData(), int(state.getSize()));
      check(restored.sampleFile() == first, "DAW state restores the sample");
      check(std::abs(restored.get(position) - 42.f) < 0.01f, "DAW state restores the parameters");
      check(restored.getCurrentProgram() == restored.presets.indexOf("Test Grains"), "DAW state restores the preset");
    }
    // always fully analog: no host parameter, and the value of an old preset
    // or DAW project (here 50, then 0) changes nothing
    {
      check(proc.apvts.getParameter("analog") == nullptr, "no Analog parameter for the host");
      const auto file = tmp.getChildFile("Test Grains.granupreset");
      const auto text = file.loadFileAsString();
      const auto old = text.replace("id=\"analog\" value=\"100.0000\"", "id=\"analog\" value=\"50.0000\"");
      check(old != text && file.replaceWithText(old), "(an old preset with Analog 50)");
      proc.presets.rescan();
      proc.loadProgram(proc.presets.indexOf("Test Grains"));
      check(proc.get(analog) == 100.f && !proc.isPresetModified(), "old preset with Analog 50: plays at 100, not modified");
      auto play = [&](float value) {
        auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), int(state.getSize()));
        auto* e = xml->createNewChildElement("PARAM");
        e->setAttribute("id", "analog");
        e->setAttribute("value", double(value));
        juce::MemoryBlock m;
        juce::AudioProcessor::copyXmlToBinary(*xml, m);
        GranuProcessor q;
        q.setStateInformation(m.getData(), int(m.getSize()));
        q.prepareToPlay(48000.0, 512);
        std::vector<float> out;
        juce::AudioBuffer<float> b(2, 512);
        for (int k = 0; k < 60; ++k)
        {
          juce::MidiBuffer midi;
          if (k == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
          b.clear();
          q.processBlock(b, midi);
          out.insert(out.end(), b.getReadPointer(0), b.getReadPointer(0) + 512);
        }
        return out;
      };
      const auto full = play(100.f);
      float peak = 0.f;
      for (float v : full) peak = std::max(peak, std::abs(v));
      check(peak > 1e-4f && play(0.f) == full, "old project with Analog 0: same sound as 100, to the sample");
    }
    check(proc.deletePreset(proc.presets.indexOf("Test Grains")), "user preset deleted");
  }
  tmp.deleteRecursively();

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL OK", failures, failures == 1 ? "" : "s");
  return failures;
}
