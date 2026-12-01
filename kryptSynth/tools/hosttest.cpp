// Loads the built VST3 like a host does and checks it: parameters, programs,
// audio with MIDI notes on the pads (samples taken from the database by the
// new instance), state save / restore, editor.
//   krypt_hosttest [path/to/KryptSynth.vst3]
#include <cmath>
#include <cstdio>

#include <juce_audio_processors/juce_audio_processors.h>

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String path = argc > 1 ? juce::String(argv[1])
                                     : juce::File::getCurrentWorkingDirectory()
                                           .getChildFile("build/KryptSynth_artefacts/Release/VST3/KryptSynth.vst3")
                                           .getFullPathName();
  int failures = 0;
  auto check = [&](bool ok, const juce::String& what) {
    std::printf("%-60s %s\n", what.toRawUTF8(), ok ? "ok" : "FAIL");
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
  check(nParams > 300, "parameters exposed: " + juce::String(nParams));
  check(inst->getNumPrograms() >= 10, "programs: " + juce::String(inst->getNumPrograms()));
  for (int i = 0; i < inst->getNumPrograms(); ++i) std::printf("  program %d: %s\n", i, inst->getProgramName(i).toRawUTF8());

  inst->setPlayConfigDetails(0, 2, 48000.0, 512);
  inst->prepareToPlay(48000.0, 512);
  inst->setCurrentProgram(0);

  // a new instance fills its 16 pads from the database by itself (needs the
  // message loop, as in a DAW)
  juce::MessageManager::getInstance()->runDispatchLoopUntil(5000);

  auto render = [&](float seconds, bool withNotes) {
    juce::AudioBuffer<float> buf(2, 512);
    const int blocks = int(seconds * 48000.f / 512.f);
    double sum = 0.0;
    bool finite = true;
    for (int b = 0; b < blocks; ++b)
    {
      juce::MidiBuffer midi;
      // notes 36..51 = the 16 pads
      if (withNotes && b % 12 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 36 + (b / 12) % 16, 0.9f), 10);
      if (withNotes && b % 12 == 6) midi.addEvent(juce::MidiMessage::noteOff(1, 36 + (b / 12) % 16), 10);
      buf.clear();
      inst->processBlock(buf, midi);
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
        {
          const float v = buf.getSample(c, i);
          finite = finite && std::isfinite(v);
          sum += double(v) * v;
        }
    }
    const double rms = std::sqrt(sum / (double(blocks) * 1024.0));
    return std::make_pair(rms, finite);
  };
  const auto [rmsSilent, finite0] = render(2.f, false);
  check(finite0 && rmsSilent < 1e-6, "silent without any MIDI note, sequencer off (rms " + juce::String(rmsSilent, 7) + ")");
  const auto [rms, finite] = render(4.f, true);
  check(finite, "audio is finite");
  check(rms > 0.005, "the pads sound with MIDI notes (rms " + juce::String(rms, 4) + ")");

  // state round trip: a pad setting and a range, restore
  juce::MemoryBlock state;
  inst->getStateInformation(state);
  juce::AudioProcessorParameter* pos = nullptr;
  juce::AudioProcessorParameter* cell = nullptr;
  for (auto* p : inst->getParameters())
  {
    if (p->getName(64) == "Pad 5 Pitch") pos = p;
    if (p->getName(64) == "Cutoff Range") cell = p;
  }
  check(pos != nullptr && cell != nullptr, "pad and range parameters found by name");
  if (pos != nullptr && cell != nullptr)
  {
    const float before = pos->getValue(), beforeCell = cell->getValue();
    pos->setValueNotifyingHost(before > 0.5f ? 0.1f : 0.9f);
    cell->setValueNotifyingHost(beforeCell > 0.5f ? 0.f : 1.f);
    inst->setStateInformation(state.getData(), int(state.getSize()));
    check(std::abs(pos->getValue() - before) < 1e-4f && std::abs(cell->getValue() - beforeCell) < 1e-4f,
          "state restore brings the pad setting and the range back");
  }

  {
    std::unique_ptr<juce::AudioProcessorEditor> ed(inst->createEditorAndMakeActive());
    check(ed != nullptr, "editor created");
    if (ed) std::printf("  editor size %d x %d\n", ed->getWidth(), ed->getHeight());
  }
  inst->releaseResources();
  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL OK", failures, failures == 1 ? "" : "s");
  return failures;
}
