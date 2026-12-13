#pragma once

#include "PluginProcessor.h"
#include "ui/RackView.h"

// The cables as a list: one row each, plus an empty row to add one.
class PatchList : public juce::Component
{
public:
  explicit PatchList(SergeProcessor&);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh();

private:
  struct Row : juce::Component
  {
    juce::ComboBox src, dst;
    juce::Slider amount;
    juce::TextButton del{"UNPLUG"};
    void resized() override;
  };
  void commit(int row);
  SergeProcessor& proc;
  juce::Viewport view;
  juce::Component holder;
  std::vector<std::unique_ptr<Row>> rows;
  int shown = -1;
};

class SergeEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit SergeEditor(SergeProcessor&);
  ~SergeEditor() override;
  void paint(juce::Graphics&) override;
  void resized() override;

private:
  class Scope : public juce::Component
  {
  public:
    explicit Scope(SergeProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
  private:
    SergeProcessor& proc;
  };
  class Notes : public juce::Component
  {
  public:
    void paint(juce::Graphics&) override;
  };
  void timerCallback() override;
  void showPage(int);
  void layout();
  void refreshPresetList();
  void savePresetDialog();
  void deletePresetDialog();

  static constexpr int kW = 1400, kH = 900;   // design size; the window scales it
  static constexpr int kPages = 3;
  SergeProcessor& proc;
  rnui::Look look;
  juce::Component content, play;
  juce::TextButton tabs[kPages] = {juce::TextButton("PANEL / PATCH CORDS"), juce::TextButton("PATCH LIST"), juce::TextButton("PLAY / INSTRUMENT")};
  juce::TextButton cableBtn{"CORDS: FULL"}, unplugBtn{"UNPLUG ALL"};
  RackView rackView;
  PatchList list;
  rnui::Section keySection{"KEYBOARD"}, unitSection{"INSTRUMENT"};
  Notes notes;
  Scope scope;
  juce::ComboBox presetBox;
  juce::TextButton prevBtn{"<"}, nextBtn{">"}, initBtn{"INIT"}, saveBtn{"SAVE"}, replaceBtn{"REPLACE"}, delBtn{"DEL"};
  rnui::Knob volumeControl;
  rnui::Choice qualityControl;
  juce::MidiKeyboardComponent keyboard;
  juce::TooltipWindow tips{this, 600};
  std::unique_ptr<juce::AlertWindow> alert;
  juce::String hint;
  int selected = 0, cordView = 0, shownPresetVersion = -1, shownProgram = -1;
  bool shownModified = false;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SergeEditor)
};
