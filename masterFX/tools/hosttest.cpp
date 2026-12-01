// Loads the built VST3 like a host does and checks it: parameters, programs,
// latency (and its change with the oversampling), audio, state, editor.
//   mfx_hosttest [path/to/MasterFX.vst3]
#include <cmath>
#include <cstdio>

#include <juce_audio_processors/juce_audio_processors.h>

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String path = argc > 1 ? juce::String(argv[1])
                                     : juce::File::getCurrentWorkingDirectory()
                                           .getChildFile("build/MasterFX_artefacts/Release/VST3/MasterFX.vst3")
                                           .getFullPathName();
  int failures = 0;
  auto check = [&](bool ok, const juce::String& what) {
    std::printf("%-64s %s\n", what.toRawUTF8(), ok ? "ok" : "FAIL");
    failures += ok ? 0 : 1;
  };
  auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(150); };

  juce::AudioPluginFormatManager fm;
  juce::addDefaultFormatsToManager(fm);
  juce::OwnedArray<juce::PluginDescription> types;
  for (auto* f : fm.getFormats())
    if (f->getName() == "VST3") f->findAllTypesForFile(types, path);
  check(types.size() == 1, "VST3 found: " + path);
  if (types.isEmpty()) return 1;
  std::printf("  %s by %s, effect=%d, ins %d outs %d\n", types[0]->name.toRawUTF8(), types[0]->manufacturerName.toRawUTF8(),
              int(!types[0]->isInstrument), types[0]->numInputChannels, types[0]->numOutputChannels);

  juce::String err;
  auto inst = fm.createPluginInstance(*types[0], 48000.0, 512, err);
  check(inst != nullptr, "instance created " + err);
  if (inst == nullptr) return 1;

  check(!types[0]->isInstrument, "registered as an effect");
  const int nParams = inst->getParameters().size();
  check(nParams >= 39, "parameters exposed: " + juce::String(nParams));
  check(inst->getNumPrograms() == 9, "factory programs: " + juce::String(inst->getNumPrograms()));
  for (int i = 0; i < inst->getNumPrograms(); ++i) std::printf("  program %d: %s\n", i, inst->getProgramName(i).toRawUTF8());

  inst->setPlayConfigDetails(2, 2, 48000.0, 512);
  inst->prepareToPlay(48000.0, 512);
  check(inst->getLatencySamples() == 55, "latency at 2x: " + juce::String(inst->getLatencySamples()) + " samples");

  auto render = [&](float seconds, float level) {
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    const int blocks = int(seconds * 48000.f / 512.f);
    double sum = 0.0, t = 0.0;
    bool finite = true;
    for (int b = 0; b < blocks; ++b)
    {
      for (int i = 0; i < 512; ++i, t += 1.0 / 48000.0)
      {
        const float v = float(level * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t));
        buf.setSample(0, i, v);
        buf.setSample(1, i, v);
      }
      inst->processBlock(buf, midi);
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
        {
          const float v = buf.getSample(c, i);
          finite = finite && std::isfinite(v);
          sum += double(v) * v;
        }
    }
    return std::make_pair(std::sqrt(sum / (double(blocks) * 1024.0)), finite);
  };
  const auto [rms, finite] = render(2.f, 0.5f);
  check(finite && rms > 0.05, "audio passes and is finite (rms " + juce::String(rms, 4) + ")");

  // oversampling -> latency follows (told to the host on the message thread)
  juce::AudioProcessorParameter* os = nullptr;
  juce::AudioProcessorParameter* thr = nullptr;
  for (auto* p : inst->getParameters())
  {
    if (p->getName(64) == "Oversampling") os = p;
    if (p->getName(64) == "Threshold") thr = p;
  }
  check(os != nullptr && thr != nullptr, "parameters found by name");
  if (os != nullptr)
  {
    os->setValueNotifyingHost(1.f); // 4x
    render(0.2f, 0.5f);
    pump();
    check(inst->getLatencySamples() == 61, "latency at 4x: " + juce::String(inst->getLatencySamples()) + " samples");
    os->setValueNotifyingHost(0.f); // 1x
    render(0.2f, 0.5f);
    pump();
    check(inst->getLatencySamples() == 0, "latency at 1x: " + juce::String(inst->getLatencySamples()) + " samples");
  }

  // program change + state round trip
  inst->setCurrentProgram(4);
  pump();
  juce::MemoryBlock state;
  inst->getStateInformation(state);
  if (thr != nullptr)
  {
    const float before = thr->getValue();
    thr->setValueNotifyingHost(before > 0.5f ? 0.1f : 0.9f);
    inst->setStateInformation(state.getData(), int(state.getSize()));
    check(std::abs(thr->getValue() - before) < 1e-4f, "state restore brings the threshold back");
  }
  check(inst->getCurrentProgram() == 4, "current program kept in the state: " + juce::String(inst->getCurrentProgram()));

  {
    std::unique_ptr<juce::AudioProcessorEditor> ed(inst->createEditorAndMakeActive());
    check(ed != nullptr, "editor created");
    if (ed) std::printf("  editor size %d x %d\n", ed->getWidth(), ed->getHeight());
  }
  inst->releaseResources();
  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL OK", failures, failures == 1 ? "" : "s");
  return failures;
}
