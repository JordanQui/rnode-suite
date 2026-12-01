#pragma once

#include <memory>
#include <vector>

#include "PluginProcessor.h"
#include "ui/MasterUi.h"

// Front panel. Fixed design size, scaled when the window is resized.
//   INPUT | EQUALISER | BUS COMPRESSOR | HARMONICS (8755) | OUTPUT
class MasterEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit MasterEditor(MasterProcessor&);
  ~MasterEditor() override;
  void resized() override;
  void refreshNow(); // used by the snapshot tool

  static constexpr int kW = 1440;
  static constexpr int kH = 640;

private:
  void timerCallback() override;
  void buildHeader();
  void buildSections();
  void showText(const juce::String& a, const juce::String& b);
  juce::String idleLine1() const;
  juce::String idleLine2() const;
  void tick(float dt);

  template <class T, class... Args>
  T* make(juce::Component& parent, Args&&... args)
  {
    auto c = std::make_unique<T>(std::forward<Args>(args)...);
    T* ptr = c.get();
    parent.addAndMakeVisible(*ptr);
    owned.push_back(std::move(c));
    if constexpr (std::is_same_v<T, mfxui::Knob>) knobs.push_back(ptr);
    return ptr;
  }

  MasterProcessor& proc;
  mfxui::MasterLook look;
  mfxui::UiContext ui;

  class Panel : public juce::Component
  {
  public:
    void paint(juce::Graphics&) override;
    juce::String latencyText;
  };
  Panel content;
  mfxui::LedDisplay display;
  juce::ComboBox programBox, osBox;
  juce::TextButton prevBtn{"<"}, nextBtn{">"};
  juce::TooltipWindow tooltips{this, 700};

  std::vector<std::unique_ptr<juce::Component>> owned;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> osAtt;
  std::vector<mfxui::Knob*> knobs;
  mfxui::Knob* driveKnob = nullptr;
  mfxui::Knob* hxDriveKnob = nullptr;
  mfxui::GrMeter* grMeter = nullptr;
  mfxui::TransferView* transfer = nullptr;
  mfxui::LevelMeters* meters = nullptr;
  juce::uint32 lastTouch = 0;
  int shownProgram = -1;
  bool shownModified = false;
  float shownGr = 0.f;
};
