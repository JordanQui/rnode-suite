#include "Processor.h"

namespace airnode {
namespace {
const auto face = juce::Colour(0xff111117);
const auto ink = juce::Colour(0xffe6e8ed);
const auto accent = juce::Colour(0xff2de2ff);

class MasterEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit MasterEditor(Master& p)
        : AudioProcessorEditor(p), master(p),
          trimLink(p.state,"trim",trim), faderLink(p.state,"fader",fader),
          monoLink(p.state,"mono",mono), muteLink(p.state,"mute",mute), bypassLink(p.state,"bypass",bypass) {
        trim.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        fader.setSliderStyle(juce::Slider::LinearVertical);
        for (auto* control : {&trim,&fader}) {
            control->setTextBoxStyle(juce::Slider::TextBoxBelow,false,78,22);
            control->setDoubleClickReturnValue(true,0);
            control->setTextValueSuffix(" dB");
            control->setColour(juce::Slider::thumbColourId,accent);
            control->setColour(juce::Slider::rotarySliderFillColourId,accent);
            addAndMakeVisible(control);
        }
        trim.setTitle("Input trim");
        fader.setTitle("Master fader");
        fader.setSkewFactorFromMidPoint(-15);
        for (auto* button : {&mono,&mute,&bypass}) {
            button->setClickingTogglesState(true);
            button->setColour(juce::TextButton::buttonOnColourId,accent);
            button->setColour(juce::TextButton::textColourOnId,face);
            addAndMakeVisible(button);
        }
        setSize(430,320);
        startTimerHz(30);
    }
    void resized() override {
        trim.setBounds(30,104,96,102);
        fader.setBounds(150,88,84,208);
        mono.setBounds(30,219,96,24);
        mute.setBounds(30,247,96,24);
        bypass.setBounds(30,275,96,24);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(face);
        g.setColour(ink);
        g.setFont(24.f);
        g.drawText("Schlumberger Master",24,12,370,36,juce::Justification::centredLeft);
        g.setColour(accent);
        g.drawHorizontalLine(51,24,406);
        g.setFont(14.f);
        g.drawText("INPUT TRIM",23,66,110,24,juce::Justification::centred);
        g.drawText("MASTER",142,66,100,24,juce::Justification::centred);
        g.drawText("OUT  /  dBFS",267,66,130,24,juce::Justification::centred);
        constexpr int top = 105, bottom = 267;
        auto y = [](float db) { return juce::jmap(juce::jlimit(-60.f,6.f,db),-60.f,6.f,267.f,105.f); };
        for (int c=0; c<2; ++c) {
            const int x = 278+24*c;
            g.setColour(face.darker(.6f));
            g.fillRect(x,top,17,bottom-top);
            const float levelY = y(juce::Decibels::gainToDecibels(master.peaks[c].load()));
            g.setColour(juce::Colour(0xff92c99a));
            g.fillRect(float(x),levelY,17.f,bottom-levelY);
            if (levelY < y(0)) {
                g.setColour(juce::Colour(0xffff2d8a));
                g.fillRect(float(x),levelY,17.f,y(0)-levelY);
            }
            g.setColour(ink);
            g.drawText(c ? "R" : "L",x,273,17,20,juce::Justification::centred);
        }
        for (int mark : {6,0,-6,-12,-18,-24,-36,-48,-60}) {
            const int row = juce::roundToInt(y(float(mark)));
            g.drawHorizontalLine(row,326,332);
            g.drawText(mark>0 ? "+6" : juce::String(mark),338,row-8,43,16,juce::Justification::centredLeft);
        }
    }
private:
    void timerCallback() override { repaint(270,95,115,180); }
    Master& master;
    juce::Slider trim,fader;
    juce::TextButton mono{"MONO"},mute{"MUTE"},bypass{"BYPASS"};
    using State = juce::AudioProcessorValueTreeState;
    State::SliderAttachment trimLink,faderLink;
    State::ButtonAttachment monoLink,muteLink,bypassLink;
};
}
juce::AudioProcessorEditor* Master::createEditor() { return new MasterEditor(*this); }
}
