// Processor self test: factory kits, pads by MIDI note, MIDI learn, aux
// outputs, user preset save / program change / replace / delete, state round
// trip, oversampling settings, and the circuit models themselves (tube DC
// points, calibrated decay, frequency, trigger threshold, preamp overdrive).
#include <cmath>
#include <cstdio>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "dsp/FactoryPresets.h"

static float value(D1kProcessor& p, const char* id)
{
  auto* prm = p.apvts.getParameter(id);
  return prm->convertFrom0to1(prm->getValue());
}

// ringing frequency (zero crossings) and 60 dB decay of a voice's direct out
struct Measure
{
  float hz = 0.f, t60 = 0.f, peak = 0.f;
  bool finite = true;
};

static Measure measureVoice(int voice, std::vector<std::pair<int, float>> params, float vel = 1.f, double sr = 48000.0)
{
  d1k::Engine e;
  for (auto [id, v] : params) e.setParam(id, v);
  e.prepare(sr);
  const int n = int(sr * 3.0);
  std::vector<float> L(static_cast<size_t>(n)), R(static_cast<size_t>(n)), D[4];
  for (auto& d : D) d.assign(size_t(n), 0.f);
  e.hit(voice, vel);
  for (int pos = 0; pos < n; pos += 64)
  {
    float* dp[4] = {D[0].data() + pos, D[1].data() + pos, D[2].data() + pos, D[3].data() + pos};
    e.process(L.data() + pos, R.data() + pos, std::min(64, n - pos), dp);
  }
  const auto& y = D[voice];
  Measure m;
  for (float v : y)
  {
    m.finite = m.finite && std::isfinite(v);
    m.peak = std::max(m.peak, std::abs(v));
  }
  // envelope in 10 ms windows
  const int w = int(sr * 0.01);
  std::vector<float> env;
  for (int i = 0; i + w <= n; i += w)
  {
    float a = 0.f;
    for (int k = 0; k < w; ++k) a = std::max(a, std::abs(y[size_t(i + k)]));
    env.push_back(a);
  }
  // decay slope between -10 and -40 dB of the envelope peak after 30 ms
  float ref = 0.f;
  for (size_t i = 3; i < env.size(); ++i) ref = std::max(ref, env[i]);
  int i10 = -1, i40 = -1;
  for (size_t i = 3; i < env.size(); ++i)
  {
    if (i10 < 0 && env[i] < ref * 0.316f) i10 = int(i);
    if (i40 < 0 && env[i] < ref * 0.01f) i40 = int(i);
  }
  if (i10 > 0 && i40 > i10) m.t60 = float(i40 - i10) * 0.01f * 2.f;
  // frequency: interpolated upward zero crossings between 60 and 260 ms
  double first = -1.0, last = -1.0;
  int zc = 0;
  const int a = int(sr * 0.06), b = int(sr * 0.26);
  for (int i = a; i < b; ++i)
    if (y[size_t(i)] < 0.f && y[size_t(i + 1)] >= 0.f)
    {
      const double t = double(i) + double(-y[size_t(i)]) / double(y[size_t(i + 1)] - y[size_t(i)]);
      if (first < 0.0) first = t;
      last = t;
      ++zc;
    }
  m.hz = zc > 1 ? float(double(zc - 1) * sr / (last - first)) : 0.f;
  return m;
}

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  D1kProcessor p;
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
  auto settle = [&] {
    float pk;
    run(400, {}, pk); // 4 s
  };

  // 1. factory bank
  const int nFactory = int(d1k::factoryPresets().size());
  check(p.presets.size() >= nFactory && p.presets.isFactory(0) && p.presets.nameOf(0) == "Init",
        "factory bank listed first");

  // 2. every kit: every pad sounds by its MIDI note, finite, <= 0 dBFS
  bool allOk = true;
  for (int i = 0; i < nFactory; ++i)
  {
    p.loadPreset(i);
    for (int v = 0; v < d1k::kNumVoices; ++v)
    {
      juce::MidiBuffer m;
      m.addEvent(juce::MidiMessage::noteOn(1, juce::roundToInt(value(p, d1k::paramDefs()[size_t(d1k::noteParam(v))].id.c_str())), 0.9f), 0);
      float peak = 0.f;
      const bool ok = run(30, m, peak) && peak > 0.01f && peak <= 1.f;
      if (!ok) std::printf("      %s / %s: peak %.3f\n", p.presets.nameOf(i).toRawUTF8(), d1k::voiceName(v), double(peak));
      allOk = allOk && ok;
      settle();
    }
  }
  check(allOk, "every kit: every pad plays from its note (finite, audible, <= 0 dBFS)");
  p.loadPreset(0);

  // 3. silence when idle, unmapped notes ignored
  {
    settle();
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 100, 1.f), 0);
    float peak = 0.f;
    run(20, m, peak);
    check(peak < 0.003f, "an unmapped note does nothing (hum floor only)");
  }

  // 4. pads from the editor
  {
    float peak = 0.f;
    p.hitFromUi(0, 1.f);
    run(10, {}, peak);
    check(peak > 0.05f, "pad click hits the voice");
    settle();
  }

  // 5. MIDI learn
  {
    p.learnNote(1);
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.f), 0);
    float peak = 0.f;
    run(2, m, peak);
    p.applyPendingUpdates();
    check(std::lround(value(p, "d2Note")) == 60 && p.learningVoice() < 0, "MIDI learn assigns the next note");
    set("d2Note", 45.f);
    settle();
  }

  // 6. oversampling settings x extreme settings
  bool osOk = true;
  for (int os = 0; os <= 2; ++os)
  {
    set("oversampling", float(os));
    for (const char* id : {"d1Tune", "d2Tune", "snTune"}) set(id, 10.f);
    for (const char* id : {"d1Decay", "d2Decay", "snDecay", "cyDecay", "drive", "d1Level", "d2Level", "snLevel", "cyLevel",
                           "d1Sweep", "d1Punch", "snSnap", "hum"})
      set(id, 10.f);
    juce::MidiBuffer m;
    for (int note : {36, 45, 38, 42}) m.addEvent(juce::MidiMessage::noteOn(1, note, 1.f), 0);
    float peak = 0.f;
    bool ok = run(60, m, peak) && peak > 0.01f && peak <= 1.f;
    for (const char* id : {"d1Tune", "d2Tune", "snTune"}) set(id, 0.f);
    juce::MidiBuffer m2;
    for (int note : {36, 45, 38}) m2.addEvent(juce::MidiMessage::noteOn(1, note, 1.f), 0);
    float peak2 = 0.f;
    ok = ok && run(100, m2, peak2) && peak2 <= 1.f;
    if (!ok) std::printf("      os %d: peaks %.3f %.3f\n", os, double(peak), double(peak2));
    osOk = osOk && ok;
    p.initSound();
    settle();
  }
  check(osOk, "every oversampling, extreme settings: finite, audible, <= 0 dBFS");
  set("oversampling", 1.f);

  // 7. user presets: save, program change, replace, delete
  set("d1Decay", 7.25f);
  const int a = p.savePreset("__d1k_selftest_A__");
  check(a >= nFactory && p.presets.nameOf(a) == "__d1k_selftest_A__", "save user kit (after the factory bank)");
  check(p.presets.userFolder().getChildFile("__d1k_selftest_A__.d1kpreset").existsAsFile(), "kit file written");
  set("d1Decay", 1.f);
  {
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::controllerEvent(1, 0, a / 128), 0);
    m.addEvent(juce::MidiMessage::programChange(1, a % 128), 10);
    float peak = 0.f;
    run(1, m, peak);
    check(std::abs(value(p, "d1Decay") - 7.25f) < 0.01f, "program change recalls the user kit");
  }
  check(!p.isPresetModified(), "recalled kit is not modified");
  set("cyTone", 9.5f);
  check(p.isPresetModified(), "edit marks the kit modified");
  check(p.replacePreset(a), "replace user kit");
  p.loadPreset(0);
  p.loadPreset(a);
  check(std::abs(value(p, "cyTone") - 9.5f) < 0.01f, "replaced values reload");
  check(!p.replacePreset(0), "factory kits are read only");
  {
    set("d1Tune", 3.333f);
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    set("d1Tune", 8.f);
    p.setStateInformation(mb.getData(), int(mb.getSize()));
    check(std::abs(value(p, "d1Tune") - 3.333f) < 0.002f, "state round trip");
  }
  check(p.deletePreset(p.presets.indexOf("__d1k_selftest_A__", true)), "delete user kit");
  check(p.presets.indexOf("__d1k_selftest_A__", true) < 0, "deleted kit gone");

  // 8. the circuits
  {
    using namespace d1k;
    // frequency and decay calibrated from the poles of the linearised circuit
    bool tuneOk = true, decayOk = true;
    for (float hz : {45.f, 110.f, 300.f, 900.f})
      for (float t60 : {0.15f, 0.6f})
      {
        const float tune = hzToTune(hz);
        const float dec = 10.f * std::log(t60 / 0.04f) / std::log(100.f);
        const auto m = measureVoice(1, {{d2Tune, tune}, {d2Decay, dec}, {d2Sweep, 0.f}, {d2Level, 10.f}}, 0.5f);
        const float qOk = 3.14159f * hz * t60 / 6.9f; // skip settings below Q ~ 1.5 (no ring)
        std::printf("      %5.0f Hz T60 %.2f s -> %6.1f Hz, T60 %.2f s, peak %.3f\n", double(hz), double(t60), double(m.hz),
                    double(m.t60), double(m.peak));
        tuneOk = tuneOk && m.finite && std::abs(m.hz / hz - 1.f) < 0.04f;
        if (qOk > 1.5f && hz * t60 > 20.f) decayOk = decayOk && m.t60 > 0.6f * t60 && m.t60 < 1.5f * t60;
      }
    check(tuneOk, "twin-T rings at the TUNE frequency (+-4 %)");
    check(decayOk, "DECAY sets the 60 dB ring time (calibrated small-signal poles, +-50 % with the tube)");

    // the trigger transistor: soft hits fall into the Vbe threshold
    const auto hard = measureVoice(0, {{velSens, 100.f}, {d1Sweep, 0.f}}, 1.f);
    const auto soft = measureVoice(0, {{velSens, 100.f}, {d1Sweep, 0.f}}, 0.2f);
    const auto none = measureVoice(0, {{velSens, 100.f}, {d1Sweep, 0.f}}, 0.08f);
    std::printf("      trigger: vel 1 peak %.3f, vel 0.2 %.4f, vel 0.08 %.5f\n", double(hard.peak), double(soft.peak),
                double(none.peak));
    check(hard.peak > 4.f * soft.peak && none.peak < 0.002f, "trigger transistor: velocity curve with a Vbe threshold");

    // DC operating points of the tubes are sane (no stage saturated at rest)
    DrumCircuit c;
    c.setRate(96000.0);
    c.jumpNetwork(100.0, 1.0);
    c.dcInit(44.5);
    double op[12];
    c.debugOp(op);
    std::printf("      drum stage at rest: grid %.2f, cathode %.2f, plate %.2f, follower %.2f V\n", op[0], op[1], op[2], op[3]);
    check(op[2] > 12.0 && op[2] < 32.0 && op[1] > 0.8 && op[1] < 3.5 && op[3] > op[2], "pentode / follower DC point");
    Preamp pre;
    pre.setRate(96000.0);
    pre.dcInit(44.5);
    std::printf("      preamp at rest: plate %.2f V, %.0f uA\n", pre.plateDc(), pre.plateCurrent() * 1e6);
    check(pre.plateDc() > 20.0 && pre.plateDc() < 42.0, "preamp DC point (starved 12AX7)");

    // preamp: clean when soft, compressing and asymmetric when driven
    auto thd = [](double amp) {
      Preamp q;
      q.setRate(96000.0);
      q.dcInit(44.5);
      const int n = 48000;
      std::vector<double> y(static_cast<size_t>(n));
      for (int i = 0; i < n; ++i) y[size_t(i)] = q.step(amp * std::sin(2.0 * 3.14159265358979 * 200.0 * i / 96000.0), 44.5) - q.plateDc();
      double h[4]{};
      for (int k = 1; k < 4; ++k)
      {
        double re = 0, im = 0;
        for (int i = n / 2; i < n; ++i)
        {
          re += y[size_t(i)] * std::cos(2.0 * 3.14159265358979 * 200.0 * k * i / 96000.0);
          im += y[size_t(i)] * std::sin(2.0 * 3.14159265358979 * 200.0 * k * i / 96000.0);
        }
        h[k] = std::sqrt(re * re + im * im);
      }
      return std::make_pair(20.0 * std::log10(h[2] / h[1]), h[1] * 4.0 / n / amp);
    };
    const auto clean = thd(0.02), dirty = thd(0.6);
    std::printf("      preamp: 20 mV gain %.1f H2 %.1f dB | 600 mV gain %.1f H2 %.1f dB\n", clean.second, clean.first,
                dirty.second, dirty.first);
    check(clean.first < -45.0 && dirty.first > -20.0 && dirty.second < 0.6 * clean.second,
          "preamp: clean when soft, compresses and adds even harmonics when driven");
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
