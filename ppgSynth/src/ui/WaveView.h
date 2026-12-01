// Wavetable screen: the 64 waves of the selected table stacked in
// perspective (the Waveterm way), the waves played by oscillators A (pink)
// and B (cyan) highlighted live, and a close-up of the 128 steps of the wave
// played by A (8 bit staircase) with B over it.
// Click / drag on the stack: sets WAVE A (Shift / Alt: WAVE B).
#pragma once

#include "ui/PpgUi.h"

namespace gui
{

class WaveView : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit WaveView(UiContext& u);
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void refresh(); // editor timer

private:
  juce::Rectangle<float> stackArea() const;
  juce::Rectangle<float> zoomArea() const;
  juce::Path wavePath(int wave, juce::Rectangle<float> r, bool steps) const;
  juce::Point<float> waveOrigin(int wave, juce::Rectangle<float> area, float& w, float& h) const;
  void renderStack();
  int waveAt(juce::Point<float> p) const;

  UiContext& ui;
  juce::Image stack;
  int shownBank = -1;
  float shownA = -2.f, shownB = -2.f;
  int dragParam = -1;
};

} // namespace gui
