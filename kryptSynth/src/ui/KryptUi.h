// KryptSynth editor widgets - RNODE look shared with evoPlugin / granuSynth:
// dark flat panels, neon pink accent, cyan for what moves (modulation, grains,
// playheads, the running step), live visualisations.
#pragma once

#include <cmath>
#include <functional>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace gui
{

namespace col
{
// brand colour: change it here to retune the whole interface
const juce::Colour accent{0xffff2d8a}; // RNODE pink
const juce::Colour mod{0xff2de2ff};    // modulation / live movement (cyan)

const juce::Colour bg{0xff09090d};
const juce::Colour face{0xff111117};     // section panels
const juce::Colour faceDark{0xff18181f}; // controls
const juce::Colour line{0xff272733};     // hairlines / borders
const juce::Colour text{0xffecebf3};
const juce::Colour dim{0xff7a7a8c};
const juce::Colour led = accent;         // values, selections
const juce::Colour ledBg{0xff0c0c11};    // screens
const juce::Colour knob{0xff16161d};
} // namespace col

juce::Font uiFont(float size, bool bold = true);    // labels (spaced capitals)
juce::Font monoFont(float size, bool bold = false); // values / screens

// ---------------------------------------------------------------------------
class KryptLook : public juce::LookAndFeel_V4
{
public:
  KryptLook();
  void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end,
                        juce::Slider&) override;
  void drawLinearSlider(juce::Graphics&, int x, int y, int w, int h, float pos, float min, float max,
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
  KryptProcessor& proc;
  std::function<void(const juce::String&, const juce::String&)> show; // LED display
  std::function<void(int)> selectPad;                                  // editor: focus a pad

  juce::RangedAudioParameter* param(int id) const { return proc.param(id); }
  float get(int id) const { return proc.get(id); }
  void set(int id, float v) const { proc.set(id, v); }
  const krypt::LiveState& live() const { return proc.live(); }
  int pad() const { return proc.selectedPad.load(); }
  // a dynamic parameter moves with velocity (RANGE) or an LFO
  bool modulated(int dyn) const
  {
    if (get(krypt::modRange(dyn)) > 0.01f) return true;
    for (int b : {krypt::lfo1Dest, krypt::lfo2Dest})
      if (juce::roundToInt(get(b)) - 1 == dyn && std::abs(get(b + krypt::kLfDepth)) > 0.01f) return true;
    return false;
  }
  juce::String padName(int pad) const;  // sample name or "empty"
};

// ---------------------------------------------------------------------------
class FaderSlider : public juce::Slider
{
public:
  std::function<void(bool)> onHover;
  void mouseEnter(const juce::MouseEvent& e) override
  {
    Slider::mouseEnter(e);
    if (onHover) onHover(true);
  }
};

// ---------------------------------------------------------------------------
// Rotary knob with LED readout. For a dynamic parameter of a pad, the live
// modulated value (velocity / LFO) of the pad's playing voice is drawn as a
// cyan arc + dot.
class Knob : public juce::Component
{
public:
  Knob(UiContext&, int paramId, const juce::String& label, int dyn = -1);
  void resized() override;
  void paint(juce::Graphics&) override;
  void paintOverChildren(juce::Graphics&) override;
  void update();
  void rebind(int paramId); // pad editor: another pad
  void setDimmed(bool d);
  int param() const { return paramId; }
  std::function<juce::String()> textOverride; // value shown instead of the parameter text (if not empty)

private:
  void showValue();
  UiContext& ui;
  int paramId, dyn;
  juce::String label;
  FaderSlider slider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
  juce::String lastText;
  float liveNorm = -1.f;
  bool dimmed = false, quiet = false; // quiet: rebinding, the screen is left alone
};

// Pill switch bound to an On / Off parameter, with a label
class Toggle : public juce::Component
{
public:
  Toggle(UiContext&, int paramId, const juce::String& label, const juce::String& text = "ON");
  void resized() override;
  void paint(juce::Graphics&) override;
  void rebind(int paramId);

private:
  UiContext& ui;
  juce::String label;
  juce::ToggleButton button;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};

// Labelled dropdown bound to a parameter
class Choice : public juce::Component
{
public:
  Choice(UiContext&, int paramId, const juce::String& label);
  void resized() override;
  void paint(juce::Graphics&) override;
  void rebind(int paramId);
  juce::ComboBox& combo() { return box; }

private:
  UiContext& ui;
  juce::String label;
  juce::ComboBox box;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

// Framed panel section with a silk-screen title
class Section : public juce::Component
{
public:
  explicit Section(const juce::String& t) : title(t) {}
  void paint(juce::Graphics&) override;
  juce::Rectangle<int> inner() const { return getLocalBounds().reduced(5).withTrimmedTop(16); }
  void resized() override
  {
    if (layout) layout(*this);
  }
  void setTitle(const juce::String& t)
  {
    if (t == title) return;
    title = t;
    repaint();
  }
  std::function<void(Section&)> layout;
  juce::String title;
};

// Dialog drawn inside the plug-in window (separate dialog windows tend to open
// behind plug-in windows in DAWs, or lose the keyboard to the host).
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
  const krypt::LiveState* live = nullptr;

private:
  juce::String line1{"KRYPT"}, line2;
};

// small flat button with a callback (no parameter)
juce::TextButton* styleButton(juce::TextButton& b, const juce::String& tip);

} // namespace gui
