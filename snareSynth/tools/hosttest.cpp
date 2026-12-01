// Loads the built VST3 like a host does and checks it: parameters, programs,
// audio with MIDI notes (velocities, aftertouch), state save / restore, editor.
//   snr_hosttest [path/to/SnareSynth.vst3]
#include <cmath>
#include <cstdio>

#include <juce_audio_processors/juce_audio_processors.h>

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String path = argc > 1 ? juce::String(argv[1])
                                     : juce::File::getCurrentWorkingDirectory()
                                           .getChildFile("build/SnareSynth_artefacts/Release/VST3/SnareSynth.vst3")
                                           .getFullPathName();
  int failures = 0;
  auto check = [&](bool ok, const juce::String& what) {
    std::printf("%-64s %s\n", what.toRawUTF8(), ok ? "ok" : "FAIL");
    failures += ok ? 0 : 1;
  };

  juce::AudioPluginFormatManager fm;
  juce::addDefaultFormatsToManager(fm);
  juce::OwnedArray<juce::PluginDescription> types;
  for (auto* f : fm.getFormats())
    if (f->getName() == "VST3") f->findAllTypesForFile(types, path);
  check(types.size() == 1, "VST3 found: " + path);
  if (types.isEmpty()) return 1;
  std::printf("  %s by %s, instrument=%d\n", types[0]->name.toRawUTF8(), types[0]->manufacturerName.toRawUTF8(),
              int(types[0]->isInstrument));

  juce::String err;
  auto inst = fm.createPluginInstance(*types[0], 48000.0, 512, err);
  check(inst != nullptr, "instance created " + err);
  if (inst == nullptr) return 1;

  const int nParams = inst->getParameters().size();
  check(nParams >= 39, "parameters exposed: " + juce::String(nParams));
  check(inst->getNumPrograms() >= 18, "programs: " + juce::String(inst->getNumPrograms()));
  check(inst->getProgramName(1).isNotEmpty(), "program 1: " + inst->getProgramName(1));

  inst->prepareToPlay(48000.0, 512);
  juce::AudioBuffer<float> buf(2, 512);
  auto play = [&](int program, float& peak, bool& finite) {
    inst->setCurrentProgram(program);
    peak = 0.f;
    finite = true;
    for (int b = 0; b < 60; ++b)
    {
      juce::MidiBuffer midi;
      if (b == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 127), 0);
      if (b == 10) midi.addEvent(juce::MidiMessage::noteOn(1, 62, (juce::uint8) 40), 0);
      if (b == 11) midi.addEvent(juce::MidiMessage::channelPressureChange(1, 100), 0);
      if (b == 20) midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
      if (b == 21) midi.addEvent(juce::MidiMessage::noteOff(1, 62), 0);
      buf.clear();
      inst->processBlock(buf, midi);
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
        {
          const float v = buf.getSample(c, i);
          finite = finite && std::isfinite(v);
          peak = std::max(peak, std::abs(v));
        }
    }
  };
  bool allOk = true;
  for (int prg = 0; prg < 18; ++prg)
  {
    float peak = 0.f;
    bool finite = true;
    play(prg, peak, finite);
    const bool ok = finite && peak > 0.05f && peak <= 1.f;
    if (!ok) std::printf("  program %d (%s): peak %.3f\n", prg, inst->getProgramName(prg).toRawUTF8(), double(peak));
    allOk = allOk && ok;
  }
  check(allOk, "every factory program plays through the host (finite, audible, <= 0 dBFS)");

  // state round trip through the host
  auto* prm = inst->getParameters()[1]; // tune
  prm->setValueNotifyingHost(0.25f);
  juce::MemoryBlock mb;
  inst->getStateInformation(mb);
  prm->setValueNotifyingHost(0.9f);
  inst->setStateInformation(mb.getData(), int(mb.getSize()));
  check(std::abs(prm->getValue() - 0.25f) < 0.002f, "state save / restore: " + prm->getName(32));

  std::unique_ptr<juce::AudioProcessorEditor> ed(inst->createEditorAndMakeActive());
  check(ed != nullptr && ed->getWidth() > 600, "editor opens");
  ed.reset();
  inst->releaseResources();
  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
