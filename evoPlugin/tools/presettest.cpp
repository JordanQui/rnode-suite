// Self-test: save a user preset, recall it with a MIDI Program Change
// (including Bank Select) inside processBlock, then remove it.
#include <cstdio>
#include <thread>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

static int value(EvoProcessor& p, const char* id)
{
  auto* prm = p.apvts.getParameter(id);
  return juce::roundToInt(prm->convertFrom0to1(prm->getValue()));
}

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  EvoProcessor p;
  p.prepareToPlay(48000.0, 512);
  juce::AudioBuffer<float> buf(2, 512);
  juce::MidiBuffer midi;
  int failures = 0;
  auto check = [&](bool ok, const char* what) { std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what); failures += ok ? 0 : 1; };

  auto set = [&](const char* id, float v) { auto* prm = p.apvts.getParameter(id); prm->setValueNotifyingHost(prm->convertTo0to1(v)); };

  // 1. two user presets
  set("lpfFreq", 77); set("lpfRes", 63); set("voiceMode", 1);
  const int idxA = p.savePreset("__evo_selftest_A__");
  check(idxA >= 0 && p.presets.nameOf(idxA) == "__evo_selftest_A__", "save user preset A");
  check(p.presets.userFolder().getChildFile("__evo_selftest_A__.evopreset").existsAsFile(), "preset file written");
  set("lpfFreq", 40); set("lpfRes", 100); set("voiceMode", 0);
  p.savePreset("__evo_selftest_B__");
  const int a = p.presets.indexOf("__evo_selftest_A__", true), b = p.presets.indexOf("__evo_selftest_B__", true);
  check(a >= 0 && b >= 0, "both presets listed");

  // 2. no factory bank: every entry is a user preset
  bool allUser = true;
  for (int i = 0; i < p.presets.size(); ++i) allUser = allUser && !p.presets.isFactory(i);
  check(allUser, "only user presets are loaded");

  // 3. host program API
  p.loadPreset(a);
  check(value(p, "lpfFreq") == 77 && value(p, "voiceMode") == 1, "preset A loads");

  // 4. MIDI bank select + program change on the audio thread
  midi.addEvent(juce::MidiMessage::controllerEvent(1, 0, b / 128), 0);
  midi.addEvent(juce::MidiMessage::programChange(1, b % 128), 10);
  p.processBlock(buf, midi);
  check(value(p, "lpfFreq") == 40 && value(p, "lpfRes") == 100 && value(p, "voiceMode") == 0,
        "program change recalls preset B");
  check(p.currentPreset() == b && p.getCurrentProgram() == b % 128, "current program follows program change");
  midi.clear();
  midi.addEvent(juce::MidiMessage::controllerEvent(1, 0, a / 128), 0);
  midi.addEvent(juce::MidiMessage::programChange(1, a % 128), 0);
  p.processBlock(buf, midi);
  check(value(p, "lpfFreq") == 77 && value(p, "voiceMode") == 1, "program change back to preset A");

  // 5. REPLACE: overwrite the loaded preset with the current sound
  p.loadPreset(a);
  check(!p.isPresetModified(), "freshly loaded preset is not modified");
  set("lpfFreq", 123);
  check(p.isPresetModified(), "editing a knob marks the preset modified");
  check(p.replacePreset(a), "replace current preset");
  check(!p.isPresetModified(), "not modified after replace");
  check(p.presets.nameOf(p.currentPreset()) == "__evo_selftest_A__", "replace keeps name and slot");
  p.loadPreset(b);
  p.loadPreset(p.presets.indexOf("__evo_selftest_A__", true));
  check(value(p, "lpfFreq") == 123 && value(p, "voiceMode") == 1, "replaced values are recalled");

  // 6. host echoes the program after a save (the reported bug)
  {
    const int before = p.getNumPrograms();
    set("lpfFreq", 99);
    const int idx = p.savePreset("__evo_selftest_C__");
    check(p.getNumPrograms() == before, "program count seen by the host is stable");
    p.setCurrentProgram(p.getCurrentProgram());           // host echo, message thread
    std::thread audio([&] { p.setCurrentProgram(p.getCurrentProgram()); }); // host echo, audio thread
    audio.join();
    check(value(p, "lpfFreq") == 99 && p.currentPreset() == idx, "save survives the host echo");
    std::thread audio2([&] { p.setCurrentProgram(a % 128); }); // VST3 program parameter from the audio thread
    audio2.join();
    check(value(p, "lpfFreq") == 123, "host program change on the audio thread loads the preset");
    check(p.deletePreset(p.presets.indexOf("__evo_selftest_C__", true)), "delete preset C");
  }

  // 7. INIT resets every sound parameter
  set("lpfFreq", 12); set("o3Shape", 40); set("tuning", evo::kTunJust5); set("mpeBendRange", 24);
  p.initSound();
  check(value(p, "lpfFreq") == 164 && value(p, "o3Shape") == 1 && value(p, "tuning") == 0 && value(p, "voiceMode") == 0,
        "init restores defaults");
  check(value(p, "mpeBendRange") == 24, "init keeps the MPE bend range (controller setting)");

  // 8. banks of 128: the preset after the 128th stays loaded when the host
  // echoes its program, and the host can change program inside a bank
  if (p.presets.size() >= 256)
  {
    auto loaded = [&](int index) {
      std::vector<int> v;
      return p.currentPreset() == index && p.presets.copyValues(index, v) && !p.isPresetModified();
    };
    bool all = true;
    for (int i = 0; i < 256; ++i)
    {
      p.loadPreset(i);
      p.setCurrentProgram(juce::jlimit(0, p.getNumPrograms() - 1, p.getCurrentProgram())); // what a VST3 host does
      all = all && loaded(i) && p.getProgramName(p.getCurrentProgram()) == p.presets.nameOf(i);
    }
    check(all, "256 presets load and survive the host echo");
    p.setCurrentProgram(3);
    check(loaded(128 + 3), "host program 4 in bank 2");
    for (int i : {0, 128, 255, 127, 130})
    {
      midi.clear();
      midi.addEvent(juce::MidiMessage::controllerEvent(1, 0, i / 128), 0);
      midi.addEvent(juce::MidiMessage::programChange(1, i % 128), 0);
      p.processBlock(buf, midi);
      check(loaded(i), "bank select + program change");
    }
    midi.clear();
  }
  else std::printf("SKIP  banks (fewer than 256 presets)\n");

  // 9. clean up
  check(p.deletePreset(p.presets.indexOf("__evo_selftest_A__", true)), "delete preset A");
  check(p.deletePreset(p.presets.indexOf("__evo_selftest_B__", true)), "delete preset B");

  // 9. Scala tuning travels with a preset
  p.setScala("! test\n5-EDO test\n5\n!\n240.0\n480.0\n720.0\n960.0\n2/1\n", {});
  set("tuning", evo::kTunScala);
  p.rebuildTuning();
  check(p.tuningInfo().ok && p.tuningInfo().degrees == 5, "scala scale parsed");
  const int sIdx = p.savePreset("__evo_scala_test__");
  p.setScala({}, {});
  set("tuning", evo::kTun12Tet);
  p.loadPreset(sIdx);
  p.rebuildTuning();
  check(p.scalaText().contains("5-EDO") && p.tuningInfo().degrees == 5, "scala restored with preset");
  set("tuning", evo::kTunJust5);
  p.rebuildTuning();
  check(std::abs(p.tuningInfo().centsFromEt[4] + 13.69f) < 0.1f, "just intonation major third = -13.7 cents");
  check(p.deletePreset(p.presets.indexOf("__evo_scala_test__", true)), "delete scala preset");
  return failures;
}
