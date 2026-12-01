// D-1K specific widgets: the pads, a live vacuum tube per voice (its glow
// follows the signal, readouts of the ringing frequency and the plate
// current), the preamp tube with the B+ rail, the distortion curve, a meter.
#pragma once

#include "ui/RnodeUi.h"

class D1kProcessor;

namespace rnui
{

// Pad of a voice: click to hit (higher on the pad = harder), lights on every
// hit (MIDI included). Shows the assigned note; LEARN arms MIDI learn.
class Pad : public juce::Component, public juce::SettableTooltipClient
{
public:
  Pad(D1kProcessor&, UiContext&, int voice);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick();

private:
  juce::Rectangle<float> learnBox() const;
  D1kProcessor& proc;
  UiContext& ui;
  int voice;
  int seen = -1;
  float glow = 0.f;
  bool down = false;
  juce::String shownNote;
};

// A vacuum tube drawn on the panel. Filament always warm; the plate glows
// with the voice's output level. Readouts under it.
class TubeView : public juce::Component
{
public:
  TubeView(UiContext& u, int voice, juce::String type) : ui(u), voice(voice), type(std::move(type))
  {
    setInterceptsMouseClicks(false, false);
  }
  void paint(juce::Graphics&) override;
  void tick();

private:
  UiContext& ui;
  int voice; // -1 = the mix preamp
  juce::String type;
  float glow = 0.f, flicker = 0.f;
  juce::Random rng;
};

// Distortion curve (Evolver stage) with the live input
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

// Two-position switch bound to a choice parameter (MAINS 50 / 60 Hz,
// oversampling)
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

} // namespace rnui
