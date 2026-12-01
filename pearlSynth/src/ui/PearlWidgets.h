// PearlSynth specific widgets: OSC MODE rotary with its routing diagram,
// 2/3-position switches, trigger pad, live VCF (pole spreading) and envelope
// displays, distortion curve, output meter.
#pragma once

#include "ui/RnodeUi.h"

class PearlProcessor;

namespace rnui
{

// Toggle switch with 2 or 3 labelled positions (SWEEP UP/OFF/DOWN, LFO
// SQUARE/OFF/TRI, S&H OFF/ON), bound to a choice parameter.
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

// OSC MODE: letters A..F wired to a rotary knob, like the SY-1 panel.
class ModeSelector : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit ModeSelector(UiContext&);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
  juce::Rectangle<float> letterBox(int i) const;
  juce::Point<float> knobCentre() const;
  float knobRadius() const;
  void select(int m);
  UiContext& ui;
  int value = 0, dragStart = 0;
  float wheelAcc = 0.f;
  std::unique_ptr<juce::ParameterAttachment> att;
};

// What the selected mode wires: VCO 1 / VCO 2 / NOISE -> VCF -> VCA
class ModeDiagram : public juce::Component
{
public:
  explicit ModeDiagram(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

// TRIGGER button with its LED (lights on every hit, keys included)
class TriggerPad : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit TriggerPad(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick(); // editor timer
  std::function<void()> onHit;

private:
  UiContext& ui;
  int seen = -1;
  float glow = 0.f;
  bool down = false;
};

// Live response of the pole-spreading VCF: both poles, their spread, the
// (modded) resonance. Moves with EG2 / sweep / LFO while playing.
class VcfGraph : public juce::Component
{
public:
  explicit VcfGraph(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

// EG2 (dynamic, pink) and EG1 (sweep, cyan) shapes from their settings, with
// the live levels.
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

// TUNING: system / root, Scala .scl / .kbm loading, MTS-ESP status
class TuningBox : public juce::Component
{
public:
  TuningBox(PearlProcessor&, UiContext&);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh();

private:
  void load(bool kbm);
  PearlProcessor& proc;
  UiContext& ui;
  Choice system, root;
  juce::TextButton loadScl{"LOAD .SCL"}, loadKbm{"KBM"};
  std::unique_ptr<juce::FileChooser> chooser;
  juce::String shown;
};

} // namespace rnui
