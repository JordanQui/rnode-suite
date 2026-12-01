// RNODE editor kit (same look as EvoPlugin): dark flat panels, neon pink
// accent, cyan for live values, LED screen with oscilloscope.
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/Engine.h"
#include "dsp/Params.h"

namespace rnui
{

namespace col
{
// brand colour: change it here to retune the whole interface
const juce::Colour accent{0xffff2d8a}; // RNODE pink
const juce::Colour mod{0xff2de2ff};    // live values (cyan)

const juce::Colour bg{0xff09090d};
const juce::Colour face{0xff111117};     // section panels
const juce::Colour faceDark{0xff18181f}; // controls
const juce::Colour line{0xff272733};     // hairlines / borders
const juce::Colour text{0xffecebf3};
const juce::Colour dim{0xff7a7a8c};
const juce::Colour led = accent;
const juce::Colour ledBg{0xff0c0c11}; // screens
} // namespace col

juce::Font uiFont(float size, bool bold = true);    // labels (spaced capitals)
juce::Font monoFont(float size, bool bold = false); // values / screens

// ---------------------------------------------------------------------------
class RnodeLook : public juce::LookAndFeel_V4
{
public:
  RnodeLook();
  void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end,
                        juce::Slider&) override;
  void drawLinearSlider(juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                        juce::Slider::SliderStyle, juce::Slider&) override;
  void drawComboBox(juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
  juce::Font getComboBoxFont(juce::ComboBox&) override;
  void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
  void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
  void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
  juce::Font getPopupMenuFont() override;
  juce::Font getTextButtonFont(juce::TextButton&, int) override;
  void drawPopupMenuBackground(juce::Graphics&, int w, int h) override;
};

// ---------------------------------------------------------------------------
// Shared editor services
struct UiContext
{
  juce::AudioProcessorValueTreeState& apvts;
  const snr::LiveState& live;
  std::function<void(const juce::String&, const juce::String&)> show; // LED display

  juce::RangedAudioParameter* param(int id) const;
  float get(int id) const; // native units
  int geti(int id) const { return juce::roundToInt(get(id)); }
  void set(int id, float value) const;
  juce::String text(int id) const; // value as displayed
};

// ---------------------------------------------------------------------------
class DragSlider : public juce::Slider
{
public:
  std::function<void(bool)> onHover;
  void mouseEnter(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
};

// Rotary knob with its label and value readout
class Knob : public juce::Component, public juce::SettableTooltipClient
{
public:
  Knob(UiContext&, int paramId, const juce::String& label);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh(); // repaint when the value text changed (editor timer)

private:
  void showValue();
  UiContext& ui;
  int paramId;
  juce::String label, lastText;
  DragSlider slider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// Vertical fader, 0..10 scale like the sliders of the drum machines
class Fader : public juce::Component, public juce::SettableTooltipClient
{
public:
  Fader(UiContext&, int paramId, const juce::String& label);
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh();

private:
  void showValue();
  UiContext& ui;
  int paramId;
  juce::String label, lastText;
  DragSlider slider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// Labelled dropdown bound to a choice parameter
class Choice : public juce::Component, public juce::SettableTooltipClient
{
public:
  Choice(UiContext&, int paramId, const juce::String& label);
  void resized() override;
  void paint(juce::Graphics&) override;

private:
  juce::String label;
  juce::ComboBox box;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

class Toggle : public juce::Component, public juce::SettableTooltipClient
{
public:
  Toggle(UiContext&, int paramId, const juce::String& label);
  void resized() override;

private:
  juce::ToggleButton button;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};

// Framed panel section with a silk-screen title
class Section : public juce::Component
{
public:
  explicit Section(const juce::String& t) : title(t) {}
  void paint(juce::Graphics&) override;
  juce::Rectangle<int> inner() const { return getLocalBounds().reduced(6).withTrimmedTop(18); }
  void resized() override { if (layout) layout(*this); }
  std::function<void(Section&)> layout;
  juce::String title;
};

// Dialog drawn inside the plug-in window
class InlineDialog : public juce::Component
{
public:
  InlineDialog();
  void showConfirm(const juce::String& title, const juce::String& message, const juce::String& okText,
                   std::function<void()> onOk);
  void showTextInput(const juce::String& title, const juce::String& initial, const juce::String& okText,
                     std::function<juce::String(const juce::String&)> hint, std::function<void(juce::String)> onOk);
  void close();
  void paint(juce::Graphics&) override;
  void resized() override;
  bool keyPressed(const juce::KeyPress&) override;
  void mouseDown(const juce::MouseEvent&) override {} // modal: swallow clicks

private:
  juce::Rectangle<int> panel() const;
  void accept();
  juce::String title, message;
  juce::TextEditor editor;
  juce::TextButton ok, cancel{"CANCEL"};
  bool withText = false;
  std::function<void()> confirmCb;
  std::function<void(juce::String)> textCb;
  std::function<juce::String(const juce::String&)> hintCb;
};

// Screen of the header: two text lines over a live oscilloscope
class LedDisplay : public juce::Component
{
public:
  void paint(juce::Graphics&) override;
  void setText(const juce::String& l1, const juce::String& l2);
  const snr::LiveState* live = nullptr;

private:
  juce::String line1{"SNR-1"}, line2;
};

} // namespace rnui
