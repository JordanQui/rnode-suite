// KickSynth widgets: ENGINE menu (the kick engines of the MDM1, grouped),
// engine slot columns (fader + the velocity / mod wheel depths of the MDM1),
// display of the last hit (output envelope + sweep of the engine), the EQ of
// the MDM1 strip, wheel / pressure meters; from PearlSynth: trigger pad,
// Evolver distortion curve, output meter, tuning box.
#pragma once

#include "dsp/Strip.h"
#include "ui/RnodeUi.h"

class KickProcessor;

namespace rnui
{

// ENGINE: dropdown with group headings, < > to step through the engines.
// Choosing an engine resets its faders (KickProcessor::selectEngine).
class EngineMenu : public juce::Component, public juce::SettableTooltipClient
{
public:
  EngineMenu(KickProcessor&, UiContext&);
  void resized() override;
  void refresh(); // follows the parameter (automation, presets)

private:
  void choose(int engine);
  KickProcessor& proc;
  UiContext& ui;
  juce::ComboBox box;
  juce::TextButton prev{"<"}, next{">"};
  int shown = -1;
};

// Small bipolar depth dial (VEL / MW of the MDM1 faders)
class DepthKnob : public juce::Component, public juce::SettableTooltipClient
{
public:
  DepthKnob(UiContext&, int paramId, const juce::String& label, juce::Colour colour);
  void resized() override;
  void paint(juce::Graphics&) override;
  void setTarget(const juce::String& t) { target = t; }
  void refresh();

private:
  void showValue();
  UiContext& ui;
  int paramId;
  juce::String label, target, lastText;
  juce::Colour colour;
  DragSlider slider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// One fader of the selected engine, with its velocity and wheel depths
class SlotColumn : public juce::Component, public juce::SettableTooltipClient
{
public:
  SlotColumn(UiContext&, int slot);
  void resized() override;
  void paint(juce::Graphics&) override;
  void setEngine(int engine); // label, tooltip, double-click default
  void refresh();

private:
  void showValue();
  UiContext& ui;
  int slot;
  juce::String label, lastText;
  DragSlider slider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
  DepthKnob vel, wheel;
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

// The last hit: output envelope (pink) and the instantaneous frequency of
// the engine (cyan, the sweep), recorded by the engine at every hit
class HitGraph : public juce::Component
{
public:
  explicit HitGraph(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

// EQ of the strip: response of the 4 bands, a node per band (drag = freq /
// gain inside the band range, wheel = Q, double click = 0 dB)
class EqGraph : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit EqGraph(UiContext& u);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;

private:
  juce::Rectangle<float> plot() const;
  float xOf(float hz) const;
  float yOf(float db) const;
  int nodeAt(juce::Point<float>) const;
  void showBand(int b);
  UiContext& ui;
  int drag = -1, hover = -1;
};

// Wheel / pressure / voices: what the MDM1 track gets from the keyboard
class PlayMeters : public juce::Component
{
public:
  explicit PlayMeters(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;
  void tick();

private:
  UiContext& ui;
  float wheel = -1.f, touch = -1.f;
  int voices = -1;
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
  TuningBox(KickProcessor&, UiContext&);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh();

private:
  void load(bool kbm);
  KickProcessor& proc;
  UiContext& ui;
  Choice system, root;
  juce::TextButton loadScl{"LOAD .SCL"}, loadKbm{"KBM"};
  std::unique_ptr<juce::FileChooser> chooser;
  juce::String shown;
};

} // namespace rnui
