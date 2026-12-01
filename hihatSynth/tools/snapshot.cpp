// Renders the plug-in editor to a PNG without a host. A few hits are played
// first so the live displays (filter, envelope, scope, hit LEDs) show something.
//   hht_snapshot <out.png> [program]
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "editor.png";
  HihatProcessor proc;
  proc.prepareToPlay(48000.0, 256);
  if (argc > 2) proc.loadPreset(juce::String(argv[2]).getIntValue());
  juce::AudioBuffer<float> buf(2, 256);
  for (int b = 0; b < 14; ++b)
  {
    juce::MidiBuffer midi;
    if (b == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
    if (b == 3) midi.addEvent(juce::MidiMessage::noteOn(1, 62, 0.7f), 0);
    if (b == 6) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    proc.processBlock(buf, midi);
  }
  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* he = dynamic_cast<HihatEditor*>(ed.get());
  ed->setSize(HihatEditor::kW, HihatEditor::kH);
  he->refreshNow();
  auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
  juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
  f.deleteFile();
  juce::FileOutputStream os(f);
  juce::PNGImageFormat().writeImageToStream(img, os);
  return 0;
}
