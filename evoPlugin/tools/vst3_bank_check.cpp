// Loads the built VST3 through JUCE's hosting layer, like a DAW, and recalls
// presets of several banks: Bank Select (CC0) + the host's Program parameter,
// which is how a program change reaches a VST3. The parameters are compared
// with the preset files.
//   evo_vst3_check [path/to/EvoPlugin.vst3]
#include <cstdio>
#include <map>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PresetManager.h"

static int fails = 0;
static void expect(bool ok, const juce::String& what)
{
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
  fails += ok ? 0 : 1;
}

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String path = argc > 1 ? juce::String(argv[1])
                                     : juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                                           .getChildFile("Library/Audio/Plug-Ins/VST3/EvoPlugin.vst3").getFullPathName();
  PresetManager presets;
  if (presets.size() < 256) { std::printf("SKIP  fewer than 256 presets\n"); return 0; }

  juce::VST3PluginFormat fmt;
  juce::OwnedArray<juce::PluginDescription> found;
  fmt.findAllTypesForFile(found, path);
  if (found.isEmpty()) { expect(false, "plug-in found: " + path); return 1; }
  juce::String err;
  auto p = fmt.createInstanceFromDescription(*found[0], 48000.0, 512, err);
  expect(p != nullptr, "instantiation " + err);
  if (!p) return 1;
  p->prepareToPlay(48000.0, 512);

  std::map<juce::String, juce::AudioProcessorParameter*> byName;
  for (auto* prm : p->getParameters()) byName[prm->getName(128)] = prm;
  const auto& defs = evo::paramDefs();

  auto run = [&](const juce::MidiBuffer& first) {
    juce::AudioBuffer<float> buf(p->getTotalNumOutputChannels(), 512);
    for (int b = 0; b < 12; ++b)
    {
      juce::MidiBuffer m;
      if (b == 0) m = first;
      p->processBlock(buf, m);
      juce::MessageManager::getInstance()->runDispatchLoopUntil(15); // host <-> plug-in echoes
    }
  };
  // index of the preset whose values are in the plug-in
  auto loaded = [&] {
    for (int i = 0; i < presets.size(); ++i)
    {
      std::vector<int> v;
      presets.copyValues(i, v);
      bool same = true;
      for (size_t k = 0; k < defs.size() && same; ++k)
      {
        const auto it = byName.find(defs[k].name);
        if (it == byName.end() || defs[k].id == "mpeBendRange" || defs[k].id == "oversampling") continue;
        same = juce::roundToInt(it->second->getValue() * float(defs[k].max - defs[k].min)) + defs[k].min == v[k];
      }
      if (same) return i;
    }
    return -1;
  };
  auto bank = [](int b) { juce::MidiBuffer m; m.addEvent(juce::MidiMessage::controllerEvent(1, 0, b), 0); return m; };

  for (auto [b, prog] : {std::pair{0, 5}, {1, 5}, {1, 0}, {1, 127}, {0, 127}, {1, 1}, {0, 0}})
  {
    run(bank(b));
    p->setCurrentProgram(prog);
    run({});
    const int got = loaded();
    expect(got == b * 128 + prog, "bank " + juce::String(b + 1) + " program " + juce::String(prog + 1) + " -> "
                                    + (got < 0 ? juce::String("?") : presets.nameOf(got)));
  }
  // the project is saved and opened again in bank 2
  run(bank(1));
  p->setCurrentProgram(9);
  run({});
  juce::MemoryBlock state;
  p->getStateInformation(state);
  auto q = fmt.createInstanceFromDescription(*found[0], 48000.0, 512, err);
  if (q)
  {
    p = std::move(q);
    p->prepareToPlay(48000.0, 512);
    byName.clear();
    for (auto* prm : p->getParameters()) byName[prm->getName(128)] = prm;
    p->setStateInformation(state.getData(), int(state.getSize()));
    run({});
    const int got = loaded();
    expect(got == 128 + 9, "project reopened in bank 2 -> " + (got < 0 ? juce::String("?") : presets.nameOf(got)));
  }
  return fails;
}
