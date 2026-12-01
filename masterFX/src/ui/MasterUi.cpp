#include "MasterUi.h"

namespace mfxui
{

using namespace juce;

Font uiFont(float size, bool bold) { return FontOptions(size, bold ? Font::bold : Font::plain).withKerningFactor(0.06f); }

Font monoFont(float size, bool bold)
{
  return FontOptions(Font::getDefaultMonospacedFontName(), size, bold ? Font::bold : Font::plain);
}

// ===========================================================================
// Look and feel (RNODE, as evoPlugin / metaSynth)
// ===========================================================================

MasterLook::MasterLook()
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

// flat dial: hairline track, glowing pink value arc, dark cap with a pointer;
// stepped controls get a dot per position
void MasterLook::drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider& s)
{
  const auto bounds = Rectangle<float>(float(x), float(y), float(w), float(h)).reduced(4.f);
  const float r = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
  const auto c = bounds.getCentre();
  const float ang = start + pos * (end - start);
  const float ar = r - 3.f;

  Path track;
  track.addCentredArc(c.x, c.y, ar, ar, 0.f, start, end, true);
  g.setColour(Colour(0xff23232e));
  g.strokePath(track, PathStrokeType(3.f, PathStrokeType::curved, PathStrokeType::rounded));

  const double range = s.getMaximum() - s.getMinimum();
  const bool stepped = s.getInterval() >= 1.0 && range <= 12.0;
  if (stepped)
  {
    const int steps = int(std::lround(range));
    for (int i = 0; i <= steps; ++i)
    {
      const float a = start + float(i) / float(steps) * (end - start);
      const float dr = r + 1.f;
      const auto p = Point<float>(c.x + dr * std::sin(a), c.y - dr * std::cos(a));
      const bool on = std::abs(float(i) / float(steps) - pos) < 1e-3f;
      g.setColour(on ? col::accent : col::dim.withAlpha(0.6f));
      g.fillEllipse(p.x - 2.f, p.y - 2.f, 4.f, 4.f);
    }
  }
  else
  {
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float from = bipolar ? start + float(s.valueToProportionOfLength(0.0)) * (end - start) : start;
    if (std::abs(ang - from) > 0.001f)
    {
      Path val;
      val.addCentredArc(c.x, c.y, ar, ar, 0.f, std::min(from, ang), std::max(from, ang), true);
      g.setColour(col::accent.withAlpha(0.18f));
      g.strokePath(val, PathStrokeType(8.f, PathStrokeType::curved, PathStrokeType::rounded));
      g.setColour(col::accent);
      g.strokePath(val, PathStrokeType(3.f, PathStrokeType::curved, PathStrokeType::rounded));
    }
  }

  const float kr = r * 0.62f;
  g.setGradientFill(ColourGradient(Colour(0xff24242e), c.x, c.y - kr, Colour(0xff111117), c.x, c.y + kr, false));
  g.fillEllipse(c.x - kr, c.y - kr, kr * 2.f, kr * 2.f);
  g.setColour(Colour(0xff2c2c3a));
  g.drawEllipse(c.x - kr, c.y - kr, kr * 2.f, kr * 2.f, 1.f);
  Path ptr;
  ptr.addRoundedRectangle(-1.2f, -kr + 2.f, 2.4f, kr * 0.5f, 1.2f);
  g.setColour(s.isMouseOverOrDragging() ? col::accent : col::text);
  g.fillPath(ptr, AffineTransform::rotation(ang).translated(c.x, c.y));
}

void MasterLook::drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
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

Font MasterLook::getComboBoxFont(ComboBox&) { return FontOptions(13.f); }

void MasterLook::positionComboBoxText(ComboBox& box, Label& label)
{
  label.setBounds(6, 0, box.getWidth() - 22, box.getHeight());
  label.setFont(getComboBoxFont(box));
}

// pill switch
void MasterLook::drawToggleButton(Graphics& g, ToggleButton& b, bool highlighted, bool)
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

void MasterLook::drawButtonBackground(Graphics& g, Button& b, const Colour&, bool highlighted, bool down)
{
  const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
  const bool on = b.getToggleState();
  g.setColour(on ? col::accent.withAlpha(0.16f) : (down ? col::accent.withAlpha(0.25f) : col::faceDark));
  g.fillRoundedRectangle(r, 4.f);
  g.setColour(on || highlighted ? col::accent.withAlpha(on ? 1.f : 0.7f) : col::line.brighter(0.15f));
  g.drawRoundedRectangle(r, 4.f, 1.f);
}

void MasterLook::drawPopupMenuBackground(Graphics& g, int w, int h)
{
  g.fillAll(findColour(PopupMenu::backgroundColourId));
  g.setColour(col::accent.withAlpha(0.5f));
  g.drawRect(0, 0, w, h, 1);
}

Font MasterLook::getPopupMenuFont() { return FontOptions(13.f); }
Font MasterLook::getTextButtonFont(TextButton&, int h) { return uiFont(std::min(12.f, float(h) * 0.5f)); }

// ===========================================================================
// Knob
// ===========================================================================

Knob::Knob(UiContext& u, int id, const String& l, bool stepped) : ui(u), paramId(id), label(l)
{
  const auto& d = mfx::paramDefs()[size_t(id)];
  slider.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  slider.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
  slider.setRotaryParameters(MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
  slider.setMouseDragSensitivity(stepped ? 140 : 260);
  addAndMakeVisible(slider);
  att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(ui.proc.apvts, d.id, slider);
  slider.setDoubleClickReturnValue(true, double(stepped ? d.def - d.min : d.def));
  auto show = [this] {
    if (ui.show) ui.show(String(mfx::paramDefs()[size_t(paramId)].name).toUpperCase(),
                         String(mfx::valueToText(paramId, ui.proc.get(paramId))));
  };
  slider.onValueChange = show;
  slider.onDragStart = show;
  slider.setTooltip(String(d.name));
  update();
}

void Knob::resized()
{
  auto r = getLocalBounds();
  r.removeFromTop(15);
  r.removeFromBottom(16);
  const int side = std::min(r.getWidth(), r.getHeight());
  slider.setBounds(r.withSizeKeepingCentre(side, side));
}

void Knob::update()
{
  const auto t = String(mfx::valueToText(paramId, ui.proc.get(paramId)));
  if (t != lastText)
  {
    lastText = t;
    repaint();
  }
}

void Knob::paint(Graphics& g)
{
  const auto r = getLocalBounds();
  g.setFont(uiFont(10.f));
  const int tw = GlyphArrangement::getStringWidthInt(uiFont(10.f), label);
  if (heat >= 0.f)
  {
    const float hx = float(r.getCentreX() - tw / 2 - 11), hy = 3.5f;
    const float k = jlimit(0.f, 1.f, heat);
    g.setColour(col::warm.withAlpha(0.15f + 0.5f * k));
    g.fillEllipse(hx - 2.f, hy - 2.f, 11.f, 11.f);
    g.setColour(col::warm.interpolatedWith(Colours::white, k * 0.5f).withAlpha(0.35f + 0.65f * k));
    g.fillEllipse(hx, hy, 7.f, 7.f);
  }
  g.setColour(col::dim.brighter(0.3f));
  g.drawText(label, r.withHeight(14), Justification::centred);
  g.setColour(col::accent);
  g.setFont(monoFont(11.f, true));
  g.drawText(lastText, r.withTop(r.getBottom() - 15), Justification::centred);
}

// ===========================================================================
// Switch
// ===========================================================================

Switch::Switch(UiContext& ui, int id, const String& l)
{
  button.setButtonText(l);
  addAndMakeVisible(button);
  att = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(ui.proc.apvts,
                                                                          mfx::paramDefs()[size_t(id)].id, button);
  button.setTooltip(String(mfx::paramDefs()[size_t(id)].name));
}

void Switch::resized() { button.setBounds(getLocalBounds()); }

// ===========================================================================
// Section
// ===========================================================================

void Section::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(0.5f);
  g.setColour(col::face);
  g.fillRoundedRectangle(r, 8.f);
  g.setColour(col::line);
  g.drawRoundedRectangle(r, 8.f, 1.f);
  g.setColour(col::accent);
  g.fillRoundedRectangle(12.f, 10.f, 3.f, 11.f, 1.5f);
  g.setColour(col::text);
  g.setFont(uiFont(12.f).withExtraKerningFactor(0.18f));
  g.drawText(title, 20, 6, getWidth() - 40, 18, Justification::centredLeft);
  if (subtitle.isNotEmpty())
  {
    const int tw = GlyphArrangement::getStringWidthInt(uiFont(12.f).withExtraKerningFactor(0.18f), title);
    g.setColour(col::dim);
    g.setFont(uiFont(9.f).withExtraKerningFactor(0.15f));
    g.drawText(subtitle, 26 + tw, 7, getWidth() - tw - 100, 18, Justification::centredLeft);
  }
  g.setColour(col::line.brighter(0.1f));
  g.fillRect(10.f, 27.f, float(getWidth() - 20), 1.f);
}

// ===========================================================================
// Gain reduction meter
// ===========================================================================

void GrMeter::setValue(float grDb, float dt)
{
  // moving coil: damped second order needle (~250 ms rise, slight overshoot)
  const float w = 22.f, z = 0.75f;
  const int sub = 4;
  const float h = dt / float(sub);
  for (int i = 0; i < sub; ++i)
  {
    const float acc = w * w * (jlimit(0.f, 22.f, grDb) - needle) - 2.f * z * w * velocity;
    velocity += acc * h;
    needle += velocity * h;
  }
  needle = jlimit(-0.5f, 22.f, needle);
  shownPeak = grDb > shownPeak ? grDb : shownPeak + (grDb - shownPeak) * (1.f - std::exp(-dt / 0.6f));
  repaint();
}

void GrMeter::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  g.setGradientFill(ColourGradient(Colour(0xff17151a), r.getCentreX(), r.getY(), Colour(0xff0a0a0e), r.getCentreX(),
                                   r.getBottom(), false));
  g.fillRoundedRectangle(r, 6.f);
  g.setColour(col::line);
  g.drawRoundedRectangle(r, 6.f, 1.f);

  // warm backlight like the console meters
  g.setGradientFill(ColourGradient(col::warm.withAlpha(0.10f), r.getCentreX(), r.getBottom() - 10.f,
                                   col::warm.withAlpha(0.f), r.getCentreX(), r.getY(), true));
  g.fillRoundedRectangle(r.reduced(2.f), 6.f);

  const float cx = r.getCentreX(), cy = r.getBottom() + r.getHeight() * 0.20f;
  const float rad = r.getHeight() * 0.80f;
  const float a0 = 0.72f; // 0 dB at the right
  auto angleOf = [&](float db) { return a0 - jlimit(0.f, 20.f, db) / 20.f * 2.f * a0; };
  auto pt = [&](float a, float rr) { return Point<float>(cx + rr * std::sin(a), cy - rr * std::cos(a)); };

  Path arc;
  arc.addCentredArc(cx, cy, rad, rad, 0.f, angleOf(20.f), angleOf(0.f), true);
  g.setColour(col::text.withAlpha(0.6f));
  g.strokePath(arc, PathStrokeType(1.2f));
  for (int d = 0; d <= 20; ++d)
  {
    const float a = angleOf(float(d));
    const bool major = d % 4 == 0;
    g.setColour(col::text.withAlpha(major ? 0.85f : 0.45f));
    g.drawLine(Line<float>(pt(a, rad), pt(a, rad + (major ? 9.f : 5.f))), major ? 1.5f : 1.f);
    if (major)
    {
      g.setFont(uiFont(11.f));
      const auto p = pt(a, rad + 18.f);
      g.drawText(String(d), Rectangle<float>(p.x - 14.f, p.y - 7.f, 28.f, 14.f), Justification::centred);
    }
  }
  g.setColour(col::dim);
  g.setFont(uiFont(9.f).withExtraKerningFactor(0.2f));
  g.drawText("GAIN REDUCTION  dB", r.withTop(r.getBottom() - 46.f).withHeight(14.f), Justification::centred);

  // needle
  const float a = angleOf(needle);
  const auto tip = pt(a, rad + 4.f), base = pt(a, rad * 0.30f);
  g.setColour(col::accent.withAlpha(0.25f));
  g.drawLine(Line<float>(base, tip), 5.f);
  g.setColour(Colour(0xfff2f0f6));
  g.drawLine(Line<float>(base, tip), 1.6f);

  g.setColour(col::accent);
  g.setFont(monoFont(12.f, true));
  g.drawText(String(shownPeak, 1), r.reduced(8.f, 6.f).removeFromBottom(16.f), Justification::bottomRight);
}

// ===========================================================================
// Transfer curve
// ===========================================================================

void TransferView::setLevel(float levelDb)
{
  if (std::abs(levelDb - level) > 0.05f)
  {
    level = levelDb;
    repaint();
  }
}

void TransferView::paint(Graphics& g)
{
  using namespace mfx;
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 6.f);
  g.setColour(col::line);
  g.drawRoundedRectangle(r, 6.f, 1.f);
  const auto plot = r.reduced(8.f).withTrimmedBottom(12.f);
  const float lo = -36.f, hi = 6.f;
  auto X = [&](float db) { return plot.getX() + (db - lo) / (hi - lo) * plot.getWidth(); };
  auto Y = [&](float db) { return plot.getBottom() - (jlimit(lo, hi, db) - lo) / (hi - lo) * plot.getHeight(); };
  g.setColour(col::line);
  for (float d = lo; d <= hi; d += 6.f)
  {
    g.drawVerticalLine(int(X(d)), plot.getY(), plot.getBottom());
    g.drawHorizontalLine(int(Y(d)), plot.getX(), plot.getRight());
  }
  Path diag;
  diag.startNewSubPath(X(lo), Y(lo));
  diag.lineTo(X(hi), Y(hi));
  float dashes[] = {3.f, 3.f};
  PathStrokeType(1.f).createDashedStroke(diag, diag, dashes, 2);
  g.setColour(col::dim.withAlpha(0.6f));
  g.fillPath(diag);

  auto& p = ui.proc;
  const bool on = p.get(compIn) >= 0.5f;
  const float thrDb = p.get(threshold), mk = p.get(makeup);
  const int rat = int(std::lround(p.get(ratio))), rel = int(std::lround(p.get(release))),
            att = int(std::lround(p.get(attack)));
  Path curve;
  for (int i = 0; i <= 60; ++i)
  {
    const float in = lo + (hi - lo) * float(i) / 60.f;
    const float out = on ? in - Engine::staticGrDb(in, thrDb, rat, rel, att) + mk : in;
    if (i == 0) curve.startNewSubPath(X(in), Y(out));
    else curve.lineTo(X(in), Y(out));
  }
  g.setColour(col::accent.withAlpha(0.25f));
  g.strokePath(curve, PathStrokeType(5.f));
  g.setColour(on ? col::accent : col::dim);
  g.strokePath(curve, PathStrokeType(1.8f));

  if (on && level > -100.f)
  {
    const float in = jlimit(lo, hi, level - 15.f); // detector level is relative to the -15 dBFS knee
    const float out = in - Engine::staticGrDb(in, thrDb, rat, rel, att) + mk;
    g.setColour(col::mod.withAlpha(0.3f));
    g.fillEllipse(X(in) - 6.f, Y(out) - 6.f, 12.f, 12.f);
    g.setColour(col::mod);
    g.fillEllipse(X(in) - 3.f, Y(out) - 3.f, 6.f, 6.f);
  }
  g.setColour(col::dim);
  g.setFont(uiFont(8.5f).withExtraKerningFactor(0.15f));
  g.drawText("IN -36..+6 dBFS", r.withTop(r.getBottom() - 16.f), Justification::centred);
}

// ===========================================================================
// Level meters
// ===========================================================================

void LevelMeters::setValues(float inL, float inR, float outL, float outR, float clipDb, float ceilingDb, float dt)
{
  const float in[4] = {inL, inR, outL, outR};
  for (int i = 0; i < 4; ++i)
  {
    const float db = 20.f * std::log10(std::max(in[i], 1e-6f));
    v[i] = db > v[i] ? db : v[i] - 24.f * dt; // 24 dB/s fall
    if (db >= hold[i])
    {
      hold[i] = db;
      holdTime[i] = 1.2f;
    }
    else if ((holdTime[i] -= dt) <= 0.f) hold[i] -= 12.f * dt;
  }
  clip = clipDb > 0.1f ? 1.f : clip * std::exp(-dt / 0.25f);
  ceiling = ceilingDb;
  repaint();
}

void LevelMeters::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat();
  const float lo = -48.f, hi = 6.f;
  const auto area = r.withTrimmedTop(16.f).withTrimmedBottom(16.f);
  auto Y = [&](float db) { return area.getBottom() - (jlimit(lo, hi, db) - lo) / (hi - lo) * area.getHeight(); };
  const float bw = 11.f, gap = 3.f, pairGap = 22.f;
  const float total = 4.f * bw + 2.f * gap + pairGap;
  const float x0 = r.getCentreX() - total * 0.5f + 6.f;
  const float xs[4] = {x0, x0 + bw + gap, x0 + 2.f * bw + gap + pairGap, x0 + 3.f * bw + 2.f * gap + pairGap};

  // scale
  g.setFont(uiFont(8.f, false));
  for (float d : {0.f, -6.f, -12.f, -24.f, -48.f})
  {
    g.setColour(col::dim);
    g.drawText(String(int(d)), Rectangle<float>(xs[1] + bw + 1.f, Y(d) - 5.f, pairGap - 2.f, 10.f),
               Justification::centred);
    g.setColour(col::line);
    g.drawHorizontalLine(int(Y(d)), xs[0] - 2.f, xs[1] + bw);
    g.drawHorizontalLine(int(Y(d)), xs[2], xs[3] + bw + 2.f);
  }
  for (int i = 0; i < 4; ++i)
  {
    const auto slot = Rectangle<float>(xs[i], area.getY(), bw, area.getHeight());
    g.setColour(col::ledBg);
    g.fillRoundedRectangle(slot.expanded(1.5f), 2.f);
    const float top = Y(v[i]);
    if (v[i] > lo)
    {
      const auto bar = slot.withTop(top);
      g.setGradientFill(ColourGradient(col::mod, 0.f, area.getBottom(), col::accent, 0.f, Y(-3.f), false));
      g.fillRect(bar);
    }
    if (hold[i] > lo)
    {
      g.setColour(hold[i] > ceiling - 0.05f ? col::warm : col::text);
      g.fillRect(slot.getX(), Y(hold[i]) - 1.f, bw, 2.f);
    }
  }
  // ceiling mark on the outputs
  g.setColour(col::warm.withAlpha(0.8f));
  g.drawLine(xs[2] - 2.f, Y(ceiling), xs[3] + bw + 2.f, Y(ceiling), 1.f);

  g.setColour(col::dim.brighter(0.2f));
  g.setFont(uiFont(9.f));
  g.drawText("IN", Rectangle<float>(xs[0], area.getBottom() + 3.f, 2.f * bw + gap, 12.f), Justification::centred);
  g.drawText("OUT", Rectangle<float>(xs[2], area.getBottom() + 3.f, 2.f * bw + gap, 12.f), Justification::centred);

  // clip LED: the output transistors are at the ceiling
  const auto led = Rectangle<float>(xs[2], r.getY() + 1.f, 2.f * bw + gap, 10.f);
  g.setColour(col::warm.withAlpha(0.12f + 0.88f * clip));
  g.fillRoundedRectangle(led, 3.f);
  g.setColour(col::dim);
  g.setFont(uiFont(8.f));
  g.drawText("CLIP", Rectangle<float>(xs[0] - 4.f, r.getY(), 2.f * bw + gap + 8.f, 12.f), Justification::centred);
}

// ===========================================================================
// Header screen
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
  const auto r = getLocalBounds().toFloat();
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 6.f);
  g.setColour(col::line);
  g.drawRoundedRectangle(r.reduced(0.5f), 6.f, 1.f);
  g.setColour(col::accent.withAlpha(0.05f));
  for (float y = r.getY() + 2.f; y < r.getBottom(); y += 3.f) g.fillRect(r.getX() + 2.f, y, r.getWidth() - 4.f, 1.f);
  g.setColour(col::accent);
  g.setFont(monoFont(17.f, true));
  g.drawText(line1, r.reduced(12.f, 8.f).removeFromTop(24.f), Justification::centredLeft);
  g.setColour(col::text.withAlpha(0.8f));
  g.setFont(monoFont(12.f));
  g.drawText(line2, r.reduced(12.f, 8.f).removeFromBottom(20.f), Justification::centredLeft);
}

} // namespace mfxui
