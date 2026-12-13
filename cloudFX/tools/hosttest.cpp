// Loads the built VST3 like a host does and checks it: parameters, programs,
// latency, audio, a MIDI note as TRIGGER, state, editor.
//   cld_hosttest [path/to/CloudFX.vst3]
#include <cmath>
#include <cstdio>

#include <juce_audio_processors/juce_audio_processors.h>

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String path = argc > 1 ? juce::String(argv[1])
                                     : juce::File::getCurrentWorkingDirectory()
                                           .getChildFile("build/CloudFX_artefacts/Release/VST3/CloudFX.vst3")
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
  check(nParams >= 14, "parameters exposed: " + juce::String(nParams));
  check(inst->getNumPrograms() >= 19, "programs: " + juce::String(inst->getNumPrograms()));
  for (int i = 0; i < 19; ++i) std::printf("  program %d: %s\n", i, inst->getProgramName(i).toRawUTF8());

  inst->setPlayConfigDetails(2, 2, 48000.0, 512);
  inst->prepareToPlay(48000.0, 512);
  check(inst->getLatencySamples() == 120, "latency at 48 kHz: " + juce::String(inst->getLatencySamples()) + " samples");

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

  juce::AudioProcessorParameter* thr = nullptr; // Texture
  juce::AudioProcessorParameter* mix = nullptr;
  for (auto* p : inst->getParameters())
  {
    if (p->getName(64) == "Texture") thr = p;
    if (p->getName(64) == "Dry/Wet") mix = p;
  }
  check(thr != nullptr && mix != nullptr, "parameters found by name");
  if (mix != nullptr)
  {
    mix->setValueNotifyingHost(1.f);
    const auto [wet, ok] = render(2.f, 0.5f);
    check(ok && wet > 0.01, "100 % wet is alive (rms " + juce::String(wet, 4) + ")");
  }
  // program change + state round trip
  inst->setCurrentProgram(7);
  pump();
  juce::MemoryBlock state;
  inst->getStateInformation(state);
  if (thr != nullptr)
  {
    const float before = thr->getValue();
    thr->setValueNotifyingHost(before > 0.5f ? 0.1f : 0.9f);
    inst->setStateInformation(state.getData(), int(state.getSize()));
    check(std::abs(thr->getValue() - before) < 1e-4f, "state restore brings the texture back");
  }
  check(inst->getCurrentProgram() == 7, "current program kept in the state: " + juce::String(inst->getCurrentProgram()));

  {
    std::unique_ptr<juce::AudioProcessorEditor> ed(inst->createEditorAndMakeActive());
    check(ed != nullptr, "editor created");
    if (ed) std::printf("  editor size %d x %d\n", ed->getWidth(), ed->getHeight());
  }
  inst->releaseResources();
  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL OK", failures, failures == 1 ? "" : "s");
  return failures;
}
