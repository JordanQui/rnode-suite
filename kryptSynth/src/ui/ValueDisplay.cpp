#include "ui/ValueDisplay.h"

namespace gui
{

using namespace juce;
using namespace krypt;

ValuePanel::ValuePanel(UiContext& u, int g) : ui(u), group(g)
{
  for (int i = 0; i < 4; ++i)
  {
    auto& b = selBtn[i];
    b.setButtonText(dynShort(group * 4 + i));
    b.setClickingTogglesState(false);
    b.setTooltip(String("Show ") + dynName(group * 4 + i) + " for the 16 pads");
    b.onClick = [this, i] { select(i); };
    addAndMakeVisible(b);
  }
  static const char* names[3] = {"DRW", "RND", "VAR"};
  static const char* tips[3] = {"Draw the value of every pad", "The bars under the mouse get random values",
                                "Drag up / down: all 16 values move together, their offsets kept"};
  for (int i = 0; i < 3; ++i)
  {
    modeBtn[i].setButtonText(names[i]);
    modeBtn[i].setTooltip(tips[i]);
    modeBtn[i].onClick = [this, i] {
      mode = i;
      for (int k = 0; k < 3; ++k) modeBtn[k].setToggleState(k == mode, dontSendNotification);
    };
    addAndMakeVisible(modeBtn[i]);
  }
  modeBtn[0].setToggleState(true, dontSendNotification);
  valBtn.setTooltip(group == 0 ? "Random START / PITCH / SPEED / GRAIN for the 16 pads (Krypt Val)"
                               : "Random PAN / CUTOFF / SIZE / SEND for the 16 pads (Krypt Val)");
  modBtn.setTooltip("Random velocity ranges and phases of this side (Krypt Mod)");
  valBtn.onClick = [this] {
    ui.proc.randomValues(group);
    if (ui.show) ui.show(group == 0 ? "RANDOM SAMPLE VALUES" : "RANDOM EFFECT VALUES", "16 pads");
  };
  modBtn.onClick = [this] {
    ui.proc.randomMods(group);
    if (ui.show) ui.show(group == 0 ? "RANDOM SAMPLE MODS" : "RANDOM EFFECT MODS", "ranges / phases");
  };
  addAndMakeVisible(valBtn);
  addAndMakeVisible(modBtn);
  rng = std::make_unique<Knob>(ui, modRange(group * 4), "RANGE");
  phs = std::make_unique<Knob>(ui, modPhase(group * 4), "PHASE");
  addAndMakeVisible(*rng);
  addAndMakeVisible(*phs);
  select(0);
}

void ValuePanel::select(int i)
{
  sel = jlimit(0, 3, i);
  for (int k = 0; k < 4; ++k) selBtn[k].setToggleState(k == sel, dontSendNotification);
  rng->rebind(modRange(dynParam()));
  phs->rebind(modPhase(dynParam()));
  repaint();
}

void ValuePanel::resized()
{
  auto r = getLocalBounds();
  auto left = r.removeFromLeft(58);
  const int bh = left.getHeight() / 4;
  for (int i = 0; i < 4; ++i) selBtn[i].setBounds(left.removeFromTop(bh).reduced(1, 2));
  r.removeFromLeft(6);
  auto right = r.removeFromRight(78);
  r.removeFromRight(6);
  auto btns = right.removeFromBottom(24);
  valBtn.setBounds(btns.removeFromLeft(btns.getWidth() / 2).reduced(1, 0));
  modBtn.setBounds(btns.reduced(1, 0));
  right.removeFromBottom(4);
  rng->setBounds(right.removeFromTop(right.getHeight() / 2));
  phs->setBounds(right);
  auto modes = r.removeFromBottom(20);
  const int mw = modes.getWidth() / 3;
  for (int i = 0; i < 3; ++i) modeBtn[i].setBounds(modes.removeFromLeft(mw).reduced(1, 0));
  r.removeFromBottom(3);
  numbers = r.removeFromBottom(12);
  bars = r;
}

int ValuePanel::padAtX(float x) const
{
  return jlimit(0, kNumPads - 1, int((x - float(bars.getX())) / float(bars.getWidth()) * float(kNumPads)));
}

float ValuePanel::valueAtY(float y) const
{
  return jlimit(0.f, 1.f, 1.f - (y - float(bars.getY())) / float(std::max(1, bars.getHeight())));
}

void ValuePanel::paint(Graphics& g)
{
  const auto br = bars.toFloat();
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(br.expanded(2.f), 4.f);
  g.setColour(col::line);
  g.drawRoundedRectangle(br.expanded(2.f), 4.f, 1.f);
  const int d = dynParam();
  const int id0 = padParam(0, d);
  const auto& def = paramDefs()[size_t(id0)];
  const bool bipolar = def.min < 0.f && def.max > 0.f;
  const float zero = bipolar ? normOf(id0, 0.f) : 0.f;
  const float yZero = br.getBottom() - zero * br.getHeight();
  g.setColour(col::line.brighter(0.2f));
  if (bipolar) g.drawHorizontalLine(int(yZero), br.getX(), br.getRight());
  for (int i = 1; i < 4; ++i)
    g.drawVerticalLine(int(br.getX() + br.getWidth() * float(i) / 4.f), br.getY(), br.getBottom());

  const float bw = br.getWidth() / float(kNumPads);
  const int selPad = ui.pad();
  for (int pd = 0; pd < kNumPads; ++pd)
  {
    const int id = padParam(pd, d);
    const float v = normOf(id, ui.get(id));
    const float x = br.getX() + float(pd) * bw;
    const float y = br.getBottom() - v * br.getHeight();
    const auto bar = Rectangle<float>(x + 2.f, std::min(y, yZero), bw - 4.f, std::max(1.5f, std::abs(yZero - y)));
    const bool hasSample = ui.proc.padSample(pd) != nullptr;
    g.setColour(col::accent.withAlpha(pd == selPad ? 0.95f : (hasSample ? 0.55f : 0.22f)));
    g.fillRect(bar);
    g.setColour(col::accent);
    g.fillRect(bar.getX(), y - 1.f, bar.getWidth(), 2.f);
    // live value of the playing voice (velocity + LFO)
    const float lvv = shownLive[size_t(pd)];
    if (lvv >= 0.f && std::abs(lvv - v) > 0.002f)
    {
      const float ly = br.getBottom() - lvv * br.getHeight();
      g.setColour(col::mod);
      g.fillRect(x + 1.f, ly - 1.f, bw - 2.f, 2.f);
    }
    g.setColour(pd == selPad ? col::accent : col::dim);
    g.setFont(monoFont(9.f, pd == selPad));
    g.drawText(String(pd + 1), Rectangle<float>(x, float(numbers.getY()), bw, float(numbers.getHeight())),
               Justification::centred);
  }
  // parameter name / selected pad value
  g.setColour(col::text.withAlpha(0.7f));
  g.setFont(monoFont(9.5f));
  const int sid = padParam(selPad, d);
  g.drawText(String(dynShort(d)) + " " + String(selPad + 1) + ": " + String(valueToText(sid, ui.get(sid))),
             br.reduced(4.f, 2.f), Justification::topLeft);
}

void ValuePanel::drawAt(Point<float> p)
{
  const int d = dynParam();
  const int pd = padAtX(p.x);
  auto put = [&](int pad, float n) {
    const int id = padParam(pad, d);
    ui.set(id, nativeOf(id, n));
  };
  if (mode == 1)
  {
    // RND: every bar crossed gets a random value
    auto& r = Random::getSystemRandom();
    const int a = lastPad < 0 ? pd : std::min(lastPad, pd), b = lastPad < 0 ? pd : std::max(lastPad, pd);
    for (int i = a; i <= b; ++i)
      if (i != lastPad || a == b) put(i, r.nextFloat());
  }
  else
  {
    // DRW: the bars between two mouse positions are interpolated
    const float v = valueAtY(p.y);
    if (lastPad < 0 || lastPad == pd) put(pd, v);
    else
    {
      const int step = pd > lastPad ? 1 : -1;
      for (int i = lastPad + step; i != pd + step; i += step)
        put(i, lastValue + (v - lastValue) * float(i - lastPad) / float(pd - lastPad));
    }
    lastValue = v;
  }
  lastPad = pd;
  const int id = padParam(pd, d);
  if (ui.show) ui.show("PAD " + String(pd + 1) + " " + String(dynShort(d)), String(valueToText(id, ui.get(id))));
  repaint();
}

void ValuePanel::mouseDown(const MouseEvent& e)
{
  const auto p = e.position;
  if (numbers.contains(p.toInt()))
  {
    if (ui.selectPad) ui.selectPad(padAtX(p.x));
    return;
  }
  if (!bars.expanded(2).contains(p.toInt())) return;
  lastPad = -1;
  if (mode == 2)
  {
    dragY0 = p.y;
    for (int pd = 0; pd < kNumPads; ++pd)
    {
      const int id = padParam(pd, dynParam());
      dragStart[size_t(pd)] = normOf(id, ui.get(id));
    }
    return;
  }
  drawAt(p);
}

void ValuePanel::mouseDrag(const MouseEvent& e)
{
  if (lastPad < 0 && mode != 2) return;
  if (mode == 2)
  {
    if (!bars.expanded(2).contains(e.getMouseDownPosition())) return;
    const float delta = (dragY0 - e.position.y) / float(std::max(1, bars.getHeight()));
    for (int pd = 0; pd < kNumPads; ++pd)
    {
      const int id = padParam(pd, dynParam());
      ui.set(id, nativeOf(id, jlimit(0.f, 1.f, dragStart[size_t(pd)] + delta)));
    }
    if (ui.show) ui.show(String("VAR ") + dynShort(dynParam()), String(roundToInt(delta * 100.f)) + "%");
    repaint();
    return;
  }
  drawAt(e.position);
}

void ValuePanel::mouseUp(const MouseEvent&) { lastPad = -1; }

void ValuePanel::mouseDoubleClick(const MouseEvent& e)
{
  if (!bars.contains(e.getPosition()) || mode == 2) return;
  const int id = padParam(padAtX(e.position.x), dynParam());
  ui.set(id, paramDefs()[size_t(id)].def);
  repaint();
}

void ValuePanel::refresh()
{
  rng->update();
  phs->update();
  bool dirty = shownSel != ui.pad();
  shownSel = ui.pad();
  const int d = dynParam();
  for (int pd = 0; pd < kNumPads; ++pd)
  {
    const float v = ui.get(padParam(pd, d));
    const float lvv = ui.modulated(d) ? ui.live().padDyn[size_t(pd * kNumDyn + d)].load(std::memory_order_relaxed) : -1.f;
    if (std::abs(v - shown[size_t(pd)]) > 1e-4f || std::abs(lvv - shownLive[size_t(pd)]) > 0.002f) dirty = true;
    shown[size_t(pd)] = v;
    shownLive[size_t(pd)] = lvv;
  }
  if (dirty) repaint();
}

} // namespace gui
