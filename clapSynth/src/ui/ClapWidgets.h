// ClapSynth widgets: the engine menu (MDM1 catalogue, grouped), the slot
// cells (knob + velocity / wheel depth bars, like the MDM1 sliders), live
// contour of the hands and the VCA, EQ curve, distortion curve, output meter,
// voice LEDs, trigger pad, tuning box.
#pragma once

#include <array>
#include <memory>

#include <juce_dsp/juce_dsp.h>

#include "dsp/ClapModels.h"
#include "ui/RnodeUi.h"

class ClapProcessor;

namespace rnui
{

const juce::Colour velCol{0xffff7a5c}; // velocity depth (MDM1: red)
const juce::Colour wheelCol{0xff2de2ff}; // wheel depth (cyan, as the live values)

// The engine menu: groups of the MDM1 catalogue, < > to step. Picking an
// engine loads its defaults (like the MDM1 track menu).
class EngineSelector : public juce::Component, public juce::SettableTooltipClient
{
public:
  EngineSelector(ClapProcessor&, UiContext&);
  void resized() override;
  void paint(juce::Graphics&) override;

private:
  void pick(int index);
  ClapProcessor& proc;
  UiContext& ui;
  juce::ComboBox box;
  juce::TextButton prev{"<"}, next{">"};
  std::unique_ptr<juce::ParameterAttachment> att;
  int value = 0;
};

// Bipolar depth bar (-100 % .. +100 %), drag horizontally, double click = 0
class DepthBar : public juce::Component, public juce::SettableTooltipClient
{
public:
  DepthBar(UiContext&, int paramId, const juce::String& tag, juce::Colour colour);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void mouseEnter(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override { repaint(); }
  std::function<void()> onShow;

private:
  juce::Rectangle<float> bar() const;
  void setFromX(float x);
  UiContext& ui;
  int paramId;
  juce::String tag;
  juce::Colour colour;
  float value = 0.f, dragStartValue = 0.f;
  std::unique_ptr<juce::ParameterAttachment> att;
};

// One slot: knob (its meaning comes from the engine), value, VEL and MW depth
class SlotCell : public juce::Component, public juce::SettableTooltipClient
{
public:
  SlotCell(UiContext&, int slot);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh(); // engine changed / value text changed (editor timer)

private:
  void showValue();
  const clp::SlotSpec* spec() const;
  UiContext& ui;
  int slot, paramId;
  int shownEngine = -1;
  juce::String lastText;
  DragSlider knob;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
  DepthBar vel, wheel;
};

// The 4-band EQ of the MDM1 strip: the curve, its points to drag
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

// The contour of a hit for the current settings: the hands then the tail (the
// envelopes inside the engine), through the VCA of a 100 ms note (the note-off
// marked), the live level of the last hit. Time runs as a square root: the
// hands are milliseconds apart, the tail is much longer.
class EnvGraph : public juce::Component
{
public:
  explicit EnvGraph(UiContext&);
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
  std::array<std::unique_ptr<clp::ModelBase>, clp::kNumEngines> models;
};

// Live spectrum of the output (FFT 2048, peak hold): where the clap sits
class SpectrumView : public juce::Component
{
public:
  explicit SpectrumView(UiContext&);
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
  juce::dsp::FFT fft{11};
  std::vector<float> work, smooth;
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

// 16 voices: which hits are ringing (tails piling up, chokes)
class VoiceLeds : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit VoiceLeds(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;
  void tick();

private:
  UiContext& ui;
  unsigned shown = 0;
};

// Toggle switch with labelled positions, bound to a choice parameter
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

// The harmonic of one sine of the hands: 16 cells, click or drag to choose.
// With CLIMB, the harmonics the next hands go to are lit dimly.
class HarmonicPicker : public juce::Component, public juce::SettableTooltipClient
{
public:
  HarmonicPicker(UiContext&, int harmParam, int levelParam, const juce::String& title);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick(); // repaint when something it shows has moved (editor timer)

private:
  juce::Rectangle<float> cells() const;
  unsigned climbMask() const; // harmonics of the hands after the first
  void pick(float x);
  UiContext& ui;
  int harmParam, levelParam;
  juce::String title;
  int value = 1;
  unsigned shownMask = 0;
  float shownPitch = 0.f;
  bool shownOn = false, dragging = false;
  std::unique_ptr<juce::ParameterAttachment> att;
};

// The Evolver distortion stage: transfer curve, live input, gate LED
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
  TuningBox(ClapProcessor&, UiContext&);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh();

private:
  void load(bool kbm);
  ClapProcessor& proc;
  UiContext& ui;
  Choice system, root;
  juce::TextButton loadScl{"LOAD .SCL"}, loadKbm{"KBM"};
  std::unique_ptr<juce::FileChooser> chooser;
  juce::String shown;
};

} // namespace rnui
