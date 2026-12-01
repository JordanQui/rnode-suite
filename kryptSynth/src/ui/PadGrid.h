// The 16 pads (4 x 4, pad 1 bottom left like a drum rack): number, MIDI note,
// sample name and waveform, hit flash, playhead, mute / solo. A click selects
// the pad and plays it (higher on the pad = louder); an audio file or a row
// of the database dropped on a pad loads it there. Right click: pad menu.
#pragma once

#include <array>

#include "ui/KryptUi.h"

namespace gui
{

class PadGrid : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
{
public:
  explicit PadGrid(UiContext& u);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void refresh(); // editor timer

  bool isInterestedInFileDrag(const juce::StringArray& files) override;
  void filesDropped(const juce::StringArray& files, int x, int y) override;
  void fileDragMove(const juce::StringArray&, int x, int y) override;
  void fileDragExit(const juce::StringArray&) override;

  bool isInterestedInDragSource(const SourceDetails&) override;
  void itemDropped(const SourceDetails&) override;
  void itemDragMove(const SourceDetails&) override;
  void itemDragExit(const SourceDetails&) override;

private:
  juce::Rectangle<int> padRect(int pad) const;
  int padAt(juce::Point<int> p) const;
  void padMenu(int pad);
  void chooseFile(int pad);
  UiContext& ui;
  int pressed = -1, dropPad = -1;
  std::array<int, krypt::kNumPads> lastHits{};
  std::array<float, krypt::kNumPads> flash{};
  std::array<float, krypt::kNumPads> shownLevel{}, shownPos{};
  std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace gui
