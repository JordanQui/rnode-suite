// EVRY-1 widgets: SYNTH menu (the MPE pool of the studio, by family), the EQ
// of the mpeStrip, the expression meters; from PearlSynth: Evolver distortion
// curve, output meter, tuning box.
#pragma once

#include "dsp/Strip.h"
#include "ui/RnodeUi.h"

class EvryProcessor;

namespace rnui
{

// SYNTH: dropdown with family headings, < > to step through the synths.
// Choosing a synth sets its ctrl1 / ctrl2 (EvryProcessor::selectSynth).
class EngineMenu : public juce::Component, public juce::SettableTooltipClient
{
public:
  EngineMenu(EvryProcessor&, UiContext&);
  void resized() override;
  void refresh(); // follows the parameter (automation, presets)

private:
  void choose(int engine);
  EvryProcessor& proc;
  UiContext& ui;
  juce::ComboBox box;
  juce::TextButton prev{"<"}, next{">"};
  int shown = -1;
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

// Expression of the last note (pressure, slide, bend, wheel) and voices
class PlayMeters : public juce::Component
{
public:
  explicit PlayMeters(UiContext& u) : ui(u) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;
  void tick();

private:
  UiContext& ui;
  float vals[4]{-1.f, -1.f, -1.f, -1.f};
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
  TuningBox(EvryProcessor&, UiContext&);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh();

private:
  void load(bool kbm);
  EvryProcessor& proc;
  UiContext& ui;
  Choice system, root;
  juce::TextButton loadScl{"LOAD .SCL"}, loadKbm{"KBM"};
  std::unique_ptr<juce::FileChooser> chooser;
  juce::String shown;
};

} // namespace rnui
