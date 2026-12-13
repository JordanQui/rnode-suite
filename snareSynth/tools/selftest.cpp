// Processor self test: factory bank, user preset save / program change /
// replace / delete, state round trip, MIDI playing (one shot, gate, pad), the
// MDM1 performance features (velocity, aftertouch hold and choke, flam, hit
// spread, mod wheel), every model x oversampling free of NaN / silence, the
// Evolver distortion stage.
#include <cmath>
#include <cstdio>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "dsp/FactoryPresets.h"
#include "dsp/LineAmp.h"

static float value(SnareProcessor& p, const char* id)
{
  auto* prm = p.apvts.getParameter(id);
  return prm->convertFrom0to1(prm->getValue());
}

// renders an engine with a pattern; returns the mono output
struct Take
{
  std::vector<snr::real> L, R; // engine samples (64-bit)
  bool finite = true;
  float peak = 0.f;
  float rms(float t0, float t1, int sr = 48000) const
  {
    double s = 0.0;
    const int a = int(t0 * float(sr)), b = std::min(int(t1 * float(sr)), int(L.size()));
    for (int i = a; i < b; ++i) s += 0.5 * (double(L[size_t(i)]) * L[size_t(i)] + double(R[size_t(i)]) * R[size_t(i)]);
    return float(std::sqrt(s / std::max(1, b - a)));
  }
};

template <class Setup, class Events>
static Take render(float seconds, Setup setup, Events events)
{
  snr::Engine e;
  setup(e);
  e.prepare(48000.0);
  Take t;
  const int total = int(seconds * 48000.f);
  t.L.resize(size_t(total));
  t.R.resize(size_t(total));
  for (int pos = 0; pos < total; pos += 48)
  {
    events(e, pos);
    e.process(t.L.data() + pos, t.R.data() + pos, std::min(48, total - pos));
  }
  for (int i = 0; i < total; ++i)
  {
    t.finite = t.finite && std::isfinite(t.L[size_t(i)]) && std::isfinite(t.R[size_t(i)]);
    t.peak = std::max(t.peak, float(std::max(std::abs(t.L[size_t(i)]), std::abs(t.R[size_t(i)]))));
  }
  return t;
}

// lag of R behind L (samples) that best lines the two up, 0 .. maxLag
template <class V>
static int bestLag(const V& L, const V& R, int maxLag)
{
  int best = 0;
  double bestC = -1e300;
  for (int k = 0; k <= maxLag; ++k)
  {
    double c = 0.0;
    for (size_t i = 0; i + size_t(k) < L.size(); ++i) c += double(L[i]) * double(R[i + size_t(k)]);
    if (c > bestC)
    {
      bestC = c;
      best = k;
    }
  }
  return best;
}

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  SnareProcessor p;
  p.prepareToPlay(48000.0, 512);
  juce::AudioBuffer<float> buf(2, 512);
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    failures += ok ? 0 : 1;
  };
  auto set = [&](const char* id, float v) {
    auto* prm = p.apvts.getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
  };
  auto run = [&](int blocks, juce::MidiBuffer midi, float& peak) {
    bool finite = true;
    peak = 0.f;
    for (int b = 0; b < blocks; ++b)
    {
      buf.clear();
      p.processBlock(buf, midi);
      midi.clear();
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
          const float v = buf.getSample(c, i);
          finite = finite && std::isfinite(v);
          peak = std::max(peak, std::abs(v));
        }
    }
    return finite;
  };
  auto silence = [&] {
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
    float peak = 0.f;
    run(1, off, peak);
  };

  // 1. factory bank
  const int nFactory = int(snr::factoryPresets().size());
  check(p.presets.size() >= nFactory && p.presets.isFactory(0) && p.presets.nameOf(0) == "Init",
        "factory bank listed first");

  // 2. every factory sound plays, finite, audible, under 0 dBFS
  bool allOk = true;
  for (int i = 0; i < nFactory; ++i)
  {
    p.loadPreset(i);
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.f), 0);
    m.addEvent(juce::MidiMessage::noteOff(1, 60), 400);
    float peak = 0.f;
    const bool ok = run(40, m, peak) && peak > 0.1f && peak <= 1.f;
    if (!ok) std::printf("      %s: peak %.3f\n", p.presets.nameOf(i).toRawUTF8(), double(peak));
    allOk = allOk && ok;
    silence();
  }
  check(allOk, "every factory sound plays (finite, audible, <= 0 dBFS)");

  // 3. every head x snares model x oversampling, extreme settings
  p.initSound();
  bool modelsOk = true;
  for (int os = 0; os <= 2; ++os)
    for (int m = 0; m < snr::kNumHeadModels; ++m)
      for (int w = 0; w < snr::kNumWireModels; ++w)
      {
        set("oversampling", float(os));
        set("model", float(m));
        set("wireModel", float(w));
        for (const char* id : {"tune", "color", "tension", "bend", "stick", "snap", "rim", "snappy", "wireTone",
                               "wireTension", "body", "decay", "wireDecay"})
          set(id, 10.f);
        set("drive", 100.f);
        set("shell", 100.f);
        set("resoHead", 0.f);
        juce::MidiBuffer mm;
        mm.addEvent(juce::MidiMessage::noteOn(1, 96, 1.f), 0);
        mm.addEvent(juce::MidiMessage::noteOn(1, 98, 1.f), 100);
        float peak = 0.f;
        bool ok = run(12, mm, peak) && peak > 0.01f && peak <= 1.f;
        for (const char* id : {"tune", "color", "tension", "bend", "stick", "wireTone", "wireTension"}) set(id, 0.f);
        set("muffle", 100.f);
        juce::MidiBuffer lo;
        lo.addEvent(juce::MidiMessage::noteOn(1, 24, 0.05f), 0);
        float peak2 = 0.f;
        ok = ok && run(12, lo, peak2) && peak2 <= 1.f;
        if (!ok) std::printf("      os %d head %d wires %d: peak %.4f / %.4f\n", os, m, w, double(peak), double(peak2));
        modelsOk = modelsOk && ok;
        set("muffle", 15.f);
        silence();
      }
  check(modelsOk, "6 heads x 3 snares x 3 oversampling, extreme settings: finite, audible, <= 0 dBFS");
  p.initSound();
  set("oversampling", 2.f);

  // 4. one shot rings out after the note off, gate releases
  {
    set("decay", 8.f);
    set("wireDecay", 8.f);
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.f), 0);
    m.addEvent(juce::MidiMessage::noteOff(1, 60), 100);
    float peak = 0.f;
    run(1, m, peak);
    run(20, {}, peak);
    run(5, {}, peak); // 0.22 .. 0.27 s
    check(peak > 0.01f, "one shot: the drum rings out after the note off");
    silence();
    set("envMode", 1.f);
    set("release", 10.f);
    run(30, {}, peak);
    juce::MidiBuffer m2;
    m2.addEvent(juce::MidiMessage::noteOn(1, 60, 1.f), 0);
    m2.addEvent(juce::MidiMessage::noteOff(1, 60), 100);
    run(1, m2, peak);
    run(20, {}, peak);
    run(5, {}, peak);
    check(peak < 1e-4f, "gate: the note off releases the VCA");
    set("envMode", 0.f);
    p.initSound();
  }

  // 5. HIT pad
  {
    float peak = 0.f;
    run(40, {}, peak);
    p.triggerFromUi(1.f);
    run(4, {}, peak);
    check(peak > 0.1f, "HIT pad strikes the drum");
    silence();
  }

  // 6. user presets: save, program change (bank select), replace, delete
  set("decay", 7.25f);
  set("model", 4.f);
  const int a = p.savePreset("__snr_selftest_A__");
  check(a >= nFactory && p.presets.nameOf(a) == "__snr_selftest_A__", "save user preset (after the factory bank)");
  check(p.presets.userFolder().getChildFile("__snr_selftest_A__.snrpreset").existsAsFile(), "preset file written");
  set("decay", 1.f);
  set("model", 0.f);
  {
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::controllerEvent(1, 0, a / 128), 0);
    m.addEvent(juce::MidiMessage::programChange(1, a % 128), 10);
    float peak = 0.f;
    run(1, m, peak);
    check(std::abs(value(p, "decay") - 7.25f) < 0.01f && std::lround(value(p, "model")) == 4,
          "program change recalls the user preset");
  }
  check(!p.isPresetModified(), "recalled preset is not modified");
  set("color", 9.5f);
  check(p.isPresetModified(), "edit marks the preset modified");
  check(p.replacePreset(a), "replace user preset");
  p.loadPreset(0);
  p.loadPreset(a);
  check(std::abs(value(p, "color") - 9.5f) < 0.01f, "replaced values reload");
  check(!p.replacePreset(1), "factory presets are read only");
  {
    set("tune", 3.333f);
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    set("tune", 8.f);
    p.setStateInformation(mb.getData(), int(mb.getSize()));
    check(std::abs(value(p, "tune") - 3.333f) < 0.002f, "state round trip");
  }
  check(p.deletePreset(p.presets.indexOf("__snr_selftest_A__", true)), "delete user preset");
  check(p.presets.indexOf("__snr_selftest_A__", true) < 0, "deleted preset gone");

  // 7. the drum and the MDM1 track (engine level)
  auto hitAt = [](float t, float vel = 1.f, int note = 60) {
    return [=](snr::Engine& e, int pos) {
      if (pos == int(t * 48000.f)) e.noteOn(note, vel);
    };
  };
  {
    // WIRES: the wires only rattle above a threshold, soft hits barely buzz
    auto wires = [](float vel) {
      return render(0.6f, [](snr::Engine& e) { e.setParam(snr::body, 0.f), e.setParam(snr::snap, 0.f),
                                                   e.setParam(snr::shell, 0.f), e.setParam(snr::drift, 0.f); },
                    [vel](snr::Engine& e, int pos) {
                      if (pos == 0) e.noteOn(60, vel);
                    });
    };
    auto bodyOnly = [](float vel) {
      return render(0.6f, [](snr::Engine& e) { e.setParam(snr::snappy, 0.f), e.setParam(snr::snap, 0.f),
                                                   e.setParam(snr::shell, 0.f), e.setParam(snr::drift, 0.f); },
                    [vel](snr::Engine& e, int pos) {
                      if (pos == 0) e.noteOn(60, vel);
                    });
    };
    const float wHard = wires(1.f).rms(0.f, 0.3f), wSoft = wires(0.3f).rms(0.f, 0.3f);
    const float bHard = bodyOnly(1.f).rms(0.f, 0.3f), bSoft = bodyOnly(0.3f).rms(0.f, 0.3f);
    std::printf("      soft / hard: body %.1f dB, wires %.1f dB\n", 20.0 * std::log10(bSoft / bHard),
                20.0 * std::log10(wSoft / wHard));
    check(wSoft / wHard < 0.7f * bSoft / bHard, "WIRES threshold: soft hits have relatively fewer snares");

    // aftertouch hold: the pressure holds the drum after TOUCH HIT
    auto touchTake = [](bool pressed) {
      return render(1.f,
                    [](snr::Engine& e) {
                      e.setParam(snr::decay, 9.f), e.setParam(snr::wireDecay, 9.f);
                      e.setParam(snr::touchDepth, 100.f), e.setParam(snr::touchTime, 30.f);
                    },
                    [pressed](snr::Engine& e, int pos) {
                      if (pos == 0)
                      {
                        e.noteOn(60, 1.f);
                        e.channelPressure(pressed ? 1.f : 0.f);
                      }
                    });
    };
    const float held = touchTake(true).rms(0.3f, 0.4f), free = touchTake(false).rms(0.3f, 0.4f);
    std::printf("      aftertouch hold: %.1f dB vs %.1f dB\n", 20.0 * std::log10(held + 1e-9), 20.0 * std::log10(free + 1e-9));
    check(held > 20.f * free && held > 1e-3f, "aftertouch > 0: the pressure holds the drum after the hit time");

    // aftertouch choke: a hand on the drum, lifting it does not bring it back
    const Take ch = render(1.f,
                           [](snr::Engine& e) {
                             e.setParam(snr::decay, 9.f), e.setParam(snr::wireDecay, 9.f);
                             e.setParam(snr::touchDepth, -100.f);
                           },
                           [](snr::Engine& e, int pos) {
                             if (pos == 0) e.noteOn(60, 1.f);
                             if (pos == 48 * 200) e.channelPressure(1.f);
                             if (pos == 48 * 300) e.channelPressure(0.f);
                           });
    const float before = ch.rms(0.15f, 0.2f), after = ch.rms(0.5f, 0.6f);
    std::printf("      choke: %.1f dB before, %.1f dB after the hand is lifted\n", 20.0 * std::log10(before),
                20.0 * std::log10(after + 1e-9));
    check(after < 0.01f * before, "aftertouch < 0: choke damps the drum, it does not come back");

    // flam: a grace note, then the hit
    const Take fl = render(0.3f, [](snr::Engine& e) { e.setParam(snr::flam, 100.f); }, hitAt(0.f));
    const float grace = fl.rms(0.f, 0.02f), main = fl.rms(0.061f, 0.081f);
    check(grace > 0.01f && main > 1.3f * fl.rms(0.04f, 0.059f), "flam: grace note then the hit 60 ms later");

    // hit spread: every hit somewhere else
    const Take sp = render(1.f, [](snr::Engine& e) { e.setParam(snr::spread, 100.f); },
                           [](snr::Engine& e, int pos) {
                             if (pos % (48 * 250) == 0) e.noteOn(60, 1.f);
                           });
    double dl = 0.0, dr = 0.0;
    for (size_t i = 0; i < sp.L.size(); ++i)
    {
      dl += std::abs(double(sp.L[i]) - sp.R[i]);
      dr += std::abs(double(sp.L[i])) + std::abs(double(sp.R[i]));
    }
    const Take ce = render(0.3f, [](snr::Engine&) {}, hitAt(0.f));
    double dc = 0.0;
    for (size_t i = 0; i < ce.L.size(); ++i) dc += std::abs(double(ce.L[i]) - ce.R[i]);
    check(dl > 0.1 * dr && dc == 0.0 && sp.peak <= 1.f, "hit spread: hits move in the stereo field (centre = mono)");

    // Haas (MDM1 strip): the right side lags by the delay above the crossover
    const Take hz = render(0.2f,
                           [](snr::Engine& e) {
                             e.setParam(snr::haasMix, 100.f);
                             e.setParam(snr::haasDelay, 100.f * std::log(10.f) / std::log(40.f)); // 10 ms
                             e.setParam(snr::haasFreq, 0.f);                                     // 80 Hz
                           },
                           hitAt(0.f));
    const int lag = bestLag(hz.L, hz.R, 960);
    std::printf("      Haas 100 %%, 10 ms, 80 Hz: R lags by %.2f ms\n", double(lag) / 48.);
    check(std::abs(lag - 480) <= 12 && hz.finite && hz.peak <= 1.f, "Haas: the right side is delayed");

    // mod wheel -> muffle shortens the drum
    const Take wh = render(0.8f, [](snr::Engine&) {}, [](snr::Engine& e, int pos) {
      if (pos == 0)
      {
        e.controller(1, 1.f);
        e.noteOn(60, 1.f);
      }
    });
    const Take nw = render(0.8f, [](snr::Engine&) {}, hitAt(0.f));
    check(wh.rms(0.25f, 0.35f) < 0.3f * nw.rms(0.25f, 0.35f), "mod wheel (> Muffle) shortens the drum");

    // the key moves the pitch (MDM1: C3 = TUNE, +12 = an octave)
    {
      auto zc = [](const Take& t) {
        int n = 0;
        for (size_t i = 2400; i < 2400 + 4800 && i < t.L.size(); ++i) n += (t.L[i - 1] <= 0.f && t.L[i] > 0.f) ? 1 : 0;
        return n;
      };
      auto pure = [](snr::Engine& e) {
        e.setParam(snr::model, float(snr::kHead909)), e.setParam(snr::snappy, 0.f), e.setParam(snr::snap, 0.f);
        e.setParam(snr::shell, 0.f), e.setParam(snr::bend, 0.f), e.setParam(snr::color, 0.f);
        e.setParam(snr::decay, 8.f), e.setParam(snr::drift, 0.f);
      };
      const int z60 = zc(render(0.3f, pure, hitAt(0.f, 1.f, 60))), z72 = zc(render(0.3f, pure, hitAt(0.f, 1.f, 72)));
      std::printf("      pitch: %d / %d zero crossings in 100 ms (key 60 / 72)\n", z60, z72);
      check(z60 >= 21 && z60 <= 24 && std::abs(z72 - 2 * z60) <= 2, "TUNE at key 60, the keys transpose");
    }
  }

  // 8. the Evolver distortion + noise gate
  {
    auto take = [](float dist, float level) {
      return render(2.f,
                    [=](snr::Engine& e) {
                      e.setParam(snr::model, float(snr::kHead808));
                      e.setParam(snr::wireModel, float(snr::kWireNoise));
                      e.setParam(snr::decay, 7.f), e.setParam(snr::wireDecay, 7.f), e.setParam(snr::drift, 0.f);
                      e.setParam(snr::distortion, dist);
                      e.setParam(snr::output, level);
                    },
                    [](snr::Engine& e, int pos) {
                      if (pos == 0) e.noteOn(60, 1.f);
                    });
    };
    auto end = [](const Take& t) {
      int last = 0;
      for (size_t i = 0; i < t.L.size(); ++i)
        if (std::abs(t.L[i]) > 1e-4f) last = int(i);
      return float(last) / 48000.f;
    };
    const Take off = take(0.f, 7.f), hard = take(99.f, 7.f), gated = take(60.f, 7.f), quiet = take(99.f, 3.5f);
    const float crestOff = off.peak / off.rms(0.f, 0.1f), crestHard = hard.peak / hard.rms(0.f, 0.1f);
    std::printf("      crest off %.1f, 99 %.1f | end: off %.2f s, 60 %.2f s\n", double(crestOff), double(crestHard),
                double(end(off)), double(end(gated)));
    check(hard.finite && hard.peak <= 1.f && hard.rms(0.f, 0.1f) > 1.5f * off.rms(0.f, 0.1f) && crestHard < crestOff,
          "distortion: finite, <= 0 dBFS, denser (lower crest factor)");
    check(end(gated) < end(off), "noise gate: chops the driven tail before the clean one ends");
    const float ratio = quiet.peak / hard.peak;
    check(ratio > 0.2f && ratio < 0.3f, "level after the distortion: a volume (-12 dB at half travel), not a drive");
  }

  // analog character: the line amplifier of the voice (LineAmp.h)
  {
    const Take silent = render(1.f, [](snr::Engine& e) { e.setParam(snr::analog, 100.f); }, [](snr::Engine&, int) {});
    check(silent.finite && silent.peak == 0.f, "line amplifier: silence stays silence (no drift of the operating point)");
    auto take = [](float an) {
      return render(1.f, [an](snr::Engine& e) { e.setParam(snr::analog, an); },
                    [](snr::Engine& e, int pos) {
                      if (pos == 0) e.noteOn(60, 1.f);
                    });
    };
    const Take ideal = take(0.f), worn = take(100.f);
    const float db = 20.f * std::log10(worn.rms(0.f, 1.f) / ideal.rms(0.f, 1.f));
    std::printf("      worn (100) vs ideal: %+.2f dB\n", double(db));
    check(worn.finite && worn.peak <= 1.f && std::abs(db) < 1.5f, "Analog Character 100: finite, <= 0 dBFS, same level within 1.5 dB");
    // memory: saturation moves the bias of the input capacitor, which comes
    // back through Rb Cin (47 ms)
    snr::LineAmp amp;
    amp.setRate(192000);
    std::vector<snr::real> a(16);
    double shifted = 0;
    const int blocks = 12 * 3000, last = 240;
    for (int k = 0; k < blocks; ++k)
    {
      for (int i = 0; i < 16; ++i) a[size_t(i)] = 1.6 * std::sin(6.283185307 * 50 * (k * 16 + i) / 192000.0);
      amp.process(a.data(), 16, 2);
      if (k >= blocks - last) shifted += amp.bias(0) / last;
    }
    for (int k = 0; k < 12 * 3000; ++k)
    {
      std::fill(a.begin(), a.end(), 0.0);
      amp.process(a.data(), 16, 2);
    }
    std::printf("      bias after 200 ms at 50 Hz / 1.6: %+.3f V, 200 ms later %+.4f V\n", shifted, amp.bias(0));
    check(shifted > 0.05 && std::abs(amp.bias(0)) < 0.03 * shifted,
          "line amplifier: saturation shifts the bias, which recovers (memory)");
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
