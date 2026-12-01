// TUNING (same as evoPlugin): system / root dropdowns, Scala (.scl/.kbm)
// loading, scale info and the deviation of each key from equal temperament.
// Shown in a popup opened from the TUNING section of the header.
#pragma once

#include "ui/MetaUi.h"

namespace metaui
{

class TuningPanel : public juce::Component
{
public:
  explicit TuningPanel(UiContext& u);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh(); // editor timer

private:
  void load(bool kbm);

  UiContext& ui;
  Choice system, root;
  juce::TextButton loadScl{"LOAD .SCL"}, loadKbm{"LOAD .KBM"}, clearKbm{"CLEAR KBM"};
  std::unique_ptr<juce::FileChooser> chooser;
  juce::Rectangle<int> infoArea, barsArea;
  int shownVersion = -1;
  int shownSystem = -1, shownRoot = -1;
  bool shownMts = false;
};

// Popup holding the tuning panel
class TuningPopup : public juce::Component
{
public:
  explicit TuningPopup(UiContext& u);
  void open();
  void close() { setVisible(false); }
  void update() { if (isVisible()) panel.refresh(); }
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  bool keyPressed(const juce::KeyPress&) override;

private:
  juce::Rectangle<int> frame() const { return getLocalBounds().withSizeKeepingCentre(760, 270); }
  TuningPanel panel;
  juce::TextButton closeBtn{"CLOSE"};
};

} // namespace metaui
