// Loads the built VST3 like a host does and checks it: parameters, programs,
// audio with MIDI notes (sample restored from the state), state save /
// restore, editor.
//   granu_hosttest [path/to/GranuSynth.vst3]
#include <cmath>
#include <cstdio>

#include <juce_audio_processors/juce_audio_processors.h>

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String path = argc > 1 ? juce::String(argv[1])
                                     : juce::File::getCurrentWorkingDirectory()
                                           .getChildFile("build/GranuSynth_artefacts/Release/VST3/GranuSynth.vst3")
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
  check(nParams > 150, "parameters exposed: " + juce::String(nParams));
  check(inst->getNumPrograms() >= 10, "programs: " + juce::String(inst->getNumPrograms()));
  for (int i = 0; i < inst->getNumPrograms(); ++i) std::printf("  program %d: %s\n", i, inst->getProgramName(i).toRawUTF8());

  inst->setPlayConfigDetails(0, 2, 48000.0, 512);
  inst->prepareToPlay(48000.0, 512);
  inst->setCurrentProgram(2);

  // a new instance picks the first sample of its database by itself (needs
  // the message loop, as in a DAW)
  juce::MessageManager::getInstance()->runDispatchLoopUntil(5000);

  auto render = [&](float seconds, bool withNotes) {
    juce::AudioBuffer<float> buf(2, 512);
    const int blocks = int(seconds * 48000.f / 512.f);
    double sum = 0.0;
    bool finite = true;
    for (int b = 0; b < blocks; ++b)
    {
      juce::MidiBuffer midi;
      if (withNotes && b == blocks / 4) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 10);
      if (withNotes && b == 3 * blocks / 4) midi.addEvent(juce::MidiMessage::noteOff(1, 60), 10);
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
  check(finite0 && rmsSilent < 1e-6, "silent without any MIDI note (rms " + juce::String(rmsSilent, 7) + ")");
  const auto [rms, finite] = render(4.f, true);
  check(finite, "audio is finite");
  check(rms > 0.005, "sounds with a MIDI note (rms " + juce::String(rms, 4) + ")");

  // 64 bit processing through the VST3 wrapper (hosts that offer it)
  check(inst->supportsDoublePrecisionProcessing(), "VST3 offers 64 bit processing");
  {
    inst->releaseResources();
    inst->setProcessingPrecision(juce::AudioProcessor::doublePrecision);
    inst->prepareToPlay(48000.0, 512);
    juce::AudioBuffer<double> buf(2, 512);
    double sum = 0.0;
    bool fin = true;
    for (int b = 0; b < 200; ++b)
    {
      juce::MidiBuffer midi;
      if (b == 20) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 10);
      if (b == 150) midi.addEvent(juce::MidiMessage::noteOff(1, 60), 10);
      buf.clear();
      inst->processBlock(buf, midi);
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
        {
          fin = fin && std::isfinite(buf.getSample(c, i));
          sum += buf.getSample(c, i) * buf.getSample(c, i);
        }
    }
    const double r = std::sqrt(sum / (200.0 * 1024.0));
    check(fin && r > 0.005, "sounds in 64 bit (rms " + juce::String(r, 4) + ")");
    inst->releaseResources();
    inst->setProcessingPrecision(juce::AudioProcessor::singlePrecision);
    inst->prepareToPlay(48000.0, 512);
  }

  // state round trip: a matrix cell and the position, restore
  juce::MemoryBlock state;
  inst->getStateInformation(state);
  juce::AudioProcessorParameter* pos = nullptr;
  juce::AudioProcessorParameter* cell = nullptr;
  for (auto* p : inst->getParameters())
  {
    if (p->getName(64) == "Position") pos = p;
    if (p->getName(64) == "Mod Wheel > Position") cell = p;
  }
  check(pos != nullptr && cell != nullptr, "position and matrix cell parameters found by name");
  if (pos != nullptr && cell != nullptr)
  {
    const float before = pos->getValue(), beforeCell = cell->getValue();
    pos->setValueNotifyingHost(before > 0.5f ? 0.1f : 0.9f);
    cell->setValueNotifyingHost(beforeCell > 0.5f ? 0.f : 1.f);
    inst->setStateInformation(state.getData(), int(state.getSize()));
    check(std::abs(pos->getValue() - before) < 1e-4f && std::abs(cell->getValue() - beforeCell) < 1e-4f,
          "state restore brings the position and the matrix cell back");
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
