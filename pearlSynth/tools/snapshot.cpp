// Renders the plug-in editor to a PNG without a host. A few notes are played
// first so the live displays (VCF poles, envelopes, scope) show something.
//   prl_snapshot <out.png> [program]
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "editor.png";
  PearlProcessor proc;
  proc.setCurrentProgram(argc > 2 ? juce::String(argv[2]).getIntValue() : 1);
  proc.prepareToPlay(48000.0, 256);
  // play a hit and stop shortly after it, while the envelopes are still up
  juce::AudioBuffer<float> buf(2, 256);
  for (int b = 0; b < 12; ++b)
  {
    juce::MidiBuffer midi;
    if (b == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 57, 0.9f), 0);
    proc.processBlock(buf, midi);
  }
  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* pe = dynamic_cast<PearlEditor*>(ed.get());
  ed->setSize(PearlEditor::kW, PearlEditor::kH);
  pe->refreshNow();
  auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
  juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
  f.deleteFile();
  juce::FileOutputStream os(f);
  juce::PNGImageFormat().writeImageToStream(img, os);
  return 0;
}
