// Processor self test: factory bank, engines (every engine x model rate x
// oversampling, extreme settings), engine menu, MDM1 behaviours (choke,
// velocity / wheel depths, aftertouch VCA), user presets, state, the Evolver
// distortion, and the levels of a few engines against the MDM1 (scsynth
// renders of studio/modules/drums.scd, 48 kHz, amp 0.8).
#include <cmath>
#include <cstdio>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "dsp/FactoryPresets.h"

static float value(ClapProcessor& p, const char* id)
{
  auto* prm = p.apvts.getParameter(id);
  return prm->convertFrom0to1(prm->getValue());
}

// offline engine render (no JUCE): mono mid, n samples at 48 kHz
static std::vector<float> renderEngine(clp::Engine& e, int samples, std::vector<std::pair<int, float>> hits = {{0, 1.f}},
                                       int holdSamples = 4800, int note = 60)
{
  e.prepare(48000.0);
  std::vector<float> out(static_cast<size_t>(samples)), L(32), R(32);
  for (int pos = 0; pos < samples; pos += 32)
  {
    for (auto [t, v] : hits)
    {
      if (t >= pos && t < pos + 32) e.noteOn(note, v);
      if (t + holdSamples >= pos && t + holdSamples < pos + 32) e.noteOff(note);
    }
    e.process(L.data(), R.data(), 32);
    for (int i = 0; i < 32 && pos + i < samples; ++i) out[size_t(pos + i)] = 0.5f * (L[size_t(i)] + R[size_t(i)]);
  }
  return out;
}

// without the sines of the hands: the MDM1 engine alone
static void noBody(clp::Engine& e)
{
  e.setParam(clp::bodyLevel1, 0.f);
  e.setParam(clp::bodyLevel2, 0.f);
}

// -40 dB length (relative to the peak), s
static float length40(const std::vector<float>& x)
{
  float pk = 0.f;
  for (float v : x) pk = std::max(pk, std::abs(v));
  int last = 0;
  for (size_t i = 0; i < x.size(); ++i)
    if (std::abs(x[i]) > 0.01f * pk) last = int(i);
  return float(last) / 48000.f;
}

// RMS over 150 ms from the onset (5 % of the peak), dB: same as the analysis of the scsynth renders
static float onsetRms(const std::vector<float>& x)
{
  float pk = 0.f;
  for (float v : x) pk = std::max(pk, std::abs(v));
  size_t on = 0;
  while (on < x.size() && std::abs(x[on]) < 0.05f * pk) ++on;
  double s = 0.0;
  size_t n = 0;
  for (size_t i = on; i < std::min(x.size(), on + 7200); ++i, ++n) s += double(x[i]) * double(x[i]);
  return float(10.0 * std::log10(s / double(std::max<size_t>(n, 1)) + 1e-20));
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
  ClapProcessor p;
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
    run(400, {}, pk); // ~4 s: long tails out
  };

  // 1. factory bank
  const int nFactory = int(clp::factoryPresets().size());
  check(p.presets.size() >= nFactory && p.presets.isFactory(0) && p.presets.nameOf(0) == "Init",
        "factory bank listed first");

  // 2. every factory sound plays, finite, audible, under 0 dBFS (the key is
  // held 1.5 s)
  bool allOk = true;
  for (int i = 0; i < nFactory; ++i)
  {
    p.loadPreset(i);
    juce::MidiBuffer m, off;
    m.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
    off.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
    float peak = 0.f, peak2 = 0.f;
    const bool ok = run(140, m, peak) && run(100, off, peak2) && std::max(peak, peak2) > 0.01f
                    && std::max(peak, peak2) <= 1.f;
    peak = std::max(peak, peak2);
    if (!ok) std::printf("      %s: peak %.4f\n", p.presets.nameOf(i).toRawUTF8(), double(peak));
    allOk = allOk && ok;
    silence();
  }
  check(allOk, "every factory sound plays (finite, audible, <= 0 dBFS)");

  // 3. every engine x model rate x oversampling, slots at both ends
  {
    bool ok = true;
    for (int e = 0; e < clp::kNumEngines; ++e)
      for (int mr = 0; mr <= 1; ++mr)
        for (int os = 0; os <= 2; os += (mr == 0 ? 2 : 1))
          for (float pos : {0.f, 1.f})
          {
            clp::Engine eng;
            eng.loadEngineDefaults(e);
            eng.setParam(clp::modelRate, float(mr));
            eng.setParam(clp::oversampling, float(os));
            for (int s = 0; s < clp::kNumSlots; ++s)
              if (clp::slotSpec(e, s)) eng.setParam(clp::slotParam(s), pos);
            for (int b = 0; b < 4; ++b) eng.setParam(clp::eqGainParam(b), pos > 0.5f ? 20.f : -60.f);
            eng.setParam(clp::distortion, pos > 0.5f ? 99.f : 0.f);
            const auto x = renderEngine(eng, 24000, {{0, 1.f}, {6000, 0.5f}}, 2400, pos > 0.5f ? 96 : 30);
            float pk = 0.f;
            bool finite = true;
            for (float v : x)
            {
              finite = finite && std::isfinite(v);
              pk = std::max(pk, std::abs(v));
            }
            if (!finite || pk > 1.f)
            {
              std::printf("      %s, rate %d, os %d, slots %.0f: peak %.4f%s\n", clp::engineSpec(e).name, mr, os,
                          double(pos), double(pk), finite ? "" : " NaN");
              ok = false;
            }
          }
    check(ok, "every engine x model rate x oversampling, slots at both ends: finite, <= 0 dBFS");
  }

  // 4. the engine menu loads the engine defaults (MDM1 track menu)
  {
    set("v2", 0.5f);
    set("p1", 0.9f);
    p.selectEngine(clp::kVox);
    const auto& e = clp::engineSpec(clp::kVox);
    const bool slots = std::abs(value(p, "p1") - e.slots[0].pos(e.slots[0].def)) < 1e-3f;
    check(std::lround(value(p, "engine")) == clp::kVox && slots && std::abs(value(p, "v2")) < 1e-4f,
          "engine menu: engine defaults, depths back to 0");
  }

  // 4b. the menu goes through every engine once, every slot of every engine
  // converts both ways, the engine parameter reaches the last engine
  {
    bool seen[clp::kNumEngines]{}, ok = true;
    for (int k = 0; k < clp::kNumEngines; ++k)
    {
      const int e = clp::menuEngine(k);
      ok = ok && !seen[e] && clp::menuPosition(e) == k;
      seen[e] = true;
      for (int s = 0; s < clp::engineSpec(e).nSlots; ++s)
      {
        const auto* sp = clp::slotSpec(e, s);
        ok = ok && sp->def >= sp->min && sp->def <= sp->max
             && std::abs(sp->value(sp->pos(sp->def)) - sp->def) < 1e-9 * std::max(1., sp->max);
      }
    }
    ok = ok && std::lround(clp::paramDefs()[clp::engine].max) == clp::kNumEngines - 1;
    check(ok, "catalogue: menu, slot travels and defaults consistent");
    bool noKnob = true;
    for (const auto& d : clp::paramDefs()) noKnob = noKnob && juce::String(d.name).indexOfIgnoreCase("analog") < 0;
    check(noKnob, "no Analog parameter (the analog character is always on)");
  }

  // 5. MDM1 behaviours (offline engine)
  {
    // choke: a held hit is released by the next one
    auto count = [](int mode) {
      clp::Engine e;
      e.loadEngineDefaults(clp::kBurst);
      e.setParam(clp::slotParam(0), clp::engineSpec(clp::kBurst).slots[0].pos(0.05));
      e.setParam(clp::voiceMode, float(mode));
      e.prepare(48000.0);
      std::vector<float> L(480), R(480);
      e.noteOn(60, 1.f);
      e.process(L.data(), R.data(), 480);
      e.noteOn(64, 1.f);
      for (int b = 0; b < 40; ++b) e.process(L.data(), R.data(), 480); // 0.4 s, both keys held
      return e.live.voices.load();
    };
    const int choke = count(clp::kVoiceChoke), poly = count(clp::kVoicePoly);
    std::printf("      hits ringing with two keys held: choke %d, poly %d\n", choke, poly);
    check(choke == 1 && poly == 2, "choke: a new hit releases the previous one (MDM1), poly keeps both");

    // a note-off at the very time of the note-on, and the TRIGGER button, still play
    {
      auto energy = [](int how) {
        clp::Engine e;
        e.prepare(48000.0);
        std::vector<double> L(9600), R(9600);
        if (how == 2) e.hit(1.);
        else e.noteOn(60, 1.);
        if (how == 1) e.noteOff(60);
        e.process(L.data(), R.data(), 9600);
        double s = 1e-20;
        for (double x : L) s += x * x;
        return 10. * std::log10(s);
      };
      const double full = energy(0), zero = energy(1), trig = energy(2);
      std::printf("      held %.1f dB, zero-length note %.1f dB, TRIGGER %.1f dB\n", full, zero, trig);
      check(zero > full - 6. && trig > full - 2., "zero-length notes and the TRIGGER button play");
    }

    // velocity depth on the decay: soft hits shorter
    auto lenAt = [](float vel, float velDepth, float wheel, float wheelDepth) {
      clp::Engine e;
      e.loadEngineDefaults(clp::kBurst);
      e.setParam(clp::slotParam(0), clp::engineSpec(clp::kBurst).slots[0].pos(0.4));
      e.setParam(clp::velParam(0), velDepth);
      e.setParam(clp::wheelParam(0), wheelDepth);
      e.controller(1, wheel);
      return length40(renderEngine(e, 72000, {{0, vel}}, 48000));
    };
    const float hard = lenAt(1.f, 0.6f, 0.f, 0.f), soft = lenAt(0.3f, 0.6f, 0.f, 0.f);
    const float wheelUp = lenAt(1.f, 0.f, 1.f, 0.4f), wheelDown = lenAt(1.f, 0.f, 0.f, 0.4f);
    std::printf("      decay -40 dB: vel 1 %.3f s, vel 0.3 %.3f s | wheel 1 %.3f s, wheel 0 %.3f s\n", double(hard),
                double(soft), double(wheelUp), double(wheelDown));
    check(soft < 0.7f * hard, "velocity depth: soft hits move the knob down (shorter decay)");
    check(wheelUp > 1.3f * wheelDown, "wheel depth: the mod wheel moves the knob up (longer decay)");

    // aftertouch: depth +1, the pressure holds what the engine still plays (a
    // bell that does not die)
    auto atLen = [](float pressure) {
      clp::Engine e;
      e.loadEngineDefaults(clp::kBraidsBell);
      e.setParam(clp::slotParam(0), 1.f);
      e.setParam(clp::atDepth, 100.f);
      e.channelPressure(pressure);
      return length40(renderEngine(e, 48000, {{0, 1.f}}, 36000));
    };
    const float held = atLen(1.f), free = atLen(0.f);
    std::printf("      aftertouch +100 %%: pressed %.3f s, no pressure %.3f s\n", double(held), double(free));
    check(held > 0.6f && free < 0.3f, "aftertouch VCA: the pressure holds the hit while the key is down");

    // Haas (MDM1 strip): off = a centred hit stays mono; on, the right side
    // lags by the delay above the crossover
    auto haasTake = [](float mix, std::vector<double>& L, std::vector<double>& R) {
      clp::Engine e;
      e.loadEngineDefaults(clp::kBurst);
      e.setParam(clp::haasMix, mix);
      e.setParam(clp::haasDelay, 0.01f);
      e.setParam(clp::haasFreq, 80.f);
      e.prepare(48000.0);
      L.assign(9600, 0.);
      R.assign(9600, 0.);
      e.noteOn(60, 1.f);
      for (int pos = 0; pos < 9600; pos += 32) e.process(L.data() + pos, R.data() + pos, 32);
    };
    std::vector<double> L0, R0, L1, R1;
    haasTake(0.f, L0, R0);
    haasTake(100.f, L1, R1);
    // (the pan law of a hit leaves one ulp between the sides at the centre)
    double d0 = 0., s0 = 0.;
    for (size_t i = 0; i < L0.size(); ++i)
    {
      d0 += std::abs(L0[i] - R0[i]);
      s0 += std::abs(L0[i]);
    }
    const int lag = bestLag(L1, R1, 960);
    std::printf("      Haas 100 %%, 10 ms, 80 Hz: R lags by %.2f ms\n", double(lag) / 48.);
    check(d0 <= 1e-12 * s0 && s0 > 0. && std::abs(lag - 480) <= 12, "Haas: off = centred hit mono, on = right side delayed");

    // pan and EQ of the strip
    auto strip = [](int id, float v, double& l, double& r) {
      clp::Engine e;
      e.loadEngineDefaults(clp::kBurst);
      e.setParam(id, v);
      e.prepare(48000.0);
      std::vector<double> L(9600), R(9600);
      e.noteOn(60, 1.f);
      for (int pos = 0; pos < 9600; pos += 32) e.process(L.data() + pos, R.data() + pos, 32);
      l = r = 1e-20;
      for (double x : L) l += x * x;
      for (double x : R) r += x * x;
      l = 10. * std::log10(l);
      r = 10. * std::log10(r);
    };
    double l0, r0, l1, r1, l2, r2;
    strip(clp::pan, 0.f, l0, r0);
    strip(clp::pan, -100.f, l1, r1);
    strip(clp::mid2Gain, 12.f, l2, r2);
    std::printf("      pan L: left %.1f dB, right %.1f dB | Mid 2 +12 dB: %+.1f dB\n", l1, r1, l2 - l0);
    check(l1 > l0 && r1 < l0 - 100., "pan: at the end a mono hit is on one side");
    check(l2 > l0 + 2., "EQ: a band raises the clap");

    // a noise clap sounds the same on every key, TUNE moves its colour
    auto bright = [](int note, float tn) {
      clp::Engine e;
      e.loadEngineDefaults(clp::kBurst);
      noBody(e);
      e.setParam(clp::tune, tn);
      const auto x = renderEngine(e, 9600, {{0, 1.f}}, 4800, note);
      double d = 0., s = 1e-20;
      for (size_t i = 1; i < x.size(); ++i)
      {
        d += (double(x[i]) - x[i - 1]) * (double(x[i]) - x[i - 1]);
        s += double(x[i]) * x[i];
      }
      return std::sqrt(d / s);
    };
    const double b60 = bright(60, 0.f), b84 = bright(84, 0.f), bUp = bright(60, 12.f);
    // (the noise: the sines of the hands follow the keys)
    check(std::abs(b84 - b60) < 1e-9 && bUp > 1.15 * b60, "noise claps: the key leaves them alone, TUNE moves the colour");
  }

  // 5b. the sines of the hands
  {
    // what they add to the same hit (same noise): with - without
    auto added = [](int en, std::vector<std::pair<int, float>> values, int note) {
      std::vector<float> x[2];
      for (int on = 0; on < 2; ++on)
      {
        clp::Engine e;
        e.loadEngineDefaults(en);
        e.setIdeal(true); // no line amplifier: its bias remembers the hands a little
        e.setParam(clp::output, 5.f);
        for (auto [id, v] : values) e.setParam(id, v);
        if (on == 0) noBody(e);
        x[on] = renderEngine(e, 14400, {{0, 1.f}}, 9600, note);
      }
      for (size_t i = 0; i < x[0].size(); ++i) x[1][i] -= x[0][i];
      return x[1];
    };
    auto rms = [](const std::vector<float>& x, int from, int to) {
      double s = 1e-30;
      for (int i = from; i < to; ++i) s += double(x[size_t(i)]) * double(x[size_t(i)]);
      return 10. * std::log10(s / double(to - from));
    };
    bool hands = true, tail = true, others = true;
    for (int en = 0; en < clp::kNumEngines; ++en)
    {
      const auto d = added(en, {{clp::bodyLevel1, 100.f}, {clp::bodyLevel2, 100.f}}, 60);
      const double h = rms(d, 0, 2400), t = rms(d, 4800, 14400);
      if (!clp::hasHands(en))
      {
        others = others && h < -200.;
        continue;
      }
      std::printf("      %-12s sines: hands %6.1f dB, after 100 ms %6.1f dB\n", clp::engineSpec(en).name, h, t);
      hands = hands && h > -30.;
      tail = tail && t < h - 60.;
    }
    check(hands, "body: every clap engine plays the sines in its hands");
    check(tail, "body: nothing in the tail, even through the combs and the spring");
    check(others, "body: the rims, chaos and metal engines are left alone");

    // the harmonic and the key set the pitch: one hand, one sine, the strongest frequency
    auto peakHz = [&](int harm, int note) {
      const auto d = added(clp::kBurst,
                           {{clp::slotParam(1), 0.f}, {clp::bodyPitch, 200.f}, {clp::bodyHarm1, float(harm)},
                            {clp::bodyLevel1, 20.f}, {clp::bodyLevel2, 0.f}, {clp::bodyLength, 0.06f}, {clp::bodyBend, 0.f}},
                           note);
      double best = 0., at = 0.;
      for (double f = 50.; f < 5000.; f *= 1.005)
      {
        double re = 0., im = 0.;
        for (int i = 0; i < 2880; ++i)
        {
          re += double(d[size_t(i)]) * std::cos(6.283185307 * f * i / 48000.);
          im += double(d[size_t(i)]) * std::sin(6.283185307 * f * i / 48000.);
        }
        if (re * re + im * im > best)
        {
          best = re * re + im * im;
          at = f;
        }
      }
      return at;
    };
    const double f1 = peakHz(1, 60), f5 = peakHz(5, 60), f5up = peakHz(5, 72);
    std::printf("      pitch 200 Hz: H1 %.0f Hz, H5 %.0f Hz, H5 an octave up %.0f Hz\n", f1, f5, f5up);
    check(std::abs(f1 / 200. - 1.) < 0.03 && std::abs(f5 / 1000. - 1.) < 0.03 && std::abs(f5up / 2000. - 1.) < 0.03,
          "body: the sine plays its harmonic, and follows the keys");
    check(clp::Body::harmonic(2, 1, 3) == 5 && clp::Body::harmonic(15, 1, 3) == 14 && clp::Body::harmonic(2, -1, 3) == 3,
          "body: climb steps through the harmonics and stays in 1..16");

    // every setting at both ends
    bool ok = true;
    for (int en = 0; en < clp::kNumEngines; ++en)
      for (int bits = 0; bits < 32; ++bits)
      {
        clp::Engine e;
        e.loadEngineDefaults(en);
        e.setParam(clp::bodyLevel1, 100.f);
        e.setParam(clp::bodyLevel2, 100.f);
        e.setParam(clp::bodyPitch, bits & 1 ? 4000.f : 40.f);
        e.setParam(clp::bodyHarm1, bits & 2 ? 16.f : 1.f);
        e.setParam(clp::bodyHarm2, bits & 2 ? 16.f : 1.f);
        e.setParam(clp::bodyLength, bits & 4 ? 0.06f : 0.001f);
        e.setParam(clp::bodyBend, bits & 8 ? 100.f : -100.f);
        e.setParam(clp::bodyFm, bits & 16 ? 100.f : 0.f);
        e.setParam(clp::bodyClimb, bits & 16 ? 4.f : -4.f);
        for (float v : renderEngine(e, 9600, {{0, 1.f}}, 2400, bits & 1 ? 108 : 24))
          ok = ok && std::isfinite(v) && std::abs(v) <= 1.f;
      }
    check(ok, "body: every setting at both ends, finite, <= 0 dBFS");

    // a project saved before the sines recalls without them
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    auto xml = juce::AudioProcessor::getXmlFromBinary(mb.getData(), int(mb.getSize()));
    for (const char* id : {"bodyLevel1", "bodyLevel2"})
      if (auto* c = xml->getChildByAttribute("id", id)) xml->removeChildElement(c, true);
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary(*xml, old);
    set("bodyLevel1", 60.f);
    p.setStateInformation(old.getData(), int(old.getSize()));
    check(value(p, "bodyLevel1") == 0.f && value(p, "bodyLevel2") == 0.f, "a project from before the sines plays without them");
  }

  // 6. user presets: save, program change (bank select), replace, delete
  p.selectEngine(clp::kRing);
  set("p2", 0.73f);
  set("distortion", 12.f);
  const int a = p.savePreset("__clp_selftest_A__");
  check(a >= nFactory && p.presets.nameOf(a) == "__clp_selftest_A__", "save user preset (after the factory bank)");
  check(p.presets.userFolder().getChildFile("__clp_selftest_A__.clppreset").existsAsFile(), "preset file written");
  p.selectEngine(2);
  {
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::controllerEvent(1, 0, a / 128), 0);
    m.addEvent(juce::MidiMessage::programChange(1, a % 128), 10);
    float peak = 0.f;
    run(1, m, peak);
    check(std::lround(value(p, "engine")) == clp::kRing && std::abs(value(p, "p2") - 0.73f) < 0.001f &&
              std::lround(value(p, "distortion")) == 12,
          "program change recalls the user preset");
  }
  check(!p.isPresetModified(), "recalled preset is not modified");
  set("mid1Freq", 900.f);
  check(p.isPresetModified(), "edit marks the preset modified");
  check(p.replacePreset(a), "replace user preset");
  p.loadPreset(0);
  p.loadPreset(a);
  check(std::abs(value(p, "mid1Freq") - 900.f) < 1.f, "replaced values reload");
  check(!p.replacePreset(1), "factory presets are read only");
  {
    set("tune", -7.25f);
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    set("tune", 3.f);
    p.setStateInformation(mb.getData(), int(mb.getSize()));
    check(std::abs(value(p, "tune") + 7.25f) < 0.01f, "state round trip");
  }
  check(p.deletePreset(p.presets.indexOf("__clp_selftest_A__", true)), "delete user preset");
  check(p.presets.indexOf("__clp_selftest_A__", true) < 0, "deleted preset gone");

  // 7. the Evolver distortion + noise gate (Braids Bell)
  {
    auto take = [](float dist, float level, float& rms, float& end) {
      clp::Engine e;
      e.loadEngineDefaults(clp::kBraidsBell);
      e.setParam(clp::distortion, dist);
      e.setParam(clp::output, level);
      const auto x = renderEngine(e, 144000, {{0, 1.f}}, 4800);
      double s = 0.0;
      float pk = 0.f;
      int last = 0;
      for (size_t i = 0; i < x.size(); ++i)
      {
        if (i < 9600) s += double(x[i]) * double(x[i]);
        pk = std::max(pk, std::abs(x[i]));
        if (std::abs(x[i]) > 1e-5f) last = int(i);
      }
      rms = float(std::sqrt(s / 9600.0));
      end = float(last) / 48000.f;
      return pk;
    };
    float r0, e0, r1, e1, r2, e2;
    const float p0 = take(0.f, 7.f, r0, e0), p1 = take(99.f, 7.f, r1, e1), p2 = take(99.f, 3.5f, r2, e2);
    std::printf("      off: peak %.3f rms %.3f end %.2f s | 99: peak %.3f rms %.3f end %.2f s | 99 half level: peak %.3f\n",
                double(p0), double(r0), double(e0), double(p1), double(r1), double(e1), double(p2));
    check(p1 <= 1.f && r1 > 1.5f * r0 && p1 / r1 < p0 / r0, "distortion: <= 0 dBFS, denser (lower crest factor)");
    check(e1 < e0, "noise gate: chops the driven tail before the clean one ends");
    const float ratio = p2 / p1;
    check(ratio > 0.2f && ratio < 0.3f, "level after the distortion: a volume (-12 dB at half travel), not a drive");
  }

  // 8. MDM1 levels: RMS of the first 150 ms against the scsynth renders of
  // drums.scd (defaults, amp 0.8, 12 hits), with ideal components (the test
  // hook) and as the plug-in plays (analog character on). Averaged (power)
  // over 12 hits: every hit draws its own noise and hands.
  {
    const float refs[clp::kNumEngines] = {-13.0f, -16.4f, 10.4f,  -9.1f,  -15.6f, -14.9f, -11.6f,
                                          -12.9f, -17.7f, -12.6f, -15.3f, -13.2f, -13.8f, -12.2f};
    bool ok = true, okWarm = true;
    for (int en = 0; en < clp::kNumEngines; ++en)
    {
      float db[2];
      for (int warm = 0; warm < 2; ++warm)
      {
        clp::Engine e;
        e.loadEngineDefaults(en);
        noBody(e); // the MDM1 has no sines in the hands
        e.setIdeal(warm == 0);
        e.setParam(clp::output, 5.f); // level 0.5: under the knee of the output
        constexpr int kHits = 12, kSpacing = 144000;
        std::vector<std::pair<int, float>> hits;
        for (int h = 0; h < kHits; ++h) hits.push_back({h * kSpacing, 1.f});
        const auto x = renderEngine(e, kHits * kSpacing, hits, 4800);
        double power = 0.0;
        for (int h = 0; h < kHits; ++h)
          power += std::pow(10.0, 0.1 * double(onsetRms({x.begin() + h * kSpacing, x.begin() + (h + 1) * kSpacing})));
        db[warm] = float(10.0 * std::log10(power / kHits) + 20. * std::log10(2. / clp::engineSpec(en).trim));
      }
      std::printf("      %-12s MDM1 %6.1f dB, ideal %6.1f dB, plug-in %6.1f dB\n", clp::engineSpec(en).name,
                  double(refs[en]), double(db[0]), double(db[1]));
      ok = ok && std::abs(db[0] - refs[en]) < 0.8f;
      okWarm = okWarm && std::abs(db[1] - refs[en]) < 2.f;
    }
    check(ok, "MDM1 levels: ideal components within 0.8 dB of the scsynth renders");
    check(okWarm, "analog character on: within 2 dB of the scsynth renders");
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
