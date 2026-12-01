// MetaSynth editor widgets - RNODE look shared with evoPlugin: dark flat
// panels, neon pink accent, cyan for what moves (curves playing, live
// values), live visualisations. Vertical faders like the Metaphysical
// Function; under every fader an icon shows its drawn curve, clicking it
// opens the curve editor.
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace metaui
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
class MetaLook : public juce::LookAndFeel_V4
{
public:
  MetaLook();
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
  MetaProcessor& proc;
  std::function<void(const juce::String&, const juce::String&)> show; // LED display
  std::function<void(int)> openCurve;                                 // curve editor of a fader

  juce::RangedAudioParameter* param(int id) const { return proc.param(id); }
  float get(int id) const { return proc.get(id); }
  void set(int id, float v) const { proc.set(id, v); }
  const meta::LiveState& live() const { return proc.live(); }
  int curveMode(int f) const { return juce::roundToInt(get(meta::curveParam(f, meta::kCurveMode))); }
};

// draws a curve in a rectangle (used by the icons and the editor)
juce::Path curvePath(const meta::CurvePoints& pts, juce::Rectangle<float> r, int resolution = 0);

// normalised range covered by a fader's curve, after mode and depth
void curveRange(const UiContext&, int fader, float& lo, float& hi);

// ---------------------------------------------------------------------------
// Icon representing a fader's curve. Click: opens the curve editor.
class CurveIcon : public juce::Component, public juce::SettableTooltipClient
{
public:
  CurveIcon(UiContext&, int fader);
  void paint(juce::Graphics&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseEnter(const juce::MouseEvent&) override { repaint(); }
  void mouseExit(const juce::MouseEvent&) override { repaint(); }
  void update(); // live phase / shape changes

private:
  UiContext& ui;
  int fader;
  int shownVersion = -1, shownMode = -1;
  float shownPhase = -1.f;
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

// Vertical fader: label, slider, LED readout, curve icon, and an optional
// toggle under it (KEY / DRONE of the pitch matrix).
class Fader : public juce::Component
{
public:
  Fader(UiContext&, int fader, const juce::String& label, int toggleParam = -1);
  void resized() override;
  void paint(juce::Graphics&) override;
  void paintOverChildren(juce::Graphics&) override;
  void update();
  int faderId() const { return fader; }
  void setTooltip(const juce::String& t) { slider.setTooltip(t); }

private:
  void showValue();
  UiContext& ui;
  int fader;
  juce::String label;
  FaderSlider slider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
  CurveIcon icon;
  juce::ToggleButton toggle;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> toggleAtt;
  float liveNorm = -1.f, rangeLo = 0.f, rangeHi = 0.f;
  bool active = false;
  juce::String lastText;
};

// ---------------------------------------------------------------------------
// Rotary knob with LED readout
class Knob : public juce::Component
{
public:
  Knob(UiContext&, int paramId, const juce::String& label);
  void resized() override;
  void paint(juce::Graphics&) override;
  void update();
  void rebind(int paramId); // the curve editor follows the selected fader

private:
  void showValue();
  UiContext& ui;
  int paramId;
  juce::String label;
  FaderSlider slider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
  juce::String lastText;
};

// Labelled dropdown bound to a parameter
class Choice : public juce::Component
{
public:
  Choice(UiContext&, int paramId, const juce::String& label);
  void resized() override;
  void paint(juce::Graphics&) override;
  void rebind(int paramId);
  void setTooltip(const juce::String& t) { box.setTooltip(t); }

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
  const meta::LiveState* live = nullptr;

private:
  juce::String line1{"META"}, line2;
};

} // namespace metaui
