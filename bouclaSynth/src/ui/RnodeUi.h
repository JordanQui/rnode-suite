#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <memory>

namespace rnui {
namespace col {
const juce::Colour accent{0xffff2d8a}, mod{0xff2de2ff}, bg{0xff09090d}, face{0xff111117};
const juce::Colour faceDark{0xff18181f}, line{0xff272733}, text{0xffecebf3}, dim{0xff7a7a8c};
}
juce::Font font(float, bool bold=true);

class Look : public juce::LookAndFeel_V4 {
public:
  Look();
  void drawRotarySlider(juce::Graphics&,int,int,int,int,float,float,float,juce::Slider&) override;
  void drawComboBox(juce::Graphics&,int,int,bool,int,int,int,int,juce::ComboBox&) override;
  juce::Font getComboBoxFont(juce::ComboBox&) override;
  void positionComboBoxText(juce::ComboBox&,juce::Label&) override;
  void drawButtonBackground(juce::Graphics&,juce::Button&,const juce::Colour&,bool,bool) override;
  juce::Font getTextButtonFont(juce::TextButton&,int) override;
};

class Knob : public juce::Component {
public:
  Knob(juce::AudioProcessorValueTreeState&,const juce::String&,const juce::String&);
  void paint(juce::Graphics&) override;
  void resized() override;
private:
  juce::String label;
  juce::Slider slider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

class Choice : public juce::Component {
public:
  Choice(juce::AudioProcessorValueTreeState&,const juce::String&,const juce::String&);
  void paint(juce::Graphics&) override;
  void resized() override;
private:
  juce::String label;
  juce::ComboBox box;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};

class Section : public juce::Component {
public:
  explicit Section(juce::String t):title(std::move(t)){}
  void paint(juce::Graphics&) override;
  void resized() override;
  void addControl(std::unique_ptr<juce::Component>);
  void setHint(juce::String h){hint=std::move(h);resized();repaint();}
  void setColumns(int n){columns=n;resized();}
private:
  juce::String title,hint;
  int columns=0;
  std::vector<std::unique_ptr<juce::Component>> controls;
};
}
