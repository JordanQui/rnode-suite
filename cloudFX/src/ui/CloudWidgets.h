// CloudFX widgets: the recording buffer of the module with the zone the
// current mode reads, radio buttons for the MODE / QUALITY buttons of the
// module, FREEZE / TRIGGER pads with their LEDs, IN / OUT meters.
#pragma once

#include "ui/RnodeUi.h"

namespace rnui
{

// The recording buffer (its whole length, the most recent audio on the
// right): peaks of what is written, the zone the grains / window / delay tap
// read (from the smoothed pots, the module's own formulas), FROZEN state.
// Drag = POSITION, double click = its default.
class BufferView : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit BufferView(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;

private:
  juce::Rectangle<float> plot() const;
  void setFromX(float x);
  UiContext& ui;
  bool dragging = false;
};

// Exclusive buttons bound to a choice parameter (MODE, QUALITY), laid out
// in `columns` columns, each with its LED
class RadioGroup : public juce::Component, public juce::SettableTooltipClient
{
public:
  RadioGroup(UiContext&, int paramId, juce::StringArray labels, int columns);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
  void refresh(); // follows the parameter (automation, presets)
  std::function<juce::String(int)> tooltipFor;

private:
  juce::Rectangle<float> cell(int i) const;
  int indexAt(juce::Point<float>) const;
  UiContext& ui;
  int paramId, columns;
  juce::StringArray labels;
  int shown = -1, hover = -1;
};

// Square pad with a LED: FREEZE (latching, bound to the parameter) or
// TRIGGER (momentary: the gate is held while pressed)
class Pad : public juce::Component, public juce::SettableTooltipClient
{
public:
  Pad(UiContext&, const juce::String& label, juce::Colour led);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick(bool lit); // editor timer: LED state, flash
  void flash() { glow = 1.f; }
  std::function<void()> onPress, onRelease;

private:
  juce::String label;
  juce::Colour led;
  bool on = false, down = false;
  float glow = 0.f;
};

// IN / OUT peak meters, with the clip LED of the 16-bit input
class LevelMeters : public juce::Component
{
public:
  explicit LevelMeters(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;
  void tick();

private:
  UiContext& ui;
  float in = 0.f, out = 0.f;
  int lastClips = 0;
  float clipGlow = 0.f;
};

} // namespace rnui
