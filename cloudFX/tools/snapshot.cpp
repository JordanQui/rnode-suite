// Renders the plug-in editor to a PNG without a host. Two seconds of a test
// phrase are played first so the buffer view, meters and scope show something.
//   cld_snapshot <out.png> [program]
#include <cmath>

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "editor.png";
  CloudProcessor proc;
  proc.setPlayConfigDetails(2, 2, 48000.0, 256);
  proc.prepareToPlay(48000.0, 256);
  proc.setCurrentProgram(argc > 2 ? juce::String(argv[2]).getIntValue() : 1);
  juce::AudioBuffer<float> buf(2, 256);
  double t = 0.0;
  for (int b = 0; b < 48000 * 3 / 256; ++b)
  {
    for (int i = 0; i < 256; ++i)
    {
      const double tn = std::fmod(t, 0.375);
      const double f = 220.0 * std::pow(2.0, double(int(t / 0.375) % 5) / 4.0);
      const float s = float(0.4 * std::exp(-tn * 6.0) * std::sin(2.0 * M_PI * f * t));
      buf.setSample(0, i, s);
      buf.setSample(1, i, s);
      t += 1.0 / 48000.0;
    }
    juce::MidiBuffer midi;
    proc.processBlock(buf, midi);
  }
  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* ce = dynamic_cast<CloudEditor*>(ed.get());
  ed->setSize(CloudEditor::kW, CloudEditor::kH);
  ce->refreshNow();
  auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
  juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
  f.deleteFile();
  juce::FileOutputStream os(f);
  juce::PNGImageFormat().writeImageToStream(img, os);
  return 0;
}
