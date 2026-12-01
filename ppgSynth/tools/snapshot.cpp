// Renders the editor to PNG without a host: a pad playing (wave scan
// visible), the arpeggiator, the tuning popup.
//   ppg_snapshot <out.png>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "ppgsynth.png";
  PpgProcessor proc;
  proc.setPlayConfigDetails(0, 2, 48000.0, 512);
  proc.prepareToPlay(48000.0, 512);

  auto play = [&](int blocks) {
    juce::AudioBuffer<float> buffer(2, 512);
    for (int i = 0; i < blocks; ++i)
    {
      juce::MidiBuffer midi;
      if (i == 0)
      {
        midi.addEvent(juce::MidiMessage::noteOn(2, 48, 0.8f), 0);
        midi.addEvent(juce::MidiMessage::noteOn(3, 55, 0.8f), 0);
        midi.addEvent(juce::MidiMessage::noteOn(4, 63, 0.8f), 0);
      }
      midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, juce::jlimit(0, 127, i)), 0);
      midi.addEvent(juce::MidiMessage::channelPressureChange(2, juce::jlimit(0, 127, i / 2)), 0);
      midi.addEvent(juce::MidiMessage::controllerEvent(4, 74, juce::jlimit(0, 127, i)), 0);
      buffer.clear();
      proc.processBlock(buffer, midi);
    }
  };

  std::unique_ptr<juce::AudioProcessorEditor> ed;
  auto save = [&](const juce::String& suffix) {
    auto* pe = dynamic_cast<PpgEditor*>(ed.get());
    pe->refreshNow();
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    juce::File f(out.replace(".png", suffix + ".png"));
    f.deleteFile();
    juce::FileOutputStream os(f);
    juce::PNGImageFormat().writeImageToStream(img, os);
    std::printf("%s\n", f.getFullPathName().toRawUTF8());
  };

  proc.loadProgram(1); // Wave Sweep Pad
  play(90);
  ed.reset(proc.createEditor());
  ed->setSize(PpgEditor::kW, PpgEditor::kH);
  save("_pad");

  proc.loadProgram(14); // MPE Wavescape
  play(120);
  save("_mpe");

  dynamic_cast<PpgEditor*>(ed.get())->openTuning();
  save("_tuning");
  return 0;
}
