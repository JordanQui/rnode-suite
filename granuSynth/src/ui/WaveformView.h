// Main screen: the waveform of the current sample with what plays in it
// (GR-1 / GR-2 style): position line, spray area, the scan playhead of every
// voice, the grains (granular) or the FFT blocks and the live spectrum
// (spectral). Click / drag sets the position; an audio file dropped here is
// loaded.
#pragma once

#include "ui/GranuUi.h"

namespace gui
{

class WaveformView : public juce::Component, public juce::FileDragAndDropTarget
{
public:
  explicit WaveformView(UiContext& u);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void refresh() { repaint(); }

  bool isInterestedInFileDrag(const juce::StringArray& files) override;
  void filesDropped(const juce::StringArray& files, int, int) override;
  void fileDragEnter(const juce::StringArray&, int, int) override;
  void fileDragExit(const juce::StringArray&) override;

private:
  juce::Rectangle<float> waveArea() const;
  void setPositionFrom(float x);
  UiContext& ui;
  bool dropHover = false, dragging = false;
};

// Small screen of the GRAIN / SPECTRAL section: the grain window and
// "density = rate x size" (granular), or the live spectrum and the spectral
// window (spectral)
class EngineScreen : public juce::Component
{
public:
  explicit EngineScreen(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
};

} // namespace gui
