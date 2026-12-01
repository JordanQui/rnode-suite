// Renders the plug-in editor to PNG without a host: the front panel, then
// the curve popup of one fader.
//   meta_snapshot <out.png> [program] [fader id]
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "metasynth.png";
  const int program = argc > 2 ? juce::String(argv[2]).getIntValue() : 1;
  const juce::String faderId = argc > 3 ? argv[3] : "aCutoff";

  MetaProcessor proc;
  proc.loadProgram(program);
  proc.set(meta::tuning, float(meta::kTunJust7)); // shows the tuning section with a scale
  proc.set(meta::tuningRoot, 2.f);
  proc.rebuildTuning();
  proc.setPlayConfigDetails(0, 2, 48000.0, 512);
  proc.prepareToPlay(48000.0, 512);
  juce::AudioBuffer<float> buffer(2, 512);
  juce::MidiBuffer midi;
  for (int i = 0; i < 300; ++i) // ~3 s of a held note, so the curves have moved
  {
    buffer.clear();
    midi.clear();
    if (i == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.8f), 0);
    proc.processBlock(buffer, midi);
  }

  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* me = dynamic_cast<MetaEditor*>(ed.get());
  ed->setSize(MetaEditor::kW, MetaEditor::kH);
  auto save = [&](const juce::String& suffix) {
    me->refreshNow();
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    juce::File f(out.replace(".png", suffix + ".png"));
    f.deleteFile();
    juce::FileOutputStream os(f);
    juce::PNGImageFormat().writeImageToStream(img, os);
  };
  save("_panel");

  int fader = meta::aCutoff;
  for (int f = 0; f < meta::kNumFaders; ++f)
    if (faderId == juce::String(meta::paramDefs()[size_t(f)].id)) fader = f;
  me->openCurve(fader);
  save("_curve");
  me->openTuning();
  save("_tuning");
  return 0;
}
