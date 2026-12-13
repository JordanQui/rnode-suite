// Melowtronc widgets: the tape frame (three tracks, the head block to drag
// across them), the 35 tapes at work, the speed of the capstan, the response
// and the levels of the amplifiers, controllers with their depth; switches,
// distortion curve, meter and tuning box of the suite.
#pragma once

#include <array>
#include <memory>

#include "ui/RnodeUi.h"

class MelowProcessor;

namespace rnui
{

// The frame: one line per track (tape menu, folder of a user tape, waveform of
// the key played last) and the head block, dragged up and down over the tracks
class FrameView : public juce::Component, public juce::SettableTooltipClient
{
public:
  FrameView(MelowProcessor&, UiContext&);
  void resized() override;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void tick(); // editor timer

private:
  juce::Rectangle<float> lane(int t) const;
  juce::Rectangle<float> head(float position) const;
  void chooseFolder(int t);
  void buildPeaks();
  void moveHead(float y, bool free);

  MelowProcessor& proc;
  UiContext& ui;
  std::array<juce::ComboBox, 3> box;
  std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>, 3> boxAtt;
  std::array<juce::TextButton, 3> folder;
  std::unique_ptr<juce::ParameterAttachment> headAtt;
  std::unique_ptr<juce::FileChooser> chooser;
  std::array<std::vector<float>, 3> peaks;
  int shownVersion = -1, shownKey = -1;
  std::array<int, 3> lastTape{{-1, -1, -1}};
  float position = 0.f, grab = 0.f;
  bool dragging = false;
};

// The 35 tapes, seen from the front: how much of each has gone in the box
class TapesView : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit TapesView(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

// Speed error of the capstan over the last four seconds, in cents
class SpeedGraph : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit SpeedGraph(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
  float scale = 20.f;
};

// Response from the tape to the output jack for the current Tone
class ToneGraph : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit ToneGraph(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

// Volts in the two amplifiers against their clipping points
class VoltsGraph : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit VoltsGraph(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

// Bipolar depth bar (-100 .. +100), drag horizontally, double click = 0
class DepthBar : public juce::Component, public juce::SettableTooltipClient
{
public:
  DepthBar(UiContext&, int paramId, juce::Colour colour);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void mouseEnter(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override { repaint(); }

private:
  juce::Rectangle<float> bar() const;
  void setFromX(float x);
  void show() const;
  UiContext& ui;
  int paramId;
  juce::Colour colour;
  float value = 0.f, dragStartValue = 0.f;
  std::unique_ptr<juce::ParameterAttachment> att;
};

// One controller: destination and depth
class ModCell : public juce::Component
{
public:
  ModCell(UiContext&, int destParam, int amountParam, const juce::String& title, const juce::String& tip);
  void resized() override;

private:
  Choice dest;
  DepthBar depth;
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
  TuningBox(MelowProcessor&, UiContext&);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh();

private:
  void load(bool kbm);
  MelowProcessor& proc;
  UiContext& ui;
  Choice system, root;
  juce::TextButton loadScl{"LOAD .SCL"}, loadKbm{"KBM"};
  std::unique_ptr<juce::FileChooser> chooser;
  juce::String shown;
};

} // namespace rnui
