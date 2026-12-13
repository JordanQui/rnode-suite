#pragma once

#include "PluginProcessor.h"
#include "ui/CloudWidgets.h"
#include "ui/RnodeUi.h"

// Front panel editor (RNODE look). Fixed design size, scaled when resized.
class CloudEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit CloudEditor(CloudProcessor&);
  ~CloudEditor() override;
  void paint(juce::Graphics&) override;
  void resized() override;

  void refreshNow(); // used by the snapshot tool

  static constexpr int kW = 1120;
  static constexpr int kH = 600;

private:
  void timerCallback() override;
  void buildHeader();
  void buildPanel();
  void showText(const juce::String& a, const juce::String& b);
  void refreshPresetList();
  void savePresetDialog();
  void deletePresetDialog();
  void replacePreset();
  void initSound();
  void modeChanged(int mode); // titles, tooltips, hint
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
    return ptr;
  }
  rnui::Knob* knob(juce::Component& parent, int id, const juce::String& label)
  {
    return make<rnui::Knob>(parent, ui, id, label);
  }
  rnui::Fader* fader(juce::Component& parent, int id, const juce::String& label)
  {
    return make<rnui::Fader>(parent, ui, id, label);
  }
  rnui::Section* section(juce::Component& parent, const juce::String& title)
  {
    return make<rnui::Section>(parent, title);
  }

  CloudProcessor& proc;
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
  int shownPresetVersion = -1, shownProgram = -1, shownMode = -1, shownTriggers = 0;

  std::vector<std::unique_ptr<juce::Component>> owned;
  std::vector<rnui::Knob*> knobs;
  std::vector<rnui::Fader*> faders;
  std::vector<rnui::RadioGroup*> radios;
  std::vector<std::pair<int, rnui::Knob*>> pots; // the five pots (tooltips follow the mode)
  rnui::Section* potSection = nullptr;
  rnui::BufferView* bufferView = nullptr;
  rnui::Pad* freezePad = nullptr;
  rnui::Pad* triggerPad = nullptr;
  rnui::LevelMeters* meters = nullptr;
  juce::Label* hint = nullptr;
  juce::uint32 lastTouch = 0;
};
