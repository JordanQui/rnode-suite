#pragma once

#include <array>

#include "PluginProcessor.h"
#include "ui/EvoUi.h"
#include "ui/TuningPanel.h"

// Front panel editor. Fixed design size, scaled when the window is resized.
class EvoEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit EvoEditor(EvoProcessor&);
  ~EvoEditor() override;
  void paint(juce::Graphics&) override;
  void resized() override;

  void refreshNow(int page); // used by the snapshot tool

  static constexpr int kW = 1300;
  static constexpr int kH = 900;

private:
  void timerCallback() override;
  void buildHeader();
  void buildSynthPage();
  void buildModPage();
  void setPage(int p);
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
    if constexpr (std::is_same_v<T, evoui::EvoKnob>) knobs.push_back(ptr);
    return ptr;
  }
  evoui::EvoKnob* knob(juce::Component& parent, int id, const juce::String& label, std::vector<int> dests = {})
  {
    return make<evoui::EvoKnob>(parent, ui, id, label, std::move(dests));
  }
  evoui::Section* section(juce::Component& parent, const juce::String& title)
  {
    return make<evoui::Section>(parent, title);
  }

  EvoProcessor& proc;
  evoui::EvoLook look;
  evoui::UiContext ui;

  class Panel : public juce::Component
  {
  public:
    void paint(juce::Graphics&) override;
  };
  Panel content;
  juce::Component synthPage, modPage;
  evoui::LedDisplay display;
  juce::ComboBox presetBox;
  juce::TextButton prevBtn{"<"}, nextBtn{">"}, saveBtn{"SAVE AS"}, replaceBtn{"REPLACE"}, delBtn{"DEL"},
      initBtn{"INIT"};
  evoui::InlineDialog dialog;
  juce::TooltipWindow tooltips{this, 700};
  bool shownModified = false;
  int shownPresetVersion = -1, shownProgram = -1;
  juce::TextButton tabSynth{"SYNTH"}, tabMod{"MODULATION / MIDI"};
  juce::MidiKeyboardComponent keyboard;

  std::vector<std::unique_ptr<juce::Component>> owned;
  std::vector<evoui::EvoKnob*> knobs;
  std::vector<juce::Component*> graphs; // envelope / LFO curves, repainted by the timer
  // LFO Morph/Sym knobs, dimmed unless the LFO shape is "Morph"
  std::array<std::array<juce::Component*, 2>, 4> lfoMorphKnobs{};
  evoui::RouteList* routeList = nullptr;
  evoui::TuningPanel* tuningPanel = nullptr;
  evoui::Section* voiceSection = nullptr;
  std::array<evoui::Section*, 2> polySections{}; // osc 3/4: layout depends on the model
  int shownModel[2]{-1, -1};
  int page = 0;
  juce::uint32 lastTouch = 0;
  float meter = 0.f;
};
