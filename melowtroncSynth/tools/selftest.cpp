// Self test: factory bank, tuning, behaviour of the machine (end of the tape,
// spring, range, motor, head block), expression, user tapes, presets, state,
// extreme settings. Offline: the processor waits for its tapes.
#include <cmath>
#include <cstdio>
#include <vector>

#include "PluginProcessor.h"
#include "dsp/FactoryPresets.h"

using juce::MidiMessage;
using namespace mlt;

static int failures = 0;
static void check(bool ok, const juce::String& what)
{
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
  failures += ok ? 0 : 1;
}

struct Rig
{
  MelowProcessor p;
  double sr;
  bool finite = true;
  double peak = 0.;
  explicit Rig(double rate = 48000.) : sr(rate)
  {
    p.setNonRealtime(true);
    p.setPlayConfigDetails(0, 2, sr, 256);
    p.prepareToPlay(sr, 256);
  }
  void set(int id, float v)
  {
    const auto& d = paramDefs()[size_t(id)];
    auto* prm = p.apvts.getParameter(d.id);
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
  }
  float get(int id) { auto* prm = p.apvts.getParameter(paramDefs()[size_t(id)].id); return prm->convertFrom0to1(prm->getValue()); }
  void clean() // a perfect machine: steady, new, silent
  {
    for (int id : {wow, flutter, wear, noise}) set(id, 0.f);
  }
  std::vector<float> run(double seconds, std::vector<MidiMessage> first = {})
  {
    std::vector<float> out;
    juce::AudioBuffer<float> b(2, 256);
    juce::MidiBuffer m;
    for (const auto& e : first) m.addEvent(e, 0);
    for (int n = int(seconds * sr); n > 0; n -= 256)
    {
      p.processBlock(b, m);
      m.clear();
      for (int i = 0; i < 256; ++i)
      {
        const float l = b.getSample(0, i), r = b.getSample(1, i);
        finite = finite && std::isfinite(l) && std::isfinite(r);
        peak = std::max(peak, double(std::max(std::abs(l), std::abs(r))));
        out.push_back(l);
      }
    }
    return out;
  }
  void hush()
  {
    run(0.1, {MidiMessage::allNotesOff(1)});
    run(6.5);
  }
};

static MidiMessage on(int n, float v = 0.8f) { return MidiMessage::noteOn(1, n, v); }
static MidiMessage off(int n) { return MidiMessage::noteOff(1, n); }
static MidiMessage cc(int c, int v) { return MidiMessage::controllerEvent(1, c, v); }

static double rmsDb(const std::vector<float>& x, double from = 0., double to = 1.)
{
  double s = 0.;
  const size_t a = size_t(from * double(x.size())), b = size_t(to * double(x.size()));
  for (size_t i = a; i < b; ++i) s += double(x[i]) * double(x[i]);
  return 10. * std::log10(s / double(std::max<size_t>(b - a, 1)) + 1e-20);
}

// pitch near `guess` Hz: autocorrelation over the whole of x, parabola on top
static double cents(const std::vector<float>& x, double sr, double guess)
{
  const int lag0 = int(sr / guess * 0.93), lag1 = int(sr / guess * 1.07) + 2, mult = 8;
  double best = -1e300;
  int at = 0;
  std::vector<double> c(size_t(lag1 * mult + 2));
  auto corr = [&](int lag) {
    double s = 0.;
    for (size_t i = 0; i + size_t(lag) < x.size(); ++i) s += double(x[i]) * double(x[i + size_t(lag)]);
    return s / double(x.size() - size_t(lag));
  };
  for (int l = lag0; l <= lag1; ++l)
    if (const double v = corr(l); v > best) { best = v; at = l; }
  // refine on the 8th period
  int centre = at * mult, span = mult;
  best = -1e300;
  int b2 = centre;
  for (int l = centre - span; l <= centre + span; ++l)
    if (const double v = corr(l); v > best) { best = v; b2 = l; }
  const double a = corr(b2 - 1), b = best, d = corr(b2 + 1);
  const double lag = double(b2) + 0.5 * (a - d) / (a - 2. * b + d);
  return 1200. * std::log2(sr * mult / lag / guess);
}
static double hzOf(double note) { return 440. * std::exp2((note - 69.) / 12.); }

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;

  { // --- bank ---------------------------------------------------------------------
    Rig r;
    bool ok = true;
    const int n = int(factoryPresets().size());
    for (int i = 0; i < n; ++i)
    {
      r.p.loadPreset(i);
      r.peak = 0.;
      const auto x = r.run(1.5, {on(60), on(67)});
      const double level = rmsDb(x, 0.6, 1.);
      r.run(0.3, {off(60), off(67)});
      if (!(r.finite && level > -45. && r.peak <= 1.))
      {
        ok = false;
        std::printf("      %s: %.1f dB, peak %.3f\n", r.p.presets.nameOf(i).toRawUTF8(), level, r.peak);
      }
      r.hush();
    }
    check(ok && r.p.presets.nameOf(0) == "Init", juce::String(n) + " factory sounds play (finite, audible, <= 0 dBFS)");
    r.run(0.1, {MidiMessage::programChange(1, 4)});
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    check(r.p.getCurrentProgram() == 4 && r.get(tapeA) == float(tChoir), "program change");
  }

  { // --- pitch ---------------------------------------------------------------------
    Rig r;
    r.clean();
    r.set(track, 1.f); // flute
    auto pitchAt = [&](int note, double expected) {
      r.run(0.7, {on(note)});
      const double c = cents(r.run(1.2), r.sr, hzOf(expected));
      r.run(0.1, {off(note)});
      r.run(1.);
      return c;
    };
    double worst = 0.;
    for (int note : {57, 60, 65, 69, 72, 77}) worst = std::max(worst, std::abs(pitchAt(note, note)));
    check(worst < 8., "flute in tune on six keys, worst " + juce::String(worst, 1) + " cents (the players included)");
    const double ref = pitchAt(69, 69);
    r.set(tune, 3.f);
    check(std::abs(pitchAt(69, 72) - ref) < 1.5, "Transpose +3");
    r.set(tune, 0.f);
    r.set(pitch, -10.f);
    r.run(2.);
    check(std::abs(pitchAt(69, 69. + 12. * std::log2(0.9)) - ref) < 4., "Pitch -10 % with one key on the motor");
    r.set(pitch, 0.f);
    r.run(2.);
    r.set(speed, 0.f);
    check(std::abs(pitchAt(69, 57) - ref) < 3., "half speed");
    r.set(speed, 1.f);
    r.run(0.1, {MidiMessage::pitchWheel(1, 16383)});
    check(std::abs(pitchAt(69, 71) - ref) < 2., "pitch bend +2");
    r.run(0.1, {MidiMessage::pitchWheel(1, 8192)});
    r.set(tuning, float(kTun24Edo)); // quarter tones around the root
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    TuningTable t;
    buildTuning(kTun24Edo, 0, "", "", t);
    check(std::abs(pitchAt(62, t[62]) - pitchAt(62, t[62])) < 1. && std::abs(t[62] - 62.) > 0.4 && std::abs(pitchAt(62, t[62])) < 12., "24-EDO tuning");
  }

  { // --- the tape ---------------------------------------------------------------------
    Rig r;
    r.clean();
    auto x = r.run(10., {on(60)});
    check(rmsDb(x, 0.6, 0.7) > -40. && rmsDb(x, 0.85, 1.) < rmsDb(x, 0.6, 0.7) - 45., "the tape ends after 8 s");
    r.run(1.2, {off(60)});
    r.set(tapeEnd, 1.f);
    x = r.run(20., {on(60)});
    double lo = 1e9, hi = -1e9;
    for (int i = 2; i < 20; ++i) { const double v = rmsDb(x, i / 20., (i + 1) / 20.); lo = std::min(lo, v); hi = std::max(hi, v); }
    check(lo > hi - 9., "Loop goes on for 20 s, level within " + juce::String(hi - lo, 1) + " dB");
    r.run(1.5, {off(60)});
    r.set(tapeEnd, 0.f);

    auto posOf = [&](int note) { return double(r.p.live().keyPos[size_t(note - kFirstKey)].load()); };
    r.run(4., {on(60)});
    const double deep = posOf(60);
    r.run(0.15, {off(60)});
    r.run(0.02, {on(60)});
    const double again = posOf(60);
    check(deep > 0.48 && again > 0.1 && again < deep, "Spring: struck again at once, the key goes on from " + juce::String(again * 8., 1) + " s");
    r.run(0.1, {off(60)});
    r.run(1.2);
    r.run(0.02, {on(60)});
    check(posOf(60) < 0.01, "Spring: the tape is back after a second");
    r.run(4.);
    r.run(0.1, {off(60)});
    r.set(mlt::rewind, 0.f);
    r.run(0.02, {on(60)});
    check(posOf(60) < 0.01, "Instant: always from the start");
    r.hush();
    r.set(range, 0.f);
    check(rmsDb(r.run(0.5, {on(42)})) < -90. && rmsDb(r.run(0.5, {on(78)})) < -90., "35 Keys: the others are silent");
    r.set(range, 1.f);
    check(rmsDb(r.run(0.8, {on(36)}), 0.5) > -45. && rmsDb(r.run(0.8, {on(90)}), 0.5) > -45., "Full: they play");
    r.hush();
    // sustain pedal
    r.run(0.8, {cc(64, 127), on(60)});
    check(rmsDb(r.run(1., {off(60)}), 0.5) > -40., "sustain pedal holds the key");
    r.run(0.3, {cc(64, 0)});
    check(rmsDb(r.run(0.3)) < -80., "and lets it go");
  }

  { // --- motor ---------------------------------------------------------------------------
    Rig r;
    r.clean();
    auto speedNow = [&] {
      const auto& l = r.p.live();
      double s = 0.;
      for (int i = 1; i <= 30; ++i) s += double(l.speed[size_t((l.speedPos.load() - i + 2 * LiveState::kSpeedSize) % LiveState::kSpeedSize)].load()) / 30.;
      return s;
    };
    double drop[2][2];
    for (int m = 0; m < 2; ++m)
      for (int k = 0; k < 2; ++k)
      {
        r.set(motor, float(m));
        std::vector<MidiMessage> ev;
        for (int n = 0; n < (k == 0 ? 4 : 10); ++n) ev.push_back(on(45 + 3 * n));
        r.run(3., ev);
        drop[m][k] = speedNow();
        r.hush();
      }
    std::printf("      CMC-10: 4 keys %.1f, 10 keys %.1f cents; SMS-2: %.1f, %.1f\n", drop[0][0], drop[0][1], drop[1][0], drop[1][1]);
    check(drop[0][1] < drop[0][0] - 25. && drop[1][1] > -10. && drop[0][0] > -15., "CMC-10 gives way under 10 keys, SMS-2 holds");
  }

  { // --- head block, expression -----------------------------------------------------------------
    Rig r;
    r.clean();
    auto level = [&](std::vector<MidiMessage> ev = {}) { return rmsDb(r.run(0.7, ev), 0.5); };
    const double a = level({on(60)});
    r.set(track, 0.5f);
    const double mid = level();
    r.set(track, 1.f);
    const double b = level();
    check(mid < std::max(a, b) - 2. && mid > std::min(a, b) - 14., "between two tracks: quieter (" + juce::String(a, 1) + " / " + juce::String(mid, 1) + " / " + juce::String(b, 1) + " dB)");
    r.set(track, 0.f);
    level();
    check(std::abs(level({cc(2, 127)}) - level()) < 3. && level({cc(2, 0)}) < -60., "breath (CC2) > VCA closes at 0");
    level({cc(2, 127)});
    check(level({cc(11, 0)}) < -60., "expression (CC11) is the swell pedal");
    level({cc(11, 127), off(60)});
    r.run(1.5);
    level({on(60)}); // a fresh tape: 8 s are short
    r.set(atDest, float(kDestVca));
    r.set(atAmt, 100.f);
    const double shut = level(), open = level({MidiMessage::channelPressureChange(1, 127)});
    check(shut < -60. && open > -40., "aftertouch > VCA opens the key");
    level({on(72), MidiMessage::channelPressureChange(1, 0)});
    const double poly = level({MidiMessage::aftertouchChange(1, 72, 127)});
    check(poly > -45., "polyphonic aftertouch opens one key alone");
    r.hush();
    r.set(atDest, float(kDestOff));
    r.set(mwDest, float(kDestTrack));
    r.set(mwAmt, 100.f);
    level({on(60), cc(1, 127)});
    check(std::abs(r.p.live().headPos.load() - 2.) < 0.01, "wheel > Head Position");
    r.hush();
  }

  { // --- MPE ------------------------------------------------------------------------------------------
    Rig r;
    r.clean();
    r.set(track, 1.f); // flute
    auto chOn = [](int ch, int n) { return MidiMessage::noteOn(ch, n, 0.8f); };
    auto chOff = [](int ch, int n) { return MidiMessage::noteOff(ch, n); };
    auto wheelFor = [](double semis) { return juce::jlimit(0, 16383, 8192 + juce::roundToInt(semis / 48. * 8192.)); };
    auto posOf = [&](int note) { return double(r.p.live().keyPos[size_t(note - kFirstKey)].load()); };
    auto lvl = [&](std::vector<MidiMessage> ev = {}) { return rmsDb(r.run(0.6, ev), 0.6); };
    auto quiet = [&] { r.run(0.05, {chOff(2, 69), chOff(3, 60), chOff(1, 60), chOff(1, 69), chOff(2, 60), chOff(4, 69)}); r.run(1.5); };

    r.run(0.6, {MidiMessage::pitchWheel(2, wheelFor(3.)), chOn(2, 69)});
    check(std::abs(cents(r.run(1.), r.sr, hzOf(72))) < 8., "MPE: a bend of 3 semitones (+-48) on channel 2 plays 3 semitones");
    quiet();
    r.run(1., {MidiMessage::pitchWheel(2, wheelFor(12.)), MidiMessage::pitchWheel(3, 8192), chOn(2, 69), chOn(3, 60)});
    const double ratio = posOf(69) / posOf(60);
    check(std::abs(ratio - 2.) < 0.05, "MPE: the bend of one note leaves the other alone (tape speeds 1 : " + juce::String(ratio, 2) + ")");
    quiet();
    r.run(0.6, {MidiMessage::pitchWheel(1, 16383), chOn(1, 69)});
    check(std::abs(cents(r.run(1.), r.sr, hzOf(71))) < 8., "MPE: channel 1 stays a plain keyboard (Bend +2)");
    r.run(0.1, {MidiMessage::pitchWheel(1, 8192)});
    quiet();

    r.set(atDest, float(kDestVca));
    check(r.get(atAmt) == 100.f, "choosing VCA is enough: the depth is already 100 %");
    const double none = lvl({MidiMessage::pitchWheel(2, 8192), chOn(2, 69), chOn(3, 60)});
    const double one = lvl({MidiMessage::channelPressureChange(2, 127)});
    const double f69 = cents(r.run(0.6), r.sr, hzOf(69));
    const double other = lvl({MidiMessage::channelPressureChange(2, 0), MidiMessage::channelPressureChange(3, 127)});
    check(none < -60. && one > -40. && other > -40. && std::abs(f69) < 10., "MPE: each finger opens the VCA of its own note");
    r.run(0.1, {MidiMessage::channelPressureChange(3, 0)});
    quiet();
    // the reset of the channel after the note off must not touch the tail
    r.set(release, 3.f);
    r.run(1., {MidiMessage::channelPressureChange(2, 127), chOn(2, 69)});
    r.run(0.02, {chOff(2, 69)});
    const double tail = rmsDb(r.run(0.4, {MidiMessage::channelPressureChange(2, 0), MidiMessage::pitchWheel(2, 0)}));
    check(tail > -45., "MPE: a released note keeps its expression");
    r.set(release, 0.035f);
    quiet();
    r.run(4.);
    // the same key from two fingers
    r.run(0.1, {MidiMessage::channelPressureChange(2, 127), MidiMessage::channelPressureChange(4, 127), MidiMessage::pitchWheel(2, 8192), chOn(2, 69)});
    r.run(0.1, {chOn(4, 69)});
    const double kept = lvl({chOff(2, 69)}), gone = lvl({chOff(4, 69)});
    check(kept > -40. && gone < -60., "MPE: a key taken over by a second finger belongs to it");
    // slide
    r.set(atDest, float(kDestOff));
    r.set(track, 0.f);
    r.set(slDest, float(kDestTrack));
    r.run(0.5, {MidiMessage::controllerEvent(2, 74, 127), MidiMessage::controllerEvent(3, 74, 0), chOn(2, 69)});
    const double slid = r.p.live().headPos.load();
    r.run(0.5, {chOn(3, 60)});
    check(std::abs(slid - 2.) < 0.02 && r.p.live().headPos.load() < 0.02, "MPE: the slide (CC74) moves the head of its own note");
    quiet();
    r.run(0.2, {chOn(2, 69)});
    r.set(playMode, 0.f);
    r.run(1.);
    check(lvl() < -60., "changing the mode leaves no note behind");
    r.set(slDest, float(kDestOff));
    r.set(track, 1.f);
    r.run(0.6, {MidiMessage::pitchWheel(5, 16383), chOn(5, 69)});
    check(std::abs(cents(r.run(1.), r.sr, hzOf(71))) < 8., "Standard: any channel is a plain keyboard");
    r.p.loadPreset(3);
    check(r.get(playMode) == 0.f && r.finite, "presets leave the play mode alone");
  }

  { // --- drive: louder circuits, same loudness -------------------------------------------------------
    Rig r;
    r.clean();
    double volts = 0.;
    auto level = [&] { r.run(0.5, {on(55), on(62)}); const double v = rmsDb(r.run(0.8)); volts = r.p.live().preampPeak.load(); r.run(1.5, {off(55), off(62)}); return v; };
    const double base = level(), clean = volts;
    r.set(headGain, 36.f);
    const double hg = level();
    check(volts > 4. * clean && std::abs(hg - base) < 7., "Head Gain 36 dB: " + juce::String(clean, 1) + " > " + juce::String(volts, 1) + " V in the pre-amplifier, " + juce::String(hg - base, 1) + " dB louder");
    r.set(headGain, 12.f);
    r.set(recLevel, 18.f);
    const double rl = level();
    check(rl < base + 1. && rl > base - 9., "Rec Level +18 dB: " + juce::String(rl - base, 1) + " dB");
  }

  { // --- changing tapes while playing, idle, mono, double ---------------------------------------------
    Rig r;
    r.clean();
    r.run(1., {on(60)});
    float jump = 0.f, last = 0.f;
    for (int i = 0; i < 12; ++i)
    {
      r.set(tapeA, float(i));
      const auto x = r.run(0.25);
      if (i == 0) last = x.back();
      for (float v : x) { jump = std::max(jump, std::abs(v - last)); last = v; }
      juce::MessageManager::getInstance()->runDispatchLoopUntil(100); // frees the old sets
    }
    check(r.finite && jump < 0.25f, "twelve tapes changed under a held key, largest step " + juce::String(jump, 3));
    r.hush();
    check(rmsDb(r.run(0.2)) < -190., "silent and idle five seconds after the last key");
    juce::AudioBuffer<double> d(2, 256);
    juce::MidiBuffer m;
    m.addEvent(on(60), 0);
    double pk = 0.;
    for (int i = 0; i < 200; ++i) { r.p.processBlock(d, m); m.clear(); pk = std::max(pk, d.getMagnitude(0, 256)); }
    juce::AudioBuffer<float> mono(1, 256);
    r.p.processBlock(mono, m);
    check(pk > 0.01 && mono.getMagnitude(0, 256) > 0.001f, "64-bit and mono buffers");
  }

  { // --- user tapes ---------------------------------------------------------------------------------------
    int n = 0;
    check(TapeLibrary::noteInName("Flute_A#3", n) && n == 58 && TapeLibrary::noteInName("My Choir C4 long", n) && n == 60 && TapeLibrary::noteInName("pad Eb2", n)
              && n == 39 && TapeLibrary::noteInName("strings 72", n) && n == 72 && !TapeLibrary::noteInName("Thunder", n),
          "notes found in file names");
    const auto dir = juce::File::createTempFile("mlt");
    dir.createDirectory();
    auto wav = [&](const juce::String& name, double hz) {
      juce::AudioBuffer<float> b(1, 44100 * 5);
      for (int i = 0; i < b.getNumSamples(); ++i) b.setSample(0, i, 0.4f * float(std::sin(6.283185307 * hz * i / 44100.)));
      std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream>(dir.getChildFile(name));
      auto w = juce::WavAudioFormat().createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(44100).withNumChannels(1).withBitsPerSample(24));
      if (w != nullptr) w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
    };
    wav("test_C4.wav", hzOf(60));
    wav("test_A4.wav", hzOf(69));
    Rig r;
    r.clean();
    r.set(tapeA, float(kUserTape));
    r.p.setTapeFolder(0, dir.getFullPathName());
    double worst = 0.;
    for (int note : {57, 60, 64, 69, 74})
    {
      r.run(0.5, {on(note)});
      worst = std::max(worst, std::abs(cents(r.run(0.8), r.sr, hzOf(note))));
      r.run(1.2, {off(note)});
    }
    check(worst < 2. && r.p.tapes().errorOf(0).isEmpty(), "user folder: five keys from two files, worst " + juce::String(worst, 2) + " cents");
    juce::MemoryBlock state;
    r.p.getStateInformation(state);
    {
      Rig q;
      q.p.setStateInformation(state.getData(), int(state.getSize()));
      check(q.p.tapeFolder(0) == dir.getFullPathName() && rmsDb(q.run(0.8, {on(60)}), 0.5) > -40. && q.get(wow) == 0.f, "state: parameters and user folder come back");
    }
    // preset file
    const auto file = dir.getChildFile("x.mltpreset");
    std::vector<float> v = factoryValues(factoryPresets()[5]);
    MelowPreset back;
    const bool ok = PresetManager::write(file, "X", v, "scl", "", {dir.getFullPathName(), "", "/b"}) && PresetManager::read(file, back);
    check(ok && back.values == v && back.folders[0] == dir.getFullPathName() && back.folders[2] == "/b" && back.scl == "scl", "preset file");
    r.p.setTapeFolder(0, "/nowhere/at/all");
    r.run(0.1);
    check(r.p.tapes().errorOf(0).isNotEmpty() && rmsDb(r.run(0.5, {on(60)}), 0.5) < -90., "missing folder: a message and a blank tape");
    dir.deleteRecursively();
  }

  { // --- text of the parameters -----------------------------------------------------------------------------
    bool ok = true;
    for (const auto& d : paramDefs())
      for (float pos : {0.f, 0.3f, 0.5f, 1.f})
      {
        float v = fromPos(d, pos);
        if (d.isChoice()) v = std::round(v);
        const float b = textToValue(d, valueToText(d, v));
        if (std::abs(toPos(d, b) - toPos(d, v)) > 0.02f)
        {
          ok = false;
          std::printf("      %s: %g > \"%s\" > %g\n", d.name.c_str(), double(v), valueToText(d, v).c_str(), double(b));
        }
      }
    check(ok, "values survive a round trip through their text");
  }

  { // --- extremes ---------------------------------------------------------------------------------------------
    juce::Random rnd(42);
    bool ok = true;
    for (double rate : {44100., 96000., 192000.})
    {
      Rig r(rate);
      for (int trial = 0; trial < 25; ++trial)
      {
        for (int id = 0; id < kNumParams; ++id)
        {
          const auto& d = paramDefs()[size_t(id)];
          const float q = rnd.nextFloat();
          float v = fromPos(d, q < 0.3f ? 0.f : q > 0.7f ? 1.f : rnd.nextFloat());
          if (id >= tapeA && id <= tapeC) v = float(rnd.nextInt(kNumTapes));
          if (id == tuning) v = float(rnd.nextInt(16));
          r.set(id, d.isChoice() ? std::round(v) : v);
        }
        std::vector<MidiMessage> ev;
        for (int k = 0; k < 8; ++k) ev.push_back(on(rnd.nextInt(128), rnd.nextFloat()));
        for (int c : {1, 2, 4, 11}) ev.push_back(cc(c, rnd.nextInt(128)));
        ev.push_back(MidiMessage::pitchWheel(1, rnd.nextInt(16384)));
        for (int c = 2; c < 6; ++c)
        {
          ev.push_back(MidiMessage::pitchWheel(c, rnd.nextInt(16384)));
          ev.push_back(MidiMessage::channelPressureChange(c, rnd.nextInt(128)));
          ev.push_back(MidiMessage::controllerEvent(c, 74, rnd.nextInt(128)));
          ev.push_back(MidiMessage::noteOn(c, rnd.nextInt(128), rnd.nextFloat()));
        }
        r.run(0.4, ev);
        r.run(0.1, {MidiMessage::allNotesOff(1)});
        if (!r.finite || r.peak > 1.)
        {
          ok = false;
          std::printf("      %.0f Hz, trial %d: peak %g, finite %d\n", rate, trial, r.peak, int(r.finite));
          break;
        }
      }
    }
    check(ok, "75 random extreme settings at 44.1, 96 and 192 kHz: finite, <= 0 dBFS");
  }

  std::printf("\n%d failure(s)\n", failures);
  return failures;
}
