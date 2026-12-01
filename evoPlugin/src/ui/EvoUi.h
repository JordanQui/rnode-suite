// EvoPlugin editor widgets - RNODE look: dark flat panels, neon pink accent
// (the RNODE pink), cyan for modulation, live visualisations.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/EvolverEngine.h"
#include "dsp/Params.h"

namespace evoui
{

namespace col
{
// brand colour: change it here to retune the whole interface
const juce::Colour accent{0xffff2d8a}; // RNODE pink
const juce::Colour mod{0xff2de2ff};    // modulation (cyan)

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

juce::Font uiFont(float size, bool bold = true);  // labels (spaced capitals)
juce::Font monoFont(float size, bool bold = false); // values / screens

// ---------------------------------------------------------------------------
class EvoLook : public juce::LookAndFeel_V4
{
public:
  EvoLook();
  void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end,
                        juce::Slider&) override;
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
  const evo::LiveState& live;
  std::function<void(const juce::String&, const juce::String&)> show; // LED display

  juce::RangedAudioParameter* param(int id) const;
  int get(int id) const;
  void set(int id, int value) const;
};

// A modulation route of the Evolver (fixed routings + the 4 mod slots)
struct Route
{
  int source = 0;      // evo::Source
  float amount = 0.f;  // -1..1
  int dest = 0;        // evo::Dest
  juce::String name;   // where it is programmed
  std::function<void()> remove;
};
std::vector<Route> allRoutes(const UiContext&);
bool isBipolarSource(int s);

// ---------------------------------------------------------------------------
class KnobSlider : public juce::Slider
{
public:
  std::function<void()> onRightClick;
  std::function<void(bool)> onHover;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseEnter(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
};

// Rotary knob with LED value readout and a modulation point:
// amber arc = modulation range of every route aimed at this control,
// amber dot = live modulated value of the last played voice.
class EvoKnob : public juce::Component, public juce::SettableTooltipClient
{
public:
  EvoKnob(UiContext&, int paramId, const juce::String& label, std::vector<int> dests = {});
  void resized() override;
  void paint(juce::Graphics&) override;
  void paintOverChildren(juce::Graphics&) override;
  void updateMod();
  bool isModulatable() const { return !dests.empty(); }
  // optional value readout (e.g. a shape whose meaning depends on a mode)
  std::function<juce::String(int)> textFn;
  juce::String valueText() const;

private:
  void showModMenu();
  void showValue();

  UiContext& ui;
  int paramId;
  juce::String label;
  std::vector<int> dests;
  KnobSlider slider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
  float modLo = 0.f, modHi = 0.f, livePos = -1.f;
  bool hasMod = false;
  juce::String lastText;
};

// Labelled dropdown bound to a parameter (sources/destinations get sections)
class EvoChoice : public juce::Component, public juce::SettableTooltipClient
{
public:
  EvoChoice(UiContext&, int paramId, const juce::String& label);
  void resized() override;
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
  juce::String label;
  juce::ComboBox box;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

class EvoToggle : public juce::Component
{
public:
  EvoToggle(UiContext&, int paramId, const juce::String& label);
  void resized() override;

private:
  juce::ToggleButton button;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};

// Framed panel section with a silk-screen title
class Section : public juce::Component
{
public:
  explicit Section(const juce::String& title) : title(title) {}
  void paint(juce::Graphics&) override;
  juce::Rectangle<int> inner() const { return getLocalBounds().reduced(6).withTrimmedTop(18); }
  void resized() override { if (layout) layout(*this); }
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
  const evo::LiveState* live = nullptr;

private:
  juce::String line1{"EVO"}, line2;
};

// Envelope shape drawn from its parameters, with the live level
class EnvGraph : public juce::Component
{
public:
  // delayId < 0: no delay segment. liveIndex: 0 filter, 1 amp, 2 env 3
  EnvGraph(UiContext& u, int delayId, int a, int d, int s, int r, int liveIndex)
      : ui(u), ids{delayId, a, d, s, r}, liveIndex(liveIndex) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
  int ids[5];
  int liveIndex;
};

// LFO waveform with its live output
class LfoGraph : public juce::Component
{
public:
  LfoGraph(UiContext& u, int shapeId, int amtId, int morphId, int symId, int index)
      : ui(u), shapeId(shapeId), amtId(amtId), morphId(morphId), symId(symId), index(index)
  {
    setInterceptsMouseClicks(false, false);
  }
  void paint(juce::Graphics&) override;

private:
  UiContext& ui;
  int shapeId, amtId, morphId, symId, index;
};

// Overview of all programmed modulations
class RouteList : public juce::Component
{
public:
  explicit RouteList(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;
  void refresh();

private:
  UiContext& ui;
  juce::StringArray lines;
};

} // namespace evoui
