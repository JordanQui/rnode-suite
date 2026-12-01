// Krypt value display: one dynamic parameter for the 16 pads as 16 bars.
// The buttons on the left pick the parameter (SAMPLE side: START PITCH SPEED
// GRAIN, EFFECT side: PAN CUTOFF SIZE SEND); drawing modes as in Krypt:
//   DRW  draw every pad's value with the mouse
//   RND  the bars under the mouse get random values
//   VAR  drag up / down shifts all 16 values, their offsets kept
// RANGE / PHASE: how far, and in which way, velocity moves the parameter
// (the live value of a playing pad is the cyan tick). VAL / MOD randomise the
// values / the ranges and phases of the side (Krypt Val / Mod).
#pragma once

#include <array>

#include "ui/KryptUi.h"

namespace gui
{

class ValuePanel : public juce::Component
{
public:
  ValuePanel(UiContext& u, int group);
  void resized() override;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void refresh(); // editor timer
  void select(int index);

private:
  int dynParam() const { return group * 4 + sel; }
  int padAtX(float x) const;
  float valueAtY(float y) const;
  void drawAt(juce::Point<float> p);
  UiContext& ui;
  int group, sel = 0, mode = 0;
  juce::TextButton selBtn[4], modeBtn[3], valBtn{"VAL"}, modBtn{"MOD"};
  std::unique_ptr<Knob> rng, phs;
  juce::Rectangle<int> bars, numbers;
  int lastPad = -1;
  float lastValue = 0.f, dragY0 = 0.f;
  std::array<float, krypt::kNumPads> dragStart{};
  std::array<float, krypt::kNumPads> shown{}, shownLive{};
  int shownSel = -1;
};

} // namespace gui
