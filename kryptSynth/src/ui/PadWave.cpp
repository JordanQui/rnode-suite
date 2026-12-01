#include "ui/PadWave.h"

namespace gui
{

using namespace juce;
using namespace krypt;

static String secs(double s) { return String(s, s < 10.0 ? 3 : 2) + " s"; }

Rectangle<float> PadWave::waveArea() const
{
  return getLocalBounds().toFloat().reduced(8.f, 0.f).withTrimmedTop(20.f).withTrimmedBottom(24.f);
}

PadWave::View& PadWave::view()
{
  const int pad = ui.pad();
  auto& v = views[size_t(pad)];
  const auto* s = ui.proc.padSample(pad);
  const auto seq = s != nullptr ? s->seq : 0ull;
  if (v.seq != seq) v = {0.0, 1.0, seq}; // another sample: the whole of it
  return v;
}

double PadWave::posAt(float x) const
{
  const auto a = waveArea();
  const auto& v = views[size_t(ui.pad())];
  return jlimit(0.0, 1.0, v.lo + double((x - a.getX()) / a.getWidth()) * (v.hi - v.lo));
}

float PadWave::xOf(double pos) const
{
  const auto a = waveArea();
  const auto& v = views[size_t(ui.pad())];
  return a.getX() + float((pos - v.lo) / (v.hi - v.lo)) * a.getWidth();
}

Region PadWave::region() const
{
  const int pad = ui.pad();
  const auto* s = ui.proc.padSample(pad);
  const float st = ui.get(padParam(pad, pf_start)) / 100.f, en = ui.get(padParam(pad, pf_end)) / 100.f;
  const double minLen = s != nullptr ? 0.005 * s->sampleRate / double(std::max<int64_t>(1, s->length)) : 0.0;
  return playRegion(st, en, st, roundToInt(ui.get(padParam(pad, pf_mode))),
                    roundToInt(ui.get(padParam(pad, pf_slices))), minLen);
}

// ---------------------------------------------------------------------------

void PadWave::buildPeaks(const SampleData& s, int cols)
{
  const auto& v = views[size_t(ui.pad())];
  if (peakSample == &s && peakSeq == s.seq && std::abs(peakLo - v.lo) < 1e-12 && std::abs(peakHi - v.hi) < 1e-12
      && int(pMin.size()) == cols)
    return;
  peakSample = &s;
  peakSeq = s.seq;
  peakLo = v.lo;
  peakHi = v.hi;
  pMin.assign(size_t(cols), 0.f);
  pMax.assign(size_t(cols), 0.f);
  pRms.assign(size_t(cols), 0.f);
  // one vertical scale for the whole sample: zooming does not change it
  pPeak = 1e-6f;
  for (int i = 0; i < SampleData::kOverview; ++i) pPeak = std::max(pPeak, std::max(s.ovMax[size_t(i)], -s.ovMin[size_t(i)]));

  const double len = double(s.length);
  const double perCol = (v.hi - v.lo) * len / double(cols);
  if (perCol >= len / SampleData::kOverview)
  {
    // the overview is fine enough
    for (int c = 0; c < cols; ++c)
    {
      const double a = v.lo + (v.hi - v.lo) * double(c) / cols, b = v.lo + (v.hi - v.lo) * double(c + 1) / cols;
      const int b0 = std::clamp(int(a * SampleData::kOverview), 0, SampleData::kOverview - 1);
      const int b1 = std::clamp(int(b * SampleData::kOverview), b0 + 1, SampleData::kOverview);
      for (int k = b0; k < b1; ++k)
      {
        pMin[size_t(c)] = std::min(pMin[size_t(c)], s.ovMin[size_t(k)]);
        pMax[size_t(c)] = std::max(pMax[size_t(c)], s.ovMax[size_t(k)]);
        pRms[size_t(c)] = std::max(pRms[size_t(c)], s.ovRms[size_t(k)]);
      }
    }
    return;
  }
  // zoomed in: from the samples themselves (mono mix)
  for (int c = 0; c < cols; ++c)
  {
    const auto f0 = int64_t(v.lo * len + double(c) * perCol);
    const auto f1 = std::max(f0 + 1, int64_t(v.lo * len + double(c + 1) * perCol));
    float mn = 1e9f, mx = -1e9f;
    double sq = 0.0;
    for (int64_t i = f0; i < f1; ++i)
    {
      const float m = 0.5f * (s.at(0, i) + s.at(1, i));
      mn = std::min(mn, m);
      mx = std::max(mx, m);
      sq += double(m) * m;
    }
    pMin[size_t(c)] = mn;
    pMax[size_t(c)] = mx;
    pRms[size_t(c)] = float(std::sqrt(sq / double(f1 - f0)));
  }
}

void PadWave::paint(Graphics& g)
{
  const auto b = getLocalBounds().toFloat();
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(b, 6.f);
  g.setColour(dropHover ? col::mod : col::line);
  g.drawRoundedRectangle(b.reduced(0.5f), 6.f, dropHover ? 1.6f : 1.f);

  const int pad = ui.pad();
  const auto* s = ui.proc.padSample(pad);
  if (s == nullptr)
  {
    g.setColour(col::dim);
    g.setFont(monoFont(12.f));
    const auto err = ui.proc.padError(pad);
    g.drawText(ui.proc.padLoading(pad) ? "loading..."
               : err.isNotEmpty()      ? err
                                       : "empty pad - pick a sample in the database, or drop a file here",
               b, Justification::centred);
    return;
  }
  auto& v = view();
  const auto area = waveArea();
  const int cols = std::max(16, int(area.getWidth()));
  buildPeaks(*s, cols);
  const auto p = [&](int field) { return ui.get(padParam(pad, field)); };
  const int mode = roundToInt(p(pf_mode));
  const bool rev = p(pf_reverse) > 0.5f;
  const auto rg = region();
  const float xs = xOf(rg.lo), xe = xOf(rg.hi);

  // selection
  g.saveState();
  g.reduceClipRegion(area.expanded(0.f, 10.f).toNearestInt());
  g.setColour(col::accent.withAlpha(0.07f));
  g.fillRect(Rectangle<float>(xs, area.getY() - 10.f, xe - xs, area.getHeight() + 20.f));

  // waveform: brighter inside the selection
  const float hScale = area.getHeight() * 0.5f / pPeak;
  for (int c = 0; c < cols && c < int(pMin.size()); ++c)
  {
    const float x = area.getX() + float(c) * area.getWidth() / float(cols);
    const bool in = x >= xs - 0.5f && x <= xe + 0.5f;
    const float lo = pMin[size_t(c)], hi = pMax[size_t(c)], rm = pRms[size_t(c)];
    g.setColour(col::accent.withAlpha(in ? 0.38f : 0.13f));
    g.fillRect(x, area.getCentreY() - hi * hScale, 1.f, std::max(1.f, (hi - lo) * hScale));
    g.setColour(col::accent.withAlpha(in ? 0.85f : 0.25f));
    g.fillRect(x, area.getCentreY() - rm * hScale, 1.f, std::max(1.f, 2.f * rm * hScale));
  }
  g.setColour(col::line);
  g.drawHorizontalLine(int(area.getCentreY()), area.getX(), area.getRight());

  // slices
  if (mode == kModeSlice)
  {
    const int q = sliceCount(roundToInt(p(pf_slices)));
    g.setColour(col::line.brighter(0.45f));
    for (int i = 1; i < q; ++i)
      if (const float x = xOf(double(i) / q); x > area.getX() && x < area.getRight())
        g.drawVerticalLine(int(x), area.getY() - 4.f, area.getBottom() + 4.f);
  }

  // markers: START (S, flag at the top) and END (E, flag at the bottom: a
  // short selection keeps both readable)
  auto marker = [&](float x, const String& label, bool endFlag) {
    if (x < area.getX() - 1.f || x > area.getRight() + 1.f) return;
    g.setColour(col::accent);
    g.fillRect(x - 1.f, area.getY() - 6.f, 2.f, area.getHeight() + 12.f);
    const auto flag = Rectangle<float>(endFlag ? x - 13.f : x + 1.f, endFlag ? area.getBottom() - 6.f : area.getY() - 6.f,
                                       12.f, 12.f);
    g.fillRoundedRectangle(flag, 2.f);
    g.setColour(col::bg);
    g.setFont(uiFont(9.f));
    g.drawText(label, flag, Justification::centred);
  };
  marker(xs, "S", false);
  marker(xe, "E", true);
  {
    // arrow: where a hit goes (REVERSE: from END to START)
    const float y = area.getY() - 4.f, from = rev ? xe : xs, to = rev ? xs : xe;
    if (std::abs(to - from) > 24.f)
    {
      const float dir = to > from ? 1.f : -1.f;
      const float ax = jlimit(area.getX() + 6.f, area.getRight() - 6.f, from + dir * 22.f);
      Path arrow;
      arrow.addTriangle(ax + dir * 6.f, y + 3.f, ax, y, ax, y + 6.f);
      g.setColour(col::accent.withAlpha(0.9f));
      g.fillPath(arrow);
    }
  }

  // grains and playhead of the playing voice
  const auto& lv = ui.live();
  const int ng = lv.grainCount.load(std::memory_order_relaxed);
  for (int i = 0; i < ng; ++i)
  {
    if (lv.grainPad[size_t(i)].load(std::memory_order_relaxed) != pad) continue;
    const float gp = lv.grainPos[size_t(i)].load(std::memory_order_relaxed);
    const float ga = lv.grainAmp[size_t(i)].load(std::memory_order_relaxed);
    const float x = xOf(gp);
    if (x < area.getX() || x > area.getRight()) continue;
    g.setColour(col::mod.withAlpha(0.2f + 0.7f * std::min(1.f, ga)));
    g.fillEllipse(x - 3.f, area.getCentreY() - 3.f - ga * area.getHeight() * 0.3f, 6.f, 6.f);
  }
  const float ph = lv.padPos[size_t(pad)].load(std::memory_order_relaxed);
  if (ph >= 0.f && lv.padLevel[size_t(pad)].load(std::memory_order_relaxed) > 0.001f)
  {
    g.setColour(col::mod);
    g.fillRect(xOf(ph) - 0.75f, area.getY() - 4.f, 1.5f, area.getHeight() + 8.f);
  }
  g.restoreState();

  // view of the whole sample when zoomed
  const bool zoomed = v.hi - v.lo < 0.999;
  if (zoomed)
  {
    const auto bar = Rectangle<float>(area.getX(), area.getBottom() + 9.f, area.getWidth(), 3.f);
    g.setColour(col::line);
    g.fillRoundedRectangle(bar, 1.5f);
    g.setColour(col::mod.withAlpha(0.8f));
    g.fillRoundedRectangle(bar.withX(bar.getX() + float(v.lo) * bar.getWidth()).withWidth(std::max(4.f, float(v.hi - v.lo) * bar.getWidth())),
                           1.5f);
  }

  // texts: name / format, selection times, slice tempo, zoom
  auto top = getLocalBounds().reduced(10, 3).removeFromTop(15);
  g.setColour(col::text.withAlpha(0.9f));
  g.setFont(FontOptions(11.f, Font::bold));
  const String name = String(s->name);
  g.drawText(name, top, Justification::centredLeft);
  g.setColour(col::dim.brighter(0.25f));
  g.setFont(monoFont(10.f));
  String fmt = secs(s->seconds()) + "  " + String(s->sampleRate / 1000.0, 1) + " kHz  " + (s->channels > 1 ? "stereo" : "mono");
  if (s->truncated) fmt << "  (first " << String(roundToInt(SampleLibrary::kMaxSeconds)) << " s)";
  g.drawText(fmt, top, Justification::centredRight);

  auto bottom = getLocalBounds().reduced(10, 2).removeFromBottom(13);
  const double dur = s->seconds();
  g.setColour(col::text.withAlpha(0.85f));
  g.drawText("START " + secs(rg.lo * dur) + "   END " + secs(rg.hi * dur) + "   = " + secs((rg.hi - rg.lo) * dur),
             bottom, Justification::centredLeft);
  String right;
  if (mode == kModeSlice)
  {
    double beats = loopBeatsOf(roundToInt(p(pf_bars)));
    const bool autoLen = beats <= 0.0;
    if (autoLen) beats = autoLoopBeats(dur);
    right << String(beats, beats < 1.0 ? 2 : 0) << " beats" << (autoLen ? " (auto)" : "") << " = "
          << String(beats * 60.0 / dur, 1) << " BPM -> " << String(ui.proc.hostBpm(), 1);
  }
  if (rev) right << (right.isEmpty() ? "" : "   ") << "REVERSE";
  if (zoomed) right << (right.isEmpty() ? "" : "   ") << "x" << String(1.0 / (v.hi - v.lo), 1);
  g.setColour(col::mod.withAlpha(0.85f));
  g.drawText(right, bottom, Justification::centredRight);
}

// ---------------------------------------------------------------------------

void PadWave::showSelection(const String& what)
{
  const auto* s = ui.proc.padSample(ui.pad());
  if (s == nullptr || !ui.show) return;
  const auto rg = region();
  ui.show("PAD " + String(ui.pad() + 1) + " " + what,
          secs(rg.lo * s->seconds()) + " - " + secs(rg.hi * s->seconds()) + "  (" + secs((rg.hi - rg.lo) * s->seconds()) + ")");
}

void PadWave::setStart(double pos, bool push)
{
  const int pad = ui.pad();
  const auto* s = ui.proc.padSample(pad);
  if (s == nullptr) return;
  const int mode = roundToInt(ui.get(padParam(pad, pf_mode)));
  const int q = sliceCount(roundToInt(ui.get(padParam(pad, pf_slices))));
  const double minLen = 0.005 * s->sampleRate / double(s->length);
  double st = jlimit(0.0, 1.0, pos);
  if (mode == kModeSlice) st = (std::min(double(q - 1), std::floor(st * q)) + 0.5) / q; // middle of its slice
  ui.set(padParam(pad, pf_start), float(st * 100.0));
  const double en = ui.get(padParam(pad, pf_end)) / 100.0;
  if (push && en < 0.9995)
  {
    // START never passes END: END goes along
    const double lo = mode == kModeSlice ? std::floor(st * q) / q : st;
    if (en < lo + minLen)
      ui.set(padParam(pad, pf_end), float(std::min(1.0, mode == kModeSlice ? lo + 1.0 / q : lo + minLen) * 100.0));
  }
}

void PadWave::setEnd(double pos, bool push)
{
  const int pad = ui.pad();
  const auto* s = ui.proc.padSample(pad);
  if (s == nullptr) return;
  const int mode = roundToInt(ui.get(padParam(pad, pf_mode)));
  const int q = sliceCount(roundToInt(ui.get(padParam(pad, pf_slices))));
  const double minLen = 0.005 * s->sampleRate / double(s->length);
  double en = jlimit(0.0, 1.0, pos);
  if (mode == kModeSlice) en = std::max(1.0, std::round(en * q)) / q; // a slice edge
  ui.set(padParam(pad, pf_end), float(en * 100.0));
  if (push)
  {
    const double st = ui.get(padParam(pad, pf_start)) / 100.0;
    const double lo = mode == kModeSlice ? std::floor(st * q) / q : st;
    if (lo > en - minLen)
      ui.set(padParam(pad, pf_start),
             float((mode == kModeSlice ? (en * q - 0.5) / q : std::max(0.0, en - minLen)) * 100.0));
  }
}

void PadWave::zoomAround(double centre, double factor)
{
  auto& v = view();
  const auto* s = ui.proc.padSample(ui.pad());
  if (s == nullptr) return;
  const double minSpan = std::min(1.0, std::max(32.0, double(waveArea().getWidth()) * 0.25) / double(s->length));
  const double span = v.hi - v.lo;
  const double ns = jlimit(minSpan, 1.0, span * factor);
  double lo = centre - (centre - v.lo) * ns / span;
  lo = jlimit(0.0, 1.0 - ns, lo);
  v.lo = lo;
  v.hi = lo + ns;
  repaint();
}

void PadWave::scrollBy(double fraction)
{
  auto& v = view();
  const double span = v.hi - v.lo;
  v.lo = jlimit(0.0, 1.0 - span, v.lo + fraction * span);
  v.hi = v.lo + span;
  repaint();
}

void PadWave::zoomToSelection()
{
  auto& v = view();
  const auto rg = region();
  const double margin = std::max(0.002, (rg.hi - rg.lo) * 0.08);
  const double lo = std::max(0.0, rg.lo - margin), hi = std::min(1.0, rg.hi + margin);
  v.lo = lo;
  v.hi = hi;
  zoomAround((lo + hi) * 0.5, 1.0); // keeps the smallest span
}

void PadWave::zoomToFit()
{
  auto& v = view();
  v.lo = 0.0;
  v.hi = 1.0;
  repaint();
}

void PadWave::menu()
{
  PopupMenu m;
  m.addItem(1, "Zoom to the selection");
  m.addItem(2, "Whole sample");
  m.addItem(3, "Select the whole sample (START 0, END 100 %)");
  m.addItem(4, "Play the pad");
  m.showMenuAsync(PopupMenu::Options().withTargetComponent(this), [this](int r) {
    const int pad = ui.pad();
    switch (r)
    {
      case 1: zoomToSelection(); break;
      case 2: zoomToFit(); break;
      case 3:
        ui.set(padParam(pad, pf_start), 0.f);
        ui.set(padParam(pad, pf_end), 100.f);
        showSelection("SELECTION");
        break;
      case 4:
        ui.proc.auditionPad(pad, 0.85f);
        ui.proc.releasePad(pad);
        break;
      default: break;
    }
    repaint();
  });
}

void PadWave::mouseDown(const MouseEvent& e)
{
  drag = kNone;
  if (ui.proc.padSample(ui.pad()) == nullptr) return;
  view();
  if (e.mods.isPopupMenu())
  {
    menu();
    return;
  }
  if (e.mods.isAltDown())
  {
    ui.proc.auditionPad(ui.pad(), 0.85f);
    ui.proc.releasePad(ui.pad());
    return;
  }
  const auto rg = region();
  const float x = e.position.x, xs = xOf(rg.lo), xe = xOf(rg.hi);
  const float ds = std::abs(x - xs), de = std::abs(x - xe);
  if (std::min(ds, de) <= 7.f)
    drag = (ds < de || (!(de < ds) && x < xs)) ? kStart : kEnd;
  else if (e.mods.isShiftDown() && x > xs && x < xe)
  {
    drag = kMove;
    anchor = posAt(x);
    moveStart = ui.get(padParam(ui.pad(), pf_start)) / 100.0;
    moveEnd = ui.get(padParam(ui.pad(), pf_end)) / 100.0;
  }
  else
  {
    drag = kSelect;
    anchor = posAt(x);
  }
  moved = false;
}

void PadWave::mouseDrag(const MouseEvent& e)
{
  if (drag == kNone) return;
  const double pos = posAt(e.position.x);
  // dragging past the edges scrolls a zoomed view
  const auto a = waveArea();
  if (e.position.x < a.getX()) scrollBy(-0.02);
  else if (e.position.x > a.getRight()) scrollBy(0.02);
  if (std::abs(e.getDistanceFromDragStartX()) > 3) moved = true;
  const int pad = ui.pad();
  switch (drag)
  {
    case kStart:
      setStart(pos, true);
      showSelection("START");
      break;
    case kEnd:
      setEnd(pos, true);
      showSelection("END");
      break;
    case kSelect:
      if (!moved) break;
      setStart(std::min(anchor, pos), false);
      setEnd(std::max(anchor, pos), false);
      showSelection("SELECTION");
      break;
    case kMove:
    {
      const double len = moveEnd - moveStart;
      const double st = jlimit(0.0, 1.0 - std::max(0.0, len), moveStart + pos - anchor);
      ui.set(padParam(pad, pf_start), float(st * 100.0));
      if (moveEnd < 0.9995) ui.set(padParam(pad, pf_end), float(std::min(1.0, st + len) * 100.0));
      showSelection("SELECTION");
      break;
    }
    case kNone: break;
  }
  repaint();
}

void PadWave::mouseUp(const MouseEvent& e)
{
  if (drag == kSelect && !moved)
  {
    // a click: the nearest marker comes here
    const auto rg = region();
    const double pos = posAt(e.position.x);
    if (std::abs(pos - rg.lo) <= std::abs(pos - rg.hi))
    {
      setStart(pos, true);
      showSelection("START");
    }
    else
    {
      setEnd(pos, true);
      showSelection("END");
    }
    repaint();
  }
  drag = kNone;
}

void PadWave::mouseDoubleClick(const MouseEvent&)
{
  if (ui.proc.padSample(ui.pad()) == nullptr) return;
  const auto& v = view();
  if (v.hi - v.lo > 0.999) zoomToSelection();
  else zoomToFit();
}

void PadWave::mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& w)
{
  if (ui.proc.padSample(ui.pad()) == nullptr) return;
  view();
  const float dx = w.isReversed ? -w.deltaX : w.deltaX, dy = w.isReversed ? -w.deltaY : w.deltaY;
  if (e.mods.isShiftDown() || std::abs(dx) > std::abs(dy)) scrollBy(-double(e.mods.isShiftDown() ? dy : dx) * 0.5);
  else if (std::abs(dy) > 0.f) zoomAround(posAt(e.position.x), std::pow(0.5, double(dy) * 2.0));
}

void PadWave::mouseMagnify(const MouseEvent& e, float scale)
{
  if (ui.proc.padSample(ui.pad()) == nullptr || scale <= 0.f) return;
  view();
  zoomAround(posAt(e.position.x), 1.0 / double(scale));
}

bool PadWave::isInterestedInFileDrag(const StringArray& files)
{
  for (const auto& f : files)
    if (SampleLibrary::isAudioFile(File(f))) return true;
  return false;
}

void PadWave::filesDropped(const StringArray& files, int, int)
{
  dropHover = false;
  for (const auto& f : files)
    if (SampleLibrary::isAudioFile(File(f)))
    {
      ui.proc.loadPadAsync(ui.pad(), File(f));
      break;
    }
  repaint();
}

void PadWave::fileDragEnter(const StringArray&, int, int)
{
  dropHover = true;
  repaint();
}

void PadWave::fileDragExit(const StringArray&)
{
  dropHover = false;
  repaint();
}

} // namespace gui
