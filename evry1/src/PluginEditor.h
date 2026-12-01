#pragma once

#include "PluginProcessor.h"
#include "ui/EvryWidgets.h"
#include "ui/RnodeUi.h"

// Front panel editor (RNODE look). Fixed design size, scaled when resized.
class EvryEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit EvryEditor(EvryProcessor&);
  ~EvryEditor() override;
  void paint(juce::Graphics&) override;
  void resized() override;

  void refreshNow(); // used by the snapshot tool

  static constexpr int kW = 1240;
  static constexpr int kH = 744;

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
  void engineChanged(int synth); // titles, hint, ctrl knobs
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

  EvryProcessor& proc;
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
  std::vector<juce::Component*> graphs; // repainted by the timer
  rnui::Section* synthSection = nullptr;
  rnui::EngineMenu* engineMenu = nullptr;
  juce::Label* hint = nullptr;
  rnui::Knob* ctrl1Knob = nullptr;
  rnui::Knob* ctrl2Knob = nullptr;
  rnui::Meter* meter = nullptr;
  rnui::PlayMeters* playMeters = nullptr;
  rnui::TuningBox* tuningBox = nullptr;
  juce::uint32 lastTouch = 0;
};
