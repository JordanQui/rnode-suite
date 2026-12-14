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

static float value(HihatProcessor& p, const char* id)
{
  auto* prm = p.apvts.getParameter(id);
  return prm->convertFrom0to1(prm->getValue());
}

// offline engine render (no JUCE): mono mid, n samples at 48 kHz
static std::vector<float> renderEngine(hht::Engine& e, int samples, std::vector<std::pair<int, float>> hits = {{0, 1.f}},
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

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  HihatProcessor p;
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
    run(400, {}, pk); // ~4 s: crash tails out
  };

  // 1. factory bank
  const int nFactory = int(hht::factoryPresets().size());
  check(p.presets.size() >= nFactory && p.presets.isFactory(0) && p.presets.nameOf(0) == "Init",
        "factory bank listed first");

  // 2. every factory sound plays, finite, audible, under 0 dBFS (the key is
  // held 1.5 s: a reversed crash / a riser rise while the key is down)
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
    for (int e = 0; e < hht::kNumEngines; ++e)
      for (int mr = 0; mr <= 1; ++mr)
        for (int os = 0; os <= 2; os += (mr == 0 ? 2 : 1))
          for (float pos : {0.f, 1.f})
          {
            hht::Engine eng;
            eng.loadEngineDefaults(e);
            eng.setParam(hht::modelRate, float(mr));
            eng.setParam(hht::oversampling, float(os));
            for (int s = 0; s < hht::kNumEngineSlots; ++s)
              if (hht::slotSpec(e, s)) eng.setParam(hht::slotParam(s), pos);
            eng.setParam(hht::res, pos);
            eng.setParam(hht::distortion, pos > 0.5f ? 99.f : 0.f);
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
              std::printf("      %s, rate %d, os %d, slots %.0f: peak %.4f%s\n", hht::engineSpec(e).name, mr, os,
                          double(pos), double(pk), finite ? "" : " NaN");
              ok = false;
            }
          }
    check(ok, "every engine x model rate x oversampling, slots at both ends: finite, <= 0 dBFS");
  }

  // The stereo spectral bank must reach both host channels through either model clock.
  // Repeated strikes on one MIDI key retain the preceding mallet releases.
  {
    p.selectEngine(hht::kAdditiveRide);
    check(std::lround(value(p, "engine")) == hht::kAdditiveRide, "Istanbul Ride selectable through the host parameter");
    auto energy = [&](bool soft, int rateMode, int hits) {
      auto engine = std::make_unique<hht::Engine>();
      engine->loadEngineDefaults(hht::kAdditiveRide);
      engine->setParam(hht::slotParam(0), soft ? 0.18 : 1.);
      engine->setParam(hht::modelRate, rateMode);
      engine->setParam(hht::voiceMode, hht::kVoicePoly);
      engine->prepare(44100.);
      double left[64], right[64], previous = 0.;
      std::array<double, 4> result{}; // signal, first difference, stereo difference, active voices
      for (int block = 0; block < 150; ++block)
      {
        if (block % 32 == 0 && block/32 < hits) engine->noteOn(60, 1.);
        if (block % 32 == 2) engine->noteOff(60);
        engine->process(left, right, 64);
        for (int i = 0; i < 64; ++i)
        {
          result[0] += left[i]*left[i];
          result[1] += (left[i]-previous)*(left[i]-previous);
          result[2] += (left[i]-right[i])*(left[i]-right[i]);
          previous = left[i];
        }
      }
      result[3] = engine->live.voices.load();
      return result;
    };
    for (int mode : {0, 1})
    {
      const auto stick = energy(false, mode, 1), mallet = energy(true, mode, 1), roll = energy(true, mode, 4);
      check(stick[0] > 0. && stick[2] > 0.1*stick[0], "Istanbul Ride retains stereo");
      check(mallet[0] > 0. && mallet[1]/mallet[0] < stick[1]/stick[0], "mallet excites fewer high partials");
      check(roll[3] == 4. && roll[0] > mallet[0], "four same-key mallet releases overlap");
    }
  }

  // 4. the engine menu loads the engine defaults (MDM1 track menu)
  {
    set("v2", 0.5f);
    set("p1", 0.9f);
    p.selectEngine(13); // Ride Acou
    const auto& e = hht::engineSpec(13);
    const bool slots = std::abs(value(p, "p1") - e.slots[0].pos(e.slots[0].def)) < 1e-3f;
    check(std::lround(value(p, "engine")) == 13 && slots && std::abs(value(p, "v2")) < 1e-4f,
          "engine menu: engine defaults, depths back to 0");
  }

  // 5. MDM1 behaviours (offline engine)
  {
    // choke: a held open Modo hat is released by the next hit
    auto count = [](int mode) {
      hht::Engine e;
      e.loadEngineDefaults(25); // Modo HH, long decay: rings while held
      e.setParam(hht::slotParam(1), 1.f);
      e.setParam(hht::slotParam(2), hht::engineSpec(25).slots[2].pos(0.05));
      e.setParam(hht::voiceMode, float(mode));
      e.prepare(48000.0);
      std::vector<float> L(480), R(480);
      e.noteOn(60, 1.f);
      e.process(L.data(), R.data(), 480);
      e.noteOn(64, 1.f);
      for (int b = 0; b < 40; ++b) e.process(L.data(), R.data(), 480); // 0.4 s, both keys held
      return e.live.voices.load();
    };
    const int choke = count(hht::kVoiceChoke), poly = count(hht::kVoicePoly);
    std::printf("      hits ringing with two keys held: choke %d, poly %d\n", choke, poly);
    check(choke == 1 && poly == 2, "choke: a new hit releases the previous one (MDM1), poly keeps both");

    // velocity depth on the decay: soft hits shorter
    auto lenAt = [](float vel, float velDepth, float wheel, float wheelDepth) {
      hht::Engine e;
      e.loadEngineDefaults(0); // MI HiHat
      e.setParam(hht::slotParam(1), hht::engineSpec(0).slots[1].pos(0.4));
      e.setParam(hht::velParam(1), velDepth);
      e.setParam(hht::wheelParam(1), wheelDepth);
      e.setParam(hht::analog, 0.f);
      e.controller(1, wheel);
      return length40(renderEngine(e, 72000, {{0, vel}}, 48000));
    };
    const float hard = lenAt(1.f, 0.6f, 0.f, 0.f), soft = lenAt(0.3f, 0.6f, 0.f, 0.f);
    const float wheelUp = lenAt(1.f, 0.f, 1.f, 0.4f), wheelDown = lenAt(1.f, 0.f, 0.f, 0.4f);
    std::printf("      decay -40 dB: vel 1 %.3f s, vel 0.3 %.3f s | wheel 1 %.3f s, wheel 0 %.3f s\n", double(hard),
                double(soft), double(wheelUp), double(wheelDown));
    check(soft < 0.7f * hard, "velocity depth: soft hits move the knob down (shorter decay)");
    check(wheelUp > 1.3f * wheelDown, "wheel depth: the mod wheel moves the knob up (longer decay)");

    // aftertouch: depth +1, the pressure holds a hat (no sustain slot)
    auto atLen = [](float pressure) {
      hht::Engine e;
      e.loadEngineDefaults(0);
      e.setParam(hht::atDepth, 100.f);
      e.channelPressure(pressure);
      return length40(renderEngine(e, 48000, {{0, 1.f}}, 36000));
    };
    const float held = atLen(1.f), free = atLen(0.f);
    std::printf("      aftertouch +100 %%: pressed %.3f s, no pressure %.3f s\n", double(held), double(free));
    check(held > 0.6f && free < 0.3f, "aftertouch VCA: the pressure holds the hit while the key is down");

    // Wide: off = a centred hit stays mono; on, the sound is the same in mono
    auto wideTake = [](float mix, std::vector<double>& L, std::vector<double>& R) {
      hht::Engine e;
      e.loadEngineDefaults(hht::k909Hat); // every hit the same
      e.setParam(hht::analog, 0.f);
      e.setParam(hht::output, 4.f); // under the knee of the output stage
      e.setParam(hht::haasMix, mix);
      e.prepare(48000.0);
      L.assign(9600, 0.);
      R.assign(9600, 0.);
      e.noteOn(60, 1.f);
      for (int pos = 0; pos < 9600; pos += 32) e.process(L.data() + pos, R.data() + pos, 32);
    };
    std::vector<double> L0, R0, L1, R1;
    wideTake(0.f, L0, R0);
    wideTake(60.f, L1, R1);
    // (the hat's own pan law leaves one ulp between the sides at the centre)
    double d0 = 0., s0 = 0., s1 = 0.;
    for (size_t i = 0; i < L0.size(); ++i)
    {
      d0 += std::abs(L0[i] - R0[i]);
      s0 += std::abs(L0[i]);
    }
    double mono = 0., side = 0.;
    for (size_t i = 0; i < L0.size(); ++i)
    {
      mono += std::pow(L1[i] + R1[i] - L0[i] - R0[i], 2.);
      side += std::pow(L1[i] - R1[i], 2.);
      s1 += std::pow(L0[i] + R0[i], 2.);
    }
    std::printf("      Wide 60 %%: side %.1f dB under the mid, change in mono %.1f dB\n", 10. * std::log10(side / s1),
                10. * std::log10(mono / s1 + 1e-30));
    check(d0 <= 1e-12 * s0 && s0 > 0. && side > 0.1 * s1 && mono < 1e-6 * s1,
          "Wide: off = centred hit mono, on = wide, and the same sound in mono");
  }

  // 5b. 808 HH / 909 HH: additive models, one-shot
  for (int eng : {hht::k808Hat, hht::k909Hat})
  {
    const char* name = hht::engineSpec(eng).name;
    auto take = [eng](float decay, int hold, float pressure = 0.f, std::vector<std::pair<int, float>> hits = {{0, 1.f}}, float vary = 0.f) {
      hht::Engine e;
      e.loadEngineDefaults(eng);
      e.setParam(hht::analog, 0.f);
      if (decay > 0.f) e.setParam(hht::slotParam(0), hht::slotSpec(eng, 0)->pos(decay));
      e.setParam(hht::slotParam(4), vary);
      if (pressure > 0.f)
      {
        e.setParam(hht::atDepth, 100.f);
        e.channelPressure(pressure);
      }
      return renderEngine(e, 96000, hits, hold);
    };
    const auto tap = take(-1.f, 0), key = take(-1.f, 24000);
    double diff = 0., sum = 0.;
    for (size_t i = 0; i < tap.size(); ++i)
    {
      diff += std::abs(double(tap[i]) - double(key[i]));
      sum += std::abs(double(tap[i]));
    }
    check(sum > 0. && diff < 1e-6 * sum, (juce::String(name) + ": a zero length note plays the whole hat").toRawUTF8());
    const float closed = length40(take(0.05f, 0)), half = length40(take(0.2f, 0)), open = length40(take(0.57f, 0));
    std::printf("      Decay 50 / 200 / 570 ms: %.3f / %.3f / %.3f s to -40 dB\n", double(closed), double(half), double(open));
    check(closed < 0.12f && half > 1.8f * closed && open > 1.8f * half, (juce::String(name) + ": Decay goes from closed to open").toRawUTF8());
    check(length40(take(0.05f, 0, 1.f)) > 1.5f, (juce::String(name) + ": AT Depth +100 %, the pressure keeps the hat open").toRawUTF8());
    const auto roll = take(3.f, 0, 0.f, {{0, 1.f}, {12000, 0.02f}});
    double before = 0., after = 0.;
    for (size_t i = 0; i < 2400; ++i)
    {
      before += double(roll[9000 + i]) * double(roll[9000 + i]);
      after += double(roll[12600 + i]) * double(roll[12600 + i]);
    }
    check(after < 0.01 * before, (juce::String(name) + ": a new hit chokes an open hat whose key is up").toRawUTF8());
    auto twoHits = [&](float vary) {
      const auto x = take(0.05f, 0, 0.f, {{0, 1.f}, {48000, 1.f}}, vary);
      double d = 0., r = 0.;
      for (size_t i = 0; i < 4800; ++i)
      {
        d += std::pow(double(x[i]) - double(x[i + 48000]), 2.);
        r += std::pow(double(x[i]), 2.);
      }
      return d / r;
    };
    if (eng == hht::k909Hat) check(twoHits(0.f) < 1e-6 && twoHits(0.5f) > 0.1, "909 HH: hits repeat like the ROM, Vary makes them differ");
    else
    {
      // free oscillators: never the same wave, always the same level
      std::vector<std::pair<int, float>> hits;
      for (int h = 0; h < 12; ++h) hits.push_back({h * 8000, 1.f});
      const auto x = take(0.05f, 0, 0.f, hits);
      double lo = 1e9, hi = 0.;
      for (size_t h = 0; h < 12; ++h)
      {
        double r = 0.;
        for (size_t i = 0; i < 2400; ++i) r += std::pow(double(x[h * 8000 + i]), 2.);
        lo = std::min(lo, r);
        hi = std::max(hi, r);
      }
      std::printf("      12 hits: level within %.1f dB\n", 10. * std::log10(hi / lo));
      check(twoHits(0.f) > 0.1 && hi < 2. * lo, "808 HH: every hit catches the oscillators elsewhere, at the same level");
    }
  }

  // 6. user presets: save, program change (bank select), replace, delete
  p.selectEngine(7);
  set("p2", 0.73f);
  set("distortion", 12.f);
  const int a = p.savePreset("__hht_selftest_A__");
  check(a >= nFactory && p.presets.nameOf(a) == "__hht_selftest_A__", "save user preset (after the factory bank)");
  check(p.presets.userFolder().getChildFile("__hht_selftest_A__.hhtpreset").existsAsFile(), "preset file written");
  p.selectEngine(2);
  {
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::controllerEvent(1, 0, a / 128), 0);
    m.addEvent(juce::MidiMessage::programChange(1, a % 128), 10);
    float peak = 0.f;
    run(1, m, peak);
    check(std::lround(value(p, "engine")) == 7 && std::abs(value(p, "p2") - 0.73f) < 0.001f &&
              std::lround(value(p, "distortion")) == 12,
          "program change recalls the user preset");
  }
  check(!p.isPresetModified(), "recalled preset is not modified");
  set("lpf", 5000.f);
  check(p.isPresetModified(), "edit marks the preset modified");
  check(p.replacePreset(a), "replace user preset");
  p.loadPreset(0);
  p.loadPreset(a);
  check(std::abs(value(p, "lpf") - 5000.f) < 1.f, "replaced values reload");
  check(!p.replacePreset(1), "factory presets are read only");
  {
    set("tune", -7.25f);
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    set("tune", 3.f);
    p.setStateInformation(mb.getData(), int(mb.getSize()));
    check(std::abs(value(p, "tune") + 7.25f) < 0.01f, "state round trip");
  }
  check(p.deletePreset(p.presets.indexOf("__hht_selftest_A__", true)), "delete user preset");
  check(p.presets.indexOf("__hht_selftest_A__", true) < 0, "deleted preset gone");

  // 7. the Evolver distortion + noise gate (909 Ride)
  {
    auto take = [](float dist, float level, float& rms, float& end) {
      hht::Engine e;
      e.loadEngineDefaults(15);
      e.setParam(hht::distortion, dist);
      e.setParam(hht::output, level);
      e.setParam(hht::analog, 0.f);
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
  // drums.scd (defaults, amp 0.8; the plug-in trims by -6 dB, level 1).
  // Averaged (power) over 8 hits: every hit draws its own noise, and on the
  // resonator engines the strike noise adds to the impulse in or out of phase
  // (Ride Acou: -12 .. -5 dB from one hit to the next).
  {
    struct Ref
    {
      int engine;
      float rmsDb;
    } refs[] = {{0, -18.9f}, {2, -19.5f}, {13, -8.2f}, {19, -24.1f}, {25, -12.9f}, {17, -8.9f}};
    bool ok = true;
    for (auto r : refs)
    {
      hht::Engine e;
      e.loadEngineDefaults(r.engine);
      e.setParam(hht::output, 7.0710678f); // level 1.0
      e.setParam(hht::analog, 0.f);
      constexpr int kHits = 8, kSpacing = 120000; // 2.5 s: the previous hit has died out
      std::vector<std::pair<int, float>> hits;
      for (int h = 0; h < kHits; ++h) hits.push_back({h * kSpacing, 1.f});
      const auto x = renderEngine(e, kHits * kSpacing, hits, 4800);
      double power = 0.0;
      for (int h = 0; h < kHits; ++h)
        power += std::pow(10.0, 0.1 * double(onsetRms({x.begin() + h * kSpacing, x.begin() + (h + 1) * kSpacing})));
      const float db = float(10.0 * std::log10(power / kHits)) - 20.f * float(std::log10(hht::Voice::kTrim));
      std::printf("      %-10s MDM1 %.1f dB, plug-in %.1f dB\n", hht::engineSpec(r.engine).name, double(r.rmsDb), double(db));
      ok = ok && std::abs(db - r.rmsDb) < 1.6f;
    }
    check(ok, "MDM1 levels: within 1.6 dB of the scsynth renders");
  }

  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
