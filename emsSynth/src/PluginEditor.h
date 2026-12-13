#pragma once

#include "PluginProcessor.h"
#include "ui/RnodeUi.h"

// Pin matrix view: the first `rows` source rows x the first `cols` destination
// columns of the extended matrix (AKS page: 16 x 13; Matrix 100 page: all).
// Right click: adds a white pin on an empty hole, removes a pin. Click: empty
// -> white, then white -> red -> knob -> white. Drag on a knob pin: its amount
// (-100 .. +100 %); alt-click: back to +50 %. Hover names the route.
class MatrixView : public juce::Component
{
public:
  MatrixView(EmsProcessor&, int rows, int cols, juce::String title);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;

private:
  juce::Rectangle<float> cell(int r, int c) const;
  bool hit(juce::Point<float>, int& r, int& c) const;
  juce::String colLabel(int c) const;
  EmsProcessor& proc;
  const int nRows, nCols;
  const juce::String title;
  int hoverR = -1, hoverC = -1, dragR = -1, dragC = -1;
  float dragStart = 0.f;
  bool dragged = false;
  float labelW() const { return nCols > 13 ? 118.f : 104.f; }
  float headH() const { return nCols > 13 ? 62.f : 46.f; }
  static constexpr float kFootH = 26.f;
};

class EmsEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit EmsEditor(EmsProcessor&);
  ~EmsEditor() override;
  void paint(juce::Graphics&) override;
  void resized() override;

private:
  class Scope : public juce::Component
  {
  public:
    explicit Scope(EmsProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
  private:
    EmsProcessor& proc;
  };
  void timerCallback() override;
  void showPage(int);
  void layout();
  rnui::Section& section(int page, const juce::String& name, int columns);
  void knob(rnui::Section&, const char*, const char*);
  void choice(rnui::Section&, const char*, const char*);
  void refreshPresetList();
  void savePresetDialog();
  void deletePresetDialog();

  static constexpr int kW = 1280, kH = 800;   // design size; the window scales it
  EmsProcessor& proc;
  rnui::Look look;
  juce::Component content;
  static constexpr int kPages = 4;
  juce::Component pageContent[kPages];
  std::vector<std::unique_ptr<rnui::Section>> sections[kPages];
  juce::TextButton tabs[kPages] = {juce::TextButton("AKS PANEL / MATRIX"), juce::TextButton("SYNTHI 100 MODULES"),
                                   juce::TextButton("MATRIX 100"), juce::TextButton("EXPRESSION / MIDI")};
  MatrixView matrix, bigMatrix;
  Scope scope;
  juce::ComboBox presetBox;
  juce::TextButton prevBtn{"<"}, nextBtn{">"}, initBtn{"INIT"}, saveBtn{"SAVE"}, replaceBtn{"REPLACE"}, delBtn{"DEL"};
  rnui::Knob volumeControl;
  rnui::Choice qualityControl;
  juce::MidiKeyboardComponent keyboard;
  std::unique_ptr<juce::AlertWindow> alert;
  int selected = 0, shownPresetVersion = -1, shownProgram = -1;
  bool shownModified = false;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EmsEditor)
};
