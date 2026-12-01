// Renders the plug-in editor to PNG without a host, after playing a test
// signal through it (meters, needle and transfer dot have moved).
//   mfx_snapshot <out.png> [program]
#include <cmath>

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "masterfx.png";
  const int program = argc > 2 ? juce::String(argv[2]).getIntValue() : 1;

  MasterProcessor proc;
  proc.loadProgram(program);
  proc.setPlayConfigDetails(2, 2, 48000.0, 512);
  proc.prepareToPlay(48000.0, 512);

  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* me = dynamic_cast<MasterEditor*>(ed.get());
  ed->setSize(MasterEditor::kW, MasterEditor::kH);

  // ~1.5 s of a loud kick + bass loop, the editor polled like its timer does
  juce::AudioBuffer<float> buffer(2, 512);
  juce::MidiBuffer midi;
  double t = 0.0;
  for (int b = 0; b < 140; ++b)
  {
    for (int i = 0; i < 512; ++i, t += 1.0 / 48000.0)
    {
      const double tb = std::fmod(t, 0.5);
      const float v = float(0.8 * std::exp(-tb * 10.0) * std::sin(2.0 * juce::MathConstants<double>::pi * 55.0 * tb)
                            + 0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t));
      buffer.setSample(0, i, v);
      buffer.setSample(1, i, 0.9f * v);
    }
    proc.processBlock(buffer, midi);
    if (b % 3 == 0) me->refreshNow();
  }
  me->refreshNow();
  auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
  juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile(out));
  f.deleteFile();
  juce::FileOutputStream os(f);
  juce::PNGImageFormat().writeImageToStream(img, os);
  return 0;
}
