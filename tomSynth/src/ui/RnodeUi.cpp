#include "RnodeUi.h"

namespace rnui
{

using namespace juce;

// ===========================================================================
// Look and feel (shared with EvoPlugin)
// ===========================================================================

Font uiFont(float size, bool bold)
{
  return FontOptions(size, bold ? Font::bold : Font::plain).withKerningFactor(0.06f);
}

Font monoFont(float size, bool bold)
{
  return FontOptions(Font::getDefaultMonospacedFontName(), size, bold ? Font::bold : Font::plain);
}

RnodeLook::RnodeLook()
{
  setColour(ComboBox::backgroundColourId, col::faceDark);
  setColour(ComboBox::textColourId, col::text);
  setColour(ComboBox::outlineColourId, col::line);
  setColour(ComboBox::arrowColourId, col::accent);
  setColour(PopupMenu::backgroundColourId, Colour(0xf2131319));
  setColour(PopupMenu::textColourId, col::text);
  setColour(PopupMenu::headerTextColourId, col::accent);
  setColour(PopupMenu::highlightedBackgroundColourId, col::accent.withAlpha(0.85f));
  setColour(PopupMenu::highlightedTextColourId, Colours::white);
  setColour(TextButton::buttonColourId, col::faceDark);
  setColour(TextButton::buttonOnColourId, col::accent);
  setColour(TextButton::textColourOffId, col::text.withAlpha(0.85f));
  setColour(TextButton::textColourOnId, col::accent);
  setColour(ToggleButton::textColourId, col::text);
  setColour(TooltipWindow::backgroundColourId, Colour(0xf0131319));
  setColour(TooltipWindow::textColourId, col::text);
  setColour(TooltipWindow::outlineColourId, col::accent.withAlpha(0.6f));
  setColour(Label::textColourId, col::text);
}

// flat dial: hairline track, glowing pink value arc, dark cap with a pointer
void RnodeLook::drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                               Slider& s)
{
  const auto bounds = Rectangle<float>(float(x), float(y), float(w), float(h)).reduced(4.f);
  const float r = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
  const auto c = bounds.getCentre();
  const float ang = start + pos * (end - start);
  const float ar = r - 2.f;

  Path track;
  track.addCentredArc(c.x, c.y, ar, ar, 0.f, start, end, true);
  g.setColour(Colour(0xff23232e));
  g.strokePath(track, PathStrokeType(3.f, PathStrokeType::curved, PathStrokeType::rounded));

  // value arc (from the centre for bipolar parameters), with a soft glow
  const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
  const float from = bipolar ? start + float((0.0 - s.getMinimum()) / (s.getMaximum() - s.getMinimum())) * (end - start)
                             : start;
  // arc colour: the accent, or the colour given to this dial (depth dials)
  const Colour arc = s.isColourSpecified(Slider::rotarySliderFillColourId) ? s.findColour(Slider::rotarySliderFillColourId)
                                                                           : col::accent;
  const bool small = r < 16.f;
  if (std::abs(ang - from) > 0.001f)
  {
    Path val;
    val.addCentredArc(c.x, c.y, ar, ar, 0.f, std::min(from, ang), std::max(from, ang), true);
    g.setColour(arc.withAlpha(0.18f));
    g.strokePath(val, PathStrokeType(small ? 5.f : 8.f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour(arc);
    g.strokePath(val, PathStrokeType(small ? 2.2f : 3.f, PathStrokeType::curved, PathStrokeType::rounded));
  }

  // cap
  const float kr = r * 0.6f;
  g.setGradientFill(ColourGradient(Colour(0xff22222c), c.x, c.y - kr, Colour(0xff121218), c.x, c.y + kr, false));
  g.fillEllipse(c.x - kr, c.y - kr, kr * 2.f, kr * 2.f);
  g.setColour(Colour(0xff2c2c3a));
  g.drawEllipse(c.x - kr, c.y - kr, kr * 2.f, kr * 2.f, 1.f);
  // pointer
  Path ptr;
  ptr.addRoundedRectangle(-1.1f, -kr + 2.f, 2.2f, kr * 0.5f, 1.1f);
  g.setColour(s.isMouseOverOrDragging() ? arc : col::text);
  g.fillPath(ptr, AffineTransform::rotation(ang).translated(c.x, c.y));
}

void RnodeLook::drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
{
  const auto r = Rectangle<float>(0.f, 0.f, float(w), float(h)).reduced(0.5f);
  const bool hot = box.isMouseOver(true) || box.isPopupActive();
  g.setColour(col::faceDark);
  g.fillRoundedRectangle(r, 4.f);
  g.setColour(hot ? col::accent.withAlpha(0.8f) : col::line);
  g.drawRoundedRectangle(r, 4.f, 1.f);
  // chevron
  Path chev;
  const float ax = float(w) - 11.f, ay = float(h) * 0.5f;
  chev.startNewSubPath(ax - 3.5f, ay - 1.8f);
  chev.lineTo(ax, ay + 1.8f);
  chev.lineTo(ax + 3.5f, ay - 1.8f);
  g.setColour(col::accent);
  g.strokePath(chev, PathStrokeType(1.6f, PathStrokeType::curved, PathStrokeType::rounded));
}

Font RnodeLook::getComboBoxFont(ComboBox&) { return FontOptions(12.f); }

void RnodeLook::positionComboBoxText(ComboBox& box, Label& label)
{
  label.setBounds(6, 0, box.getWidth() - 22, box.getHeight());
  label.setFont(getComboBoxFont(box));
}

// pill switch
void RnodeLook::drawToggleButton(Graphics& g, ToggleButton& b, bool highlighted, bool)
{
  const auto r = b.getLocalBounds().toFloat();
  const bool on = b.getToggleState();
  const auto sw = Rectangle<float>(3.f, r.getCentreY() - 6.f, 24.f, 12.f);
  if (on)
  {
    g.setColour(col::accent.withAlpha(0.25f));
    g.fillRoundedRectangle(sw.expanded(2.f), 8.f);
  }
  g.setColour(on ? col::accent : col::faceDark);
  g.fillRoundedRectangle(sw, 6.f);
  g.setColour(on ? col::accent : (highlighted ? col::accent.withAlpha(0.6f) : col::line.brighter(0.3f)));
  g.drawRoundedRectangle(sw, 6.f, 1.f);
  const float dx = on ? sw.getRight() - 10.f : sw.getX() + 2.f;
  g.setColour(on ? Colours::white : col::dim);
  g.fillEllipse(dx, sw.getY() + 2.f, 8.f, 8.f);
  g.setColour(on ? col::text : col::dim.brighter(0.2f));
  g.setFont(uiFont(10.f));
  g.drawText(b.getButtonText(), r.withTrimmedLeft(33.f), Justification::centredLeft);
}

void RnodeLook::drawButtonBackground(Graphics& g, Button& b, const Colour&, bool highlighted, bool down)
{
  const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
  const bool on = b.getToggleState();
  g.setColour(on ? col::accent.withAlpha(0.16f) : (down ? col::accent.withAlpha(0.25f) : col::faceDark));
  g.fillRoundedRectangle(r, 4.f);
  g.setColour(on || highlighted ? col::accent.withAlpha(on ? 1.f : 0.7f) : col::line.brighter(0.15f));
  g.drawRoundedRectangle(r, 4.f, 1.f);
}

void RnodeLook::drawPopupMenuBackground(Graphics& g, int w, int h)
{
  g.fillAll(findColour(PopupMenu::backgroundColourId));
  g.setColour(col::accent.withAlpha(0.5f));
  g.drawRect(0, 0, w, h, 1);
}

Font RnodeLook::getPopupMenuFont() { return FontOptions(13.f); }
Font RnodeLook::getTextButtonFont(TextButton&, int h) { return uiFont(std::min(12.f, float(h) * 0.5f)); }

// vertical fader: engraved slot with a 0..10 scale, flat
// cap with a pink index line, the travel below the cap lit in pink
void RnodeLook::drawLinearSlider(Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                 Slider::SliderStyle style, Slider& s)
{
  if (style != Slider::LinearVertical)
  {
    LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, 0.f, 0.f, style, s);
    return;
  }
  const auto r = Rectangle<float>(float(x), float(y), float(w), float(h));
  const float cx = r.getCentreX();
  const float capH = 18.f;
  const float top = r.getY() + capH * 0.5f, bottom = r.getBottom() - capH * 0.5f;
  // scale: 11 ticks, 0 / 5 / 10 longer
  for (int i = 0; i <= 10; ++i)
  {
    const float ty = bottom - (bottom - top) * float(i) / 10.f;
    const bool major = i % 5 == 0;
    g.setColour(major ? col::dim : col::line.brighter(0.3f));
    const float len = major ? 9.f : 5.f;
    g.fillRect(cx - 12.f - len, ty - 0.5f, len, 1.f);
    g.fillRect(cx + 12.f, ty - 0.5f, len, 1.f);
  }
  // slot
  const auto slot = Rectangle<float>(cx - 2.5f, top, 5.f, bottom - top);
  g.setColour(Colour(0xff050507));
  g.fillRoundedRectangle(slot, 2.5f);
  g.setColour(col::line);
  g.drawRoundedRectangle(slot, 2.5f, 1.f);
  // lit travel
  const float capY = pos;
  g.setColour(col::accent.withAlpha(0.18f));
  g.fillRoundedRectangle(Rectangle<float>(cx - 4.f, capY, 8.f, bottom - capY + 2.f), 4.f);
  g.setColour(col::accent);
  g.fillRoundedRectangle(Rectangle<float>(cx - 1.5f, capY, 3.f, bottom - capY), 1.5f);
  // cap
  const auto cap = Rectangle<float>(cx - 15.f, capY - capH * 0.5f, 30.f, capH);
  g.setColour(Colours::black.withAlpha(0.5f));
  g.fillRoundedRectangle(cap.translated(0.f, 2.f), 3.f);
  g.setGradientFill(ColourGradient(Colour(0xff2a2a35), 0.f, cap.getY(), Colour(0xff15151b), 0.f, cap.getBottom(), false));
  g.fillRoundedRectangle(cap, 3.f);
  g.setColour(s.isMouseOverOrDragging() ? col::accent : Colour(0xff34343f));
  g.drawRoundedRectangle(cap, 3.f, 1.f);
  g.setColour(s.isMouseOverOrDragging() ? Colours::white : col::accent);
  g.fillRect(cap.getX() + 4.f, cap.getCentreY() - 1.f, cap.getWidth() - 8.f, 2.f);
}

// ===========================================================================
// Context
// ===========================================================================

RangedAudioParameter* UiContext::param(int id) const { return apvts.getParameter(tom::paramDefs()[size_t(id)].id); }

tom::Real UiContext::get(int id) const
{
  const auto& d = tom::paramDefs()[size_t(id)];
  if (auto* p = param(id))
  {
    const tom::Real v = p->convertFrom0to1(p->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

void UiContext::set(int id, tom::Real value) const
{
  const auto& d = tom::paramDefs()[size_t(id)];
  if (auto* p = param(id))
  {
    p->beginChangeGesture();
    p->setValueNotifyingHost(p->convertTo0to1(float(d.isChoice() ? value - d.min : value)));
    p->endChangeGesture();
  }
}

String UiContext::text(int id) const
{
  if (tom::isSlot(id)) return tom::slotText(geti(tom::engine), id - tom::p1, get(id));
  return tom::valueToText(tom::paramDefs()[size_t(id)], get(id));
}

// ===========================================================================
// Knob / fader
// ===========================================================================

void DragSlider::mouseEnter(const MouseEvent& e)
{
  Slider::mouseEnter(e);
  if (onHover) onHover(true);
}
void DragSlider::mouseExit(const MouseEvent& e)
{
  Slider::mouseExit(e);
  if (onHover) onHover(false);
}

static void setupSlider(UiContext& ui, int id, DragSlider& s)
{
  const auto& d = tom::paramDefs()[size_t(id)];
  s.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
  s.setPopupMenuEnabled(false);
  // shift = fine adjustment (velocity mode), double click = default
  s.setVelocityModeParameters(0.25, 1, 0.0, true, ModifierKeys::shiftModifier);
  s.setDoubleClickReturnValue(true, double(d.def));
  juce::ignoreUnused(ui);
}

Knob::Knob(UiContext& u, int id, const String& l) : ui(u), paramId(id), label(l)
{
  slider.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  slider.setRotaryParameters(MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
  slider.setMouseDragSensitivity(220);
  setupSlider(ui, id, slider);
  addAndMakeVisible(slider);
  att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(ui.apvts, tom::paramDefs()[size_t(id)].id,
                                                                         slider);
  slider.onValueChange = [this] {
    showValue();
    repaint();
  };
  slider.onHover = [this](bool in) {
    if (in) showValue();
  };
}

void Knob::showValue()
{
  if (ui.show) ui.show(String(tom::paramDefs()[size_t(paramId)].name).toUpperCase(), ui.text(paramId));
}

void Knob::refresh()
{
  const auto t = ui.text(paramId);
  if (t != lastText)
  {
    lastText = t;
    repaint();
  }
}

void Knob::resized()
{
  auto r = getLocalBounds();
  if (label.isNotEmpty()) r.removeFromTop(13);
  r.removeFromBottom(15);
  const int s = std::min(r.getWidth(), r.getHeight());
  slider.setBounds(r.withSizeKeepingCentre(s, s));
}

void Knob::paint(Graphics& g)
{
  auto r = getLocalBounds();
  const bool hot = slider.isMouseOverOrDragging();
  if (label.isNotEmpty())
  {
    g.setColour(hot ? col::text : col::dim.brighter(0.35f));
    g.setFont(uiFont(9.5f));
    g.drawFittedText(label.toUpperCase(), r.removeFromTop(13), Justification::centred, 1);
  }
  g.setColour(hot ? col::accent : col::text.withAlpha(0.8f));
  g.setFont(monoFont(10.5f, true));
  g.drawFittedText(ui.text(paramId), r.removeFromBottom(14).reduced(1, 0), Justification::centred, 1);
}

Fader::Fader(UiContext& u, int id, const String& l) : ui(u), paramId(id), label(l)
{
  slider.setSliderStyle(Slider::LinearVertical);
  slider.setMouseDragSensitivity(200);
  setupSlider(ui, id, slider);
  addAndMakeVisible(slider);
  att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(ui.apvts, tom::paramDefs()[size_t(id)].id,
                                                                         slider);
  slider.onValueChange = [this] {
    showValue();
    repaint();
  };
  slider.onHover = [this](bool in) {
    if (in) showValue();
  };
}

void Fader::showValue()
{
  if (ui.show)
    ui.show(String(tom::paramDefs()[size_t(paramId)].name).toUpperCase(),
            String(slider.getValue(), 2) + "   " + ui.text(paramId));
}

void Fader::refresh()
{
  const auto t = ui.text(paramId);
  if (t != lastText)
  {
    lastText = t;
    repaint();
  }
}

void Fader::resized()
{
  auto r = getLocalBounds();
  r.removeFromTop(16);
  r.removeFromBottom(18);
  slider.setBounds(r.withSizeKeepingCentre(std::min(r.getWidth(), 62), r.getHeight()));
}

void Fader::paint(Graphics& g)
{
  auto r = getLocalBounds();
  const bool hot = slider.isMouseOverOrDragging();
  g.setColour(hot ? col::text : col::dim.brighter(0.45f));
  g.setFont(uiFont(10.f));
  g.drawFittedText(label.toUpperCase(), r.removeFromTop(14), Justification::centred, 1);
  g.setColour(hot ? col::accent : col::text.withAlpha(0.85f));
  g.setFont(monoFont(10.5f, true));
  g.drawFittedText(ui.text(paramId), r.removeFromBottom(15), Justification::centred, 1);
}

// ===========================================================================
// Choice / toggle / section
// ===========================================================================

Choice::Choice(UiContext& u, int id, const String& l) : label(l)
{
  const auto& def = tom::paramDefs()[size_t(id)];
  int item = 1;
  for (const auto& s : tom::choiceLabels(def)) box.addItem(s, item++);
  addAndMakeVisible(box);
  att = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(u.apvts, def.id, box);
}

void Choice::resized()
{
  auto r = getLocalBounds();
  if (label.isNotEmpty()) r.removeFromTop(13);
  box.setBounds(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 22)));
}

void Choice::paint(Graphics& g)
{
  if (label.isEmpty()) return;
  g.setColour(col::dim.brighter(0.35f));
  g.setFont(uiFont(9.5f));
  g.drawFittedText(label.toUpperCase(), getLocalBounds().removeFromTop(13), Justification::centred, 1);
}

Toggle::Toggle(UiContext& u, int id, const String& l)
{
  button.setButtonText(l.toUpperCase());
  addAndMakeVisible(button);
  att = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(u.apvts, tom::paramDefs()[size_t(id)].id,
                                                                         button);
}

void Toggle::resized() { button.setBounds(getLocalBounds().withSizeKeepingCentre(getWidth(), 22)); }

void Section::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(2.f);
  g.setGradientFill(ColourGradient(col::face.brighter(0.04f), 0.f, r.getY(), col::face, 0.f, r.getBottom(), false));
  g.fillRoundedRectangle(r, 6.f);
  g.setColour(col::line);
  g.drawRoundedRectangle(r, 6.f, 1.f);
  // title: pink tick + spaced capitals, hairline to the right
  const auto head = Rectangle<float>(r.getX() + 10.f, r.getY() + 5.f, r.getWidth() - 20.f, 12.f);
  g.setColour(col::accent);
  g.fillRoundedRectangle(head.getX(), head.getCentreY() - 4.f, 3.f, 8.f, 1.5f);
  g.setFont(uiFont(10.f));
  const auto f = g.getCurrentFont();
  const float tw = float(GlyphArrangement::getStringWidthInt(f, title)) * 1.08f + 4.f;
  g.setColour(col::text);
  g.drawText(title, head.withTrimmedLeft(8.f), Justification::centredLeft);
  if (head.getWidth() > tw + 30.f)
  {
    g.setColour(col::line);
    g.drawHorizontalLine(int(head.getCentreY()), head.getX() + 16.f + tw, head.getRight());
  }
}

// ===========================================================================
// Inline dialog
// ===========================================================================

InlineDialog::InlineDialog()
{
  setVisible(false);
  setWantsKeyboardFocus(true);
  editor.setFont(monoFont(16.f, true));
  editor.setColour(TextEditor::backgroundColourId, col::ledBg);
  editor.setColour(TextEditor::textColourId, col::led);
  editor.setColour(TextEditor::highlightColourId, col::led.withAlpha(0.35f));
  editor.setColour(TextEditor::outlineColourId, col::line.withAlpha(0.5f));
  editor.setColour(TextEditor::focusedOutlineColourId, col::led);
  editor.setColour(CaretComponent::caretColourId, col::led);
  editor.setSelectAllWhenFocused(true);
  editor.onReturnKey = [this] { accept(); };
  editor.onEscapeKey = [this] { close(); };
  editor.onTextChange = [this] { repaint(); };
  ok.onClick = [this] { accept(); };
  cancel.onClick = [this] { close(); };
  addChildComponent(editor);
  addAndMakeVisible(ok);
  addAndMakeVisible(cancel);
}

void InlineDialog::showConfirm(const String& t, const String& m, const String& okText, std::function<void()> onOk)
{
  title = t;
  message = m;
  withText = false;
  confirmCb = std::move(onOk);
  textCb = nullptr;
  hintCb = nullptr;
  ok.setButtonText(okText);
  editor.setVisible(false);
  setVisible(true);
  toFront(true);
  resized();
  grabKeyboardFocus();
}

void InlineDialog::showTextInput(const String& t, const String& initial, const String& okText,
                                 std::function<String(const String&)> hint, std::function<void(String)> onOk)
{
  title = t;
  message = {};
  withText = true;
  textCb = std::move(onOk);
  hintCb = std::move(hint);
  confirmCb = nullptr;
  ok.setButtonText(okText);
  editor.setText(initial, false);
  editor.setVisible(true);
  setVisible(true);
  toFront(true);
  resized();
  editor.grabKeyboardFocus();
  editor.selectAll();
}

void InlineDialog::close() { setVisible(false); }

void InlineDialog::accept()
{
  if (withText)
  {
    const auto text = editor.getText().trim();
    if (text.isEmpty()) return;
    close();
    if (textCb) textCb(text);
  }
  else
  {
    close();
    if (confirmCb) confirmCb();
  }
}

bool InlineDialog::keyPressed(const KeyPress& k)
{
  if (k == KeyPress::escapeKey) { close(); return true; }
  if (k == KeyPress::returnKey) { accept(); return true; }
  return false;
}

Rectangle<int> InlineDialog::panel() const { return getLocalBounds().withSizeKeepingCentre(460, 170); }

void InlineDialog::resized()
{
  auto r = panel().reduced(18);
  r.removeFromTop(30);
  if (withText) editor.setBounds(r.removeFromTop(32));
  auto buttons = r.removeFromBottom(28);
  cancel.setBounds(buttons.removeFromRight(110));
  buttons.removeFromRight(8);
  ok.setBounds(buttons.removeFromRight(130));
}

void InlineDialog::paint(Graphics& g)
{
  g.fillAll(Colours::black.withAlpha(0.65f));
  const auto p = panel().toFloat();
  g.setColour(col::accent.withAlpha(0.12f));
  g.fillRoundedRectangle(p.expanded(6.f), 10.f);
  g.setColour(col::face);
  g.fillRoundedRectangle(p, 8.f);
  g.setColour(col::accent.withAlpha(0.8f));
  g.drawRoundedRectangle(p, 8.f, 1.2f);
  auto r = panel().reduced(18);
  g.setColour(col::text);
  g.setFont(uiFont(14.f));
  g.drawText(title, r.removeFromTop(26), Justification::centredLeft);
  String info = message;
  if (withText && hintCb) info = hintCb(editor.getText().trim());
  if (info.isNotEmpty())
  {
    if (withText) r.removeFromTop(36);
    g.setColour(withText ? col::mod : col::text);
    g.setFont(FontOptions(13.f));
    g.drawFittedText(info, r.removeFromTop(40), Justification::topLeft, 2);
  }
}

// ===========================================================================
// LED display
// ===========================================================================

void LedDisplay::setText(const String& l1, const String& l2)
{
  if (l1 == line1 && l2 == line2) return;
  line1 = l1;
  line2 = l2;
  repaint();
}

void LedDisplay::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 6.f);
  // faint grid
  g.setColour(col::accent.withAlpha(0.05f));
  for (float x = r.getX() + 12.f; x < r.getRight(); x += 12.f) g.drawVerticalLine(int(x), r.getY() + 2.f, r.getBottom() - 2.f);
  for (float y = r.getY() + 8.f; y < r.getBottom(); y += 12.f) g.drawHorizontalLine(int(y), r.getX() + 2.f, r.getRight() - 2.f);

  // oscilloscope of the output (triggered on a rising zero crossing)
  if (live != nullptr)
  {
    constexpr int N = tom::LiveState::kScopeSize;
    const int pos = live->scopePos.load(std::memory_order_relaxed);
    float buf[N];
    for (int i = 0; i < N; ++i) buf[i] = live->scope[size_t((pos + i) & (N - 1))].load(std::memory_order_relaxed);
    const int span = N / 2;
    int start = 0;
    for (int i = 1; i < N - span; ++i)
      if (buf[i - 1] <= 0.f && buf[i] > 0.f)
      {
        start = i;
        break;
      }
    float peak = 0.f;
    for (int i = 0; i < span; ++i) peak = std::max(peak, std::abs(buf[start + i]));
    const float gain = peak > 1e-4f ? std::min(0.9f / peak, 30.f) : 1.f; // auto scale
    const auto area = r.reduced(4.f, 8.f);
    Path p;
    for (int i = 0; i < span; ++i)
    {
      const float px = area.getX() + area.getWidth() * float(i) / float(span - 1);
      const float py = area.getCentreY() - buf[start + i] * gain * area.getHeight() * 0.5f;
      if (i == 0) p.startNewSubPath(px, py);
      else p.lineTo(px, py);
    }
    const float a = peak > 1e-4f ? 1.f : 0.25f;
    g.setColour(col::accent.withAlpha(0.12f * a));
    g.strokePath(p, PathStrokeType(5.f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour(col::accent.withAlpha(0.5f * a));
    g.strokePath(p, PathStrokeType(1.3f, PathStrokeType::curved, PathStrokeType::rounded));
  }

  auto t = getLocalBounds().reduced(12, 6);
  g.setColour(col::text);
  g.setFont(monoFont(15.f, true));
  g.drawFittedText(line1, t.removeFromTop(t.getHeight() / 2), Justification::centredLeft, 1);
  g.setColour(col::accent);
  g.setFont(monoFont(12.5f));
  g.drawFittedText(line2, t, Justification::centredLeft, 1);
  g.setColour(col::accent.withAlpha(0.35f));
  g.drawRoundedRectangle(r, 6.f, 1.f);
}

} // namespace rnui
