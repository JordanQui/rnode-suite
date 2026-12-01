#pragma once

#include "PluginProcessor.h"
#include "ui/D1kWidgets.h"
#include "ui/RnodeUi.h"

// Front panel editor (RNODE look). Fixed design size, scaled when resized.
class D1kEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit D1kEditor(D1kProcessor&);
  ~D1kEditor() override;
  void paint(juce::Graphics&) override;
  void resized() override;

  void refreshNow(); // used by the snapshot tool

  static constexpr int kW = 1240;
  static constexpr int kH = 620;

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
  rnui::Knob* knob(juce::Component& parent, int id, const juce::String& label, const juce::String& tip = {})
  {
    auto* k = make<rnui::Knob>(parent, ui, id, label);
    if (tip.isNotEmpty()) k->setTooltip(tip);
    return k;
  }
  rnui::Section* section(juce::Component& parent, const juce::String& title)
  {
    return make<rnui::Section>(parent, title);
  }

  D1kProcessor& proc;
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
  int shownPresetVersion = -1, shownProgram = -1;

  std::vector<std::unique_ptr<juce::Component>> owned;
  std::vector<rnui::Knob*> knobs;
  std::vector<rnui::Fader*> faders;
  std::vector<rnui::Pad*> pads;
  std::vector<rnui::TubeView*> tubes;
  std::vector<juce::Component*> graphs;
  rnui::Meter* meter = nullptr;
  juce::uint32 lastTouch = 0;
};
