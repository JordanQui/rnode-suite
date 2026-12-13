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
#include "dsp/Kicks.h"
#include "dsp/LineAmp.h"

static float value(KickProcessor& p, const char* id)
{
  auto* prm = p.apvts.getParameter(id);
  return prm->convertFrom0to1(prm->getValue());
}

// frequency from the zero crossings of x[a, b)
static float zeroCrossHz(const std::vector<kck::real>& x, int a, int b, float sr)
{
  int first = -1, last = -1, count = 0;
  for (int i = std::max(1, a); i < std::min(b, int(x.size())); ++i)
    if (x[size_t(i - 1)] <= 0.f && x[size_t(i)] > 0.f)
    {
      if (first < 0) first = i;
      last = i;
      ++count;
    }
  return count > 1 ? sr * float(count - 1) / float(last - first) : 0.f;
}

// renders an engine alone (no JUCE): one hit, returns the left channel
static std::vector<kck::real> renderEngine(int engine, int note, float vel, float seconds, float hold,
                                       std::vector<std::pair<int, float>> params = {}, int os = 2)
{
  kck::Engine e;
  const auto fp = kck::kickPreset("t", engine, {});
  for (auto [id, v] : fp.values) e.setParam(id, v);
  e.setParam(kck::oversampling, float(os));
  for (auto [id, v] : params) e.setParam(id, v);
  e.prepare(48000.0);
  const int total = int(seconds * 48000.f);
  std::vector<kck::real> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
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

static float peakOf(const std::vector<kck::real>& x, int a = 0, int b = -1)
{
  kck::real m = 0;
  for (int i = a; i < (b < 0 ? int(x.size()) : b); ++i) m = std::max(m, std::abs(x[size_t(i)]));
  return float(m);
}

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  KickProcessor p;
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
    float pk = 0.f;
    run(1, off, pk);
    run(500, {}, pk); // 5 s: every tail is over
  };

  // 1. factory bank
  const int nFactory = int(kck::factoryPresets().size());
  check(p.presets.size() >= nFactory && p.presets.isFactory(0) && p.presets.nameOf(0) == "Init",
        "factory bank listed first");
  check(nFactory > kck::kNumEngines && p.presets.nameOf(1) == "MI Kick" && p.presets.nameOf(13) == "Modo BD",
        "one factory sound per MDM1 engine");

  // 2. every factory sound plays, finite, audible, <= 0 dBFS
  bool allOk = true;
  for (int i = 0; i < nFactory; ++i)
  {
    p.loadPreset(i);
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 36, 0.9f), 0);
    m.addEvent(juce::MidiMessage::noteOff(1, 36), 400);
    float peak = 0.f;
    const bool ok = run(40, m, peak) && peak > 0.05f && peak <= 1.f;
    if (!ok) std::printf("      %s: peak %.3f\n", p.presets.nameOf(i).toRawUTF8(), double(peak));
    allOk = allOk && ok;
    silence();
  }
  check(allOk, "every factory sound plays (finite, audible, <= 0 dBFS)");

  // 3. every engine x oversampling, fader extremes, high and low keys
  bool extremes = true;
  for (int os = 0; os <= 2; ++os)
    for (int e = 0; e < kck::kNumEngines; ++e)
      for (int corner = 0; corner < 2; ++corner)
      {
        std::vector<std::pair<int, float>> params;
        for (int k = 0; k < kck::kNumSlots; ++k) params.emplace_back(kck::slotParam(k), float(corner));
        for (int note : {12, 36, 96})
        {
          const auto x = renderEngine(e, note, 1.f, 0.6f, 0.3f, params, os);
          bool finite = true;
          for (auto v : x) finite = finite && std::isfinite(v);
          const float pk = peakOf(x);
          const bool ok = finite && pk <= 1.f;
          if (!ok)
            std::printf("      %s os %d corner %d note %d: peak %.3f finite %d\n", kck::engineSpec(e).name, os, corner,
                        note, double(pk), int(finite));
          extremes = extremes && ok;
        }
      }
  check(extremes, "13 engines x 3 oversamplings, faders at 0 and 1, keys 12 / 36 / 96: finite, <= 0 dBFS");

  // 4. pitch: C1 plays the MDM1 reference, +12 keys = one octave
  {
    bool pitchOk = true;
    for (int e : {kck::k808Bd, kck::k606Bd, kck::kMdEfmBd, kck::kFmKick})
    {
      std::vector<std::pair<int, float>> params = {{kck::slotParam(0), 1.f}}; // long decay
      const auto c1 = renderEngine(e, 36, 1.f, 1.2f, 1.f, params);
      const auto c2 = renderEngine(e, 48, 1.f, 1.2f, 1.f, params);
      const float f1 = zeroCrossHz(c1, 24000, 43200, 48000.f), f2 = zeroCrossHz(c2, 24000, 43200, 48000.f);
      const float ref = kck::engineSpec(e).pitchRef;
      std::printf("      %-9s C1 %.1f Hz (MDM1 %.0f)  C2 %.1f Hz\n", kck::engineSpec(e).name, double(f1), double(ref),
                  double(f2));
      pitchOk = pitchOk && std::abs(f1 / ref - 1.f) < 0.03f && std::abs(f2 / f1 - 2.f) < 0.06f;
    }
    check(pitchOk, "C1 = pitch of the MDM1 engine, C2 = one octave higher");
    // tuning table: Pythagorean moves E1 (40) away from equal temperament
    kck::TuningTable t;
    const auto info = kck::buildTuning(kck::kTunPythagorean, 0, "", "", t);
    check(info.ok && std::abs(t[40] - 40.) > 0.05 && std::abs(t[36] - 36.) < 0.001, "Pythagorean table built");
  }

  // 5. engine menu: the faders of the new engine come back to their defaults
  {
    p.initSound();
    set("p1", 0.9f);
    set("v2", 0.5f);
    p.selectEngine(kck::k808Bd);
    const auto& spec = kck::engineSpec(kck::k808Bd);
    const float want = kck::slotPosition(spec.params[0], spec.params[0].def);
    check(std::lround(value(p, "engine")) == kck::k808Bd && std::abs(value(p, "p1") - want) < 0.001f
              && std::abs(value(p, "v2")) < 0.001f,
          "engine menu: 808 BD selected, its faders at the MDM1 defaults, depths at 0");
    const auto t = p.apvts.getParameter("p1")->getCurrentValueAsText();
    std::printf("      808 decay fader reads \"%s\"\n", t.toRawUTF8());
    check(t == "1.50 s", "slot text in the units of the engine");
  }

  // 6. velocity depth: soft hits move the fader (909 attack click)
  {
    auto click = [](float depth, float vel) {
      const auto x = renderEngine(kck::k909Bd, 36, vel, 0.05f, 0.04f,
                                  {{kck::velParam(1), depth}, {kck::velAmp, 0.f}, {kck::slotParam(0), 0.f}});
      return peakOf(x, 0, 96); // first 2 ms: the attack noise
    };
    const float flat = click(0.f, 0.3f), deep = click(1.f, 0.3f), full = click(1.f, 1.f), ref = click(0.f, 1.f);
    std::printf("      909 attack: depth 0 %.3f, depth 1 soft %.3f, depth 1 hard %.3f (ref %.3f)\n", double(flat),
                double(deep), double(full), double(ref));
    check(deep < 0.6f * flat && std::abs(full - ref) < 0.02f * ref + 1e-4f,
          "velocity depth: 127 = the fader, soft hits move it");
  }

  // 7. mod wheel moves the ringing hit (808 decay)
  {
    kck::Engine e;
    for (auto [id, v] : kck::kickPreset("t", kck::k808Bd, {{"decay", 0.3f}}).values) e.setParam(id, v);
    e.setParam(kck::wheelParam(0), 1.f);
    e.setParam(kck::envMode, float(kck::kEnvOneShot));
    e.prepare(48000.0);
    e.controller(1, 1.f);
    e.noteOn(36, 1.f);
    std::vector<kck::real> L(48000), R(48000);
    e.process(L.data(), R.data(), 48000);
    const float late = peakOf(L, 24000, 28800); // 0.5 .. 0.6 s
    const auto dry = renderEngine(kck::k808Bd, 36, 1.f, 1.f, 0.f, {{kck::slotParam(0), kck::slotPosition(kck::engineSpec(kck::k808Bd).params[0], 0.3f)}, {kck::envMode, 1.f}});
    const float lateDry = peakOf(dry, 24000, 28800);
    std::printf("      808 at 0.5 s: wheel 0 %.4f, wheel up %.4f\n", double(lateDry), double(late));
    check(late > 10.f * lateDry + 1e-4f, "mod wheel depth lengthens the decay");
  }

  // 8. aftertouch: hold (depth > 0) and choke (depth < 0)
  {
    auto take = [](float depth, float pressure) {
      kck::Engine e;
      for (auto [id, v] : kck::kickPreset("t", kck::k808Bd, {{"decay", 0.3f}}).values) e.setParam(id, v);
      e.setParam(kck::touchDepth, depth);
      e.setParam(kck::touchTime, 0.1f);
      e.prepare(48000.0);
      e.noteOn(36, 1.f);
      e.channelPressure(pressure);
      std::vector<kck::real> L(48000), R(48000);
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
    const auto gate = renderEngine(kck::kMdEfmBd, 36, 1.f, 1.2f, 1.f);
    const auto shot = renderEngine(kck::kMdEfmBd, 36, 1.f, 1.2f, 1.f, {{kck::envMode, 1.f}});
    const float g = peakOf(gate, 38400, 43200), s = peakOf(shot, 38400, 43200);
    std::printf("      0.8 s, key held: gate %.3f, one shot %.4f\n", double(g), double(s));
    check(g > 0.3f && s < 0.01f, "Gate: the body sustains while the key is held; One Shot: it decays");
  }

  // 10. a new hit closes the previous one, which rings out (overlapping tails)
  {
    kck::Engine e;
    for (auto [id, v] : kck::kickPreset("t", kck::k808Bd, {{"decay", 2.f}}).values) e.setParam(id, v);
    e.prepare(48000.0);
    std::vector<kck::real> L(4800), R(4800);
    bool finite = true;
    int maxVoices = 0;
    for (int h = 0; h < 40; ++h) // 40 hits, 100 ms apart
    {
      e.noteOn(36 + (h % 5), 1.f);
      e.process(L.data(), R.data(), 4800);
      e.noteOff(36 + (h % 5));
      for (auto v : L) finite = finite && std::isfinite(v) && std::abs(v) <= 1;
      maxVoices = std::max(maxVoices, e.live.voices.load());
    }
    std::printf("      40 hits 100 ms apart, decay 2 s: up to %d ringing hits\n", maxVoices);
    check(finite && maxVoices >= 4 && maxVoices <= kck::Engine::kVoices + 2, "overlapping tails, voice stealing");
  }

  // 11. 64-bit host processing: same hit through a float and a double buffer
  {
    check(p.supportsDoublePrecisionProcessing(), "64-bit processing offered to the host");
    KickProcessor pf, pd;
    pf.prepareToPlay(48000.0, 512);
    pd.prepareToPlay(48000.0, 512);
    pf.loadPreset(7);
    pd.loadPreset(7);
    juce::AudioBuffer<float> bf(2, 512);
    juce::AudioBuffer<double> bd(2, 512);
    double maxDiff = 0.0, peak = 0.0;
    bool finite = true;
    for (int b = 0; b < 60; ++b)
    {
      juce::MidiBuffer mf, md;
      if (b == 0)
      {
        mf.addEvent(juce::MidiMessage::noteOn(1, 36, 0.9f), 100);
        md.addEvent(juce::MidiMessage::noteOn(1, 36, 0.9f), 100);
      }
      bf.clear();
      bd.clear();
      pf.processBlock(bf, mf);
      pd.processBlock(bd, md);
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
        {
          const double d = bd.getSample(c, i);
          finite = finite && std::isfinite(d);
          peak = std::max(peak, std::abs(d));
          maxDiff = std::max(maxDiff, std::abs(d - double(bf.getSample(c, i))));
        }
    }
    std::printf("      double buffer peak %.3f, |double - float| max %.2e\n", peak, maxDiff);
    check(finite && peak > 0.1 && maxDiff < 1e-7, "64-bit host buffer = the 32-bit one before rounding");
  }

  // 12. TRIGGER button
  {
    p.loadPreset(0);
    float peak = 0.f;
    run(5, {}, peak);
    p.triggerFromUi();
    run(4, {}, peak);
    check(peak > 0.05f, "trigger button strikes a hit");
    silence();
  }

  // 13. user presets: save, program change (bank select), replace, delete
  p.selectEngine(kck::kModoBd);
  set("p2", 0.8f);
  const int a = p.savePreset("__kck_selftest_A__");
  check(a >= nFactory && p.presets.nameOf(a) == "__kck_selftest_A__", "save user preset (after the factory bank)");
  check(p.presets.userFolder().getChildFile("__kck_selftest_A__.kckpreset").existsAsFile(), "preset file written");
  p.selectEngine(kck::kMiKick);
  {
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::controllerEvent(1, 0, a / 128), 0);
    m.addEvent(juce::MidiMessage::programChange(1, a % 128), 10);
    float peak = 0.f;
    run(1, m, peak);
    check(std::lround(value(p, "engine")) == kck::kModoBd && std::abs(value(p, "p2") - 0.8f) < 0.001f,
          "program change recalls the user preset (engine + faders)");
  }
  check(!p.isPresetModified(), "recalled preset is not modified");
  set("spread", 40.f);
  check(p.isPresetModified(), "edit marks the preset modified");
  check(p.replacePreset(a), "replace user preset");
  p.loadPreset(0);
  p.loadPreset(a);
  check(std::abs(value(p, "spread") - 40.f) < 0.01f, "replaced values reload");
  check(!p.replacePreset(1), "factory presets are read only");

  // 14. state round trip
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
  check(p.deletePreset(p.presets.indexOf("__kck_selftest_A__", true)), "delete user preset");
  check(p.presets.indexOf("__kck_selftest_A__", true) < 0, "deleted preset gone");

  // 15. the Evolver distortion + noise gate
  {
    auto take = [](float dist) {
      return renderEngine(kck::k808Bd, 36, 1.f, 4.f, 0.05f, {{kck::slotParam(0), 0.2f}, {kck::distortion, dist}});
    };
    const auto off = take(0.f), hard = take(99.f), again = take(0.f);
    bool same = true;
    for (size_t i = 0; i < off.size(); ++i) same = same && off[i] == again[i];
    auto rms = [](const std::vector<kck::real>& x) {
      double s = 0.0;
      for (int i = 0; i < 9600; ++i) s += double(x[size_t(i)]) * double(x[size_t(i)]);
      return float(std::sqrt(s / 9600.0));
    };
    auto end = [](const std::vector<kck::real>& x) {
      int e = 0;
      for (int i = 0; i < int(x.size()); ++i)
        if (std::abs(x[size_t(i)]) > 1e-5f) e = i;
      return float(e) / 48000.f;
    };
    std::printf("      off: rms %.3f end %.2f s | 99: rms %.3f end %.2f s\n", double(rms(off)), double(end(off)),
                double(rms(hard)), double(end(hard)));
    check(same, "renders are deterministic (same noise, same hit)");
    check(rms(hard) > 1.3f * rms(off) && peakOf(hard) <= 1.f, "distortion: denser, <= 0 dBFS");
    // gate only (DIST 1): a hit under the -54 dB threshold never opens it
    const auto quietOff = renderEngine(kck::k808Bd, 36, 0.002f, 0.5f, 0.05f, {{kck::distortion, 0.f}});
    const auto quietGated = renderEngine(kck::k808Bd, 36, 0.002f, 0.5f, 0.05f, {{kck::distortion, 1.f}});
    const auto loudGated = renderEngine(kck::k808Bd, 36, 1.f, 0.5f, 0.05f, {{kck::distortion, 1.f}});
    const auto loudOff = renderEngine(kck::k808Bd, 36, 1.f, 0.5f, 0.05f, {{kck::distortion, 0.f}});
    std::printf("      gate only: quiet hit %.5f -> %.5f, loud hit %.3f -> %.3f\n", double(peakOf(quietOff)),
                double(peakOf(quietGated)), double(peakOf(loudOff)), double(peakOf(loudGated)));
    check(peakOf(quietOff) > 1e-4f && peakOf(quietGated) < 0.1f * peakOf(quietOff)
              && peakOf(loudGated) > 0.9f * peakOf(loudOff),
          "Evolver noise gate: closed under -54 dB, open on a hit");
  }

  // 16. the analog character of evoPlugin
  {
    auto take = [](float an, int engine) {
      return renderEngine(engine, 36, 1.f, 1.f, 0.05f, {{kck::analog, an}});
    };
    // default = worn (100, every plug of the suite); 0 bypasses every analog stage:
    // the hit is then the same whatever the voice that plays it (two
    // successive hits, below) and the same render after render
    bool nominal = std::abs(kck::paramDefs()[size_t(kck::analog)].def - 100.f) < 1e-6f, bypass = true;
    for (int e : {kck::k808Bd, kck::kPlaitsBd, kck::kBraidsBd})
    {
      const auto def = renderEngine(e, 36, 1.f, 1.f, 0.05f), zero = take(0.f, e), zero2 = take(0.f, e);
      bool differs = false;
      for (size_t i = 0; i < def.size(); ++i)
      {
        bypass = bypass && zero[i] == zero2[i];
        differs = differs || def[i] != zero[i];
      }
      nominal = nominal && differs;
    }
    check(nominal && bypass, "Analog Character: 100 by default (the suite), 0 = the ideal engine");
    // worn: the same hit, coloured (a few cents / percents apart, so the
    // levels are compared, not the samples), every engine safe
    bool safe = true;
    double worst = 0.0;
    for (int e = 0; e < kck::kNumEngines; ++e)
    {
      const auto ideal = take(0.f, e), worn = take(100.f, e);
      double ei = 0.0, ew = 0.0;
      for (size_t i = 0; i < ideal.size(); ++i)
      {
        safe = safe && std::isfinite(double(worn[i])) && std::abs(worn[i]) <= 1.0;
        ei += double(ideal[i]) * double(ideal[i]);
        ew += double(worn[i]) * double(worn[i]);
      }
      const double db = 10.0 * std::log10(std::max(ew, 1e-30) / std::max(ei, 1e-30));
      if (std::abs(db) > std::abs(worst)) worst = db;
    }
    // (the output EQ of evoPlugin, +1.2 dB at 90 Hz when worn, is gone: the
    // line amplifier has unity gain, so the hits are 0.3 .. 1.4 dB under
    // their former worn level)
    std::printf("      worn (100) vs ideal: largest level change %+.2f dB\n", worst);
    check(safe && std::abs(worst) < 2.0, "Analog Character 100: finite, <= 0 dBFS, the same level within 2 dB");
    // two hits on two voices of the pool: same pitch when ideal, a few
    // cents apart at nominal (component tolerances)
    auto twoHits = [](float an) {
      kck::Engine e;
      for (auto [id, v] : kck::kickPreset("t", kck::k808Bd, {}).values) e.setParam(id, v);
      e.setParam(kck::analog, an);
      e.prepare(48000.0);
      std::vector<kck::real> L(96000), R(96000);
      for (int h = 0; h < 2; ++h)
      {
        e.noteOn(36, 1.f);
        e.process(L.data() + 48000 * h, R.data() + 48000 * h, 48000);
        e.noteOff(36);
        e.allNotesOff();
      }
      const float f1 = zeroCrossHz(L, 4800, 19200, 48000.f), f2 = zeroCrossHz(L, 48000 + 4800, 48000 + 19200, 48000.f);
      return 1200.0 * std::abs(std::log2(double(f2) / double(f1)));
    };
    const double centsIdeal = twoHits(0.f), centsNominal = twoHits(50.f);
    std::printf("      two hits, pitch apart: ideal %.3f cents, nominal %.3f cents\n", centsIdeal, centsNominal);
    check(centsIdeal < 0.05 && centsNominal > 0.2 && centsNominal < 20.0,
          "Analog Character 50: each voice of the pool has its own components");
  }

  // 17. the line amplifier of the track (LineAmp.h): the warming circuit
  {
    // no hit, no output: the stage sits at its operating point
    kck::Engine e;
    e.setParam(kck::analog, 100.f);
    e.prepare(48000.0);
    std::vector<kck::real> L(48000), R(48000);
    e.process(L.data(), R.data(), 48000);
    float silent = peakOf(L);
    check(silent == 0.f, "line amplifier: silence stays silence (no drift of the operating point)");
    // centred hits: one circuit per side, both sides the same
    const auto l = renderEngine(kck::k808Bd, 36, 1.f, 0.5f, 0.05f, {{kck::analog, 100.f}});
    kck::Engine e2;
    for (auto [id, v] : kck::kickPreset("t", kck::k808Bd, {}).values) e2.setParam(id, v);
    e2.setParam(kck::analog, 100.f);
    e2.prepare(48000.0);
    e2.noteOn(36, 1.f);
    e2.process(L.data(), R.data(), 24000);
    double side = 0;
    for (int i = 0; i < 24000; ++i) side = std::max(side, double(std::abs(L[size_t(i)] - R[size_t(i)])));
    check(side < 1e-9 && peakOf(l) > 0.1f, "line amplifier: a centred hit stays mono");
    // memory: a loud low tone moves the bias of the input capacitor, which
    // comes back through Rb Cin (47 ms) once the tone stops
    kck::LineAmp amp;
    amp.setRate(192000);
    std::vector<kck::real> a(16), b(16);
    // (the bias also carries the 50 Hz itself through the 3.4 Hz high-pass:
    // its mean over the last cycle is the shift)
    double shifted = 0;
    const int blocks = 12 * 3000, last = 240; // 200 ms of 50 Hz at 1.6, last cycle averaged
    for (int k = 0; k < blocks; ++k)
    {
      for (int i = 0; i < 16; ++i) a[size_t(i)] = b[size_t(i)] = 1.6 * std::sin(6.283185307 * 50 * (k * 16 + i) / 192000.0);
      amp.process(a.data(), b.data(), 16, 2);
      if (k >= blocks - last) shifted += amp.bias(0) / last;
    }
    for (int k = 0; k < 12 * 3000; ++k) // 200 ms of silence
    {
      std::fill(a.begin(), a.end(), 0.0);
      std::fill(b.begin(), b.end(), 0.0);
      amp.process(a.data(), b.data(), 16, 2);
    }
    std::printf("      bias after 200 ms at 50 Hz / 1.6: %+.3f V, 200 ms later %+.4f V\n", shifted, amp.bias(0));
    check(shifted > 0.05 && std::abs(amp.bias(0)) < 0.03 * shifted,
          "line amplifier: saturation shifts the bias, which recovers (memory)");
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
