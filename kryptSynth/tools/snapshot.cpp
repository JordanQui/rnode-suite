// Renders the editor to PNG without a host: a factory kit played by MIDI notes
// (pads flashing, grains, playheads) with a START .. END selection zoomed in,
// and the slice view.
//   krypt_snapshot <out.png>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "kryptsynth.png";
  KryptProcessor proc;
  // the new instance fills its pads from the database (message loop)
  for (int i = 0; i < 400; ++i)
  {
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    if (!proc.library.isScanning() && !proc.anyLoading() && proc.padSample(15) != nullptr) break;
  }
  proc.setPlayConfigDetails(0, 2, 48000.0, 512);
  proc.prepareToPlay(48000.0, 512);

  auto play = [&](int blocks) {
    juce::AudioBuffer<float> buffer(2, 512);
    for (int i = 0; i < blocks; ++i)
    {
      juce::MidiBuffer midi;
      if (i % 12 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, proc.padNote((i / 12) % 4), 0.9f), 0);
      if (i % 24 == 6) midi.addEvent(juce::MidiMessage::noteOn(1, proc.padNote(2), 0.6f), 0);
      buffer.clear();
      proc.processBlock(buffer, midi);
    }
  };

  std::unique_ptr<juce::AudioProcessorEditor> ed;
  auto save = [&](const juce::String& suffix) {
    auto* ke = dynamic_cast<KryptEditor*>(ed.get());
    ke->refreshNow();
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    juce::File f(out.replace(".png", suffix + ".png"));
    f.deleteFile();
    juce::FileOutputStream os(f);
    juce::PNGImageFormat().writeImageToStream(img, os);
    std::printf("%s\n", f.getFullPathName().toRawUTF8());
  };

  proc.loadProgram(1); // Krypt Velocity: velocity ranges, LFOs
  proc.set(krypt::padParam(2, krypt::pf_start), 21.f);
  proc.set(krypt::padParam(2, krypt::pf_end), 48.f);
  juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
  play(150);
  ed.reset(proc.createEditor());
  ed->setSize(KryptEditor::kW, KryptEditor::kH);
  auto* ke = dynamic_cast<KryptEditor*>(ed.get());
  ke->selectPad(2);
  play(7);
  save("_pads");

  proc.loadProgram(2); // Slice Mangler
  juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
  ke->selectPad(0);
  play(97);
  save("_slice");
  return 0;
}
