// Renders the plug-in editor to a PNG without a host. A few pads are hit
// first so the live displays (tubes, scope) show something.
//   d1k_snapshot <out.png> [program]
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "editor.png";
  D1kProcessor proc;
  proc.setCurrentProgram(argc > 2 ? juce::String(argv[2]).getIntValue() : 0);
  proc.prepareToPlay(48000.0, 256);
  juce::AudioBuffer<float> buf(2, 256);
  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* pe = dynamic_cast<D1kEditor*>(ed.get());
  ed->setSize(D1kEditor::kW, D1kEditor::kH);
  for (int b = 0; b < 14; ++b)
  {
    juce::MidiBuffer midi;
    if (b == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 0);
    if (b == 4) midi.addEvent(juce::MidiMessage::noteOn(1, 38, 0.9f), 0);
    if (b == 8) midi.addEvent(juce::MidiMessage::noteOn(1, 42, 0.9f), 0);
    proc.processBlock(buf, midi);
    pe->refreshNow();
  }
  pe->refreshNow();
  auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
  juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
  f.deleteFile();
  juce::FileOutputStream os(f);
  juce::PNGImageFormat().writeImageToStream(img, os);
  return 0;
}
