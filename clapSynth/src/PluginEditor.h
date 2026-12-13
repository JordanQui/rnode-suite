#pragma once

#include "PluginProcessor.h"
#include "ui/ClapWidgets.h"
#include "ui/RnodeUi.h"

// Front panel editor (RNODE look). Fixed design size, scaled when resized.
class ClapEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit ClapEditor(ClapProcessor&);
  ~ClapEditor() override;
  void paint(juce::Graphics&) override;
  void resized() override;

  void refreshNow(); // used by the snapshot tool

  static constexpr int kW = 1240;
  static constexpr int kH = 836;

private:
  void timerCallback() override;
  void buildHeader();
  void buildPanel();
  void refreshBody();
  void showText(const juce::String& a, const juce::String& b);
  void refreshPresetList();
  void savePresetDialog();
  void deletePresetDialog();
  void replacePreset();
  void initSound();
  juce::String programLabel(int index) const;
  juce::String idleLine2() const;

  template <class T, class... Args>
  T* make(juce::Component& parent, Args&&... args)
  {
    auto c = std::make_unique<T>(std::forward<Args>(args)...);
    T* ptr = c.get();
    parent.addAndMakeVisible(*ptr);
    owned.push_back(std::move(c));
    if constexpr (std::is_same_v<T, rnui::Knob>) knobs.push_back(ptr);
    if constexpr (std::is_same_v<T, rnui::Fader>) faders.push_back(ptr);
    if constexpr (std::is_same_v<T, rnui::SlotCell>) cells.push_back(ptr);
    return ptr;
  }
  rnui::Knob* knob(juce::Component& parent, int id, const juce::String& label)
  {
    return make<rnui::Knob>(parent, ui, id, label);
  }
  rnui::Section* section(juce::Component& parent, const juce::String& title)
  {
    return make<rnui::Section>(parent, title);
  }

  ClapProcessor& proc;
  rnui::RnodeLook look;
  rnui::UiContext ui;

  class Panel : public juce::Component
  {
  public:
    void paint(juce::Graphics&) override;
  };
  Panel content;
  rnui::LedDisplay display;
  juce::ComboBox presetBox;
  juce::TextButton prevBtn{"<"}, nextBtn{">"}, saveBtn{"SAVE AS"}, replaceBtn{"REPLACE"}, delBtn{"DEL"},
      initBtn{"INIT"};
  rnui::InlineDialog dialog;
  juce::TooltipWindow tooltips{this, 700};
  bool shownModified = false;
  int shownPresetVersion = -1, shownProgram = -1, shownEngine = -1;
  juce::MidiKeyboardComponent keyboard;

  std::vector<std::unique_ptr<juce::Component>> owned;
  std::vector<rnui::Knob*> knobs;
  std::vector<rnui::Fader*> faders;
  std::vector<rnui::SlotCell*> cells;
  std::vector<juce::Component*> graphs; // repainted by the timer
  rnui::TriggerPad* trigger = nullptr;
  rnui::Section* bodySection = nullptr;
  std::vector<rnui::HarmonicPicker*> pickers;
  rnui::VoiceLeds* voiceLeds = nullptr;
  rnui::Meter* meter = nullptr;
  rnui::TuningBox* tuningBox = nullptr;
  juce::uint32 lastTouch = 0;
};
