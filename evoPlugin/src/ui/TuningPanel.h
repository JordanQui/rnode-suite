// TUNING section: system / root dropdowns, Scala (.scl/.kbm) loading, scale
// info and the deviation of each key from equal temperament.
#pragma once

#include "PluginProcessor.h"
#include "ui/EvoUi.h"

namespace evoui
{

class TuningPanel : public juce::Component
{
public:
  TuningPanel(EvoProcessor& p, UiContext& u);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh(); // editor timer

private:
  void load(bool kbm);

  EvoProcessor& proc;
  UiContext& ui;
  EvoChoice system, root;
  juce::TextButton loadScl{"LOAD .SCL"}, loadKbm{"LOAD .KBM"}, clearKbm{"CLEAR KBM"};
  std::unique_ptr<juce::FileChooser> chooser;
  juce::Rectangle<int> infoArea, barsArea;
  int shownVersion = -1;
  int shownSystem = -1;
  bool shownMts = false;
};

} // namespace evoui
