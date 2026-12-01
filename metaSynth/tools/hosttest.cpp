// Loads the built VST3 like a host does and checks it: parameters, programs,
// audio with MIDI notes, state save / restore (curves included), editor.
//   meta_hosttest [path/to/MetaSynth.vst3]
#include <cmath>
#include <cstdio>

#include <juce_audio_processors/juce_audio_processors.h>

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String path = argc > 1 ? juce::String(argv[1])
                                     : juce::File::getCurrentWorkingDirectory()
                                           .getChildFile("build/MetaSynth_artefacts/Release/VST3/MetaSynth.vst3")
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
  check(nParams > 200, "parameters exposed: " + juce::String(nParams));
  check(inst->getNumPrograms() >= 7, "programs: " + juce::String(inst->getNumPrograms()));
  for (int i = 0; i < inst->getNumPrograms(); ++i) std::printf("  program %d: %s\n", i, inst->getProgramName(i).toRawUTF8());

  inst->setPlayConfigDetails(0, 2, 48000.0, 512);
  inst->prepareToPlay(48000.0, 512);
  inst->setCurrentProgram(2);

  int firstLoud = -1; // first block with output (silence check diagnostics)
  float loudPeak = 0.f;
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
          if (!withNotes && v != 0.f)
          {
            if (firstLoud < 0) firstLoud = b;
            loudPeak = std::max(loudPeak, std::abs(v));
          }
        }
    }
    const double rms = std::sqrt(sum / (double(blocks) * 1024.0));
    return std::make_pair(rms, finite);
  };
  const auto [rmsSilent, finite0] = render(2.f, false);
  check(finite0 && rmsSilent < 1e-6, "silent without any MIDI note (rms " + juce::String(rmsSilent, 7) + ")"
                                         + (firstLoud >= 0 ? "  first output at block " + juce::String(firstLoud)
                                                                 + ", peak " + juce::String(loudPeak, 6)
                                                           : juce::String()));
  const auto [rms, finite] = render(4.f, true);
  check(finite, "audio is finite");
  check(rms > 0.005, "sounds with a MIDI note (rms " + juce::String(rms, 4) + ")");

  // state round trip: change a fader and its curve mode, restore
  juce::MemoryBlock state;
  inst->getStateInformation(state);
  juce::AudioProcessorParameter* cutoff = nullptr;
  juce::AudioProcessorParameter* cutoffMode = nullptr;
  for (auto* p : inst->getParameters())
  {
    if (p->getName(64) == "A Cutoff") cutoff = p;
    if (p->getName(64) == "A Cutoff Curve") cutoffMode = p;
  }
  check(cutoff != nullptr && cutoffMode != nullptr, "fader and curve parameters found by name");
  if (cutoff != nullptr && cutoffMode != nullptr)
  {
    const float before = cutoff->getValue(), beforeMode = cutoffMode->getValue();
    cutoff->setValueNotifyingHost(before > 0.5f ? 0.1f : 0.9f);
    cutoffMode->setValueNotifyingHost(beforeMode > 0.5f ? 0.f : 1.f);
    inst->setStateInformation(state.getData(), int(state.getSize()));
    check(std::abs(cutoff->getValue() - before) < 1e-4f && std::abs(cutoffMode->getValue() - beforeMode) < 1e-4f,
          "state restore brings the fader and its curve mode back");
    std::printf("  state size %d bytes, has curves: %s\n", int(state.getSize()),
                state.toString().contains("CURVES") ? "yes" : "no (binary)");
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
