// Screen of the pad editor: the waveform of the selected pad and the part a
// hit plays, START .. END.
//   drag a marker (S / E)     moves it (START never passes END)
//   drag elsewhere            selects a new region
//   click                     moves the nearest marker there
//   shift + drag inside       slides the selection
//   wheel / pinch             zoom around the mouse; shift + wheel: scroll
//   double click              zoom to the selection / back to the whole sample
//   alt + click               plays the pad; right click: menu
// SLICE mode: START picks a slice, END lands on slice edges. Also drawn: the
// playhead of the voice and its grains (cyan), the times of the selection,
// the loop tempo. An audio file dropped here is loaded into the pad.
#pragma once

#include <array>

#include "ui/KryptUi.h"

namespace gui
{

class PadWave : public juce::Component, public juce::FileDragAndDropTarget
{
public:
  explicit PadWave(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
  void mouseMagnify(const juce::MouseEvent&, float scale) override;
  void refresh() { repaint(); }
  void zoomToSelection();
  void zoomToFit();

  bool isInterestedInFileDrag(const juce::StringArray& files) override;
  void filesDropped(const juce::StringArray& files, int, int) override;
  void fileDragEnter(const juce::StringArray&, int, int) override;
  void fileDragExit(const juce::StringArray&) override;

private:
  enum Drag { kNone, kStart, kEnd, kSelect, kMove };
  struct View
  {
    double lo = 0.0, hi = 1.0;
    unsigned long long seq = 0; // sample the view belongs to
  };
  juce::Rectangle<float> waveArea() const;
  View& view();
  double posAt(float x) const; // normalised sample position under x
  float xOf(double pos) const;
  krypt::Region region() const; // START .. END as played (slices rounded)
  void setStart(double pos, bool push);
  void setEnd(double pos, bool push);
  void showSelection(const juce::String& what);
  void zoomAround(double centre, double factor);
  void scrollBy(double fraction);
  void buildPeaks(const krypt::SampleData& s, int cols);
  void menu();

  UiContext& ui;
  std::array<View, krypt::kNumPads> views{};
  // peaks of the view, rebuilt when the view or the sample changes
  const krypt::SampleData* peakSample = nullptr;
  unsigned long long peakSeq = 0;
  double peakLo = -1.0, peakHi = -1.0;
  std::vector<float> pMin, pMax, pRms;
  float pPeak = 1e-6f;

  Drag drag = kNone;
  double anchor = 0.0, moveStart = 0.0, moveEnd = 1.0;
  bool moved = false, dropHover = false;
};

} // namespace gui
