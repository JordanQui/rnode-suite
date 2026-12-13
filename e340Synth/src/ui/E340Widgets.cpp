#include "ui/E340Widgets.h"

#include "PluginProcessor.h"
#include "dsp/Distortion.h"

namespace rnui
{

using namespace juce;
using e340::kNumDests;
using e340::kNumSources;

static void screen(Graphics& g, Rectangle<float> r)
{
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 4.f);
  g.setColour(col::line.withAlpha(0.7f));
  g.drawRoundedRectangle(r, 4.f, 1.f);
}

// ===========================================================================
// The panel of the module
// ===========================================================================

void ModuleSection::paint(Graphics& g)
{
  Section::paint(g);
  // a trace of the brushed aluminium, so that the module stays recognisable
  const auto r = getLocalBounds().toFloat().reduced(3.f).withTrimmedTop(19.f);
  g.setGradientFill(ColourGradient(Colours::white.withAlpha(0.055f), 0.f, r.getY(), Colours::white.withAlpha(0.015f), 0.f, r.getBottom(), false));
  g.fillRoundedRectangle(r, 5.f);
  g.setColour(Colours::white.withAlpha(0.018f));
  for (float y = r.getY() + 2.f; y < r.getBottom() - 2.f; y += 3.f) g.drawHorizontalLine(int(y), r.getX() + 2.f, r.getRight() - 2.f);
  g.setColour(Colour(0xffb9bcc8).withAlpha(0.35f));
  g.drawRoundedRectangle(r, 5.f, 1.f);
  g.setColour(Colour(0xffb9bcc8).withAlpha(0.6f));
  for (auto p : {r.getTopLeft().translated(7.f, 7.f), r.getTopRight().translated(-7.f, 7.f), r.getBottomLeft().translated(7.f, -7.f),
                 r.getBottomRight().translated(-7.f, -7.f)})
    g.fillEllipse(Rectangle<float>(4.f, 4.f).withCentre(p));
}

// ===========================================================================
// Cloud
// ===========================================================================

static Colour oscColour(int i) { return col::accent.interpolatedWith(col::mod, float(i) / 7.f); }

void CloudView::tick()
{
  const auto rl = std::memory_order_relaxed;
  const bool on = ui.live.voices.load(rl) > 0;
  if (on)
  {
    for (size_t i = 0; i < 8; ++i)
      trail[i][size_t(head)] = std::log2(jlimit(0.02f, 50.f, ui.live.ratio[i].load(rl)));
    count[size_t(head)] = ui.live.count.load(rl);
    head = (head + 1) % kTrail;
    filled = std::min(filled + 1, kTrail);
  }
  if (on || wasOn) repaint();
  wasOn = on;
}

void CloudView::paint(Graphics& g)
{
  const auto rl = std::memory_order_relaxed;
  auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  r = r.reduced(8.f);
  const bool on = ui.live.voices.load(rl) > 0;
  const int n = ui.live.count.load(rl);

  // --- phases: eight hands of one clock, the arrow is their mean -----------------
  const float d = std::min(r.getHeight() - 16.f, r.getWidth() * 0.36f);
  auto left = r.removeFromLeft(d + 6.f);
  const auto c = Point<float>(left.getX() + d * 0.5f, left.getY() + d * 0.5f);
  const float rad = d * 0.5f - 6.f;
  g.setColour(col::line);
  g.drawEllipse(Rectangle<float>(2.f * rad, 2.f * rad).withCentre(c), 1.f);
  g.setColour(col::line.withAlpha(0.5f));
  g.drawEllipse(Rectangle<float>(rad, rad).withCentre(c), 1.f);
  Point<float> mean;
  if (on)
  {
    for (int i = n - 1; i >= 0; --i)
    {
      const float a = MathConstants<float>::twoPi * ui.live.phase[size_t(i)].load(rl);
      const Point<float> u(std::sin(a), -std::cos(a));
      mean += u / float(n);
      const auto p = c + u * rad;
      g.setColour(oscColour(i).withAlpha(0.25f));
      g.drawLine({c, p}, 1.f);
      g.fillEllipse(Rectangle<float>(13.f, 13.f).withCentre(p));
      g.setColour(oscColour(i));
      g.fillEllipse(Rectangle<float>(7.f, 7.f).withCentre(p));
    }
    g.setColour(Colours::white.withAlpha(0.9f));
    g.drawArrow({c, c + mean * rad}, 1.6f, 6.f, 6.f);
  }
  g.setFont(monoFont(9.f, true));
  g.setColour(col::dim);
  g.drawText("PHASE ORDER", Rectangle<float>(left.getX(), left.getBottom() - 13.f, left.getWidth(), 12.f), Justification::centredLeft);
  g.setColour(on ? col::text : col::dim);
  g.drawText(on ? String(roundToInt(100.f * ui.live.order.load(rl))) + "%" : "--", Rectangle<float>(left.getX(), left.getBottom() - 13.f, left.getWidth() - 8.f, 12.f),
             Justification::centredRight);

  // --- frequencies over the last seconds ----------------------------------------------
  r.removeFromLeft(6.f);
  auto foot = r.removeFromBottom(13.f);
  float top = 0.02f;
  for (int k = 0; k < filled; ++k)
    for (int i = 0; i < count[size_t((head + kTrail - 1 - k) % kTrail)]; ++i)
      top = std::max(top, std::abs(trail[size_t(i)][size_t((head + kTrail - 1 - k) % kTrail)]));
  scale += (jlimit(0.03f, 4.5f, top * 1.1f) - scale) * 0.15f;
  g.setColour(col::line.withAlpha(0.7f));
  g.drawHorizontalLine(int(r.getCentreY()), r.getX(), r.getRight());
  g.saveState();
  g.reduceClipRegion(r.toNearestInt());
  for (int i = 7; i >= 0; --i)
  {
    Path p;
    bool pen = false;
    for (int k = filled - 1; k >= 0; --k)
    {
      const size_t at = size_t((head + kTrail - 1 - k) % kTrail);
      if (i >= count[at]) { pen = false; continue; }
      const float x = r.getRight() - r.getWidth() * float(k) / float(kTrail - 1), y = r.getCentreY() - 0.5f * r.getHeight() * trail[size_t(i)][at] / scale;
      if (pen) p.lineTo(x, y);
      else p.startNewSubPath(x, y);
      pen = true;
    }
    g.setColour(oscColour(i).withAlpha(on ? 0.16f : 0.06f));
    g.strokePath(p, PathStrokeType(4.f));
    g.setColour(oscColour(i).withAlpha(on ? 0.9f : 0.35f));
    g.strokePath(p, PathStrokeType(1.2f));
  }
  g.restoreState();
  g.setFont(monoFont(9.f, true));
  g.setColour(col::dim);
  const float cents = scale * 1200.f;
  g.drawText("FREQUENCIES", foot, Justification::centredLeft);
  g.drawText("+-" + (cents < 1200.f ? String(roundToInt(cents)) + " ct" : String(cents / 1200.f, 1) + " oct"), foot, Justification::centredRight);
}

// ===========================================================================
// Envelope
// ===========================================================================

void EnvGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(6.f, 6.f);
  const float at = ui.get(base), de = ui.get(base + 1), su = ui.get(base + 2) / 100.f, re = ui.get(base + 3);
  const bool loop = ui.geti(base + 4) == 1;
  // square-root time axis: 1 ms and 10 s both show
  auto w = [](float t) { return std::pow(t, 0.4f); };
  const float total = w(at) + w(de) + 0.5f + w(re);
  Path p;
  float x = a.getX();
  auto X = [&](float t) { return t / total * a.getWidth(); };
  auto Y = [&](float v) { return a.getBottom() - v * a.getHeight(); };
  p.startNewSubPath(x, Y(0.f));
  for (int i = 1; i <= 16; ++i) p.lineTo(x + X(w(at)) * float(i) / 16.f, Y(1.25f * (1.f - std::exp(-1.6094f * float(i) / 16.f))));
  x += X(w(at));
  for (int i = 1; i <= 24; ++i) p.lineTo(x + X(w(de)) * float(i) / 24.f, Y(su + (1.f - su) * std::exp(-5.f * float(i) / 24.f)));
  x += X(w(de));
  p.lineTo(x + X(0.5f), Y(su));
  x += X(0.5f);
  for (int i = 1; i <= 24; ++i) p.lineTo(x + X(w(re)) * float(i) / 24.f, Y(su * std::exp(-5.f * float(i) / 24.f)));
  g.setColour(col::accent.withAlpha(0.14f));
  Path fill(p);
  fill.lineTo(a.getRight(), a.getBottom());
  fill.closeSubPath();
  g.fillPath(fill);
  g.setColour(col::accent);
  g.strokePath(p, PathStrokeType(1.4f));
  const float lv = live();
  if (lv > 0.002f)
  {
    g.setColour(col::mod.withAlpha(0.8f));
    g.drawHorizontalLine(int(Y(std::min(lv, 1.f))), a.getX(), a.getRight());
  }
  if (loop)
  {
    g.setColour(col::mod);
    g.setFont(monoFont(8.5f, true));
    g.drawText("LOOP", a, Justification::topRight);
  }
}

// ===========================================================================
// Matrix (from ppgSynth)
// ===========================================================================

ModMatrixView::ModMatrixView(UiContext& u) : ui(u)
{
  setTooltip("Drag a cell up / down to set the amount (Shift: fine). Double-click: clear. Right-click: values");
}

Rectangle<float> ModMatrixView::cell(int s, int d) const
{
  const float w = float(getWidth() - kLabelW) / float(kNumDests);
  const float h = float(getHeight() - kHeadH) / float(kNumSources);
  return {float(kLabelW) + float(d) * w, float(kHeadH) + float(s) * h, w, h};
}

bool ModMatrixView::hit(Point<int> p, int& s, int& d) const
{
  if (p.x < kLabelW || p.y < kHeadH) return false;
  const float w = float(getWidth() - kLabelW) / float(kNumDests);
  const float h = float(getHeight() - kHeadH) / float(kNumSources);
  d = jlimit(0, kNumDests - 1, int(float(p.x - kLabelW) / w));
  s = jlimit(0, kNumSources - 1, int(float(p.y - kHeadH) / h));
  return true;
}

void ModMatrixView::paint(Graphics& g)
{
  const auto rl = std::memory_order_relaxed;
  const bool active = ui.live.voices.load(rl) > 0;

  // column heads
  for (int d = 0; d < kNumDests; ++d)
  {
    bool used = false;
    for (int s = 0; s < kNumSources; ++s) used = used || std::abs(shownAmt[size_t(s * kNumDests + d)]) > 0.01f;
    const auto c = cell(0, d);
    g.setColour(d == hotD ? col::text : (used ? col::accent : col::dim.brighter(0.2f)));
    g.setFont(uiFont(8.5f));
    g.drawFittedText(e340::destShort(d), Rectangle<float>(c.getX(), 0.f, c.getWidth(), float(kHeadH)).toNearestInt(),
                     Justification::centred, 1);
  }

  for (int s = 0; s < kNumSources; ++s)
  {
    const auto row = cell(s, 0);
    // row label + live source meter
    const auto lab = Rectangle<float>(0.f, row.getY(), float(kLabelW) - 6.f, row.getHeight()).reduced(0.f, 1.f);
    g.setColour(col::faceDark);
    g.fillRoundedRectangle(lab, 3.f);
    const float v = shownSrc[size_t(s)];
    if (active && std::abs(v) > 0.002f)
    {
      const bool bip = e340::sourceIsBipolar(s);
      const float x0 = bip ? lab.getCentreX() : lab.getX();
      const float x1 = bip ? lab.getCentreX() + v * lab.getWidth() * 0.5f : lab.getX() + v * lab.getWidth();
      g.setColour(col::mod.withAlpha(0.28f));
      g.fillRoundedRectangle(Rectangle<float>(std::min(x0, x1), lab.getY(), std::abs(x1 - x0), lab.getHeight()), 3.f);
    }
    g.setColour(s == hotS ? col::text : col::text.withAlpha(0.8f));
    g.setFont(uiFont(8.5f));
    g.drawFittedText(e340::sourceShort(s), lab.reduced(5.f, 0.f).toNearestInt(), Justification::centredLeft, 1);

    for (int d = 0; d < kNumDests; ++d)
    {
      const auto c = cell(s, d).reduced(1.5f, 1.f);
      const float a = shownAmt[size_t(s * kNumDests + d)];
      const bool hot = s == hotS && d == hotD;
      g.setColour(col::faceDark);
      g.fillRoundedRectangle(c, 2.5f);
      if (hot || (s == dragS && d == dragD))
      {
        g.setColour(col::accent.withAlpha(0.7f));
        g.drawRoundedRectangle(c, 2.5f, 1.f);
      }
      else if (s == hotS || d == hotD)
      {
        g.setColour(col::line.brighter(0.3f));
        g.drawRoundedRectangle(c, 2.5f, 1.f);
      }
      if (std::abs(a) <= 0.01f)
      {
        g.setColour(col::line.brighter(0.15f));
        g.fillEllipse(Rectangle<float>(2.f, 2.f).withCentre(c.getCentre()));
        continue;
      }
      // amount bar from the centre, glow when the source moves it
      const float half = c.getWidth() * 0.5f - 2.f;
      const float x1 = c.getCentreX() + a / 100.f * half;
      const auto bar = Rectangle<float>(std::min(c.getCentreX(), x1), c.getY() + 2.f, std::abs(x1 - c.getCentreX()),
                                        c.getHeight() - 4.f);
      const float act = active ? std::min(1.f, std::abs(a / 100.f * v) * 3.f) : 0.f;
      if (act > 0.02f)
      {
        g.setColour(col::mod.withAlpha(0.25f * act));
        g.fillRoundedRectangle(c, 2.5f);
      }
      g.setColour(col::accent.withAlpha(0.75f));
      g.fillRoundedRectangle(bar, 1.5f);
      g.setColour(col::text);
      g.setFont(monoFont(8.5f, true));
      g.drawText(std::abs(a) < 9.95f && std::abs(a - std::round(a)) > 0.05f ? String(a, 1) : String(roundToInt(a)), c, Justification::centred);
    }
  }
}

void ModMatrixView::refresh()
{
  const auto rl = std::memory_order_relaxed;
  bool changed = false;
  for (int s = 0; s < kNumSources; ++s)
  {
    const float v = jlimit(-1.f, 1.f, ui.live.src[size_t(s)].load(rl)) * (ui.live.src[size_t(s)].load(rl) < 0.f && !e340::sourceIsBipolar(s) ? 0.f : 1.f);
    if (std::abs(v - shownSrc[size_t(s)]) > 0.004f)
    {
      shownSrc[size_t(s)] = v;
      changed = true;
    }
    for (int d = 0; d < kNumDests; ++d)
    {
      const float a = amount(s, d);
      if (std::abs(a - shownAmt[size_t(s * kNumDests + d)]) > 1e-4f)
      {
        shownAmt[size_t(s * kNumDests + d)] = a;
        changed = true;
      }
    }
  }
  const bool act = ui.live.voices.load(rl) > 0;
  if (changed || act != shownActive)
  {
    shownActive = act;
    repaint();
  }
}

void ModMatrixView::showCell(int s, int d)
{
  if (ui.show)
    ui.show(String(e340::sourceName(s)) + " > " + String(e340::destName(d)).toUpperCase(),
            String(e340::valueToText(e340::paramDefs()[size_t(e340::modParam(s, d))], amount(s, d))));
}

void ModMatrixView::setAmount(int s, int d, float v, bool gesture)
{
  auto* p = ui.param(e340::modParam(s, d));
  if (gesture) p->beginChangeGesture();
  p->setValueNotifyingHost(p->convertTo0to1(jlimit(-100.f, 100.f, v)));
  if (gesture) p->endChangeGesture();
  refresh();
  showCell(s, d);
}

void ModMatrixView::mouseMove(const MouseEvent& e)
{
  int s = -1, d = -1;
  if (!hit(e.getPosition(), s, d)) s = d = -1;
  if (s != hotS || d != hotD)
  {
    hotS = s;
    hotD = d;
    if (s >= 0) showCell(s, d);
    repaint();
  }
}

void ModMatrixView::mouseExit(const MouseEvent&)
{
  hotS = hotD = -1;
  repaint();
}

void ModMatrixView::mouseDown(const MouseEvent& e)
{
  int s, d;
  if (!hit(e.getPosition(), s, d)) return;
  if (e.mods.isPopupMenu())
  {
    PopupMenu m;
    m.addSectionHeader(String(e340::sourceName(s)) + " > " + e340::destName(d));
    const int vals[] = {100, 50, 25, 10, 0, -10, -25, -50, -100};
    for (int i = 0; i < 9; ++i) m.addItem(i + 1, (vals[i] > 0 ? "+" : "") + String(vals[i]) + " %");
    m.showMenuAsync(PopupMenu::Options().withTargetComponent(this), [this, s, d, vals](int r) {
      if (r > 0) setAmount(s, d, float(vals[r - 1]), true);
    });
    return;
  }
  if (e.mods.isAltDown())
  {
    setAmount(s, d, 0.f, true);
    return;
  }
  dragS = s;
  dragD = d;
  dragStart = amount(s, d);
  ui.param(e340::modParam(s, d))->beginChangeGesture();
  showCell(s, d);
}

void ModMatrixView::mouseDrag(const MouseEvent& e)
{
  if (dragS < 0) return;
  const float k = e.mods.isShiftDown() ? 0.1f : 0.6f;
  setAmount(dragS, dragD, std::round((dragStart - float(e.getDistanceFromDragStartY()) * k) * 10.f) / 10.f, false);
}

void ModMatrixView::mouseUp(const MouseEvent&)
{
  if (dragS < 0) return;
  ui.param(e340::modParam(dragS, dragD))->endChangeGesture();
  dragS = dragD = -1;
  repaint();
}

void ModMatrixView::mouseDoubleClick(const MouseEvent& e)
{
  int s, d;
  if (hit(e.getPosition(), s, d)) setAmount(s, d, 0.f, true);
}

// ===========================================================================
// Segment switch
// ===========================================================================

SegmentSwitch::SegmentSwitch(UiContext& u, int id, StringArray l, const String& t)
    : ui(u), paramId(id), labels(std::move(l)), title(t)
{
  att = std::make_unique<ParameterAttachment>(*ui.param(id), [this](float v) {
    value = roundToInt(v);
    repaint();
  });
  att->sendInitialUpdate();
}

Rectangle<float> SegmentSwitch::track() const
{
  auto r = getLocalBounds().toFloat();
  if (title.isNotEmpty()) r.removeFromTop(14.f);
  return r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 24.f));
}

void SegmentSwitch::paint(Graphics& g)
{
  if (title.isNotEmpty())
  {
    g.setColour(col::dim.brighter(0.35f));
    g.setFont(uiFont(9.5f));
    g.drawFittedText(title.toUpperCase(), getLocalBounds().removeFromTop(13), Justification::centred, 1);
  }
  const auto t = track();
  g.setColour(col::faceDark);
  g.fillRoundedRectangle(t, 5.f);
  g.setColour(col::line.brighter(0.15f));
  g.drawRoundedRectangle(t, 5.f, 1.f);
  const int n = labels.size();
  const float w = t.getWidth() / float(n);
  for (int i = 0; i < n; ++i)
  {
    const auto seg = Rectangle<float>(t.getX() + w * float(i), t.getY(), w, t.getHeight()).reduced(2.f);
    const bool on = i == value;
    if (on)
    {
      g.setColour(col::accent.withAlpha(0.22f));
      g.fillRoundedRectangle(seg, 4.f);
      g.setColour(col::accent);
      g.drawRoundedRectangle(seg, 4.f, 1.f);
    }
    g.setColour(on ? col::text : col::dim);
    g.setFont(uiFont(9.5f));
    g.drawFittedText(labels[i], seg.toNearestInt(), Justification::centred, 1);
  }
}

void SegmentSwitch::mouseDown(const MouseEvent& e)
{
  const auto t = track();
  if (!t.contains(e.position)) return;
  const int i = jlimit(0, labels.size() - 1, int((e.position.x - t.getX()) / t.getWidth() * float(labels.size())));
  att->setValueAsCompleteGesture(float(i));
  if (ui.show) ui.show(String(e340::paramDefs()[size_t(paramId)].name).toUpperCase(), ui.text(paramId));
}

// ===========================================================================
// Distortion curve / meter
// ===========================================================================

void DistGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  auto a = r.reduced(8.f, 8.f).withTrimmedBottom(14.f);
  a = a.withSizeKeepingCentre(std::min(a.getWidth(), a.getHeight()), std::min(a.getWidth(), a.getHeight()));
  const int amount = ui.geti(e340::distortion);
  const float drive = float(e340::DistortionGate::driveFor(double(amount)));
  const bool on = amount > 0, driven = amount >= 2;
  auto X = [&](float x) { return a.getCentreX() + 0.5f * x * a.getWidth(); };
  auto Y = [&](float y) { return a.getCentreY() - 0.5f * y * a.getHeight(); };
  auto shape = [&](float x) { return driven ? float(e340::DistortionGate::kMakeup) * std::tanh(drive * x) : x; };
  g.setColour(col::line.withAlpha(0.6f));
  g.drawVerticalLine(int(a.getCentreX()), a.getY(), a.getBottom());
  g.drawHorizontalLine(int(a.getCentreY()), a.getX(), a.getRight());
  Path p;
  const int n = 96;
  for (int i = 0; i <= n; ++i)
  {
    const float x = -1.f + 2.f * float(i) / float(n);
    if (i == 0) p.startNewSubPath(X(x), Y(shape(x)));
    else p.lineTo(X(x), Y(shape(x)));
  }
  g.setColour(on ? col::accent : col::dim.withAlpha(0.5f));
  g.strokePath(p, PathStrokeType(on ? 1.6f : 1.f));
  const float in = std::min(1.f, float(ui.live.distIn.load(std::memory_order_relaxed)));
  if (on && in > 0.002f)
  {
    g.setColour(col::mod.withAlpha(0.5f));
    g.drawVerticalLine(int(X(in)), a.getY(), a.getBottom());
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({X(in), Y(shape(in))}));
  }
  auto foot = r.reduced(8.f, 0.f).removeFromBottom(16.f);
  const float gate = on ? float(ui.live.distGate.load(std::memory_order_relaxed)) : 0.f;
  const auto led = Rectangle<float>(7.f, 7.f).withCentre({foot.getX() + 4.f, foot.getCentreY()});
  g.setColour(col::accent.withAlpha(0.15f + 0.85f * gate));
  g.fillEllipse(led);
  if (gate > 0.05f)
  {
    g.setColour(col::accent.withAlpha(0.3f * gate));
    g.fillEllipse(led.expanded(3.f));
  }
  g.setFont(monoFont(9.f, true));
  g.setColour(on ? col::text : col::dim);
  g.drawText("GATE", foot.withTrimmedLeft(12.f), Justification::left);
  g.setColour(driven ? col::accent : col::dim);
  g.drawText(driven ? "+" + String(roundToInt(20.f * std::log10(drive))) + " dB" : (on ? "no drive" : "off"), foot,
             Justification::right);
}

void Meter::tick()
{
  const float p = float(ui.live.peak.load(std::memory_order_relaxed));
  const float v = jlimit(0.f, 1.f, (20.f * std::log10(p + 1e-6f) + 48.f) / 48.f);
  if (std::abs(v - level) > 0.004f)
  {
    level = v;
    repaint();
  }
}

void Meter::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat();
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 3.f);
  const int segs = 24;
  const float h = (r.getHeight() - 4.f) / float(segs);
  for (int i = 0; i < segs; ++i)
  {
    const float v = float(i + 1) / float(segs);
    const auto s = Rectangle<float>(r.getX() + 2.f, r.getBottom() - 2.f - h * float(i + 1), r.getWidth() - 4.f, h - 1.f);
    const Colour c = i >= segs - 2 ? Colours::white : col::accent;
    g.setColour(v <= level ? c : c.withAlpha(0.08f));
    g.fillRect(s);
  }
}

// ===========================================================================
// Tuning
// ===========================================================================

TuningBox::TuningBox(E340Processor& p, UiContext& u)
    : proc(p), ui(u), system(u, e340::tuning, "Tuning"), root(u, e340::tuningRoot, "Root")
{
  for (Component* c : {static_cast<Component*>(&system), static_cast<Component*>(&root),
                       static_cast<Component*>(&loadScl), static_cast<Component*>(&loadKbm)})
    addAndMakeVisible(*c);
  loadScl.onClick = [this] { load(false); };
  loadKbm.onClick = [this] { load(true); };
  loadScl.setTooltip("Load a Scala scale (.scl): selects the 'Scala File' tuning");
  loadKbm.setTooltip("Optional Scala keyboard mapping (.kbm) for the loaded scale");
}

void TuningBox::load(bool kbm)
{
  chooser = std::make_unique<FileChooser>(kbm ? "Load a Scala keyboard mapping" : "Load a Scala scale",
                                          File::getSpecialLocation(File::userHomeDirectory), kbm ? "*.kbm" : "*.scl");
  chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                       [this, kbm](const FileChooser& fc) {
                         const auto f = fc.getResult();
                         if (!f.existsAsFile()) return;
                         const auto text = f.loadFileAsString();
                         if (kbm) proc.setScala(proc.scalaText(), text);
                         else proc.setScala(text, proc.kbmText());
                         ui.set(e340::tuning, float(e340::kTunScala));
                         if (ui.show) ui.show("TUNING LOADED", f.getFileName().toUpperCase());
                       });
}

void TuningBox::resized()
{
  auto r = getLocalBounds();
  auto top = r.removeFromTop(38);
  system.setBounds(top.removeFromLeft(top.getWidth() * 64 / 100).reduced(2, 0));
  root.setBounds(top.reduced(2, 0));
  r.removeFromTop(4);
  auto b = r.removeFromTop(22);
  loadScl.setBounds(b.removeFromLeft(b.getWidth() * 64 / 100).reduced(2, 0));
  loadKbm.setBounds(b.reduced(2, 0));
}

void TuningBox::refresh()
{
  String s;
  const int sys = ui.geti(e340::tuning);
  const auto& info = proc.tuningInfo();
  if (sys == e340::kTunMtsEsp) s = String("MTS-ESP: ") + (proc.mtsMasterConnected() ? "master connected" : "no master");
  else if (!info.ok) s = "ERROR " + String(info.error);
  else s = String(info.name) + "  " + String(info.degrees) + " notes";
  if (s != shown)
  {
    shown = s;
    repaint();
  }
}

void TuningBox::paint(Graphics& g)
{
  auto r = getLocalBounds().withTrimmedTop(66).toFloat();
  if (r.getHeight() < 12.f) return;
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r.withHeight(18.f), 3.f);
  g.setColour(col::led);
  g.setFont(monoFont(10.5f));
  g.drawFittedText(shown, r.withHeight(18.f).reduced(6.f, 0.f).toNearestInt(), Justification::centredLeft, 1);
}

} // namespace rnui
