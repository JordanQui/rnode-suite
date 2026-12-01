#include "MetaUi.h"

namespace metaui
{

using namespace juce;

// ===========================================================================
// Look and feel (RNODE, same as evoPlugin)
// ===========================================================================

Font uiFont(float size, bool bold) { return FontOptions(size, bold ? Font::bold : Font::plain).withKerningFactor(0.06f); }

Font monoFont(float size, bool bold)
{
  return FontOptions(Font::getDefaultMonospacedFontName(), size, bold ? Font::bold : Font::plain);
}

MetaLook::MetaLook()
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
void MetaLook::drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider& s)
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

  const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
  const float from = bipolar ? start + float((0.0 - s.getMinimum()) / (s.getMaximum() - s.getMinimum())) * (end - start)
                             : start;
  if (std::abs(ang - from) > 0.001f)
  {
    Path val;
    val.addCentredArc(c.x, c.y, ar, ar, 0.f, std::min(from, ang), std::max(from, ang), true);
    g.setColour(col::accent.withAlpha(0.18f));
    g.strokePath(val, PathStrokeType(8.f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour(col::accent);
    g.strokePath(val, PathStrokeType(3.f, PathStrokeType::curved, PathStrokeType::rounded));
  }

  const float kr = r * 0.6f;
  g.setGradientFill(ColourGradient(Colour(0xff22222c), c.x, c.y - kr, Colour(0xff121218), c.x, c.y + kr, false));
  g.fillEllipse(c.x - kr, c.y - kr, kr * 2.f, kr * 2.f);
  g.setColour(Colour(0xff2c2c3a));
  g.drawEllipse(c.x - kr, c.y - kr, kr * 2.f, kr * 2.f, 1.f);
  Path ptr;
  ptr.addRoundedRectangle(-1.1f, -kr + 2.f, 2.2f, kr * 0.5f, 1.1f);
  g.setColour(s.isMouseOverOrDragging() ? col::accent : col::text);
  g.fillPath(ptr, AffineTransform::rotation(ang).translated(c.x, c.y));
}

// vertical fader: hairline scale, dark slot, glowing pink value line, flat cap
void MetaLook::drawLinearSlider(Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                Slider::SliderStyle style, Slider& s)
{
  if (style != Slider::LinearVertical)
  {
    LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, 0.f, 0.f, style, s);
    return;
  }
  const bool hot = s.isMouseOverOrDragging();
  const float cx = float(x) + float(w) * 0.5f;
  const float top = float(y), bottom = float(y + h);
  g.setColour(col::line.brighter(0.2f));
  for (int i = 0; i <= 10; ++i)
  {
    const float ty = bottom - float(i) / 10.f * (bottom - top);
    const float len = (i % 5 == 0) ? 6.f : 3.f;
    g.drawLine(cx - 8.f - len, ty, cx - 8.f, ty, 1.f);
    g.drawLine(cx + 8.f, ty, cx + 8.f + len, ty, 1.f);
  }
  g.setColour(Colour(0xff23232e));
  g.fillRoundedRectangle(cx - 2.f, top - 4.f, 4.f, bottom - top + 8.f, 2.f);

  const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
  const float from = bipolar ? float(s.getPositionOfValue(0.0)) : bottom;
  if (std::abs(from - pos) > 0.5f)
  {
    const auto v = Rectangle<float>(cx - 1.5f, std::min(from, pos), 3.f, std::abs(from - pos));
    g.setColour(col::accent.withAlpha(0.18f));
    g.fillRoundedRectangle(v.expanded(2.5f, 0.f), 3.f);
    g.setColour(col::accent);
    g.fillRoundedRectangle(v, 1.5f);
  }

  const auto cap = Rectangle<float>(26.f, 13.f).withCentre({cx, pos});
  g.setGradientFill(ColourGradient(Colour(0xff26262f), cap.getX(), cap.getY(), Colour(0xff121218), cap.getX(),
                                   cap.getBottom(), false));
  g.fillRoundedRectangle(cap, 3.f);
  g.setColour(hot ? col::accent.withAlpha(0.8f) : Colour(0xff34344a));
  g.drawRoundedRectangle(cap, 3.f, 1.f);
  g.setColour(hot ? col::accent : col::text);
  g.fillRoundedRectangle(cap.getX() + 4.f, pos - 1.f, cap.getWidth() - 8.f, 2.f, 1.f);
}

void MetaLook::drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
{
  const auto r = Rectangle<float>(0.f, 0.f, float(w), float(h)).reduced(0.5f);
  const bool hot = box.isMouseOver(true) || box.isPopupActive();
  g.setColour(col::faceDark);
  g.fillRoundedRectangle(r, 4.f);
  g.setColour(hot ? col::accent.withAlpha(0.8f) : col::line);
  g.drawRoundedRectangle(r, 4.f, 1.f);
  Path chev;
  const float ax = float(w) - 11.f, ay = float(h) * 0.5f;
  chev.startNewSubPath(ax - 3.5f, ay - 1.8f);
  chev.lineTo(ax, ay + 1.8f);
  chev.lineTo(ax + 3.5f, ay - 1.8f);
  g.setColour(col::accent);
  g.strokePath(chev, PathStrokeType(1.6f, PathStrokeType::curved, PathStrokeType::rounded));
}

Font MetaLook::getComboBoxFont(ComboBox&) { return FontOptions(12.f); }

void MetaLook::positionComboBoxText(ComboBox& box, Label& label)
{
  label.setBounds(6, 0, box.getWidth() - 22, box.getHeight());
  label.setFont(getComboBoxFont(box));
}

// pill switch
void MetaLook::drawToggleButton(Graphics& g, ToggleButton& b, bool highlighted, bool)
{
  const auto r = b.getLocalBounds().toFloat();
  const bool on = b.getToggleState();
  const bool hasText = b.getButtonText().isNotEmpty();
  const float textW = hasText ? float(GlyphArrangement::getStringWidthInt(uiFont(10.f), b.getButtonText())) * 1.1f + 6.f
                              : 0.f;
  const float x0 = std::max(2.f, r.getCentreX() - (24.f + textW) * 0.5f);
  const auto sw = Rectangle<float>(x0, r.getCentreY() - 6.f, 24.f, 12.f);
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
  if (hasText)
  {
    g.setColour(on ? col::text : col::dim.brighter(0.2f));
    g.setFont(uiFont(10.f));
    g.drawText(b.getButtonText(), Rectangle<float>(sw.getRight() + 6.f, r.getY(), textW + 4.f, r.getHeight()),
               Justification::centredLeft);
  }
}

void MetaLook::drawButtonBackground(Graphics& g, Button& b, const Colour&, bool highlighted, bool down)
{
  const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
  const bool on = b.getToggleState();
  g.setColour(on ? col::accent.withAlpha(0.16f) : (down ? col::accent.withAlpha(0.25f) : col::faceDark));
  g.fillRoundedRectangle(r, 4.f);
  g.setColour(on || highlighted ? col::accent.withAlpha(on ? 1.f : 0.7f) : col::line.brighter(0.15f));
  g.drawRoundedRectangle(r, 4.f, 1.f);
}

void MetaLook::drawPopupMenuBackground(Graphics& g, int w, int h)
{
  g.fillAll(findColour(PopupMenu::backgroundColourId));
  g.setColour(col::accent.withAlpha(0.5f));
  g.drawRect(0, 0, w, h, 1);
}

Font MetaLook::getPopupMenuFont() { return FontOptions(13.f); }
Font MetaLook::getTextButtonFont(TextButton&, int h) { return uiFont(std::min(12.f, float(h) * 0.5f)); }

// ===========================================================================
// Curve drawing helpers
// ===========================================================================

Path curvePath(const meta::CurvePoints& pts, Rectangle<float> r, int resolution)
{
  Path p;
  if (pts.empty()) return p;
  auto map = [&](float x, float y) { return Point<float>(r.getX() + x * r.getWidth(), r.getBottom() - y * r.getHeight()); };
  p.startNewSubPath(map(pts[0].x, pts[0].y));
  const int steps = resolution > 0 ? resolution : 24;
  for (size_t i = 0; i + 1 < pts.size(); ++i)
  {
    const auto& a = pts[i];
    const auto& b = pts[i + 1];
    if (std::abs(a.t) > 1e-3f && b.x > a.x)
      for (int k = 1; k < steps; ++k)
      {
        const float u = float(k) / float(steps);
        p.lineTo(map(a.x + u * (b.x - a.x), a.y + (b.y - a.y) * meta::tensionShape(u, a.t)));
      }
    p.lineTo(map(b.x, b.y));
  }
  return p;
}

void curveRange(const UiContext& ui, int f, float& lo, float& hi)
{
  const auto& pts = ui.proc.curve(f);
  float cmin = 1.f, cmax = 0.f;
  for (const auto& p : pts) // segments are monotonic: extremes are on points
  {
    cmin = std::min(cmin, p.y);
    cmax = std::max(cmax, p.y);
  }
  const auto& d = meta::paramDefs()[size_t(f)];
  const float n0 = (ui.get(f) - d.min) / (d.max - d.min);
  const float depth = jlimit(-1.f, 1.f, ui.get(meta::curveParam(f, meta::kCurveDepth)) / 100.f);
  auto map = [&](float c) {
    if (ui.curveMode(f) == meta::kModeAbsolute)
    {
      const float t = depth >= 0.f ? c : 1.f - c;
      return n0 + std::abs(depth) * (t - n0);
    }
    return n0 + depth * (c - 0.5f);
  };
  const float a = jlimit(0.f, 1.f, map(cmin)), b = jlimit(0.f, 1.f, map(cmax));
  lo = std::min(a, b);
  hi = std::max(a, b);
}

// ===========================================================================
// Curve icon
// ===========================================================================

CurveIcon::CurveIcon(UiContext& u, int f) : ui(u), fader(f)
{
  setTooltip("Draw the automation curve of " + String(meta::paramDefs()[size_t(f)].name));
  setMouseCursor(MouseCursor::PointingHandCursor);
}

void CurveIcon::mouseUp(const MouseEvent& e)
{
  if (e.mouseWasClicked() && ui.openCurve) ui.openCurve(fader);
}

void CurveIcon::update()
{
  const int v = ui.proc.curvesVersion();
  const int m = ui.curveMode(fader);
  const float ph = m != meta::kModeOff ? ui.live().phase[size_t(fader)].load(std::memory_order_relaxed) : -1.f;
  if (v != shownVersion || m != shownMode || std::abs(ph - shownPhase) > 0.004f)
  {
    shownVersion = v;
    shownMode = m;
    shownPhase = ph;
    repaint();
  }
}

void CurveIcon::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  const bool on = ui.curveMode(fader) != meta::kModeOff;
  const bool hover = isMouseOver();
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 4.f);
  g.setColour(on ? col::accent.withAlpha(hover ? 1.f : 0.6f) : (hover ? col::accent.withAlpha(0.6f) : col::line));
  g.drawRoundedRectangle(r, 4.f, 1.f);
  const auto area = r.reduced(5.f, 4.f);
  const auto path = curvePath(ui.proc.curve(fader), area, 8);
  if (on)
  {
    g.setColour(col::accent.withAlpha(0.18f));
    g.strokePath(path, PathStrokeType(4.f, PathStrokeType::curved, PathStrokeType::rounded));
  }
  g.setColour(on ? col::accent : col::dim.withAlpha(hover ? 1.f : 0.6f));
  g.strokePath(path, PathStrokeType(1.3f, PathStrokeType::curved, PathStrokeType::rounded));
  if (on && shownPhase >= 0.f)
  {
    const float x = area.getX() + shownPhase * area.getWidth();
    const float y = area.getBottom() - meta::curveValueAt(ui.proc.curve(fader), shownPhase) * area.getHeight();
    g.setColour(col::mod.withAlpha(0.35f));
    g.fillEllipse(Rectangle<float>(8.f, 8.f).withCentre({x, y}));
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(4.f, 4.f).withCentre({x, y}));
  }
}

// ===========================================================================
// Fader
// ===========================================================================

Fader::Fader(UiContext& u, int f, const String& l, int toggleParam) : ui(u), fader(f), label(l), icon(u, f)
{
  const auto& d = meta::paramDefs()[size_t(f)];
  slider.setSliderStyle(Slider::LinearVertical);
  slider.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
  slider.setMouseDragSensitivity(250);
  slider.setPopupMenuEnabled(false);
  addAndMakeVisible(slider);
  att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(ui.proc.apvts, d.id, slider);
  slider.setDoubleClickReturnValue(true, double(d.def));
  slider.onValueChange = [this] {
    showValue();
    repaint();
  };
  slider.onHover = [this](bool in) {
    if (in) showValue();
    repaint();
  };
  addAndMakeVisible(icon);
  if (toggleParam >= 0)
  {
    toggle.setButtonText("KEY");
    toggle.setTooltip("On: follows the keyboard. Off: stays on the drone note (pitch matrix)");
    addAndMakeVisible(toggle);
    toggleAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(
        ui.proc.apvts, meta::paramDefs()[size_t(toggleParam)].id, toggle);
  }
}

void Fader::showValue()
{
  if (ui.show)
    ui.show(String(meta::paramDefs()[size_t(fader)].name).toUpperCase(), slider.getTextFromValue(slider.getValue()));
}

void Fader::resized()
{
  auto r = getLocalBounds();
  r.removeFromTop(13);
  if (toggle.isVisible()) toggle.setBounds(r.removeFromBottom(16));
  else r.removeFromBottom(16);
  icon.setBounds(r.removeFromBottom(20).withSizeKeepingCentre(std::min(r.getWidth() - 8, 48), 20));
  r.removeFromBottom(3);
  r.removeFromBottom(15); // value
  slider.setBounds(r.reduced(0, 2));
}

void Fader::paint(Graphics& g)
{
  auto r = getLocalBounds();
  const bool hot = slider.isMouseOverOrDragging();
  g.setColour(hot ? col::text : col::dim.brighter(0.35f));
  g.setFont(uiFont(9.5f));
  g.drawFittedText(label, r.removeFromTop(13), Justification::centred, 1);
  r.removeFromBottom(16 + 20 + 3);
  g.setColour(active ? col::mod : (hot ? col::accent : col::text.withAlpha(0.8f)));
  g.setFont(monoFont(10.5f, true));
  g.drawFittedText(lastText, r.removeFromBottom(14).reduced(2, 0), Justification::centred, 1);
}

void Fader::paintOverChildren(Graphics& g)
{
  if (!active) return;
  const auto& d = meta::paramDefs()[size_t(fader)];
  auto yOf = [&](float n) {
    return float(slider.getY()) + float(slider.getPositionOfValue(double(d.min + jlimit(0.f, 1.f, n) * (d.max - d.min))));
  };
  const float cx = float(slider.getBounds().getCentreX());
  // range covered by the curve
  const float y0 = yOf(rangeHi), y1 = yOf(rangeLo);
  g.setColour(col::mod.withAlpha(0.2f));
  g.fillRoundedRectangle(cx + 4.f, y0 - 1.f, 6.f, std::max(2.f, y1 - y0) + 2.f, 3.f);
  g.setColour(col::mod.withAlpha(0.9f));
  g.fillRoundedRectangle(cx + 5.5f, y0, 3.f, std::max(2.f, y1 - y0), 1.5f);
  // live position
  if (liveNorm >= 0.f)
  {
    const float y = yOf(liveNorm);
    const auto ghost = Rectangle<float>(30.f, 11.f).withCentre({cx, y});
    g.setColour(col::mod.withAlpha(0.25f));
    g.fillRoundedRectangle(ghost.expanded(2.f), 4.f);
    g.setColour(col::mod);
    g.drawRoundedRectangle(ghost, 3.f, 1.2f);
    g.fillRoundedRectangle(Rectangle<float>(18.f, 2.f).withCentre({cx, y}), 1.f);
  }
}

void Fader::update()
{
  icon.update();
  const bool on = ui.curveMode(fader) != meta::kModeOff;
  float lo = 0.f, hi = 0.f, ln = -1.f;
  String text;
  if (on)
  {
    curveRange(ui, fader, lo, hi);
    ln = ui.live().norm[size_t(fader)].load(std::memory_order_relaxed);
    const auto& d = meta::paramDefs()[size_t(fader)];
    text = String(meta::valueToText(fader, d.min + ln * (d.max - d.min)));
  }
  else
    text = slider.getTextFromValue(slider.getValue());
  if (on != active || std::abs(lo - rangeLo) > 1e-4f || std::abs(hi - rangeHi) > 1e-4f
      || std::abs(ln - liveNorm) > 0.002f || text != lastText)
  {
    active = on;
    rangeLo = lo;
    rangeHi = hi;
    liveNorm = ln;
    lastText = text;
    repaint();
  }
}

// ===========================================================================
// Knob / choice
// ===========================================================================

Knob::Knob(UiContext& u, int id, const String& l) : ui(u), paramId(id), label(l)
{
  slider.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  slider.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
  slider.setRotaryParameters(MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
  slider.setMouseDragSensitivity(220);
  slider.setPopupMenuEnabled(false);
  addAndMakeVisible(slider);
  slider.onValueChange = [this] {
    showValue();
    update();
  };
  slider.onHover = [this](bool in) {
    if (in) showValue();
    repaint();
  };
  rebind(id);
}

void Knob::rebind(int id)
{
  paramId = id;
  att.reset();
  const auto& d = meta::paramDefs()[size_t(id)];
  att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(ui.proc.apvts, d.id, slider);
  slider.setDoubleClickReturnValue(true, double(d.def));
  update();
}

void Knob::showValue()
{
  if (ui.show)
    ui.show(String(meta::paramDefs()[size_t(paramId)].name).toUpperCase(), slider.getTextFromValue(slider.getValue()));
}

void Knob::update()
{
  const auto t = slider.getTextFromValue(slider.getValue());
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
    g.drawFittedText(label, r.removeFromTop(13), Justification::centred, 1);
  }
  g.setColour(hot ? col::accent : col::text.withAlpha(0.8f));
  g.setFont(monoFont(10.5f, true));
  g.drawFittedText(lastText, r.removeFromBottom(14).reduced(2, 0), Justification::centred, 1);
}

Choice::Choice(UiContext& u, int id, const String& l) : ui(u), label(l)
{
  addAndMakeVisible(box);
  rebind(id);
}

void Choice::rebind(int id)
{
  att.reset();
  box.clear(dontSendNotification);
  const auto& d = meta::paramDefs()[size_t(id)];
  if (d.fmt == meta::kChoice)
    for (size_t i = 0; i < d.choices.size(); ++i) box.addItem(d.choices[i], int(i) + 1);
  else
    for (int v = int(d.min); v <= int(d.max); ++v) box.addItem(meta::valueToText(id, float(v)), v - int(d.min) + 1);
  att = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(ui.proc.apvts, d.id, box);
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
  g.drawFittedText(label, getLocalBounds().removeFromTop(13), Justification::centred, 1);
}

// ===========================================================================
// Section / screen
// ===========================================================================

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
// Inline dialog (from evoPlugin)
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
  if (k == KeyPress::escapeKey)
  {
    close();
    return true;
  }
  if (k == KeyPress::returnKey)
  {
    accept();
    return true;
  }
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
  g.setColour(col::accent.withAlpha(0.05f));
  for (float x = r.getX() + 12.f; x < r.getRight(); x += 12.f)
    g.drawVerticalLine(int(x), r.getY() + 2.f, r.getBottom() - 2.f);
  for (float y = r.getY() + 8.f; y < r.getBottom(); y += 12.f)
    g.drawHorizontalLine(int(y), r.getX() + 2.f, r.getRight() - 2.f);

  // oscilloscope of the output (triggered on a rising zero crossing)
  if (live != nullptr)
  {
    constexpr int N = meta::LiveState::kScopeSize;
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
    const float gain = peak > 1e-4f ? std::min(0.9f / peak, 30.f) : 1.f;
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
}

} // namespace metaui
