// Checks that the drawn curves are played like they should: rate, modes,
// depth, triggers, tempo sync, stepped faders.
//   meta_curvetest   (exit code = number of failures)
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/Presets.h"
#include "dsp/Tuning.h"

using namespace meta;

namespace
{
int failures = 0;

void check(const char* what, float got, float want, float tol = 0.02f)
{
  const bool ok = std::abs(got - want) <= tol;
  failures += ok ? 0 : 1;
  std::printf("%-58s got %7.4f  want %7.4f  %s\n", what, got, want, ok ? "ok" : "FAIL");
}

// rate value giving hz (free rates)
float rateFor(float hz) { return kRateFreeMax * std::log(hz * 600.f) / std::log(40.f * 600.f); }

struct Rig
{
  std::unique_ptr<CurveTables> tables = std::make_unique<CurveTables>();
  std::unique_ptr<Engine> eng = std::make_unique<Engine>();
  float out[2][64]{};

  Rig()
  {
    float t[kCurveTable + 1];
    renderTable(makeShape(kShapeRampUp), t);
    for (int f = 0; f < kNumFaders; ++f) tables->store(f, t);
    eng->setCurves(tables.get());
  }
  void curve(int f, const CurvePoints& pts)
  {
    float t[kCurveTable + 1];
    renderTable(pts, t);
    tables->store(f, t);
  }
  void on(int f, int mode, int trig, float rate, float depth)
  {
    eng->setParam(curveParam(f, kCurveMode), float(mode));
    eng->setParam(curveParam(f, kCurveTrig), float(trig));
    eng->setParam(curveParam(f, kCurveRate), rate);
    eng->setParam(curveParam(f, kCurveDepth), depth);
  }
  void run(float seconds)
  {
    const int n = int(seconds * 48000.f);
    for (int done = 0; done < n; done += 64) eng->process(out[0], out[1], std::min(64, n - done));
  }
  float norm(int f) const { return eng->live.norm[size_t(f)].load(); }
  // the synth only sounds under a MIDI gate: a note is held from the start
  void start()
  {
    eng->prepare(48000.0);
    eng->noteOn(48, 0.8f);
  }
};
} // namespace

int main()
{
  const float r05 = rateFor(0.5f); // 2 s per cycle
  std::printf("rateHz(rateFor(0.5)) = %.4f Hz\n\n", rateHz(r05));

  {
    Rig r;
    r.on(aCutoff, kModeAbsolute, kTrigFree, r05, 100.f);
    r.start();
    r.run(0.5f);
    check("absolute, free, ramp 2 s: t = 0.5 s", r.norm(aCutoff), 0.25f);
    r.run(0.5f);
    check("absolute, free, ramp 2 s: t = 1.0 s", r.norm(aCutoff), 0.5f);
    r.run(1.25f);
    check("absolute, free, ramp 2 s: t = 2.25 s (looped)", r.norm(aCutoff), 0.125f);
  }
  {
    Rig r;
    r.eng->setParam(aCutoff, 75.f);
    r.on(aCutoff, kModeAbsolute, kTrigFree, r05, 50.f);
    r.start();
    r.run(0.5f);
    check("absolute, depth 50, fader 75: t = 0.5 s", r.norm(aCutoff), 0.75f + 0.5f * (0.25f - 0.75f));
  }
  {
    Rig r;
    r.eng->setParam(aCutoff, 75.f);
    r.on(aCutoff, kModeAbsolute, kTrigFree, r05, -100.f);
    r.start();
    r.run(0.5f);
    check("absolute, depth -100 (upside down): t = 0.5 s", r.norm(aCutoff), 0.75f);
  }
  {
    Rig r;
    r.eng->setParam(aRes, 50.f);
    r.on(aRes, kModeRelative, kTrigFree, r05, 60.f);
    r.start();
    r.run(1.5f);
    check("relative, depth 60, fader 50: t = 1.5 s", r.norm(aRes), 0.5f + 0.6f * (0.75f - 0.5f));
  }
  {
    Rig r;
    r.on(aFm, kModeAbsolute, kTrigOneShot, r05, 100.f);
    r.start();
    r.run(1.f);
    check("one-shot from the first note: t = 1 s", r.norm(aFm), 0.5f);
    r.run(2.f);
    check("one-shot holds its end: t = 3 s", r.norm(aFm), 1.f);
    r.eng->noteOn(60, 0.8f);
    r.run(0.5f);
    check("one-shot restarted by a note: 0.5 s after", r.norm(aFm), 0.25f);
  }
  {
    Rig r;
    r.on(aS1Lvl, kModeAbsolute, kTrigRetrig, r05, 100.f);
    r.start();
    r.run(1.7f);
    check("retrig: running since the first note (1.7 s)", r.norm(aS1Lvl), 0.85f);
    r.eng->noteOn(55, 0.8f);
    r.run(0.25f);
    check("retrig: 0.25 s after the note", r.norm(aS1Lvl), 0.125f);
    r.run(2.f);
    check("retrig: loops (2.25 s after)", r.norm(aS1Lvl), 0.125f);
  }
  {
    Rig r;
    r.on(aCutoff, kModeAbsolute, kTrigFree, kRateFreeMax + 6.5f, 100.f); // 1 bar
    r.start();
    r.eng->setTransport(true, 120.0, 2.0); // beat 2 of the bar
    r.run(0.01f);
    check("tempo sync 1 bar, song at beat 2", r.norm(aCutoff), 0.5f);
    r.eng->setTransport(true, 120.0, 7.0); // beat 3 of bar 2
    r.run(0.01f);
    check("tempo sync 1 bar, song at beat 7", r.norm(aCutoff), 0.75f);
  }
  {
    Rig r;
    r.on(revMix, kModeAbsolute, kTrigFree, r05, 100.f);
    r.start();
    r.run(1.f);
    check("global fader (reverb mix), free: t = 1 s", r.norm(revMix), 0.5f);
  }
  {
    Rig r;
    // chord progression drawn as 4 steps: Major, Minor, Sus4, Maj7
    CurvePoints steps;
    const float ch[4] = {3, 4, 5, 6};
    for (int k = 0; k < 4; ++k)
    {
      steps.push_back({float(k) / 4.f, ch[k] / 15.f, 0});
      steps.push_back({float(k + 1) / 4.f, ch[k] / 15.f, 0});
    }
    sanitize(steps);
    r.curve(resoChord, steps);
    r.on(resoChord, kModeAbsolute, kTrigFree, r05, 100.f);
    r.start();
    r.run(1.25f); // third step
    check("stepped fader (chord) on its 3rd step: Sus4", r.norm(resoChord) * 15.f, 5.f, 0.01f);
  }
  {
    // no MIDI gate: silence
    Rig r;
    r.eng->prepare(48000.0);
    r.run(1.f);
    float peak = 0.f;
    for (float v : r.out[0]) peak = std::max(peak, std::abs(v));
    check("no note held: silent output", peak, 0.f, 1e-6f);
    r.eng->noteOn(60, 0.8f);
    r.run(0.5f);
    peak = 0.f;
    for (float v : r.out[0]) peak = std::max(peak, std::abs(v));
    check("note held: sound (peak > 0.01)", peak > 0.01f ? 1.f : 0.f, 1.f, 0.f);
    r.eng->noteOff(60);
    r.run(4.f);
    peak = 0.f;
    for (float v : r.out[0]) peak = std::max(peak, std::abs(v));
    check("4 s after the note off: silent again (< -80 dB)", peak < 1e-4f ? 1.f : 0.f, 1.f, 0.f);
  }
  {
    // idle with every effect wide open and automated: still exact silence
    // (an out of range read once injected garbage that recirculated)
    Rig r;
    for (int id : {int(resoMix), int(dlyMix), int(revMix), int(dlyFb), int(revSize), int(distortion)})
      r.eng->setParam(id, 100.f);
    for (int f : {int(revSize), int(revMix), int(dlyTime), int(resoPitch), int(distortion)})
      r.on(f, kModeAbsolute, kTrigFree, rateFor(3.f), 100.f);
    r.eng->prepare(48000.0);
    float peak = 0.f;
    for (int b = 0; b < 20 * 48000 / 64; ++b)
    {
      r.eng->process(r.out[0], r.out[1], 64);
      for (int c = 0; c < 2; ++c)
        for (float v : r.out[c]) peak = std::max(peak, std::abs(v));
    }
    check("20 s idle, effects open and automated: silent", peak, 0.f, 0.f);
  }
  {
    // Evolver distortion: its noise gate cuts the end of the release tail
    // (dry: still audible), and the stage at 0 changes nothing
    auto tail = [](float dist, float* held) {
      Rig r;
      for (int id : {int(revMix), int(dlyMix), int(resoMix)}) r.eng->setParam(id, 0.f);
      r.eng->setParam(ampRelease, 70.f); // ~1 s to -60 dB
      r.eng->setParam(distortion, dist);
      r.eng->prepare(48000.0);
      auto peakOver = [&](float seconds) {
        float pk = 0.f;
        for (int b = 0; b < int(seconds * 48000.f) / 64; ++b)
        {
          r.eng->process(r.out[0], r.out[1], 64);
          for (int c = 0; c < 2; ++c)
            for (float v : r.out[c]) pk = std::max(pk, std::abs(v));
        }
        return pk;
      };
      r.eng->noteOn(60, 0.8f);
      *held = peakOver(0.5f);
      r.eng->noteOff(60);
      r.run(0.9f);
      return peakOver(0.1f);
    };
    float heldDry = 0.f, heldDist = 0.f;
    const float dry = tail(0.f, &heldDry), dist = tail(60.f, &heldDist);
    check("release tail 0.9 s after the note off, dry: audible (> -70 dB)", dry > 3e-4f ? 1.f : 0.f, 1.f, 0.f);
    check("same tail through the Evolver distortion: gated (< -100 dB)", dist < 1e-5f ? 1.f : 0.f, 1.f, 0.f);
    check("distortion 60 drives the held note harder (louder)", heldDist > 1.5f * heldDry ? 1.f : 0.f, 1.f, 0.f);
  }
  {
    // delay line read at the wrap point: a position just below 0 rounds to
    // the buffer size once wrapped, it must not read past the end
    std::vector<float> b(3001, 0.f);
    b[3000] = 1000.f; // sentinel past the end of a 3000 sample line
    check("cubic read at the wrap point stays inside the line", readHermite(b, 3000, -1e-6f), 0.f, 1e-3f);
  }
  {
    // microtuning: pitch really played (zero crossings of a pure sine)
    auto measure = [](int system, int root, int note) {
      Rig r;
      for (int id : {int(drift), int(aS2Lvl), int(aS3Lvl), int(bLevel), int(revMix), int(dlyMix), int(resoMix)})
        r.eng->setParam(id, 0.f);
      r.eng->setParam(aCutoff, 100.f);
      r.eng->setParam(aRes, 0.f);
      TuningTable table;
      buildTuning(system, root, "", "", table);
      r.eng->setTuningTable(table.data());
      r.eng->prepare(48000.0);
      r.eng->noteOn(note, 0.8f);
      r.run(0.5f);
      std::vector<float> x;
      for (int b = 0; b < 48000 / 64; ++b)
      {
        r.eng->process(r.out[0], r.out[1], 64);
        x.insert(x.end(), r.out[0], r.out[0] + 64);
      }
      double first = -1, last = -1;
      int count = 0;
      for (size_t i = 1; i < x.size(); ++i)
        if (x[i - 1] <= 0.f && x[i] > 0.f)
        {
          const double t = double(i - 1) + double(x[i - 1] / (x[i - 1] - x[i]));
          if (first < 0) first = t;
          last = t;
          ++count;
        }
      return float(double(count - 1) * 48000.0 / (last - first));
    };
    check("tuning 12-TET: E4 (Hz)", measure(kTun12Tet, 0, 64), 329.628f, 0.3f);
    check("tuning just 5-limit on C: E4 = 5/4 of C4 (Hz)", measure(kTunJust5, 0, 64), 327.032f, 0.3f);
    check("tuning just 5-limit on D: the root D4 keeps its pitch (Hz)", measure(kTunJust5, 2, 62), 293.665f, 0.3f);
    check("tuning 24-EDO: C#4 key = a quarter tone above C4 (Hz)", measure(kTun24Edo, 0, 61), 269.292f, 0.3f);
  }
  {
    // Resochord balance: no level loss from MIX 0 to MIX 100
    auto level = [](float mix) {
      Rig r;
      r.eng->setParam(revMix, 0.f);
      r.eng->setParam(resoMix, mix);
      r.start();
      r.run(2.f);
      double sum = 0.0;
      int n = 0;
      for (int b = 0; b < 2 * 48000 / 64; ++b)
      {
        r.eng->process(r.out[0], r.out[1], 64);
        for (int c = 0; c < 2; ++c)
          for (float v : r.out[c]) sum += double(v) * v;
        n += 128;
      }
      return float(10.0 * std::log10(sum / n));
    };
    const float l0 = level(0.f), l50 = level(50.f), l100 = level(100.f);
    check("Resochord MIX 50 vs MIX 0 (dB)", l50 - l0, 0.f, 1.5f);
    check("Resochord MIX 100 vs MIX 0 (dB)", l100 - l0, 0.f, 1.5f);
  }
  {
    // engine precision: the sound must not depend on the oversampling
    // setting (zero delay feedback filter), phases exact (double)
    auto pitchOf = [](int os, const std::function<void(Engine&)>& setup, int note) {
      Rig r;
      for (int id : {int(drift), int(cvNoise), int(abMix), int(revMix), int(dlyMix), int(resoMix), int(aS1Lvl),
                     int(aS2Lvl), int(aS3Lvl), int(aKeyTrack), int(aRes)})
        r.eng->setParam(id, 0.f);
      r.eng->setParam(oversampling, float(os));
      setup(*r.eng);
      r.eng->prepare(48000.0);
      r.eng->noteOn(note, 0.8f);
      r.run(0.5f);
      std::vector<float> x;
      for (int b = 0; b < 48000 / 64; ++b)
      {
        r.eng->process(r.out[0], r.out[1], 64);
        x.insert(x.end(), r.out[0], r.out[0] + 64);
      }
      double first = -1, last = -1;
      int count = 0;
      for (size_t i = 1; i < x.size(); ++i)
        if (x[i - 1] <= 0.f && x[i] > 0.f)
        {
          const double t = double(i - 1) + double(x[i - 1] / (x[i - 1] - x[i]));
          if (first < 0) first = t;
          last = t;
          ++count;
        }
      return count > 4 ? float(double(count - 1) * 48000.0 / (last - first)) : 0.f;
    };
    auto selfOsc = [](Engine& e) {
      e.setParam(aRes, 100.f);
      e.setParam(aCutoff, 100.f * std::log(8000.f / 20.f) / std::log(1000.f)); // 8 kHz
    };
    const float f2 = pitchOf(1, selfOsc, 60), f4 = pitchOf(2, selfOsc, 60), f8 = pitchOf(3, selfOsc, 60);
    auto cents = [](float a, float b) { return a > 0.f && b > 0.f ? 1200.f * std::log2(a / b) : 9999.f; };
    check("filter self-oscillates at 8 kHz (2x engine)", f2 > 0.f ? 1.f : 0.f, 1.f, 0.f);
    check("filter self-oscillation pitch, 2x vs 8x (cents)", cents(f2, f8), 0.f, 10.f);
    check("filter self-oscillation pitch, 4x vs 8x (cents)", cents(f4, f8), 0.f, 5.f);
    auto lowSine = [](Engine& e) { e.setParam(aS1Lvl, 100.f); e.setParam(aCutoff, 100.f); };
    check("low sine C1 at 8x: exact pitch (Hz)", pitchOf(3, lowSine, 24), 32.7032f, 0.002f);

    // Resochord strings in tune up high, even heavily damped
    Resochord rc;
    rc.prepare(48000.f);
    float tun[128];
    for (int i = 0; i < 128; ++i) tun[i] = float(i);
    std::vector<float> zl(4096, 0.f), zr(4096, 0.f);
    for (int b = 0; b < 20; ++b) rc.process(zl.data(), zr.data(), 4096, tun, 96, 0.f, 2, 3.f, 0.8f, 1.f, false);
    std::vector<float> L(48000, 0.f), R(48000, 0.f);
    L[0] = R[0] = 1.f;
    for (size_t p = 0; p < L.size(); p += 500) rc.process(L.data() + p, R.data() + p, 500, tun, 96, 0.f, 2, 3.f, 0.8f, 1.f, false);
    float worst = 0.f;
    for (float iv : {0.f, 7.f, 12.f, 19.f, 24.f})
    {
      const double f0 = 8.1757989 * std::pow(2.0, (96.0 + iv) / 12.0);
      double best = -1.0, bestC = 0.0;
      for (double c = -40.0; c <= 40.0; c += 1.0)
      {
        const double w = 2.0 * 3.141592653589793 * f0 * std::pow(2.0, c / 1200.0) / 48000.0;
        double re = 0.0, im = 0.0;
        for (size_t i = 64; i < L.size(); ++i)
        {
          re += double(L[i] + R[i]) * std::cos(w * double(i));
          im -= double(L[i] + R[i]) * std::sin(w * double(i));
        }
        if (re * re + im * im > best)
        {
          best = re * re + im * im;
          bestC = c;
        }
      }
      if (std::abs(float(bestC)) > std::abs(worst)) worst = float(bestC);
    }
    check("Resochord strings at C7, damp 80: worst tuning (cents)", worst, 0.f, 10.f);
  }
  {
    // pencil / editing helpers
    CurvePoints p = makeShape(kShapeFlat);
    paintRange(p, 0.25f, 1.f, 0.5f, 1.f);
    check("paintRange: inside the painted range", curveValueAt(p, 0.4f), 1.f, 1e-4f);
    check("paintRange: outside, curve kept", curveValueAt(p, 0.7f), 0.5f, 1e-4f);
    check("paintRange: jump at the border (left limit)", curveValueAt(p, 0.25f, true), 0.5f, 1e-4f);
    reverseCurve(p);
    check("reverse: painted range mirrored", curveValueAt(p, 0.6f), 1.f, 1e-4f);
    const auto q = parseCurve(serialize(p));
    check("serialize / parse round trip (points)", float(q.size()), float(p.size()), 0.f);
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL OK", failures, failures == 1 ? "" : "s");
  return failures;
}
