#pragma once

#include <array>

#include "PluginProcessor.h"
#include "ui/KryptUi.h"
#include "ui/PadGrid.h"
#include "ui/PadWave.h"
#include "ui/SampleBrowser.h"
#include "ui/ValueDisplay.h"

// Front panel editor. Fixed design size, scaled when the window is resized.
//
//  header      kit presets, screen, SAMPLER (global), REVERB, OUTPUT
//  left        sample database (a row goes into the selected pad)
//  row 1       the 16 PADS | the selected PAD (waveform with START / END, all
//              its settings)
//  row 2       Krypt VALUE displays (sample side / effect side) | LFO 1 | LFO 2
class KryptEditor : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer
{
public:
  explicit KryptEditor(KryptProcessor&);
  ~KryptEditor() override;
  void resized() override;

  void refreshNow(); // snapshot tool
  void selectPad(int pad);

  static constexpr int kW = 1400;
  static constexpr int kH = 650;

private:
  void timerCallback() override;
  void buildHeader();
  void buildLeft();
  void buildPads();
  void buildPadEditor();
  void buildValues();
  void buildLfo(const juce::String& title, int base, int x);
  void rebindPadEditor();
  void showText(const juce::String& a, const juce::String& b);
  juce::String idleLine2() const;
  juce::String programLabel(int index) const;
  void refreshPresetList();
  void savePresetDialog();
  void replacePreset();
  void deletePresetDialog();
  void initSound();
  void copyPad();
  void pastePad(bool toAll);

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
  juce::TextButton* button(juce::Component& parent, const juce::String& text, const juce::String& tip,
                           std::function<void()> onClick);

  KryptProcessor& proc;
  gui::KryptLook look;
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
  gui::InlineDialog dialog;
  juce::TooltipWindow tooltips{this, 700};

  std::vector<std::unique_ptr<juce::Component>> owned;
  std::vector<gui::Knob*> knobs;
  gui::SampleBrowser* browser = nullptr;
  gui::PadGrid* pads = nullptr;
  gui::PadWave* wave = nullptr;
  gui::ValuePanel* values[2]{};
  gui::Section* padSec = nullptr;
  // controls of the selected pad (rebound when another pad is selected)
  std::vector<std::pair<gui::Knob*, int>> padKnobs;
  std::vector<std::pair<gui::Choice*, int>> padChoices;
  std::vector<std::pair<gui::Toggle*, int>> padToggles;
  gui::Knob* grainKnob = nullptr;
  gui::Choice *slicesChoice = nullptr, *barsChoice = nullptr;
  std::array<float, krypt::kNumPadFields> clip{};
  bool hasClip = false;

  juce::uint32 lastTouch = 0;
  int shownPad = -1, shownProgram = -1, shownPresetVersion = -1;
  bool shownModified = false;
};
