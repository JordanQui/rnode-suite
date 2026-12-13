// Renders the plug-in editor to a PNG without a host. A chord is played
// first so the live displays (tapes, speed, levels, scope) show something.
//   mlt_snapshot <out.png> [program]
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "editor.png";
  MelowProcessor proc;
  proc.setNonRealtime(true); // waits for the tapes
  proc.prepareToPlay(48000.0, 256);
  if (argc > 2) proc.loadPreset(juce::String(argv[2]).getIntValue());
  juce::AudioBuffer<float> buf(2, 256);
  for (int b = 0; b < 700; ++b)
  {
    juce::MidiBuffer midi;
    if (b == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.9f), 0);
    if (b == 90) midi.addEvent(juce::MidiMessage::noteOn(1, 55, 0.9f), 0);
    if (b == 200) midi.addEvent(juce::MidiMessage::noteOn(1, 70, 0.9f), 0);
    if (b == 300) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
    if (b == 670) midi.addEvent(juce::MidiMessage::noteOff(1, 48), 0);
    proc.processBlock(buf, midi);
  }
  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* he = dynamic_cast<MelowEditor*>(ed.get());
  ed->setSize(MelowEditor::kW, MelowEditor::kH);
  he->refreshNow();
  auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
  juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
  f.deleteFile();
  juce::FileOutputStream os(f);
  juce::PNGImageFormat().writeImageToStream(img, os);
  return 0;
}
