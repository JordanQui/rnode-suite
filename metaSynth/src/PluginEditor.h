#pragma once

#include "PluginProcessor.h"
#include "ui/CurveEditor.h"
#include "ui/MetaUi.h"
#include "ui/TuningPanel.h"

// Front panel editor. Fixed design size, scaled when the window is resized.
class MetaEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit MetaEditor(MetaProcessor&);
  ~MetaEditor() override;
  void resized() override;

  void refreshNow();                 // used by the snapshot tool
  void openCurve(int fader);         // opens the curve popup
  void openTuning() { tuningPopup.open(); }

  static constexpr int kW = 1360;
  static constexpr int kH = 858;

private:
  void timerCallback() override;
  void buildHeader();
  void buildSection(int s, int y);
  void buildBottomRow(int y);
  void showText(const juce::String& a, const juce::String& b);
  juce::String idleLine2() const;
  juce::String programLabel(int index) const;
  void refreshPresetList();
  void savePresetDialog();
  void replacePreset();
  void deletePresetDialog();
  void initSound();

  template <class T, class... Args>
  T* make(juce::Component& parent, Args&&... args)
  {
    auto c = std::make_unique<T>(std::forward<Args>(args)...);
    T* ptr = c.get();
    parent.addAndMakeVisible(*ptr);
    owned.push_back(std::move(c));
    if constexpr (std::is_same_v<T, metaui::Fader>) faders.push_back(ptr);
    if constexpr (std::is_same_v<T, metaui::Knob>) knobs.push_back(ptr);
    return ptr;
  }

  MetaProcessor& proc;
  metaui::MetaLook look;
  metaui::UiContext ui;

  class Panel : public juce::Component
  {
  public:
    void paint(juce::Graphics&) override;
    float meter = 0.f;
    int active = 0;
  };
  Panel content;
  metaui::LedDisplay display;
  juce::ComboBox programBox;
  juce::TextButton prevBtn{"<"}, nextBtn{">"}, initBtn{"INIT"}, saveBtn{"SAVE AS"}, replaceBtn{"REPLACE"},
      delBtn{"DEL"};
  metaui::InlineDialog dialog;
  juce::MidiKeyboardComponent keyboard;
  metaui::CurveEditor curveEditor;
  metaui::TuningPopup tuningPopup;
  juce::TextButton tuningBtn{"EDIT"};
  juce::TooltipWindow tooltips{this, 700};

  std::vector<std::unique_ptr<juce::Component>> owned;
  // destroyed before the buttons they are attached to (declared after owned)
  std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAtts;
  std::vector<metaui::Fader*> faders;
  std::vector<metaui::Knob*> knobs;
  juce::uint32 lastTouch = 0;
  int shownProgram = -1, shownPresetVersion = -1;
  bool shownModified = false;
};
