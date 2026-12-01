// Renders the editor to PNG without a host: granular view (grains playing),
// spectral view, tuning popup.
//   granu_snapshot <out.png> [sample file]
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "granusynth.png";
  GranuProcessor proc;
  for (int i = 0; i < 400 && proc.library.isScanning(); ++i) juce::Thread::sleep(50);
  juce::File sample = argc > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]) : juce::File();
  if (!sample.existsAsFile())
    for (int i = 0; i < proc.library.size(); ++i)
    {
      SampleLibrary::Entry e;
      if (proc.library.entry(i, e) && e.ok && e.seconds > 8.0)
      {
        sample = e.file;
        break;
      }
    }
  proc.loadSampleNow(sample);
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
      midi.addEvent(juce::MidiMessage::controllerEvent(3, 74, juce::jlimit(0, 127, i)), 0);
      buffer.clear();
      proc.processBlock(buffer, midi);
    }
  };

  std::unique_ptr<juce::AudioProcessorEditor> ed;
  auto save = [&](const juce::String& suffix) {
    auto* ge = dynamic_cast<GranuEditor*>(ed.get());
    ge->refreshNow();
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    juce::File f(out.replace(".png", suffix + ".png"));
    f.deleteFile();
    juce::FileOutputStream os(f);
    juce::PNGImageFormat().writeImageToStream(img, os);
    std::printf("%s\n", f.getFullPathName().toRawUTF8());
  };

  proc.loadProgram(1); // Cloud Pad
  play(200);
  ed.reset(proc.createEditor());
  ed->setSize(GranuEditor::kW, GranuEditor::kH);
  save("_granular");

  proc.loadProgram(5); // Glass Freeze (spectral)
  play(150);
  save("_spectral");

  proc.loadProgram(11); // Tempo Scan (grains, scan and LFOs synced to the tempo)
  play(120);
  save("_sync");

  dynamic_cast<GranuEditor*>(ed.get())->openTuning();
  save("_tuning");
  return 0;
}
