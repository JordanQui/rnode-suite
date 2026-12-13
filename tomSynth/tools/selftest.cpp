// Processor self test: factory bank, every engine x oversampling (finite,
// audible, <= 0 dBFS, pitch at C1 as in the MDM1), engine menu reset,
// velocity / wheel depths, aftertouch VCA, gate vs one shot, microtuning,
// user preset save / program change / replace / delete, state round trip,
// the Evolver distortion.
#include <cmath>
#include <cstdio>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "dsp/FactoryPresets.h"
#include "dsp/Toms.h"

static double value(TomProcessor& p, const char* id)
{
  auto* prm = p.apvts.getParameter(id);
  return prm->convertFrom0to1(prm->getValue());
}

// frequency from the zero crossings of x[a, b)
static double zeroCrossHz(const std::vector<tom::Real>& x, int a, int b, double sr)
{
  int first = -1, last = -1, count = 0;
  for (int i = std::max(1, a); i < std::min(b, int(x.size())); ++i)
    if (x[size_t(i - 1)] <= 0.f && x[size_t(i)] > 0.f)
    {
      if (first < 0) first = i;
      last = i;
      ++count;
    }
  return count > 1 ? sr * double(count - 1) / double(last - first) : 0.f;
}

// renders an engine alone (no JUCE): one hit, returns the left channel
static std::vector<tom::Real> renderEngine(int engine, int note, double vel, double seconds, double hold,
                                       std::vector<std::pair<int, tom::Real>> params = {}, int os = 2)
{
  tom::Engine e;
  const auto fp = tom::tomPreset("t", engine, {});
  for (auto [id, v] : fp.values) e.setParam(id, v);
  e.setParam(tom::oversampling, double(os));
  for (auto [id, v] : params) e.setParam(id, v);
  e.prepare(48000.0);
  const int total = int(seconds * 48000.f);
  std::vector<tom::Real> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
  int pos = 0;
  e.noteOn(note, vel);
  const int off = int(hold * 48000.f);
  while (pos < total)
  {
    const int n = std::min(48, total - pos);
    if (pos <= off && off < pos + n) e.noteOff(note);
    e.process(L.data() + pos, R.data() + pos, n);
    pos += n;
  }
  return L;
}

static double peakOf(const std::vector<tom::Real>& x, int a = 0, int b = -1)
{
  double m = 0.f;
  for (int i = a; i < (b < 0 ? int(x.size()) : b); ++i) m = std::max(m, std::abs(x[size_t(i)]));
  return m;
}

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  TomProcessor p;
  p.prepareToPlay(48000.0, 512);
  juce::AudioBuffer<float> buf(2, 512);
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    failures += ok ? 0 : 1;
  };
  auto set = [&](const char* id, double v) {
    auto* prm = p.apvts.getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(float(v)));
  };
  auto run = [&](int blocks, juce::MidiBuffer midi, double& peak) {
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
          const double v = buf.getSample(c, i);
          finite = finite && std::isfinite(v);
          peak = std::max(peak, std::abs(v));
        }
    }
    return finite;
  };
  auto silence = [&] {
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
    double pk = 0.f;
    run(1, off, pk);
    run(500, {}, pk); // 5 s: every tail is over
  };

  // 1. factory bank
  const int nFactory = int(tom::factoryPresets().size());
  check(p.presets.size() >= nFactory && p.presets.isFactory(0) && p.presets.nameOf(0) == "Init",
        "factory bank listed first");
  check(nFactory > tom::kNumEngines && p.presets.nameOf(1) == "Tom" && p.presets.nameOf(tom::kNumEngines) == tom::engineSpec(tom::kNumEngines - 1).name,
        "one factory sound per MDM1 engine");

  // 2. every factory sound plays, finite, audible, <= 0 dBFS
  bool allOk = true;
  for (int i = 0; i < nFactory; ++i)
  {
    p.loadPreset(i);
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 36, 0.9f), 0);
    m.addEvent(juce::MidiMessage::noteOff(1, 36), 400);
    double peak = 0.f;
    const bool ok = run(40, m, peak) && peak > 0.05f && peak <= 1.f;
    if (!ok) std::printf("      %s: peak %.3f\n", p.presets.nameOf(i).toRawUTF8(), double(peak));
    allOk = allOk && ok;
    silence();
  }
  check(allOk, "every factory sound plays (finite, audible, <= 0 dBFS)");

  // 3. every engine x oversampling, fader extremes, high and low keys
  bool extremes = true;
  for (int os = 0; os <= 2; ++os)
    for (int e = 0; e < tom::kNumEngines; ++e)
      for (int corner = 0; corner < 2; ++corner)
      {
        std::vector<std::pair<int, tom::Real>> params;
        for (int k = 0; k < tom::kNumSlots; ++k) params.emplace_back(tom::slotParam(k), double(corner));
        for (int note : {12, 36, 96})
        {
          const auto x = renderEngine(e, note, 1.f, 0.6f, 0.3f, params, os);
          bool finite = true;
          for (double v : x) finite = finite && std::isfinite(v);
          const double pk = peakOf(x);
          const bool ok = finite && pk <= 1.f;
          if (!ok)
            std::printf("      %s os %d corner %d note %d: peak %.3f finite %d\n", tom::engineSpec(e).name, os, corner,
                        note, double(pk), int(finite));
          extremes = extremes && ok;
        }
      }
  check(extremes, "every engine x 3 oversamplings, faders at 0 and 1, keys 12 / 36 / 96: finite, <= 0 dBFS");

  // 4. pitch: C1 plays the MDM1 reference, +12 keys = one octave
  {
    bool pitchOk = true;
    for (int e : {tom::k808Tom, tom::k606Tom, tom::k707Tom, tom::k909Tom})
    {
      std::vector<std::pair<int, tom::Real>> params = {{tom::slotParam(0), 1.f}}; // long decay
      const auto c1 = renderEngine(e, 36, 1.f, 1.2f, 1.f, params);
      const auto c2 = renderEngine(e, 48, 1.f, 1.2f, 1.f, params);
      const double f1 = zeroCrossHz(c1, 24000, 43200, 48000.f), f2 = zeroCrossHz(c2, 24000, 43200, 48000.f);
      const double ref = tom::engineSpec(e).pitchRef;
      std::printf("      %-9s C1 %.1f Hz (MDM1 %.0f)  C2 %.1f Hz\n", tom::engineSpec(e).name, double(f1), double(ref),
                  double(f2));
      pitchOk = pitchOk && std::abs(f1 / ref - 1.f) < 0.03f && std::abs(f2 / f1 - 2.f) < 0.06f;
    }
    check(pitchOk, "C1 = pitch of the MDM1 engine, C2 = one octave higher");
    // tuning table: Pythagorean moves E1 (40) away from equal temperament
    tom::TuningTable t;
    const auto info = tom::buildTuning(tom::kTunPythagorean, 0, "", "", t);
    check(info.ok && std::abs(t[40] - 40.f) > 0.05f && std::abs(t[36] - 36.f) < 0.001f, "Pythagorean table built");
  }

  // 5. engine menu: the faders of the new engine come back to their defaults
  {
    p.initSound();
    set("p1", 0.9f);
    set("v2", 0.5f);
    p.selectEngine(tom::k808Tom);
    const auto& spec = tom::engineSpec(tom::k808Tom);
    const double want = tom::slotPosition(spec.params[0], spec.params[0].def);
    check(std::lround(value(p, "engine")) == tom::k808Tom && std::abs(value(p, "p1") - want) < 0.001f
              && std::abs(value(p, "v2")) < 0.001f,
          "engine menu: 808 Tom selected, its faders at the MDM1 defaults, depths at 0");
    const auto t = p.apvts.getParameter("p1")->getCurrentValueAsText();
    std::printf("      808 decay fader reads \"%s\"\n", t.toRawUTF8());
    check(t == "500 ms", "slot text in the units of the engine");
  }

  // 6. velocity depth: soft hits move the fader (909 attack click)
  {
    auto click = [](double depth, double vel) {
      const auto x = renderEngine(tom::k909Tom, 36, vel, 0.05f, 0.04f,
                                  {{tom::velParam(1), depth}, {tom::velAmp, 0.f}, {tom::slotParam(0), 0.f}});
      double d = 0.; // first 4 ms: the attack noise is the fast part of the hit
      for (size_t i = 2; i < 192; ++i) d = std::max(d, std::abs(x[i] - 2. * x[i - 1] + x[i - 2]));
      return d;
    };
    const double flat = click(0.f, 0.3f), deep = click(1.f, 0.3f), full = click(1.f, 1.f), ref = click(0.f, 1.f);
    std::printf("      909 attack: depth 0 %.3f, depth 1 soft %.3f, depth 1 hard %.3f (ref %.3f)\n", double(flat),
                double(deep), double(full), double(ref));
    check(deep < 0.6f * flat && std::abs(full - ref) < 0.02f * ref + 1e-4f,
          "velocity depth: 127 = the fader, soft hits move it");
  }

  // 7. mod wheel moves the ringing hit (808 decay)
  {
    tom::Engine e;
    for (auto [id, v] : tom::tomPreset("t", tom::k808Tom, {{"decay", 0.3f}}).values) e.setParam(id, v);
    e.setParam(tom::wheelParam(0), 1.f);
    e.setParam(tom::envMode, double(tom::kEnvOneShot));
    e.prepare(48000.0);
    e.controller(1, 1.f);
    e.noteOn(36, 1.f);
    std::vector<tom::Real> L(48000), R(48000);
    e.process(L.data(), R.data(), 48000);
    const double late = peakOf(L, 24000, 28800); // 0.5 .. 0.6 s
    const auto dry = renderEngine(tom::k808Tom, 36, 1.f, 1.f, 0.f, {{tom::slotParam(0), tom::slotPosition(tom::engineSpec(tom::k808Tom).params[0], 0.3f)}, {tom::envMode, 1.f}});
    const double lateDry = peakOf(dry, 24000, 28800);
    std::printf("      808 at 0.5 s: wheel 0 %.4f, wheel up %.4f\n", double(lateDry), double(late));
    check(late > 10.f * lateDry + 1e-4f, "mod wheel depth lengthens the decay");
  }

  // 8. aftertouch: hold (depth > 0) and choke (depth < 0)
  {
    auto take = [](double depth, double pressure) {
      tom::Engine e;
      for (auto [id, v] : tom::tomPreset("t", tom::k808Tom, {{"decay", 0.3f}}).values) e.setParam(id, v);
      e.setParam(tom::touchDepth, depth);
      e.setParam(tom::touchTime, 0.1f);
      e.prepare(48000.0);
      e.noteOn(36, 1.f);
      e.channelPressure(pressure);
      std::vector<tom::Real> L(48000), R(48000);
      e.process(L.data(), R.data(), 48000);
      // 20..50 ms (after the click, which is outside the VCA in the SynthDef), 0.4..0.5 s
      return std::make_pair(peakOf(L, 960, 2400), peakOf(L, 19200, 24000));
    };
    const auto none = take(0.f, 1.f), hold = take(1.f, 1.f), holdNoPress = take(1.f, 0.f), choke = take(-1.f, 1.f);
    std::printf("      0.45 s: off %.3f, hold %.3f, hold without pressure %.3f | 50 ms: off %.3f, choke %.3f\n",
                double(none.second), double(hold.second), double(holdNoPress.second), double(none.first),
                double(choke.first));
    check(hold.second > 0.5f * none.first && holdNoPress.second < 0.5f * none.second + 0.01f,
          "aftertouch > VCA: the pressure holds the sound, without it the hit dies after AT HIT");
    check(choke.first < 0.1f * none.first, "aftertouch < 0: the pressure chokes the hit (the click stays, as in the SynthDef)");
  }

  // 9. gate (key held) vs one shot
  {
    const auto gate = renderEngine(tom::kMdEfmSd, 36, 1.f, 1.2f, 1.f);
    const auto shot = renderEngine(tom::kMdEfmSd, 36, 1.f, 1.2f, 1.f, {{tom::envMode, 1.f}});
    const double g = peakOf(gate, 38400, 43200), s = peakOf(shot, 38400, 43200);
    std::printf("      0.8 s, key held: gate %.3f, one shot %.4f\n", double(g), double(s));
    bool heard = true; // One Shot, or a pad that closes the note at once
    for (int e = 0; e < tom::kNumEngines; ++e)
    {
      const double held = peakOf(renderEngine(e, 36, 1.f, 0.3f, 1.f)),
                   one = peakOf(renderEngine(e, 36, 1.f, 0.3f, 1.f, {{tom::envMode, 1.f}})),
                   zero = peakOf(renderEngine(e, 36, 1.f, 0.3f, 0.f));
      const bool ok = one > 0.3f * held && zero > 0.3f * held;
      if (!ok) std::printf("      %s: held %.3f, one shot %.3f, zero length %.3f\n", tom::engineSpec(e).name, held, one, zero);
      heard = heard && ok;
    }
    check(heard, "One Shot and zero length notes are heard on every engine");
    check(g > 0.3f && s < 0.01f, "Gate: the body sustains while the key is held; One Shot: it decays");
  }

  // 10. a new hit closes the previous one, which rings out (overlapping tails)
  {
    tom::Engine e;
    for (auto [id, v] : tom::tomPreset("t", tom::k808Tom, {{"decay", 2.f}}).values) e.setParam(id, v);
    e.prepare(48000.0);
    std::vector<tom::Real> L(4800), R(4800);
    bool finite = true;
    int maxVoices = 0;
    for (int h = 0; h < 40; ++h) // 40 hits, 100 ms apart
    {
      e.noteOn(36 + (h % 5), 1.f);
      e.process(L.data(), R.data(), 4800);
      e.noteOff(36 + (h % 5));
      for (double v : L) finite = finite && std::isfinite(v) && std::abs(v) <= 1.f;
      maxVoices = std::max(maxVoices, e.live.voices.load());
    }
    std::printf("      40 hits 100 ms apart, decay 2 s: up to %d ringing hits\n", maxVoices);
    check(finite && maxVoices >= 4 && maxVoices <= tom::Engine::kVoices + 2, "overlapping tails, voice stealing");
  }

  // 11. TRIGGER button
  {
    p.loadPreset(0);
    double peak = 0.f;
    run(5, {}, peak);
    p.triggerFromUi();
    run(4, {}, peak);
    check(peak > 0.05f, "trigger button strikes a hit");
    silence();
  }

  // 11b. 64-bit host buffers and 32-bit ones give the same sound; a 32-bit
  // block larger than the double scratch is rendered in slices (MIDI split)
  {
    auto renderHost = [](bool dbl, int block) {
      TomProcessor q;
      q.prepareToPlay(48000.0, 512);
      q.loadPreset(1);
      const int total = 9600;
      std::vector<double> out;
      juce::AudioBuffer<float> bf(2, block);
      juce::AudioBuffer<double> bd(2, block);
      for (int pos = 0; pos < total; pos += block)
      {
        juce::MidiBuffer m;
        if (pos == 0) m.addEvent(juce::MidiMessage::noteOn(1, 36, (juce::uint8) 110), 1500);
        if (pos <= 6000 && 6000 < pos + block) m.addEvent(juce::MidiMessage::noteOn(1, 43, (juce::uint8) 90), 6000 - pos);
        if (dbl)
        {
          bd.clear();
          q.processBlock(bd, m);
          for (int i = 0; i < block; ++i) out.push_back(bd.getSample(0, i));
        }
        else
        {
          bf.clear();
          q.processBlock(bf, m);
          for (int i = 0; i < block; ++i) out.push_back(bf.getSample(0, i));
        }
      }
      return out;
    };
    const auto d = renderHost(true, 4800), f = renderHost(false, 4800);
    double err = 0., pk = 0.;
    for (size_t i = 0; i < d.size(); ++i)
    {
      err = std::max(err, std::abs(d[i] - f[i]));
      pk = std::max(pk, std::abs(d[i]));
    }
    std::printf("      64-bit vs 32-bit host: peak %.3f, max difference %.2e\n", pk, err);
    check(pk > 0.05 && err < 1e-6, "double precision host path = float host path (sliced MIDI)");
  }

  // 12. user presets: save, program change (bank select), replace, delete
  p.selectEngine(tom::kModoTom);
  set("p2", 0.8f);
  const int a = p.savePreset("__tom_selftest_A__");
  check(a >= nFactory && p.presets.nameOf(a) == "__tom_selftest_A__", "save user preset (after the factory bank)");
  check(p.presets.userFolder().getChildFile("__tom_selftest_A__.tompreset").existsAsFile(), "preset file written");
  p.selectEngine(tom::kTomAnalog);
  {
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::controllerEvent(1, 0, a / 128), 0);
    m.addEvent(juce::MidiMessage::programChange(1, a % 128), 10);
    double peak = 0.f;
    run(1, m, peak);
    check(std::lround(value(p, "engine")) == tom::kModoTom && std::abs(value(p, "p2") - 0.8f) < 0.001f,
          "program change recalls the user preset (engine + faders)");
  }
  check(!p.isPresetModified(), "recalled preset is not modified");
  set("haasMix", 40.f);
  check(p.isPresetModified(), "edit marks the preset modified");
  check(p.replacePreset(a), "replace user preset");
  p.loadPreset(0);
  p.loadPreset(a);
  check(std::abs(value(p, "haasMix") - 40.f) < 0.01f, "replaced values reload");
  check(!p.replacePreset(1), "factory presets are read only");

  // 13. state round trip
  {
    set("tune", 3.33f);
    set("lowFreq", 77.f);
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    set("tune", 8.f);
    set("lowFreq", 200.f);
    p.setStateInformation(mb.getData(), int(mb.getSize()));
    check(std::abs(value(p, "tune") - 3.33f) < 0.01f && std::abs(value(p, "lowFreq") - 77.f) < 0.2f,
          "state round trip");
  }
  check(p.deletePreset(p.presets.indexOf("__tom_selftest_A__", true)), "delete user preset");
  check(p.presets.indexOf("__tom_selftest_A__", true) < 0, "deleted preset gone");

  // 14. the Evolver distortion + noise gate
  {
    auto take = [](double dist) {
      return renderEngine(tom::k808Tom, 36, 1.f, 4.f, 0.05f, {{tom::slotParam(0), 0.2f}, {tom::distortion, dist}});
    };
    const auto off = take(0.f), hard = take(99.f), again = take(0.f);
    bool same = true;
    for (size_t i = 0; i < off.size(); ++i) same = same && off[i] == again[i];
    auto rms = [](const std::vector<tom::Real>& x) {
      double s = 0.0;
      for (int i = 0; i < 9600; ++i) s += double(x[size_t(i)]) * double(x[size_t(i)]);
      return double(std::sqrt(s / 9600.0));
    };
    auto end = [](const std::vector<tom::Real>& x) {
      int e = 0;
      for (int i = 0; i < int(x.size()); ++i)
        if (std::abs(x[size_t(i)]) > 1e-5f) e = i;
      return double(e) / 48000.f;
    };
    std::printf("      off: rms %.3f end %.2f s | 99: rms %.3f end %.2f s\n", double(rms(off)), double(end(off)),
                double(rms(hard)), double(end(hard)));
    check(same, "renders are deterministic (same noise, same hit)");
    check(rms(hard) > 1.3f * rms(off) && peakOf(hard) <= 1.f, "distortion: denser, <= 0 dBFS");
    // gate only (DIST 1): a hit under the -54 dB threshold never opens it
    const auto quietOff = renderEngine(tom::k808Tom, 36, 0.002f, 0.5f, 0.05f, {{tom::distortion, 0.f}});
    const auto quietGated = renderEngine(tom::k808Tom, 36, 0.002f, 0.5f, 0.05f, {{tom::distortion, 1.f}});
    const auto loudGated = renderEngine(tom::k808Tom, 36, 1.f, 0.5f, 0.05f, {{tom::distortion, 1.f}});
    const auto loudOff = renderEngine(tom::k808Tom, 36, 1.f, 0.5f, 0.05f, {{tom::distortion, 0.f}});
    std::printf("      gate only: quiet hit %.5f -> %.5f, loud hit %.3f -> %.3f\n", double(peakOf(quietOff)),
                double(peakOf(quietGated)), double(peakOf(loudOff)), double(peakOf(loudGated)));
    check(peakOf(quietOff) > 1e-4f && peakOf(quietGated) < 0.1f * peakOf(quietOff)
              && peakOf(loudGated) > 0.9f * peakOf(loudOff),
          "Evolver noise gate: closed under -54 dB, open on a hit");
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
