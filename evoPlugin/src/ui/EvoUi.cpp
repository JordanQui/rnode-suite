#include "EvoUi.h"

namespace evoui
{

using namespace juce;

// ===========================================================================
// Look and feel
// ===========================================================================

Font uiFont(float size, bool bold)
{
  return FontOptions(size, bold ? Font::bold : Font::plain).withKerningFactor(0.06f);
}

Font monoFont(float size, bool bold)
{
  return FontOptions(Font::getDefaultMonospacedFontName(), size, bold ? Font::bold : Font::plain);
}

EvoLook::EvoLook()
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
void EvoLook::drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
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
  if (std::abs(ang - from) > 0.001f)
  {
    Path val;
    val.addCentredArc(c.x, c.y, ar, ar, 0.f, std::min(from, ang), std::max(from, ang), true);
    g.setColour(col::accent.withAlpha(0.18f));
    g.strokePath(val, PathStrokeType(8.f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour(col::accent);
    g.strokePath(val, PathStrokeType(3.f, PathStrokeType::curved, PathStrokeType::rounded));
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
  g.setColour(s.isMouseOverOrDragging() ? col::accent : col::text);
  g.fillPath(ptr, AffineTransform::rotation(ang).translated(c.x, c.y));
}

void EvoLook::drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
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

Font EvoLook::getComboBoxFont(ComboBox&) { return FontOptions(12.f); }

void EvoLook::positionComboBoxText(ComboBox& box, Label& label)
{
  label.setBounds(6, 0, box.getWidth() - 22, box.getHeight());
  label.setFont(getComboBoxFont(box));
}

// pill switch
void EvoLook::drawToggleButton(Graphics& g, ToggleButton& b, bool highlighted, bool)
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

void EvoLook::drawButtonBackground(Graphics& g, Button& b, const Colour&, bool highlighted, bool down)
{
  const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
  const bool on = b.getToggleState();
  g.setColour(on ? col::accent.withAlpha(0.16f) : (down ? col::accent.withAlpha(0.25f) : col::faceDark));
  g.fillRoundedRectangle(r, 4.f);
  g.setColour(on || highlighted ? col::accent.withAlpha(on ? 1.f : 0.7f) : col::line.brighter(0.15f));
  g.drawRoundedRectangle(r, 4.f, 1.f);
}

void EvoLook::drawPopupMenuBackground(Graphics& g, int w, int h)
{
  g.fillAll(findColour(PopupMenu::backgroundColourId));
  g.setColour(col::accent.withAlpha(0.5f));
  g.drawRect(0, 0, w, h, 1);
}

Font EvoLook::getPopupMenuFont() { return FontOptions(13.f); }
Font EvoLook::getTextButtonFont(TextButton&, int h) { return uiFont(std::min(12.f, float(h) * 0.5f)); }

// ===========================================================================
// Context & routes
// ===========================================================================

RangedAudioParameter* UiContext::param(int id) const
{
  return apvts.getParameter(evo::paramDefs()[size_t(id)].id);
}

int UiContext::get(int id) const
{
  if (auto* p = param(id)) return roundToInt(p->convertFrom0to1(p->getValue()));
  return evo::paramDefs()[size_t(id)].def;
}

void UiContext::set(int id, int value) const
{
  if (auto* p = param(id))
  {
    p->beginChangeGesture();
    p->setValueNotifyingHost(p->convertTo0to1(float(value)));
    p->endChangeGesture();
  }
}

bool isBipolarSource(int s)
{
  return (s >= evo::sLfo1 && s <= evo::sLfo4) || s == evo::sPitchBend || s == evo::sNoise || s == evo::sOsc3
         || s == evo::sOsc4;
}

std::vector<Route> allRoutes(const UiContext& ui)
{
  using namespace evo;
  std::vector<Route> r;
  const UiContext* u = &ui;
  auto fixed = [&](int src, int amtId, float amtScale, int destId, const String& name) {
    const int d = ui.get(destId);
    if (d <= 0) return;
    r.push_back({src, float(ui.get(amtId)) / amtScale, d, name, [u, destId] { u->set(destId, 0); }});
  };
  static const int lfoAmt[4] = {l1Amt, l2Amt, l3Amt, l4Amt};
  static const int lfoDst[4] = {l1Dest, l2Dest, l3Dest, l4Dest};
  for (int i = 0; i < 4; ++i) fixed(sLfo1 + i, lfoAmt[i], 100.f, lfoDst[i], "LFO " + String(i + 1));
  fixed(sEnv3, e3Amt, 99.f, e3Dest, "Env 3");
  fixed(sVelocity, velAmt, 99.f, velDest, "Velocity");
  fixed(sModWheel, mwAmt, 99.f, mwDest, "Mod Wheel");
  fixed(sPressure, prAmt, 99.f, prDest, "Pressure");
  fixed(sBreath, brAmt, 99.f, brDest, "Breath");
  fixed(sFoot, ftAmt, 99.f, ftDest, "Foot");
  static const int ms[4][3] = {{m1Src, m1Amt, m1Dest}, {m2Src, m2Amt, m2Dest},
                               {m3Src, m3Amt, m3Dest}, {m4Src, m4Amt, m4Dest}};
  for (int i = 0; i < 4; ++i)
  {
    const int s = ui.get(ms[i][0]), d = ui.get(ms[i][2]);
    if (s <= 0 || d <= 0) continue;
    const int srcId = ms[i][0], dstId = ms[i][2];
    r.push_back({s, float(ui.get(ms[i][1])) / 99.f, d, "Mod " + String(i + 1), [u, srcId, dstId] {
                   u->set(srcId, 0);
                   u->set(dstId, 0);
                 }});
  }
  return r;
}

// ===========================================================================
// Knob
// ===========================================================================

void KnobSlider::mouseDown(const MouseEvent& e)
{
  if (e.mods.isPopupMenu())
  {
    if (onRightClick) onRightClick();
    return;
  }
  Slider::mouseDown(e);
}
void KnobSlider::mouseDrag(const MouseEvent& e)
{
  if (!e.mods.isPopupMenu()) Slider::mouseDrag(e);
}
void KnobSlider::mouseUp(const MouseEvent& e)
{
  if (!e.mods.isPopupMenu()) Slider::mouseUp(e);
}
void KnobSlider::mouseEnter(const MouseEvent& e)
{
  Slider::mouseEnter(e);
  if (onHover) onHover(true);
}
void KnobSlider::mouseExit(const MouseEvent& e)
{
  Slider::mouseExit(e);
  if (onHover) onHover(false);
}

EvoKnob::EvoKnob(UiContext& u, int id, const String& l, std::vector<int> d)
    : ui(u), paramId(id), label(l), dests(std::move(d))
{
  slider.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  slider.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
  slider.setRotaryParameters(MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
  slider.setMouseDragSensitivity(220);
  slider.setVelocityBasedMode(false);
  slider.setPopupMenuEnabled(false);
  addAndMakeVisible(slider);
  att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(ui.apvts, evo::paramDefs()[size_t(id)].id,
                                                                         slider);
  slider.setDoubleClickReturnValue(true, double(evo::paramDefs()[size_t(id)].def));
  slider.onValueChange = [this] {
    showValue();
    repaint();
  };
  slider.onRightClick = [this] { showModMenu(); };
  slider.onHover = [this](bool in) {
    if (in) showValue();
  };
}

String EvoKnob::valueText() const
{
  if (textFn) return textFn(ui.get(paramId));
  auto* p = ui.param(paramId);
  return p != nullptr ? p->getCurrentValueAsText() : String();
}

void EvoKnob::showValue()
{
  if (ui.show) ui.show(String(evo::paramDefs()[size_t(paramId)].name).toUpperCase(), valueText());
}

void EvoKnob::resized()
{
  auto r = getLocalBounds();
  if (label.isNotEmpty()) r.removeFromTop(13);
  r.removeFromBottom(15);
  const int s = std::min(r.getWidth(), r.getHeight());
  slider.setBounds(r.withSizeKeepingCentre(s, s));
}

void EvoKnob::paint(Graphics& g)
{
  auto r = getLocalBounds();
  const bool hot = slider.isMouseOverOrDragging();
  if (label.isNotEmpty())
  {
    g.setColour(hot ? col::text : col::dim.brighter(0.35f));
    g.setFont(uiFont(9.5f));
    g.drawFittedText(label.toUpperCase(), r.removeFromTop(13), Justification::centred, 1);
  }
  // value readout
  g.setColour(hot ? col::accent : col::text.withAlpha(0.8f));
  g.setFont(monoFont(10.5f, true));
  g.drawFittedText(valueText(), r.removeFromBottom(14).reduced(2, 0), Justification::centred, 1);
}

void EvoKnob::paintOverChildren(Graphics& g)
{
  if (!hasMod && livePos < 0.f) return;
  const auto b = slider.getBounds().toFloat().reduced(4.f);
  const float r = std::min(b.getWidth(), b.getHeight()) * 0.5f + 2.5f;
  const auto c = b.getCentre();
  const auto rp = slider.getRotaryParameters();
  auto angle = [&](float pos) { return rp.startAngleRadians + jlimit(0.f, 1.f, pos) * (rp.endAngleRadians - rp.startAngleRadians); };
  const float base = float(slider.valueToProportionOfLength(slider.getValue()));
  if (hasMod)
  {
    Path arc;
    arc.addCentredArc(c.x, c.y, r, r, 0.f, angle(base + modLo), angle(base + modHi), true);
    g.setColour(col::mod.withAlpha(0.2f));
    g.strokePath(arc, PathStrokeType(6.f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour(col::mod.withAlpha(0.9f));
    g.strokePath(arc, PathStrokeType(1.8f, PathStrokeType::curved, PathStrokeType::rounded));
  }
  if (livePos >= 0.f)
  {
    const float a = angle(livePos) - MathConstants<float>::halfPi;
    const Point<float> pt(c.x + r * std::cos(a), c.y + r * std::sin(a));
    g.setColour(col::mod.withAlpha(0.35f));
    g.fillEllipse(Rectangle<float>(9.f, 9.f).withCentre(pt));
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(5.f, 5.f).withCentre(pt));
  }
}

void EvoKnob::updateMod()
{
  if (dests.empty())
  {
    if (textFn && valueText() != lastText)
    {
      lastText = valueText();
      repaint();
    }
    return;
  }
  const auto& def = evo::paramDefs()[size_t(paramId)];
  const float span = float(def.max - def.min);
  float lo = 0.f, hi = 0.f;
  bool any = false;
  for (const auto& rt : allRoutes(ui))
  {
    if (std::find(dests.begin(), dests.end(), rt.dest) == dests.end()) continue;
    const float e = rt.amount * evo::destScale(rt.dest) / span;
    if (isBipolarSource(rt.source))
    {
      lo -= std::abs(e);
      hi += std::abs(e);
    }
    else if (e > 0.f)
      hi += e;
    else
      lo += e;
    any = true;
  }
  float liveOff = 0.f;
  for (int d : dests) liveOff += ui.live.mod[size_t(d)].load(std::memory_order_relaxed);
  const float base = float(slider.valueToProportionOfLength(slider.getValue()));
  const float lp = any ? jlimit(0.f, 1.f, base + liveOff / span) : -1.f;
  const auto text = valueText();
  if (any != hasMod || std::abs(lo - modLo) > 1e-4f || std::abs(hi - modHi) > 1e-4f || std::abs(lp - livePos) > 0.002f
      || text != lastText)
  {
    hasMod = any;
    modLo = lo;
    modHi = hi;
    livePos = lp;
    lastText = text;
    repaint();
  }
}

// Right-click: "modulate with" dropdown menu, plus removal of existing routes
void EvoKnob::showModMenu()
{
  using namespace evo;
  if (dests.empty()) return;
  const int dest = dests.front();
  PopupMenu menu;
  menu.addSectionHeader(String(paramDefs()[size_t(paramId)].name) + "  ->  " + destName(dest));

  PopupMenu add;
  for (int s = 1; s <= kSrcMax; ++s)
  {
    for (const auto& gr : sourceGroups())
      if (s == gr.first) add.addSectionHeader(gr.title);
    add.addItem(1000 + s, sourceName(s));
  }
  menu.addSubMenu("Modulate with...", add);

  const auto routes = allRoutes(ui);
  std::vector<std::function<void()>> removers;
  bool header = false;
  for (const auto& rt : routes)
  {
    if (std::find(dests.begin(), dests.end(), rt.dest) == dests.end()) continue;
    if (!header)
    {
      menu.addSeparator();
      menu.addSectionHeader("Remove");
      header = true;
    }
    removers.push_back(rt.remove);
    menu.addItem(2000 + int(removers.size()) - 1,
                 rt.name + ": " + sourceName(rt.source) + "  " + String(roundToInt(rt.amount * 100.f)) + "%");
  }

  menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&slider),
                     [this, dest, removers](int result) {
                       if (result >= 2000)
                       {
                         if (auto i = size_t(result - 2000); i < removers.size()) removers[i]();
                         return;
                       }
                       if (result < 1000) return;
                       const int s = result - 1000;
                       // the Evolver's dedicated routings first, then a free mod slot
                       auto tryFixed = [&](int destId, int amtId, int defaultAmt) {
                         if (ui.get(destId) != 0) return false;
                         ui.set(destId, dest);
                         if (ui.get(amtId) == 0) ui.set(amtId, defaultAmt);
                         return true;
                       };
                       static const int lfoDst[4] = {l1Dest, l2Dest, l3Dest, l4Dest};
                       static const int lfoAmt[4] = {l1Amt, l2Amt, l3Amt, l4Amt};
                       if (s >= sLfo1 && s <= sLfo4 && tryFixed(lfoDst[s - sLfo1], lfoAmt[s - sLfo1], 30)) return;
                       if (s == sEnv3 && tryFixed(e3Dest, e3Amt, 50)) return;
                       if (s == sVelocity && tryFixed(velDest, velAmt, 50)) return;
                       if (s == sModWheel && tryFixed(mwDest, mwAmt, 50)) return;
                       if (s == sPressure && tryFixed(prDest, prAmt, 50)) return;
                       if (s == sBreath && tryFixed(brDest, brAmt, 50)) return;
                       if (s == sFoot && tryFixed(ftDest, ftAmt, 50)) return;
                       static const int ms[4][3] = {{m1Src, m1Amt, m1Dest}, {m2Src, m2Amt, m2Dest},
                                                    {m3Src, m3Amt, m3Dest}, {m4Src, m4Amt, m4Dest}};
                       for (auto& m : ms)
                         if (ui.get(m[0]) == 0 || ui.get(m[2]) == 0)
                         {
                           ui.set(m[0], s);
                           ui.set(m[2], dest);
                           if (ui.get(m[1]) == 0) ui.set(m[1], 50);
                           return;
                         }
                       if (ui.show) ui.show("NO FREE MOD SLOT", "clear one of Mod 1-4");
                     });
}

// ===========================================================================
// Choice / toggle / section
// ===========================================================================

EvoChoice::EvoChoice(UiContext& u, int id, const String& l) : ui(u), label(l)
{
  using namespace evo;
  const auto& def = paramDefs()[size_t(id)];
  const auto labels = labelsFor(def.labels, def.min, def.max);
  std::map<int, const char*> headings;
  if (def.labels == kDest)
    for (const auto& gr : destGroups()) headings[gr.first] = gr.title;
  if (def.labels == kSrc)
    for (const auto& gr : sourceGroups()) headings[gr.first] = gr.title;
  for (int i = 0; i < int(labels.size()); ++i)
  {
    if (auto it = headings.find(i); it != headings.end()) box.addSectionHeading(it->second);
    box.addItem(labels[size_t(i)], i + 1);
  }
  addAndMakeVisible(box);
  att = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(ui.apvts, def.id, box);
}

void EvoChoice::resized()
{
  auto r = getLocalBounds();
  if (label.isNotEmpty()) r.removeFromTop(13);
  box.setBounds(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 22)));
}

void EvoChoice::paint(Graphics& g)
{
  if (label.isEmpty()) return;
  g.setColour(col::dim.brighter(0.35f));
  g.setFont(uiFont(9.5f));
  g.drawFittedText(label.toUpperCase(), getLocalBounds().removeFromTop(13), Justification::centred, 1);
}

EvoToggle::EvoToggle(UiContext& u, int id, const String& l)
{
  button.setButtonText(l.toUpperCase());
  addAndMakeVisible(button);
  att = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(u.apvts, evo::paramDefs()[size_t(id)].id,
                                                                         button);
}

void EvoToggle::resized() { button.setBounds(getLocalBounds().withSizeKeepingCentre(getWidth(), 22)); }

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
// LED display / route list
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
    constexpr int N = evo::LiveState::kScopeSize;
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

// ===========================================================================
// Envelope / LFO graphs
// ===========================================================================

void EnvGraph::paint(Graphics& g)
{
  using namespace evo;
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 4.f);
  const auto a = r.reduced(6.f, 5.f);
  const bool lin = ui.get(envShape) != 0;
  // segment widths: log-like time axis so short and long times both show
  auto seg = [](int v) { return 0.08f + 0.92f * std::sqrt(clampf(float(v) / 110.f, 0.f, 1.f)); };
  const float wd = ids[0] >= 0 ? 0.6f * seg(ui.get(ids[0])) : 0.f;
  const float wa = seg(ui.get(ids[1])), wdc = seg(ui.get(ids[2])), wr = seg(ui.get(ids[4]));
  const float ws = 0.6f;
  const float sus = clampf(float(ui.get(ids[3])) / 100.f, 0.f, 1.f);
  const float unit = a.getWidth() / (wd + wa + wdc + ws + wr);
  auto X = [&](float u) { return a.getX() + u * unit; };
  auto Y = [&](float lvl) { return a.getBottom() - lvl * a.getHeight(); };
  auto curve = [&](float u) { return lin ? u : std::pow(u, Envelope::kExpPow); };

  Path p;
  float u = 0.f;
  p.startNewSubPath(X(0.f), Y(0.f));
  u += wd;
  p.lineTo(X(u), Y(0.f));
  for (int i = 1; i <= 16; ++i) // attack (mirror curve)
  {
    const float k = float(i) / 16.f;
    p.lineTo(X(u + k * wa), Y(lin ? k : 1.f - (1.f - k) * (1.f - k)));
  }
  u += wa;
  for (int i = 1; i <= 16; ++i) // decay
  {
    const float k = float(i) / 16.f;
    p.lineTo(X(u + k * wdc), Y(sus + (1.f - sus) * curve(1.f - k)));
  }
  u += wdc;
  p.lineTo(X(u + ws), Y(sus));
  u += ws;
  for (int i = 1; i <= 16; ++i) // release
  {
    const float k = float(i) / 16.f;
    p.lineTo(X(u + k * wr), Y(sus * curve(1.f - k)));
  }
  Path fill(p);
  fill.lineTo(a.getRight(), a.getBottom());
  fill.closeSubPath();
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.28f), 0.f, a.getY(), col::accent.withAlpha(0.02f), 0.f,
                                   a.getBottom(), false));
  g.fillPath(fill);
  g.setColour(col::accent);
  g.strokePath(p, PathStrokeType(1.5f, PathStrokeType::curved, PathStrokeType::rounded));

  // live level of the last played voice
  const float lvl = ui.live.env[size_t(liveIndex)].load(std::memory_order_relaxed);
  if (lvl > 0.001f)
  {
    g.setColour(col::mod.withAlpha(0.8f));
    g.drawHorizontalLine(int(Y(lvl)), a.getX(), a.getRight());
    g.fillEllipse(Rectangle<float>(5.f, 5.f).withCentre({a.getRight() - 3.f, Y(lvl)}));
  }
}

void LfoGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 4.f);
  const auto a = r.reduced(6.f, 5.f);
  const int shape = ui.get(shapeId);
  const float amt = 0.85f;
  const float alpha = ui.get(amtId) > 0 ? 1.f : 0.35f;
  g.setColour(col::line);
  g.drawHorizontalLine(int(a.getCentreY()), a.getX(), a.getRight());
  const float morph = float(ui.get(morphId)) / 100.f, sym = float(ui.get(symId)) / 100.f;
  Path p;
  const int n = 192;
  uint32_t seed = 0x1234567u;
  float held = 0.f;
  for (int i = 0; i <= n; ++i)
  {
    const float ph = std::fmod(float(i) / float(n) * 2.f, 1.f); // two cycles
    if (shape == 4 && i % (n / 8) == 0)
    {
      seed = seed * 1664525u + 1013904223u;
      held = float(seed >> 8) * (2.f / 16777216.f) - 1.f;
    }
    const float v = evo::Lfo::shapeValue(ph, shape, held, morph, sym);
    const float px = a.getX() + a.getWidth() * float(i) / float(n);
    const float py = a.getCentreY() - v * amt * a.getHeight() * 0.5f;
    if (i == 0) p.startNewSubPath(px, py);
    else p.lineTo(px, py);
  }
  g.setColour(col::accent.withAlpha(0.15f * alpha));
  g.strokePath(p, PathStrokeType(5.f));
  g.setColour(col::accent.withAlpha(alpha));
  g.strokePath(p, PathStrokeType(1.5f));
  // live output of the last played voice
  const float v = ui.live.lfo[size_t(index)].load(std::memory_order_relaxed);
  if (std::abs(v) > 0.0005f)
  {
    const float py = a.getCentreY() - v * a.getHeight() * 0.5f;
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({a.getRight() - 3.f, py}));
  }
}

void RouteList::refresh()
{
  StringArray l;
  for (const auto& r : allRoutes(ui))
    l.add(r.name.paddedRight(' ', 11) + String(evo::sourceName(r.source)).paddedRight(' ', 13) + "-> "
          + String(evo::destName(r.dest)).paddedRight(' ', 15) + String(roundToInt(r.amount * 100.f)) + "%");
  if (l != lines)
  {
    lines = l;
    repaint();
  }
}

void RouteList::paint(Graphics& g)
{
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.f);
  g.setFont(monoFont(12.f));
  g.setColour(col::accent);
  if (lines.isEmpty())
  {
    g.drawText("no modulation programmed", getLocalBounds().reduced(8), Justification::topLeft);
    return;
  }
  int y = 6;
  for (const auto& l : lines)
  {
    g.drawText(l, 8, y, getWidth() - 16, 15, Justification::left);
    y += 16;
  }
}

} // namespace evoui
