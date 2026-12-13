// The panel: every module of serge::rack() with its knobs and jacks, and the
// patch cords on top.
//   drag from a jack to another   new cable (output <-> input, any colours)
//   drag on a cable's bead        its amount, -100 .. +100 % (shift: fine)
//   double click on the bead      100 %, then -100 %, and so on
//   right click on a bead         unplugs it; on a jack: list of its cables
#pragma once

#include "../PluginProcessor.h"
#include "RnodeUi.h"

class RackView : public juce::Component
{
public:
  explicit RackView(SergeProcessor&);
  void paint(juce::Graphics&) override;
  void resized() override;
  void refresh();                     // editor timer
  enum CableView { Full, Soft, Hidden };
  void setCableView(CableView v) { view = v; cords.repaint(); }
  std::function<void(const juce::String&)> onHint;

  // a jack is an input or an output port of the rack
  struct JackRef
  {
    bool output = false;
    int port = -1;
    bool valid() const { return port >= 0; }
    bool operator==(const JackRef& o) const { return output == o.output && port == o.port; }
  };
  juce::Point<float> jackPos(JackRef) const;

private:
  class MiniKnob : public juce::Component
  {
  public:
    MiniKnob(SergeProcessor&, const juce::String& id, const juce::String& label);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
  private:
    juce::String label;
    juce::Slider slider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
  };
  class MiniSwitch : public juce::Component
  {
  public:
    MiniSwitch(SergeProcessor&, const juce::String& id, const juce::String& label);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
  private:
    juce::String label;
    juce::StringArray names;
    int value = 0;
    juce::ParameterAttachment attachment;
  };
  // transparent layer above the knobs: only the jacks and the beads take the mouse
  class Cords : public juce::Component
  {
  public:
    explicit Cords(RackView& r) : rack(r) {}
    void paint(juce::Graphics&) override;
    bool hitTest(int, int) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    JackRef jackAt(juce::Point<float>) const;
    int beadAt(juce::Point<float>) const;
    juce::Path cordPath(juce::Point<float> a, juce::Point<float> b, int seed) const;
    juce::Point<float> bead(int cable) const;
    void jackMenu(JackRef);
    void hint();
    RackView& rack;
    serge::Patch patch;                 // what is drawn
    JackRef hover, from;
    int hoverBead = -1, dragBead = -1;
    float dragStart = 0.f;
    juce::Point<float> mouse;
  };
  struct Panel
  {
    juce::Rectangle<int> area;
    std::vector<std::unique_ptr<juce::Component>> controls;
  };
  juce::String describe(JackRef) const;
  SergeProcessor& proc;
  std::vector<Panel> panels;
  std::vector<juce::Point<float>> inPos, outPos;
  std::vector<float> glow;
  Cords cords;
  CableView view = Full;
  int shownPatch = -1;
};
