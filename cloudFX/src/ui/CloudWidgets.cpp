#include "CloudWidgets.h"

#include <cmath>

namespace rnui
{

using namespace juce;

// ===========================================================================
// Buffer view
// ===========================================================================

Rectangle<float> BufferView::plot() const { return getLocalBounds().toFloat().reduced(8.f, 20.f); }

namespace
{
// the zone the current mode reads, in seconds back from the write head
// (start = most recent end, end = oldest end), from the module's formulas
struct ReadZone
{
  float from = 0.f, to = 0.f;
  bool marker = false; // a single tap (looping delay, open)
  bool valid = false;
};

ReadZone readZone(const cld::LiveState& live)
{
  ReadZone z;
  const int mode = live.mode.load(std::memory_order_relaxed);
  const int q = live.quality.load(std::memory_order_relaxed);
  const float B = live.bufferSeconds.load(std::memory_order_relaxed);
  const float sr = (q & 2) ? 16000.f : 32000.f; // 8 bit qualities run at 16 kHz
  const float pos = live.position.load(std::memory_order_relaxed);
  const float size = live.size.load(std::memory_order_relaxed);
  const float ratio = std::pow(2.f, live.pitch.load(std::memory_order_relaxed) / 12.f);
  const bool frozen = live.frozen.load(std::memory_order_relaxed) != 0;
  switch (mode)
  {
    case cld::kGranular:
    {
      // granular_sample_player.h: lut_grain_size = 1024 * 16^size samples
      float g = 1024.f * std::pow(16.f, size) / sr;
      if (ratio > 1.f) g = std::min(g, B * 0.25f / ratio);
      const float avail = std::max(0.f, B - g * ratio - g);
      z.from = pos * avail;
      z.to = z.from + g * ratio;
      z.valid = true;
      break;
    }
    case cld::kStretch:
    {
      // wsola_sample_player.h: window = 4096 * 2^((size - 1) * 5) samples
      const float w = 4096.f * std::pow(2.f, (size - 1.f) * 5.f) / sr;
      const float limit = std::max(0.f, B - 2.f * w / ratio - 2.f * w);
      const float centre = limit * pos + w;
      z.from = std::max(0.f, centre - 0.5f * w);
      z.to = centre + 0.5f * w;
      z.valid = true;
      break;
    }
    case cld::kLooping:
    {
      // looping_sample_player.h
      if (!frozen)
      {
        z.from = z.to = pos * B;
        z.marker = true;
      }
      else
      {
        const float dur = (0.01f + 0.99f * size * size * size) * B;
        float lp = pos * B * 15.f / 16.f;
        if (lp + dur >= B) lp = B - dur;
        z.from = std::max(0.f, lp);
        z.to = lp + dur;
      }
      z.valid = true;
      break;
    }
    default: break;
  }
  z.from = jlimit(0.f, B, z.from);
  z.to = jlimit(0.f, B, z.to);
  return z;
}
} // namespace

void BufferView::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 6.f);
  g.setColour(col::accent.withAlpha(0.05f));
  for (float x = r.getX() + 12.f; x < r.getRight(); x += 12.f) g.drawVerticalLine(int(x), r.getY() + 2.f, r.getBottom() - 2.f);

  const auto& live = ui.live;
  const auto p = plot();
  const int mode = live.mode.load(std::memory_order_relaxed);
  const bool frozen = live.frozen.load(std::memory_order_relaxed) != 0;
  const float B = live.bufferSeconds.load(std::memory_order_relaxed);
  const Colour wave = frozen ? col::mod : col::accent;

  // recorded peaks, most recent on the right
  constexpr int N = cld::LiveState::kView;
  const int head = live.viewHead.load(std::memory_order_relaxed);
  const float cw = p.getWidth() / float(N);
  const float cy = p.getCentreY();
  const float alpha = mode == cld::kSpectral ? 0.25f : 1.f;
  for (int i = 0; i < N; ++i)
  {
    const float v = live.view[size_t((head + 1 + i) % N)].load(std::memory_order_relaxed);
    const float a = std::sqrt(std::min(v, 1.f)); // more detail at low levels
    const float h = std::max(1.f, a * p.getHeight() * 0.5f);
    const auto bar = Rectangle<float>(p.getX() + float(i) * cw, cy - h, std::max(1.f, cw - 1.f), 2.f * h);
    g.setColour(wave.withAlpha((0.25f + 0.55f * float(i) / float(N)) * alpha));
    g.fillRect(bar);
  }
  g.setColour(col::line);
  g.drawHorizontalLine(int(cy), p.getX(), p.getRight());

  // the zone read by the current mode
  const auto z = readZone(live);
  if (z.valid && B > 0.f)
  {
    auto xOf = [&](float back) { return p.getRight() - p.getWidth() * back / B; };
    if (z.marker)
    {
      const float x = xOf(z.from);
      g.setColour(col::mod.withAlpha(0.25f));
      g.fillRect(x - 3.f, p.getY(), 6.f, p.getHeight());
      g.setColour(col::mod);
      g.fillRect(x - 1.f, p.getY(), 2.f, p.getHeight());
    }
    else
    {
      const float x0 = xOf(z.to), x1 = std::max(xOf(z.from), x0 + 2.f);
      const auto zone = Rectangle<float>(x0, p.getY(), x1 - x0, p.getHeight());
      g.setColour(col::mod.withAlpha(0.14f));
      g.fillRect(zone);
      g.setColour(col::mod.withAlpha(0.9f));
      g.drawRect(zone, 1.f);
    }
  }

  // write head
  g.setColour(frozen ? col::mod : col::accent);
  g.fillRect(p.getRight() - 1.f, p.getY() - 4.f, 2.f, p.getHeight() + 8.f);

  // captions
  const auto top = r.reduced(10.f, 4.f).removeFromTop(14.f);
  g.setFont(monoFont(10.5f, true));
  g.setColour(col::text.withAlpha(0.8f));
  g.drawText(String(cld::modeName(mode)).toUpperCase() + "  /  " +
                 String(cld::qualityName(live.quality.load(std::memory_order_relaxed))).toUpperCase(),
             top, Justification::centredLeft);
  const bool rec = !frozen && mode != cld::kSpectral;
  g.setColour(frozen ? col::mod : rec ? col::accent : col::dim);
  g.drawText(frozen ? "FROZEN" : rec ? "REC" : "FFT", top, Justification::centredRight);
  if (rec)
  {
    g.fillEllipse(top.getRight() - 40.f, top.getCentreY() - 3.f, 6.f, 6.f);
  }
  const auto bottom = r.reduced(10.f, 4.f).removeFromBottom(14.f);
  g.setColour(col::dim);
  g.setFont(monoFont(10.f));
  g.drawText("-" + String(B, 2) + " s", bottom, Justification::centredLeft);
  g.drawText("NOW", bottom, Justification::centredRight);
  if (mode == cld::kSpectral)
  {
    g.setColour(col::text.withAlpha(0.6f));
    g.setFont(uiFont(11.f));
    g.drawText("PHASE VOCODER  -  NO RECORDING BUFFER", p, Justification::centred);
  }
  else if (z.valid)
  {
    String what = mode == cld::kGranular ? "GRAINS" : mode == cld::kStretch ? "WINDOW" : frozen ? "LOOP" : "TAP";
    what << "  " << String(z.from, 2) << (z.marker ? "" : " - " + String(z.to, 2)) << " s";
    g.setColour(col::mod.withAlpha(0.85f));
    g.drawText(what, bottom, Justification::centred);
  }
  g.setColour(col::accent.withAlpha(0.35f));
  g.drawRoundedRectangle(r, 6.f, 1.f);
}

void BufferView::setFromX(float x)
{
  const auto p = plot();
  const float back = jlimit(0.f, 1.f, (p.getRight() - x) / p.getWidth());
  ui.set(cld::position, back * 100.f);
}

void BufferView::mouseDown(const MouseEvent& e)
{
  if (auto* prm = ui.param(cld::position)) prm->beginChangeGesture();
  dragging = true;
  mouseDrag(e);
}

void BufferView::mouseDrag(const MouseEvent& e)
{
  const auto p = plot();
  const float back = jlimit(0.f, 1.f, (p.getRight() - e.position.x) / p.getWidth());
  if (auto* prm = ui.param(cld::position))
  {
    const auto& d = cld::paramDefs()[cld::position];
    prm->setValueNotifyingHost(prm->convertTo0to1(d.min + back * (d.max - d.min)));
  }
  if (ui.show) ui.show("POSITION", ui.text(cld::position));
}

void BufferView::mouseUp(const MouseEvent&)
{
  if (dragging)
    if (auto* prm = ui.param(cld::position)) prm->endChangeGesture();
  dragging = false;
}

void BufferView::mouseDoubleClick(const MouseEvent&)
{
  ui.set(cld::position, cld::paramDefs()[cld::position].def);
}

// ===========================================================================
// Radio group
// ===========================================================================

RadioGroup::RadioGroup(UiContext& u, int id, StringArray l, int cols)
    : ui(u), paramId(id), columns(std::max(1, cols)), labels(std::move(l))
{
}

Rectangle<float> RadioGroup::cell(int i) const
{
  const int rows = (labels.size() + columns - 1) / columns;
  const float w = float(getWidth()) / float(columns), h = float(getHeight()) / float(std::max(1, rows));
  return {float(i % columns) * w, float(i / columns) * h, w, h};
}

int RadioGroup::indexAt(Point<float> pt) const
{
  for (int i = 0; i < labels.size(); ++i)
    if (cell(i).contains(pt)) return i;
  return -1;
}

void RadioGroup::paint(Graphics& g)
{
  const int sel = ui.geti(paramId) - int(cld::paramDefs()[size_t(paramId)].min);
  for (int i = 0; i < labels.size(); ++i)
  {
    const auto c = cell(i).reduced(2.f);
    const bool on = i == sel, hot = i == hover;
    g.setColour(on ? col::accent.withAlpha(0.16f) : col::faceDark);
    g.fillRoundedRectangle(c, 4.f);
    g.setColour(on ? col::accent : hot ? col::accent.withAlpha(0.6f) : col::line.brighter(0.15f));
    g.drawRoundedRectangle(c, 4.f, 1.f);
    // LED
    const float d = 7.f;
    const auto led = Rectangle<float>(c.getX() + 9.f, c.getCentreY() - d * 0.5f, d, d);
    if (on)
    {
      g.setColour(col::accent.withAlpha(0.3f));
      g.fillEllipse(led.expanded(3.f));
    }
    g.setColour(on ? col::accent : col::accent.withAlpha(0.12f));
    g.fillEllipse(led);
    g.setColour(on ? col::text : col::dim.brighter(0.3f));
    g.setFont(uiFont(10.f));
    g.drawFittedText(labels[i], c.withTrimmedLeft(22.f).toNearestInt(), Justification::centredLeft, 1);
  }
}

void RadioGroup::mouseDown(const MouseEvent& e)
{
  const int i = indexAt(e.position);
  if (i < 0) return;
  ui.set(paramId, cld::paramDefs()[size_t(paramId)].min + float(i));
  if (ui.show) ui.show(String(cld::paramDefs()[size_t(paramId)].name).toUpperCase(), ui.text(paramId));
  refresh();
}

void RadioGroup::mouseMove(const MouseEvent& e)
{
  const int i = indexAt(e.position);
  if (i != hover)
  {
    hover = i;
    setTooltip(i >= 0 && tooltipFor ? tooltipFor(i) : String());
    repaint();
  }
}

void RadioGroup::mouseExit(const MouseEvent&)
{
  hover = -1;
  repaint();
}

void RadioGroup::refresh()
{
  const int v = ui.geti(paramId);
  if (v != shown)
  {
    shown = v;
    repaint();
  }
}

// ===========================================================================
// Pads
// ===========================================================================

Pad::Pad(UiContext&, const String& l, Colour c) : label(l), led(c) {}

void Pad::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(2.f);
  const bool lit = on || glow > 0.02f;
  const float level = on ? 1.f : glow;
  if (lit)
  {
    g.setColour(led.withAlpha(0.18f * level));
    g.fillRoundedRectangle(r.expanded(1.f), 8.f);
  }
  g.setGradientFill(ColourGradient(Colour(down ? 0xff15151b : 0xff24242e), 0.f, r.getY(), Colour(0xff131318), 0.f,
                                   r.getBottom(), false));
  g.fillRoundedRectangle(r.reduced(2.f), 6.f);
  g.setColour(lit ? led.withAlpha(0.4f + 0.6f * level) : (isMouseOver() ? led.withAlpha(0.5f) : col::line.brighter(0.2f)));
  g.drawRoundedRectangle(r.reduced(2.f), 6.f, lit ? 1.5f : 1.f);
  // LED
  const auto ledR = Rectangle<float>(r.getCentreX() - 6.f, r.getY() + 12.f, 12.f, 12.f);
  if (lit)
  {
    g.setColour(led.withAlpha(0.35f * level));
    g.fillEllipse(ledR.expanded(5.f));
  }
  g.setColour(lit ? led.interpolatedWith(Colours::white, 0.25f * level) : led.withAlpha(0.12f));
  g.fillEllipse(ledR);
  g.setColour(lit ? col::text : col::dim.brighter(0.4f));
  g.setFont(uiFont(11.f));
  g.drawText(label, r.withTrimmedTop(ledR.getBottom() - r.getY() + 4.f), Justification::centred);
}

void Pad::mouseDown(const MouseEvent&)
{
  down = true;
  if (onPress) onPress();
  repaint();
}

void Pad::mouseUp(const MouseEvent&)
{
  down = false;
  if (onRelease) onRelease();
  repaint();
}

void Pad::tick(bool lit)
{
  bool changed = lit != on;
  on = lit;
  if (glow > 0.f)
  {
    glow = std::max(0.f, glow - 0.12f);
    changed = true;
  }
  if (changed) repaint();
}

// ===========================================================================
// Meters
// ===========================================================================

void LevelMeters::tick()
{
  auto toPos = [](float p) { return jlimit(0.f, 1.f, (20.f * std::log10(p + 1e-6f) + 48.f) / 54.f); };
  const float i = toPos(ui.live.peakIn.load(std::memory_order_relaxed));
  const float o = toPos(ui.live.peakOut.load(std::memory_order_relaxed));
  const int clips = ui.live.clips.load(std::memory_order_relaxed);
  bool changed = std::abs(i - in) > 0.004f || std::abs(o - out) > 0.004f;
  in = i;
  out = o;
  if (clips != lastClips)
  {
    lastClips = clips;
    clipGlow = 1.f;
    changed = true;
  }
  else if (clipGlow > 0.f)
  {
    clipGlow = std::max(0.f, clipGlow - 0.04f);
    changed = true;
  }
  if (changed) repaint();
}

void LevelMeters::paint(Graphics& g)
{
  auto r = getLocalBounds().toFloat();
  auto labels = r.removeFromBottom(14.f);
  auto clip = r.removeFromTop(16.f);
  const float w = (r.getWidth() - 6.f) / 2.f;
  const float values[2] = {in, out};
  const int segs = 27; // 2 dB each, -48 .. +6 dBFS
  for (int m = 0; m < 2; ++m)
  {
    const auto bar = Rectangle<float>(r.getX() + float(m) * (w + 6.f), r.getY(), w, r.getHeight());
    g.setColour(col::ledBg);
    g.fillRoundedRectangle(bar, 3.f);
    const float h = (bar.getHeight() - 4.f) / float(segs);
    for (int s = 0; s < segs; ++s)
    {
      const float v = float(s + 1) / float(segs);
      const auto seg = Rectangle<float>(bar.getX() + 2.f, bar.getBottom() - 2.f - h * float(s + 1), bar.getWidth() - 4.f,
                                        h - 1.f);
      const bool over = s >= 24; // above 0 dBFS
      const Colour c = over ? Colours::white : (m == 0 ? col::mod : col::accent);
      g.setColour(v <= values[m] ? c : c.withAlpha(0.08f));
      g.fillRect(seg);
    }
  }
  // 0 dBFS
  const float zeroY = r.getBottom() - 2.f - (r.getHeight() - 4.f) * 24.f / 27.f;
  g.setColour(col::dim);
  g.fillRect(r.getX() - 3.f, zeroY - 0.5f, 3.f, 1.f);
  // clip LED of the 16-bit input
  const auto led = Rectangle<float>(r.getX() + w * 0.5f - 4.f, clip.getCentreY() - 4.f, 8.f, 8.f);
  if (clipGlow > 0.f)
  {
    g.setColour(Colours::white.withAlpha(0.3f * clipGlow));
    g.fillEllipse(led.expanded(3.f));
  }
  g.setColour(clipGlow > 0.f ? Colours::white.withAlpha(0.3f + 0.7f * clipGlow) : col::line.brighter(0.2f));
  g.fillEllipse(led);
  g.setColour(col::dim.brighter(0.3f));
  g.setFont(uiFont(8.5f));
  g.drawText("CLIP", clip.withTrimmedLeft(w + 2.f), Justification::centredLeft);
  g.drawText("IN", labels.removeFromLeft(w), Justification::centred);
  labels.removeFromLeft(6.f);
  g.drawText("OUT", labels, Justification::centred);
}

} // namespace rnui
