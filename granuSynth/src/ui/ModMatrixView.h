// Modulation matrix as a grid: one row per source (LFOs, aux envelope, mod
// wheel, velocity, key, MPE bend X / pressure Z / timbre Y, random), one
// column per destination. Drag a cell up / down to set its amount (Shift:
// fine), double-click (or Alt-click) to clear it, right-click for values.
// Row labels show the live value of the source, cells glow while they act.
#pragma once

#include "ui/GranuUi.h"

namespace gui
{

class ModMatrixView : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit ModMatrixView(UiContext& u);
  void paint(juce::Graphics&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void refresh(); // editor timer

private:
  juce::Rectangle<float> cell(int s, int d) const;
  bool hit(juce::Point<int> p, int& s, int& d) const;
  void setAmount(int s, int d, float v, bool gesture);
  void showCell(int s, int d);
  float amount(int s, int d) const { return ui.get(granu::modParam(s, d)); }

  UiContext& ui;
  int hotS = -1, hotD = -1, dragS = -1, dragD = -1;
  float dragStart = 0.f;
  std::array<float, granu::kNumSources> shownSrc{};
  std::array<float, granu::kNumSources * granu::kNumDests> shownAmt{};
  bool shownActive = false;
  static constexpr int kLabelW = 82, kHeadH = 16;
};

} // namespace gui
