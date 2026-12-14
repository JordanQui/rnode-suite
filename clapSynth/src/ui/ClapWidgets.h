// ClapSynth widgets: the strikes against time, the sines against frequency
// (both with the reference as a ghost), the hands picker, trigger pad, meter.
#pragma once

#include <memory>

#include "dsp/Additive.h"
#include "ui/RnodeUi.h"

namespace rnui
{

clp::Settings settingsOf(const UiContext&);

// The hands and the tail as they will be played, over those of the reference
class StrikesView : public juce::Component
{
public:
  explicit StrikesView(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

// The sines of the last strike, over those of the reference
class SinesView : public juce::Component
{
public:
  explicit SinesView(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

// 1..8 hands: click or drag
class HandsPicker : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit HandsPicker(UiContext&);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;

private:
  juce::Rectangle<float> cells() const { return getLocalBounds().toFloat().withTrimmedTop(16.f); }
  void pick(float x);
  UiContext& ui;
  int value = 4;
  std::unique_ptr<juce::ParameterAttachment> att;
};

// TRIGGER button with its LED (lights on every hit, keys included)
class TriggerPad : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit TriggerPad(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick();
  std::function<void()> onHit;

private:
  UiContext& ui;
  int seen = -1;
  float glow = 0.f;
  bool down = false;
};

class Meter : public juce::Component
{
public:
  explicit Meter(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;
  void tick();

private:
  UiContext& ui;
  float level = 0.f;
};

} // namespace rnui
