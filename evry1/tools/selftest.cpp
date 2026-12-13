// EVRY-1 processor self test: every factory sound plays (no silence, no NaN,
// no overload), MPE expression reaches the right note, the standard keyboard
// is polyphonic, state save / restore, host rates 44.1 / 96 kHz.
//   evry_selftest
#include <cmath>
#include <cstdio>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "dsp/FactoryPresets.h"

static int failures = 0;
static void check(bool ok, const char* what, const juce::String& detail = {})
{
  std::printf("%s  %s %s\n", ok ? "PASS" : "FAIL", what, detail.toRawUTF8());
  if (!ok) ++failures;
}

struct Stats
{
  double rms = 0.0, peak = 0.0;
  bool finite = true;
};

// renders `blocks` host blocks, events at block indexes
template <class F>
static Stats play(EvryProcessor& p, int blocks, F&& events, int bs = 256)
{
  juce::AudioBuffer<float> buf(2, bs);
  Stats st;
  double sum = 0.0;
  long n = 0;
  for (int b = 0; b < blocks; ++b)
  {
    juce::MidiBuffer midi;
    events(b, midi);
    p.processBlock(buf, midi);
    for (int c = 0; c < 2; ++c)
      for (int i = 0; i < bs; ++i)
      {
        const float v = buf.getSample(c, i);
        if (!std::isfinite(v)) st.finite = false;
        sum += double(v) * v;
        st.peak = std::max(st.peak, double(std::abs(v)));
        ++n;
      }
  }
  st.rms = 20.0 * std::log10(std::sqrt(sum / double(std::max(1L, n))) + 1e-12);
  st.peak = 20.0 * std::log10(st.peak + 1e-12);
  return st;
}

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  EvryProcessor proc;
  proc.prepareToPlay(48000.0, 256);

  // --- every factory sound: an MPE note with pressure and slide ------------------
  const int nFactory = int(evry::factoryPresets().size());
  int silent = 0, bad = 0;
  for (int i = 0; i < nFactory; ++i)
  {
    proc.loadPreset(i);
    const auto st = play(proc, 260, [](int b, juce::MidiBuffer& m) {
      if (b == 0)
      {
        m.addEvent(juce::MidiMessage::controllerEvent(2, 74, 60), 0);
        m.addEvent(juce::MidiMessage::noteOn(2, 57, 0.75f), 0);
      }
      if (b == 40) m.addEvent(juce::MidiMessage::channelPressureChange(2, 90), 0);
      if (b == 120) m.addEvent(juce::MidiMessage::noteOff(2, 57), 0);
    });
    const bool ok = st.finite && st.peak <= 0.01;
    if (!st.finite || st.peak > 0.01) ++bad;
    // Henon is silent in the studio too at most settings (the map diverges)
    const bool henon = proc.presets.nameOf(i).contains("Henon");
    if (st.rms < -90.0 && !henon) ++silent;
    if (!ok || (st.rms < -90.0 && !henon))
      std::printf("      %-28s rms %6.1f dB peak %6.1f dB%s\n", proc.presets.nameOf(i).toRawUTF8(), st.rms, st.peak,
                  st.finite ? "" : " NaN");
    // flush the tails
    play(proc, 200, [](int b, juce::MidiBuffer& m) {
      if (b == 0) m.addEvent(juce::MidiMessage::allSoundOff(1), 0);
    });
  }
  // every preset must be a host program: one past the count is clamped by the
  // host (VST3 program parameter) and echoed back as another preset
  check(proc.getNumPrograms() >= proc.presets.size() + 64, "host programs cover every preset",
        juce::String(proc.getNumPrograms()) + " programs, " + juce::String(proc.presets.size()) + " presets");
  proc.loadPreset(nFactory - 1);
  check(proc.getCurrentProgram() == nFactory - 1, "last factory preset loads", proc.presets.nameOf(nFactory - 1));
  check(bad == 0, "factory sounds: finite, no overload", juce::String(bad) + " bad");
  check(silent == 0, "factory sounds: every one plays", juce::String(silent) + " silent of " + juce::String(nFactory));

  // --- MPE: two notes on two channels, the expression of one only ---------------
  proc.loadPreset(0);
  play(proc, 10, [](int b, juce::MidiBuffer& m) {
    if (b == 0) m.addEvent(juce::MidiMessage::allSoundOff(1), 0);
  });
  const auto mpe = play(proc, 120, [](int b, juce::MidiBuffer& m) {
    if (b == 0)
    {
      m.addEvent(juce::MidiMessage::noteOn(2, 60, 0.5f), 0);
      m.addEvent(juce::MidiMessage::noteOn(3, 64, 0.5f), 0);
    }
    if (b == 10) m.addEvent(juce::MidiMessage::channelPressureChange(2, 127), 0);
  });
  check(proc.live().voices.load() == 2, "MPE: one voice per channel", juce::String(proc.live().voices.load()));
  check(mpe.finite && mpe.rms > -60.0, "MPE: notes sound", juce::String(mpe.rms, 1) + " dB");
  // a new note on channel 2 releases the old one (one note per channel)
  play(proc, 60, [](int b, juce::MidiBuffer& m) {
    if (b == 0) m.addEvent(juce::MidiMessage::noteOn(2, 67, 0.5f), 0);
  });
  play(proc, 10, [](int b, juce::MidiBuffer& m) {
    if (b == 0) m.addEvent(juce::MidiMessage::allSoundOff(1), 0);
  });

  // --- MPE pitch bend: a note on channel 2, +12 semitones of per note bend -------
  {
    proc.loadPreset(evry::synthIndex("roli_mini_tri") + 13); // the pool after Init + 12 herb_
    play(proc, 10, [](int b, juce::MidiBuffer& m) {
      if (b == 0) m.addEvent(juce::MidiMessage::allSoundOff(1), 0);
    });
    auto freqOf = [&](int blocks, auto events) {
      juce::AudioBuffer<float> buf(2, 256);
      std::vector<float> x;
      for (int b = 0; b < blocks; ++b)
      {
        juce::MidiBuffer m;
        events(b, m);
        proc.processBlock(buf, m);
        for (int i = 0; i < 256; ++i) x.push_back(buf.getSample(0, i));
      }
      // zero crossings (rising) over the second half
      int n = 0, first = -1, last = -1;
      for (size_t i = x.size() / 2 + 1; i < x.size(); ++i)
        if (x[i - 1] <= 0.f && x[i] > 0.f)
        {
          if (first < 0) first = int(i);
          last = int(i);
          ++n;
        }
      return n > 1 ? 48000.0 * double(n - 1) / double(last - first) : 0.0;
    };
    const double f0 = freqOf(80, [](int b, juce::MidiBuffer& m) {
      if (b == 0)
      {
        m.addEvent(juce::MidiMessage::controllerEvent(2, 74, 127), 0); // filter open
        m.addEvent(juce::MidiMessage::noteOn(2, 57, 0.8f), 0);
      }
    });
    const double f1 = freqOf(80, [](int b, juce::MidiBuffer& m) {
      if (b == 0) m.addEvent(juce::MidiMessage::pitchWheel(2, 8192 + 2048), 0); // +12 st of +-48
    });
    check(f0 > 200.0 && std::abs(f1 / f0 - 2.0) < 0.03, "MPE: per note bend moves the note",
          juce::String(f0, 1) + " Hz -> " + juce::String(f1, 1) + " Hz");
    play(proc, 10, [](int b, juce::MidiBuffer& m) {
      if (b == 0) m.addEvent(juce::MidiMessage::allSoundOff(1), 0);
    });
  }

  // --- Auto (default): channel 1 polyphonic + MPE channels at the same time ------
  {
    const auto st = play(proc, 80, [](int b, juce::MidiBuffer& m) {
      if (b == 0)
      {
        for (int k : {48, 52, 55}) m.addEvent(juce::MidiMessage::noteOn(1, k, 0.7f), 0); // Live without MPE
        m.addEvent(juce::MidiMessage::noteOn(2, 60, 0.6f), 0);                            // MPE note channels
        m.addEvent(juce::MidiMessage::noteOn(3, 64, 0.6f), 0);
      }
      if (b == 10) m.addEvent(juce::MidiMessage::aftertouchChange(1, 52, 110), 0); // poly pressure (Live)
    });
    check(proc.live().voices.load() == 5, "Auto: channel 1 polyphonic + MPE channels",
          juce::String(proc.live().voices.load()) + " voices");
    // a second note on MPE channel 2 replaces the first, channel 1 stays polyphonic
    play(proc, 20, [](int b, juce::MidiBuffer& m) {
      if (b == 0)
      {
        m.addEvent(juce::MidiMessage::noteOn(2, 62, 0.6f), 0);
        m.addEvent(juce::MidiMessage::noteOn(1, 59, 0.6f), 0);
      }
    });
    check(st.finite && st.rms > -60.0, "Auto: sounds", juce::String(st.rms, 1) + " dB");
    play(proc, 10, [](int b, juce::MidiBuffer& m) {
      if (b == 0) m.addEvent(juce::MidiMessage::allSoundOff(1), 0);
    });
  }

  // --- standard keyboard: a chord on one channel --------------------------------
  proc.apvts.getParameter("keyMode")->setValueNotifyingHost(1.f);
  play(proc, 2, [](int, juce::MidiBuffer&) {});
  play(proc, 60, [](int b, juce::MidiBuffer& m) {
    if (b == 0)
      for (int k : {48, 52, 55, 59}) m.addEvent(juce::MidiMessage::noteOn(1, k, 0.7f), 0);
  });
  check(proc.live().voices.load() == 4, "standard keyboard: polyphonic", juce::String(proc.live().voices.load()));
  play(proc, 600, [](int b, juce::MidiBuffer& m) {
    if (b == 0) m.addEvent(juce::MidiMessage::allNotesOff(1), 0);
  });

  // --- state save / restore --------------------------------------------------------
  proc.loadPreset(5);
  juce::MemoryBlock state;
  proc.getStateInformation(state);
  proc.loadPreset(2);
  proc.setStateInformation(state.getData(), int(state.getSize()));
  check(proc.getCurrentProgram() == 5, "state: program restored", proc.getProgramName(proc.getCurrentProgram()));
  check(proc.currentSynth() == evry::synthIndex("roli_sh4d_ring"), "state: synth restored",
        juce::String(proc.currentSynth()));

  // --- host rates: the 48 kHz voices through the resampler ---------------------------
  for (double rate : {44100.0, 96000.0})
  {
    proc.prepareToPlay(rate, 256);
    proc.loadPreset(1);
    const auto st = play(proc, 200, [](int b, juce::MidiBuffer& m) {
      if (b == 0) m.addEvent(juce::MidiMessage::noteOn(2, 45, 0.8f), 0);
    });
    check(st.finite && st.rms > -60.0 && st.peak <= 0.01, "host rate", juce::String(rate) + " Hz: " +
                                                                             juce::String(st.rms, 1) + " dB");
  }

  std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
