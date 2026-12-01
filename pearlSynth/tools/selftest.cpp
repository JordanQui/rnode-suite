// Processor self test: factory bank, user preset save / program change /
// replace / delete, state round trip, MIDI playing (keys, gate, sustain,
// trigger button), every mode and oversampling setting free of NaN / silence.
#include <cmath>
#include <cstdio>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "dsp/FactoryPresets.h"

static float value(PearlProcessor& p, const char* id)
{
  auto* prm = p.apvts.getParameter(id);
  return prm->convertFrom0to1(prm->getValue());
}

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  PearlProcessor p;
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
  // renders blocks, returns the peak and whether everything was finite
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

  // 1. factory bank
  const int nFactory = int(prl::factoryPresets().size());
  check(p.presets.size() >= nFactory && p.presets.isFactory(0) && p.presets.nameOf(0) == "Init",
        "factory bank listed first");

  // 2. every factory sound plays, finite, audible, under 0 dBFS
  bool allOk = true;
  for (int i = 0; i < nFactory; ++i)
  {
    p.loadPreset(i);
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
    m.addEvent(juce::MidiMessage::noteOff(1, 60), 400);
    float peak = 0.f;
    const bool ok = run(40, m, peak) && peak > 0.02f && peak <= 1.f;
    if (!ok) std::printf("      %s: peak %.3f\n", p.presets.nameOf(i).toRawUTF8(), double(peak));
    allOk = allOk && ok;
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
    run(1, off, peak);
  }
  check(allOk, "every factory sound plays (finite, audible, <= 0 dBFS)");

  // 3. every mode x oversampling, extreme settings
  p.initSound();
  bool modesOk = true;
  for (int os = 0; os <= 2; ++os)
    for (int m = 0; m < 6; ++m)
    {
      set("oversampling", float(os));
      set("mode", float(m));
      set("cmos", 100.f);
      set("fmDepth", 100.f);
      set("resonance", 100.f);
      set("drive", 100.f);
      set("lfoWave", 0.f);
      set("lfoDepth", 10.f);
      set("lfoSpeed", 10.f);
      set("sampleHold", 1.f);
      set("tune", 10.f);
      set("width", 10.f);
      juce::MidiBuffer mm;
      mm.addEvent(juce::MidiMessage::noteOn(1, 108, 1.f), 0);
      float peak = 0.f;
      const bool ok = run(20, mm, peak) && peak > 0.001f && peak <= 1.f;
      if (!ok) std::printf("      os %d mode %d: peak %.4f\n", os, m, double(peak));
      modesOk = modesOk && ok;
      set("tune", 0.f);
      juce::MidiBuffer lo;
      lo.addEvent(juce::MidiMessage::noteOn(1, 24, 1.f), 0);
      modesOk = modesOk && run(10, lo, peak);
    }
  check(modesOk, "all modes x oversampling, extreme settings: finite and audible");
  {
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
    float peak = 0.f;
    run(1, off, peak);
  }
  p.initSound();
  set("oversampling", 2.f);

  // 4. gate mode holds while the key is down, trigger mode decays
  {
    set("envMode", 1.f);
    set("decay", 2.f);
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
    float peak = 0.f;
    run(1, m, peak);
    run(60, {}, peak); // 0.64 s later, key still down
    check(peak > 0.05f, "gate mode: sustains while the key is held");
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
    run(1, off, peak);
    run(40, {}, peak);
    run(20, {}, peak); // 0.4 s after the release
    check(peak < 0.001f, "gate mode: decays after release");
    set("envMode", 0.f);
    juce::MidiBuffer m2;
    m2.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
    run(1, m2, peak);
    run(40, {}, peak);
    run(20, {}, peak); // 0.4 s later, key still down
    check(peak < 0.001f, "trigger mode: one-shot even with the key held");
  }

  // 5. TRIGGER button
  {
    float peak = 0.f;
    run(5, {}, peak);
    p.triggerFromUi();
    run(4, {}, peak);
    check(peak > 0.02f, "trigger button strikes the voice");
  }

  // 6. user presets: save, program change (bank select), replace, delete
  set("decay", 7.25f);
  set("mode", 4.f);
  const int a = p.savePreset("__prl_selftest_A__");
  check(a >= nFactory && p.presets.nameOf(a) == "__prl_selftest_A__", "save user preset (after the factory bank)");
  check(p.presets.userFolder().getChildFile("__prl_selftest_A__.prlpreset").existsAsFile(), "preset file written");
  set("decay", 1.f);
  set("mode", 0.f);
  {
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::controllerEvent(1, 0, a / 128), 0);
    m.addEvent(juce::MidiMessage::programChange(1, a % 128), 10);
    float peak = 0.f;
    run(1, m, peak);
    check(std::abs(value(p, "decay") - 7.25f) < 0.01f && std::lround(value(p, "mode")) == 4,
          "program change recalls the user preset");
  }
  check(!p.isPresetModified(), "recalled preset is not modified");
  set("width", 9.5f);
  check(p.isPresetModified(), "edit marks the preset modified");
  check(p.replacePreset(a), "replace user preset");
  p.loadPreset(0);
  p.loadPreset(a);
  check(std::abs(value(p, "width") - 9.5f) < 0.01f, "replaced values reload");
  check(!p.replacePreset(1), "factory presets are read only");

  // 7. state round trip
  {
    set("tune", 3.333f);
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    set("tune", 8.f);
    p.setStateInformation(mb.getData(), int(mb.getSize()));
    check(std::abs(value(p, "tune") - 3.333f) < 0.002f, "state round trip");
  }

  check(p.deletePreset(p.presets.indexOf("__prl_selftest_A__", true)), "delete user preset");
  check(p.presets.indexOf("__prl_selftest_A__", true) < 0, "deleted preset gone");

  // 8. analog models
  {
    // transistor level CD4069UB: unit gain at the switching point, monotone,
    // asymmetric (N and P devices differ), flat at the rails
    const auto& inv = prl::Cmos4069::get();
    double s0 = 0.0;
    const double y0 = inv.eval(0.0, &s0);
    bool mono = true;
    for (double u = -4.0; u < 4.0; u += 0.01) mono = mono && inv.eval(u + 0.01) >= inv.eval(u);
    const double asym = inv.eval(1.5) + inv.eval(-1.5);
    std::printf("      4069: slope %.4f, f(1.5) %.3f, f(-1.5) %.3f\n", s0, inv.eval(1.5), inv.eval(-1.5));
    check(std::abs(y0) < 1e-6 && std::abs(s0 - 1.0) < 0.01 && mono && std::abs(asym) > 0.02,
          "CD4069UB model: unit gain, monotone, asymmetric");

    // the VCA current source threshold: a soft hit decays sooner
    auto decay40 = [](float vel) {
      prl::Engine e;
      e.setParam(prl::velSens, 100.f);
      e.setParam(prl::decay, 6.f);
      e.setParam(prl::drift, 0.f);
      e.prepare(48000.0);
      e.noteOn(60, vel);
      std::vector<float> L(48), R(48);
      float peak = 0.f;
      int lastLoud = 0;
      for (int b = 0; b < 4000; ++b) // 4 s, 1 ms blocks
      {
        e.process(L.data(), R.data(), 48);
        float m = 0.f;
        for (float v : L) m = std::max(m, std::abs(v));
        peak = std::max(peak, m);
        if (m > 0.01f * peak) lastLoud = b;
      }
      return float(lastLoud) * 0.001f;
    };
    const float hard = decay40(1.f), soft = decay40(0.3f);
    std::printf("      -40 dB: hard hit %.3f s, soft hit %.3f s\n", double(hard), double(soft));
    check(soft < 0.85f * hard && hard > 0.3f, "VCA threshold: soft hits decay sooner");

    // the VCF Newton solver converges quickly, even driven hard with feedback
    prl::Engine e;
    e.setParam(prl::resonance, 100.f);
    e.setParam(prl::drive, 100.f);
    e.setParam(prl::width, 10.f);
    e.setParam(prl::cmos, 100.f);
    e.prepare(48000.0);
    std::vector<float> L(256), R(256);
    bool finite = true;
    for (int b = 0; b < 400; ++b)
    {
      if (b % 50 == 0) e.noteOn(36 + b / 10, 1.f);
      e.process(L.data(), R.data(), 256);
      for (float v : L) finite = finite && std::isfinite(v) && std::abs(v) <= 1.f;
    }
    std::printf("      VCF: %.2f Newton iterations per sample\n", e.vcfIterations());
    check(finite && e.vcfIterations() > 0.5 && e.vcfIterations() < 4.0, "VCF solver: converges, finite, <= 0 dBFS");
  }

  // 9. the Evolver distortion + noise gate
  {
    struct Take
    {
      float peak = 0.f, rms = 0.f, end = 0.f, before = 0.f; // end: last sample above -100 dBFS
      bool finite = true;
    };
    auto take = [](float dist, float level) {
      prl::Engine e;
      e.setParam(prl::mode, 1.f);
      e.setParam(prl::decay, 8.f);
      e.setParam(prl::sweepDir, float(prl::kSweepDown));
      e.setParam(prl::drift, 0.f);
      e.setParam(prl::distortion, dist);
      e.setParam(prl::output, level);
      e.prepare(48000.0);
      e.noteOn(48, 0.9f);
      std::vector<float> L(48), R(48), env;
      Take t;
      double sum = 0.0;
      for (int b = 0; b < 3000; ++b) // 3 s, 1 ms blocks
      {
        e.process(L.data(), R.data(), 48);
        float m = 0.f;
        for (float v : L)
        {
          t.finite = t.finite && std::isfinite(v);
          m = std::max(m, std::abs(v));
          if (b < 100) sum += double(v) * double(v);
        }
        env.push_back(m);
        t.peak = std::max(t.peak, m);
        if (m > 1e-5f) t.end = float(b) * 0.001f;
      }
      t.rms = float(std::sqrt(sum / (100.0 * 48.0)));
      // level 150 ms before the end: the gate cuts loud tails, it does not fade them
      const int k = std::max(0, int(t.end * 1000.f) - 150);
      t.before = env[size_t(k)];
      return t;
    };
    const Take off = take(0.f, 7.f), hard = take(99.f, 7.f), gated = take(60.f, 7.f), quiet = take(99.f, 3.5f);
    std::printf("      off: peak %.3f rms %.3f end %.2f s | 99: peak %.3f rms %.3f | 60: end %.2f s, 150 ms before %.1f dBFS"
                " | 99 at half level: peak %.3f\n",
                double(off.peak), double(off.rms), double(off.end), double(hard.peak), double(hard.rms),
                double(gated.end), 20.0 * std::log10(double(gated.before) + 1e-9), double(quiet.peak));
    check(hard.finite && hard.peak <= 1.f && hard.rms > 1.5f * off.rms && hard.peak / hard.rms < off.peak / off.rms,
          "distortion: finite, <= 0 dBFS, denser (lower crest factor)");
    check(gated.end < off.end && gated.before > 0.01f, "noise gate: chops the driven tail before the clean one ends");
    const float ratio = quiet.peak / hard.peak;
    check(ratio > 0.2f && ratio < 0.3f, "level fader after the distortion: a volume (-12 dB at half travel), not a drive");
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
