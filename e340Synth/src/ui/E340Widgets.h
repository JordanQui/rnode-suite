// E340 widgets: the panel of the module, the cloud (phases and frequencies of
// the eight oscillators), envelopes; the modulation matrix of ppgSynth;
// switches, distortion curve, meter and tuning box of the suite.
#pragma once

#include <array>
#include <functional>
#include <memory>

#include "ui/RnodeUi.h"

class E340Processor;

namespace rnui
{

// Section with the aluminium of the original: everything in it is on the module
class ModuleSection : public Section
{
public:
  using Section::Section;
  void paint(juce::Graphics&) override;
};

class CloudView : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit CloudView(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;
  void tick(); // editor timer

private:
  static constexpr int kTrail = 120;
  UiContext& ui;
  std::array<std::array<float, kTrail>, 8> trail{};
  std::array<int, kTrail> count{};
  int head = 0, filled = 0;
  float scale = 0.2f;
  bool wasOn = false;
};

class EnvGraph : public juce::Component, public juce::SettableTooltipClient
{
public:
  // base: the Attack parameter, followed by decay, sustain, release, loop
  EnvGraph(UiContext& u, int baseParam, std::function<float()> l) : ui(u), base(baseParam), live(std::move(l)) {}
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
  int base;
  std::function<float()> live;
};

// Modulation matrix: one row per source, one column per destination. Drag a
// cell up / down (Shift: fine), double-click or Alt-click clears it,
// right-click gives values. Rows show the live value, cells glow while they act.
class ModMatrixView : public juce::Component, public juce::SettableTooltipClient
{
public:
  explicit ModMatrixView(UiContext& u);
  void paint(juce::Graphics&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void refresh(); // editor timer

private:
  juce::Rectangle<float> cell(int s, int d) const;
  bool hit(juce::Point<int> p, int& s, int& d) const;
  void setAmount(int s, int d, float v, bool gesture);
  void showCell(int s, int d);
  float amount(int s, int d) const { return ui.get(e340::modParam(s, d)); }

  UiContext& ui;
  int hotS = -1, hotD = -1, dragS = -1, dragD = -1;
  float dragStart = 0.f;
  std::array<float, e340::kNumSources> shownSrc{};
  std::array<float, size_t(e340::kNumSources) * e340::kNumDests> shownAmt{};
  bool shownActive = false;
  static constexpr int kLabelW = 66, kHeadH = 15;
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
  TuningBox(E340Processor&, UiContext&);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh();

private:
  void load(bool kbm);
  E340Processor& proc;
  UiContext& ui;
  Choice system, root;
  juce::TextButton loadScl{"LOAD .SCL"}, loadKbm{"KBM"};
  std::unique_ptr<juce::FileChooser> chooser;
  juce::String shown;
};

} // namespace rnui
