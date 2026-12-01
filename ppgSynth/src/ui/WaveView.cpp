#include "ui/WaveView.h"

namespace gui
{

using namespace juce;

WaveView::WaveView(UiContext& u) : ui(u)
{
  setTooltip("Click / drag a wave of the stack: WAVE A (Shift or Alt: WAVE B). "
             "Pink: wave played by osc A, cyan: osc B");
}

Rectangle<float> WaveView::stackArea() const
{
  auto r = getLocalBounds().toFloat().reduced(6.f);
  return r.removeFromLeft(r.getWidth() * 0.58f);
}

Rectangle<float> WaveView::zoomArea() const
{
  auto r = getLocalBounds().toFloat().reduced(6.f);
  r.removeFromLeft(r.getWidth() * 0.58f + 8.f);
  return r;
}

// front wave (0) at the bottom left, the table goes up to the right; the
// upper waves (60..63) sit apart at the back
Point<float> WaveView::waveOrigin(int wave, Rectangle<float> area, float& w, float& h) const
{
  w = area.getWidth() * 0.62f;
  h = area.getHeight() * 0.30f;
  const float depthX = area.getWidth() - w, depthY = area.getHeight() - h;
  const float k = float(wave + (wave >= ppg::kScanWaves ? 3 : 0)) / float(ppg::kWavesPerTable - 1 + 3);
  return {area.getX() + k * depthX, area.getBottom() - h - k * depthY};
}

Path WaveView::wavePath(int wave, Rectangle<float> r, bool steps) const
{
  Path p;
  const auto* bank = ui.proc.currentBank();
  if (bank == nullptr) return p;
  const auto& wv = bank->shown[size_t(jlimit(0, ppg::kWavesPerTable - 1, wave))];
  const float dx = r.getWidth() / float(ppg::kWavePoints);
  auto yOf = [&](float v) { return r.getCentreY() - v * r.getHeight() * 0.46f; };
  p.startNewSubPath(r.getX(), yOf(float(wv[0])));
  for (int n = 0; n < ppg::kWavePoints; ++n)
  {
    const float x0 = r.getX() + float(n) * dx;
    if (steps)
    {
      p.lineTo(x0, yOf(float(wv[size_t(n)])));
      p.lineTo(x0 + dx, yOf(float(wv[size_t(n)])));
    }
    else p.lineTo(x0 + 0.5f * dx, yOf(float(wv[size_t(n)])));
  }
  return p;
}

void WaveView::resized() { shownBank = -1; }

void WaveView::renderStack()
{
  const auto area = stackArea();
  stack = Image(Image::ARGB, jmax(1, getWidth()), jmax(1, getHeight()), true);
  Graphics g(stack);
  for (int w = ppg::kWavesPerTable - 1; w >= 0; --w)
  {
    float ww, wh;
    const auto o = waveOrigin(w, area, ww, wh);
    const auto r = Rectangle<float>(o.x, o.y, ww, wh);
    const auto path = wavePath(w, r, false);
    // hide the waves behind: fill under the line with the screen colour
    Path fillP(path);
    fillP.lineTo(r.getRight(), r.getBottom());
    fillP.lineTo(r.getX(), r.getBottom());
    fillP.closeSubPath();
    g.setColour(col::ledBg);
    g.fillPath(fillP);
    const bool upper = w >= ppg::kScanWaves;
    const float a = upper ? 0.22f : 0.18f + 0.35f * (1.f - float(w) / float(ppg::kScanWaves));
    g.setColour((upper ? col::dim : col::text).withAlpha(a));
    g.strokePath(path, PathStrokeType(w % 10 == 0 ? 1.1f : 0.7f));
  }
}

void WaveView::refresh()
{
  const int bv = ui.proc.bankVersion();
  float a = float(ui.live().posA.load(std::memory_order_relaxed));
  float b = float(ui.live().posB.load(std::memory_order_relaxed));
  if (a < 0.f) a = float(ui.get(ppg::waveA));
  if (b < 0.f) b = float(ui.get(ppg::waveB));
  if (bv != shownBank || std::abs(a - shownA) > 0.05f || std::abs(b - shownB) > 0.05f)
  {
    if (bv != shownBank) stack = Image();
    shownBank = bv;
    shownA = a;
    shownB = b;
    repaint();
  }
}

void WaveView::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat();
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 6.f);
  g.setColour(col::line);
  g.drawRoundedRectangle(r.reduced(0.5f), 6.f, 1.f);
  if (!stack.isValid() || stack.getWidth() != getWidth()) renderStack();
  g.drawImageAt(stack, 0, 0);

  const auto* bank = ui.proc.currentBank();
  if (bank == nullptr) return;
  const bool hasB = ui.get(ppg::levelB) > 0.5f;
  const int ia = jlimit(0, 63, roundToInt(shownA)), ib = jlimit(0, 63, roundToInt(shownB));
  const auto area = stackArea();
  auto mark = [&](int w, Colour c) {
    float ww, wh;
    const auto o = waveOrigin(w, area, ww, wh);
    const auto p = wavePath(w, Rectangle<float>(o.x, o.y, ww, wh), false);
    g.setColour(c.withAlpha(0.25f));
    g.strokePath(p, PathStrokeType(4.f));
    g.setColour(c);
    g.strokePath(p, PathStrokeType(1.5f));
  };
  if (hasB) mark(ib, col::mod);
  mark(ia, col::accent);

  // close-up: the 128 steps of the wave played by A, B over it
  const auto z = zoomArea();
  g.setColour(col::line.withAlpha(0.6f));
  g.drawHorizontalLine(int(z.getCentreY()), z.getX(), z.getRight());
  for (int k = 1; k < 4; ++k) g.drawVerticalLine(int(z.getX() + z.getWidth() * float(k) / 4.f), z.getY() + 14.f, z.getBottom() - 4.f);
  const auto zr = z.withTrimmedTop(16.f).reduced(2.f, 4.f);
  if (hasB)
  {
    g.setColour(col::mod.withAlpha(0.8f));
    g.strokePath(wavePath(ib, zr, true), PathStrokeType(1.f));
  }
  const auto pa = wavePath(ia, zr, true);
  g.setColour(col::accent.withAlpha(0.2f));
  g.strokePath(pa, PathStrokeType(4.f));
  g.setColour(col::accent);
  g.strokePath(pa, PathStrokeType(1.4f));

  g.setFont(monoFont(10.5f, true));
  g.setColour(col::text);
  String label = String(bank->name).toUpperCase();
  g.drawText(label, z.withHeight(14.f), Justification::centredLeft);
  auto waveName = [](int w) {
    const char* l = ppg::waveLabel(w);
    return *l ? String(l) : String(w);
  };
  String pos = "A " + waveName(ia);
  if (hasB) pos += "  B " + waveName(ib);
  g.setColour(col::accent);
  g.drawText(pos, z.withHeight(14.f), Justification::centredRight);
  if (ui.get(ppg::oscDac) > 0.5f)
  {
    g.setColour(col::dim);
    g.setFont(uiFont(8.5f));
    g.drawText("CLEAN", area.withHeight(12.f), Justification::topLeft);
  }
}

int WaveView::waveAt(Point<float> p) const
{
  const auto area = stackArea();
  int best = 0;
  float bestD = 1e9f;
  for (int w = 0; w < ppg::kWavesPerTable; ++w)
  {
    float ww, wh;
    const auto o = waveOrigin(w, area, ww, wh);
    const float d = std::abs(p.y - (o.y + wh * 0.5f)) + 0.15f * std::abs(p.x - (o.x + ww * 0.5f));
    if (d < bestD)
    {
      bestD = d;
      best = w;
    }
  }
  return best;
}

void WaveView::mouseDown(const MouseEvent& e)
{
  if (!stackArea().contains(e.position)) return;
  dragParam = e.mods.isShiftDown() || e.mods.isAltDown() ? ppg::waveB : ppg::waveA;
  ui.param(dragParam)->beginChangeGesture();
  mouseDrag(e);
}

void WaveView::mouseDrag(const MouseEvent& e)
{
  if (dragParam < 0) return;
  const int w = waveAt(e.position);
  auto* p = ui.param(dragParam);
  p->setValueNotifyingHost(p->convertTo0to1(float(w)));
  if (ui.show)
    ui.show(dragParam == ppg::waveA ? "WAVE A" : "WAVE B", String(ppg::valueToText(dragParam, float(w))));
  refresh();
}

void WaveView::mouseUp(const MouseEvent&)
{
  if (dragParam >= 0) ui.param(dragParam)->endChangeGesture();
  dragParam = -1;
}

} // namespace gui
