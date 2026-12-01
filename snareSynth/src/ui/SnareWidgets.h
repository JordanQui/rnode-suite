// SnareSynth specific widgets: HEAD MODEL rotary with its drum diagram,
// 2/3-position switches, velocity trigger pad, live partials of the heads,
// envelopes, distortion curve, output meter, MDM1 performance bars.
#pragma once

#include "ui/RnodeUi.h"

class SnareProcessor;

namespace rnui
{

// Toggle switch with 2 or 3 labelled positions, bound to a choice parameter.
class SegmentSwitch : public juce::Component, public juce::SettableTooltipClient
{
public:
  SegmentSwitch(UiContext&, int paramId, juce::StringArray labels, const juce::String& title = {});
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;

private:
  juce::Rectangle<float> track() const;
  UiContext& ui;
  int paramId;
  juce::StringArray labels;
  juce::String title;
  int value = 0;
  std::unique_ptr<juce::ParameterAttachment> att;
};

// HEAD MODEL: names wired to a rotary knob, like a drum machine selector.
class ModelSelector : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit ModelSelector(UiContext&);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
  juce::Rectangle<float> nameBox(int i) const;
  juce::Point<float> knobCentre() const;
  float knobRadius() const;
  void select(int m);
  UiContext& ui;
  int value = 0, dragStart = 0;
  float wheelAcc = 0.f;
  std::unique_ptr<juce::ParameterAttachment> att;
};

// The drum: stick > batter head (model) > resonant head > snares (model),
// with what COLOR / TENSION / WIRE TONE / WIRE TENSION do for these models
class DrumDiagram : public juce::Component
{
public:
  explicit DrumDiagram(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

// TRIGGER pad with its LED (lights on every hit, keys included). Clicking
// higher on the pad hits harder.
class TriggerPad : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit TriggerPad(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick(); // editor timer
  std::function<void(float)> onHit;

private:
  UiContext& ui;
  int seen = -1;
  float glow = 0.f, lastVel = 1.f;
  bool down = false;
};

// Live partials: batter head modes (pink), resonant head (cyan), the crack
// and snares bands, on a log frequency axis.
class PartialsGraph : public juce::Component
{
public:
  explicit PartialsGraph(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
  float hold[snr::LiveState::kMaxPartials]{};
};

// Body decay (pink), snares decay (cyan), head relaxation (bend), aftertouch
// hit time, with the live levels.
class EnvGraph : public juce::Component
{
public:
  explicit EnvGraph(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

// The Evolver distortion stage: transfer curve at the current drive, live
// input level on it, noise gate LED.
class DistGraph : public juce::Component
{
public:
  explicit DistGraph(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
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

// MDM1 performance: mod wheel, aftertouch, VCA and the position of the last
// hit in the stereo field
class PerfBars : public juce::Component
{
public:
  explicit PerfBars(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

} // namespace rnui
