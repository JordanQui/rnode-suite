// Popup editor of a fader's curve: the curve is drawn over one cycle and is
// played at its rate like a single-cycle wavetable, in place of a recorded
// automation.
//
// Points tool : click = add a point, drag = move, double-click / right-click
//               = delete, drag a segment handle (or Alt + drag a segment) =
//               bend it. Shift = no snapping.
// Pencil tool : draw freely (grid off) or in steps (grid on).
#pragma once

#include "MetaUi.h"

namespace metaui
{

class CurveCanvas : public juce::Component
{
public:
  explicit CurveCanvas(UiContext&);
  void setFader(int f);
  void reload(); // takes the processor's curve again (shape loaded, paste...)
  void setTool(int t) { tool = t; repaint(); }
  void setGrid(int divisions) { grid = divisions; repaint(); }
  int getTool() const { return tool; }
  void update(); // live playhead
  std::function<void()> onEdit; // a change was made by the user

  void paint(juce::Graphics&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;

  enum Tool { kPoints, kPencil };

private:
  juce::Rectangle<float> plot() const;
  juce::Point<float> toScreen(float x, float y) const;
  juce::Point<float> toCurve(juce::Point<float> s) const;
  float snapX(float x, bool fine) const;
  float snapY(float y, bool fine) const;
  int hitPoint(juce::Point<float> s) const;
  int hitHandle(juce::Point<float> s) const; // segment index
  int segmentAt(float x) const;
  juce::Point<float> handlePos(int seg) const;
  void commit();
  void deletePoint(int i);
  void pencilTo(juce::Point<float> c);
  // what the fader does with curve value c, on the vertical axis of the canvas
  float effective(float c) const;

  UiContext& ui;
  int fader = 0;
  meta::CurvePoints pts;
  int tool = kPoints, grid = 0;
  enum Drag { kNone, kMovePoint, kBend, kDraw } drag = kNone;
  int dragIndex = -1;
  float startTension = 0.f;
  juce::Point<float> startPos, lastDraw;
  int hoverPoint = -1, hoverHandle = -1;
  float phase = -1.f;
  int shownVersion = -1;
  bool editedThisGesture = false;
};

class CurveEditor : public juce::Component
{
public:
  explicit CurveEditor(UiContext&);
  void open(int fader);
  void close();
  int currentFader() const { return fader; }
  void update(); // timer of the editor

  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  bool keyPressed(const juce::KeyPress&) override;

private:
  juce::Rectangle<int> panel() const;
  void step(int delta); // previous / next fader
  void loadShape(int shape);
  juce::String cycleText() const;

  UiContext& ui;
  int fader = 0;
  CurveCanvas canvas;
  juce::TextButton pointsBtn{"POINTS"}, pencilBtn{"PENCIL"}, invertBtn{"INVERT"}, reverseBtn{"REVERSE"},
      copyBtn{"COPY"}, pasteBtn{"PASTE"}, closeBtn{"CLOSE"}, prevBtn{"<"}, nextBtn{">"};
  juce::ComboBox gridBox, shapeBox;
  Choice modeChoice, trigChoice;
  Knob rateKnob, depthKnob;
  juce::String shownCycle;
};

} // namespace metaui
