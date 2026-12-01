// Renders the plug-in editor to a PNG without a host. A hit is played first
// so the live displays (last hit, scope, meters) show something.
//   kck_snapshot <out.png> [program]
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "editor.png";
  KickProcessor proc;
  proc.setCurrentProgram(argc > 2 ? juce::String(argv[2]).getIntValue() : 7);
  proc.prepareToPlay(48000.0, 256);
  // play a hit and stop while it is still ringing
  juce::AudioBuffer<float> buf(2, 256);
  for (int b = 0; b < 70; ++b)
  {
    juce::MidiBuffer midi;
    if (b == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.95f), 0);
    if (b == 20) midi.addEvent(juce::MidiMessage::noteOff(1, 36), 0);
    proc.processBlock(buf, midi);
  }
  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* ke = dynamic_cast<KickEditor*>(ed.get());
  ed->setSize(KickEditor::kW, KickEditor::kH);
  ke->refreshNow();
  auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
  juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
  f.deleteFile();
  juce::FileOutputStream os(f);
  juce::PNGImageFormat().writeImageToStream(img, os);
  return 0;
}
