#pragma once

#include "PluginProcessor.h"
#include "ui/ModMatrixView.h"
#include "ui/PpgUi.h"
#include "ui/TuningPanel.h"
#include "ui/WaveView.h"

// Front panel editor. Fixed design size, scaled when the window is resized.
class PpgEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit PpgEditor(PpgProcessor&);
  ~PpgEditor() override;
  void resized() override;

  void refreshNow(); // snapshot tool
  void openTuning() { tuningPopup.open(); }

  static constexpr int kW = 1360;
  static constexpr int kH = 900;

private:
  void timerCallback() override;
  void buildHeader();
  void buildRow1(int y, int h);
  void buildRow2(int y, int h);
  void buildRow3(int y, int h);
  void buildRow4(int y, int h);
  void showText(const juce::String& a, const juce::String& b);
  juce::String idleLine2() const;
  juce::String programLabel(int index) const;
  void refreshPresetList();
  void savePresetDialog();
  void replacePreset();
  void deletePresetDialog();
  void initSound();
  void importTable();

  template <class T, class... Args>
  T* make(juce::Component& parent, Args&&... args)
  {
    auto c = std::make_unique<T>(std::forward<Args>(args)...);
    T* ptr = c.get();
    parent.addAndMakeVisible(*ptr);
    owned.push_back(std::move(c));
    if constexpr (std::is_same_v<T, gui::Knob>) knobs.push_back(ptr);
    return ptr;
  }

  PpgProcessor& proc;
  gui::PpgLook look;
  gui::UiContext ui;

  class Panel : public juce::Component
  {
  public:
    void paint(juce::Graphics&) override;
    float meter = 0.f;
  };
  Panel content;
  gui::LedDisplay display;
  juce::ComboBox programBox;
  juce::TextButton prevBtn{"<"}, nextBtn{">"}, initBtn{"INIT"}, saveBtn{"SAVE AS"}, replaceBtn{"REPLACE"},
      delBtn{"DEL"};
  juce::TextButton importBtn{"IMPORT .WAV"};
  std::unique_ptr<juce::FileChooser> chooser;
  gui::InlineDialog dialog;
  juce::MidiKeyboardComponent keyboard;
  gui::TuningPopup tuningPopup;
  juce::TextButton tuningBtn{"EDIT"};
  juce::TooltipWindow tooltips{this, 700};

  std::vector<std::unique_ptr<juce::Component>> owned;
  std::vector<gui::Knob*> knobs;
  gui::WaveView* waves = nullptr;
  gui::ModMatrixView* matrix = nullptr;
  gui::Knob* lfoRateKnob = nullptr;
  juce::Component* lfoDivSlot = nullptr;
  juce::uint32 lastTouch = 0;
  int shownProgram = -1, shownPresetVersion = -1;
  bool shownModified = false;
};
