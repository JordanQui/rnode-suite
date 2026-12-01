#include "ui/ModMatrixView.h"

namespace gui
{

using namespace juce;
using granu::kNumDests;
using granu::kNumSources;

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
  const bool active = ui.live().activeVoices.load(rl) > 0;

  // column heads
  for (int d = 0; d < kNumDests; ++d)
  {
    bool used = false;
    for (int s = 0; s < kNumSources; ++s) used = used || std::abs(shownAmt[size_t(s * kNumDests + d)]) > 0.01f;
    const auto c = cell(0, d);
    g.setColour(d == hotD ? col::text : (used ? col::accent : col::dim.brighter(0.2f)));
    g.setFont(uiFont(8.5f));
    g.drawFittedText(granu::destShort(d), Rectangle<float>(c.getX(), 0.f, c.getWidth(), float(kHeadH)).toNearestInt(),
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
      const bool bip = granu::sourceIsBipolar(s);
      const float x0 = bip ? lab.getCentreX() : lab.getX();
      const float x1 = bip ? lab.getCentreX() + v * lab.getWidth() * 0.5f : lab.getX() + v * lab.getWidth();
      g.setColour(col::mod.withAlpha(0.28f));
      g.fillRoundedRectangle(Rectangle<float>(std::min(x0, x1), lab.getY(), std::abs(x1 - x0), lab.getHeight()), 3.f);
    }
    g.setColour(s == hotS ? col::text : col::text.withAlpha(0.8f));
    g.setFont(uiFont(8.5f));
    g.drawFittedText(granu::sourceShort(s), lab.reduced(5.f, 0.f).toNearestInt(), Justification::centredLeft, 1);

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
      g.drawText(String(roundToInt(a)), c, Justification::centred);
    }
  }
}

void ModMatrixView::refresh()
{
  const auto rl = std::memory_order_relaxed;
  bool changed = false;
  for (int s = 0; s < kNumSources; ++s)
  {
    const float v = float(ui.live().src[size_t(s)].load(rl));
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
  const bool act = ui.live().activeVoices.load(rl) > 0;
  if (changed || act != shownActive)
  {
    shownActive = act;
    repaint();
  }
}

void ModMatrixView::showCell(int s, int d)
{
  if (ui.show)
    ui.show(String(granu::sourceName(s)) + " > " + String(granu::destName(d)).toUpperCase(),
            String(granu::valueToText(granu::modParam(s, d), amount(s, d))));
}

void ModMatrixView::setAmount(int s, int d, float v, bool gesture)
{
  auto* p = ui.param(granu::modParam(s, d));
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
    m.addSectionHeader(String(granu::sourceName(s)) + " > " + granu::destName(d));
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
  ui.param(granu::modParam(s, d))->beginChangeGesture();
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
  ui.param(granu::modParam(dragS, dragD))->endChangeGesture();
  dragS = dragD = -1;
  repaint();
}

void ModMatrixView::mouseDoubleClick(const MouseEvent& e)
{
  int s, d;
  if (hit(e.getPosition(), s, d)) setAmount(s, d, 0.f, true);
}

} // namespace gui
