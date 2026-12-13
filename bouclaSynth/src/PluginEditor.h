#pragma once
#include "PluginProcessor.h"
#include "ui/RnodeUi.h"

class BouclaEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
  explicit BouclaEditor(BouclaProcessor&);
  ~BouclaEditor() override;
  void paint(juce::Graphics&) override;
  void resized() override;
private:
  class WaveDisplay : public juce::Component
  {
  public:
    explicit WaveDisplay(BouclaProcessor& p):proc(p){}
    void paint(juce::Graphics&) override;
  private:
    BouclaProcessor& proc;
  };
  void timerCallback() override;
  void showPage(int);
  void layout();
  static constexpr int kW=980,kH=700; // design size; the window scales it
  rnui::Section& section(int page,const juce::String& name);
  void knob(rnui::Section&,const char*,const char*);
  void choice(rnui::Section&,const char*,const char*);
  BouclaProcessor& proc;
  rnui::Look look;
  juce::Component content;
  juce::Viewport pages[4];
  juce::Component pageContent[4];
  std::vector<std::unique_ptr<rnui::Section>> sections[4];
  juce::TextButton tabs[4] = {juce::TextButton("SYNTH"),juce::TextButton("MODULATION"),
                              juce::TextButton("PATCH MATRIX"),juce::TextButton("PLAY / MIDI")};
  juce::MidiKeyboardComponent keyboard;
  WaveDisplay waveform;
  rnui::Choice modeControl,priorityControl;
  rnui::Knob masterControl;
  int selected=0;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BouclaEditor)
};
