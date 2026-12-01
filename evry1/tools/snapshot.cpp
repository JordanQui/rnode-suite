// Renders the plug-in editor to a PNG without a host. A chord is played
// first so the live displays (meters, voices) show something.
//   evry_snapshot <out.png> [program]
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "editor.png";
  EvryProcessor proc;
  proc.setCurrentProgram(argc > 2 ? juce::String(argv[2]).getIntValue() : 1);
  proc.prepareToPlay(48000.0, 256);
  // an MPE chord held with some expression
  juce::AudioBuffer<float> buf(2, 256);
  for (int b = 0; b < 70; ++b)
  {
    juce::MidiBuffer midi;
    if (b == 0)
      for (int k = 0; k < 3; ++k)
      {
        midi.addEvent(juce::MidiMessage::controllerEvent(2 + k, 74, 50), 0);
        midi.addEvent(juce::MidiMessage::noteOn(2 + k, 48 + 4 * k, 0.8f), 0);
      }
    if (b == 30) midi.addEvent(juce::MidiMessage::channelPressureChange(2, 100), 0);
    if (b == 40) midi.addEvent(juce::MidiMessage::pitchWheel(3, 8192 + 600), 0);
    proc.processBlock(buf, midi);
  }
  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* ke = dynamic_cast<EvryEditor*>(ed.get());
  ed->setSize(EvryEditor::kW, EvryEditor::kH);
  ke->refreshNow();
  auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
  juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
  f.deleteFile();
  juce::FileOutputStream os(f);
  juce::PNGImageFormat().writeImageToStream(img, os);
  return 0;
}
