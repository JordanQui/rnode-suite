// Renders the plug-in editor to PNG files (one per page) without a host.
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String out = argc > 1 ? argv[1] : "editor.png";
  EvoProcessor proc;
  proc.setCurrentProgram(argc > 2 ? juce::String(argv[2]).getIntValue() : 1);
  // a few routings to show the modulation points
  auto set = [&](const char* id, float v) {
    if (auto* p = proc.apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(v));
  };
  set("l1Dest", evo::dFilter); set("l1Amt", 25);
  set("m1Src", evo::sModWheel); set("m1Amt", 60); set("m1Dest", evo::dO3Lvl);
  set("m2Src", evo::sEnv3); set("m2Amt", -40); set("m2Dest", evo::dFM43);
  set("velDest", evo::dVca); set("velAmt", 30);
  set("tuning", evo::kTunJust7); set("tuningRoot", 2);
  set("o4Model", 13); set("o4Level", 60); set("o1Wave", 1); set("chorusMode", 1); set("haasTime", 120);
  set("l2Shape", 5); set("l2Morph", 20); set("l2Sym", 25); set("l2Amt", 40);
  set("l3Shape", 5); set("l3Morph", 85); set("l3Sym", 30); set("l3Dest", evo::dL2Morph); set("l3Amt", 50);
  proc.rebuildTuning();
  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* evoEd = dynamic_cast<EvoEditor*>(ed.get());
  ed->setSize(EvoEditor::kW, EvoEditor::kH);
  for (int page = 0; page < 2; ++page)
  {
    evoEd->refreshNow(page);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    juce::File f(out.replace(".png", "_" + juce::String(page) + ".png"));
    f.deleteFile();
    juce::FileOutputStream os(f);
    juce::PNGImageFormat().writeImageToStream(img, os);
  }
  return 0;
}
