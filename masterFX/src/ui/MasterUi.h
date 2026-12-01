// MasterFX editor widgets - RNODE look shared with evoPlugin / metaSynth: dark
// flat panels, neon pink accent, cyan for what moves (meters, live values).
#pragma once

#include <functional>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace mfxui
{

namespace col
{
const juce::Colour accent{0xffff2d8a}; // RNODE pink
const juce::Colour mod{0xff2de2ff};    // live movement (cyan)
const juce::Colour warm{0xffffa040};   // transistor heat / clipping
const juce::Colour bg{0xff09090d};
const juce::Colour face{0xff111117};
const juce::Colour faceDark{0xff18181f};
const juce::Colour line{0xff272733};
const juce::Colour text{0xffecebf3};
const juce::Colour dim{0xff7a7a8c};
const juce::Colour ledBg{0xff0c0c11};
} // namespace col

juce::Font uiFont(float size, bool bold = true);
juce::Font monoFont(float size, bool bold = false);

class MasterLook : public juce::LookAndFeel_V4
{
public:
  MasterLook();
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

struct UiContext
{
  MasterProcessor& proc;
  std::function<void(const juce::String&, const juce::String&)> show; // header screen
};

// ---------------------------------------------------------------------------
// Rotary knob: label, dial, LED readout. Works for continuous and stepped
// (choice) parameters. Double-click: default value.
class Knob : public juce::Component
{
public:
  Knob(UiContext&, int paramId, const juce::String& label, bool stepped = false);
  void resized() override;
  void paint(juce::Graphics&) override;
  void update();
  float heat = -1.f; // >= 0: draws the transistor heat LED next to the label

private:
  UiContext& ui;
  int paramId;
  juce::String label;
  juce::Slider slider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
  juce::String lastText;
};

// Labelled pill switch bound to a bool / two-way parameter
class Switch : public juce::Component
{
public:
  Switch(UiContext&, int paramId, const juce::String& label);
  void resized() override;

private:
  juce::ToggleButton button;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};

// Framed section with a silk-screen title (and optional IN switch in the bar)
class Section : public juce::Component
{
public:
  Section(const juce::String& t, const juce::String& sub = {}) : title(t), subtitle(sub) {}
  void paint(juce::Graphics&) override;
  juce::Rectangle<int> inner() const { return getLocalBounds().reduced(8).withTrimmedTop(26); }
  juce::Rectangle<int> titleSwitchArea() const { return {getWidth() - 78, 4, 72, 20}; }
  void resized() override
  {
    if (layout) layout(*this);
  }
  std::function<void(Section&)> layout;
  juce::String title, subtitle;
};

// Gain reduction meter: moving coil, 0 dB at the right, 20 dB at the left,
// ballistics of a damped needle.
class GrMeter : public juce::Component
{
public:
  void paint(juce::Graphics&) override;
  void setValue(float grDb, float dt);

private:
  float needle = 0.f, velocity = 0.f, shownPeak = 0.f;
};

// Static transfer curve of the compressor (82E26 loop steady state) with the
// live detector level.
class TransferView : public juce::Component
{
public:
  explicit TransferView(UiContext& u) : ui(u) {}
  void paint(juce::Graphics&) override;
  void setLevel(float levelDb);

private:
  UiContext& ui;
  float level = -120.f;
};

// Peak meters: IN L/R and OUT L/R, dBFS, ceiling mark, clip LED.
class LevelMeters : public juce::Component
{
public:
  void paint(juce::Graphics&) override;
  void setValues(float inL, float inR, float outL, float outR, float clipDb, float ceilingDb, float dt);

private:
  float v[4]{}, hold[4]{}, holdTime[4]{};
  float clip = 0.f, ceiling = -0.3f;
};

// Header screen: two lines of text
class LedDisplay : public juce::Component
{
public:
  void paint(juce::Graphics&) override;
  void setText(const juce::String& l1, const juce::String& l2);

private:
  juce::String line1{"MASTER"}, line2;
};

} // namespace mfxui
