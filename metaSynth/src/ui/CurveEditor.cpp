#include "CurveEditor.h"

namespace metaui
{

using namespace juce;
using meta::CurvePoint;

namespace
{
meta::CurvePoints clipboard;

int gridOf(int item)
{
  static const int g[] = {0, 2, 3, 4, 6, 8, 12, 16, 24, 32, 64};
  return g[jlimit(0, 10, item - 1)];
}
} // namespace

// ===========================================================================
// Canvas
// ===========================================================================

CurveCanvas::CurveCanvas(UiContext& u) : ui(u) { setMouseCursor(MouseCursor::CrosshairCursor); }

void CurveCanvas::setFader(int f)
{
  fader = f;
  reload();
}

void CurveCanvas::reload()
{
  pts = ui.proc.curve(fader);
  shownVersion = ui.proc.curvesVersion();
  hoverPoint = hoverHandle = -1;
  repaint();
}

Rectangle<float> CurveCanvas::plot() const
{
  return getLocalBounds().toFloat().withTrimmedLeft(70.f).withTrimmedRight(14.f).withTrimmedTop(14.f).withTrimmedBottom(
      24.f);
}

Point<float> CurveCanvas::toScreen(float x, float y) const
{
  const auto p = plot();
  return {p.getX() + x * p.getWidth(), p.getBottom() - y * p.getHeight()};
}

Point<float> CurveCanvas::toCurve(Point<float> s) const
{
  const auto p = plot();
  return {jlimit(0.f, 1.f, (s.x - p.getX()) / p.getWidth()), jlimit(0.f, 1.f, (p.getBottom() - s.y) / p.getHeight())};
}

float CurveCanvas::snapX(float x, bool fine) const
{
  if (grid > 0 && !fine) x = std::round(x * float(grid)) / float(grid);
  return jlimit(0.f, 1.f, x);
}

float CurveCanvas::snapY(float y, bool fine) const
{
  const auto& d = meta::paramDefs()[size_t(fader)];
  if (d.stepped && !fine && ui.curveMode(fader) != meta::kModeRelative)
  {
    const float steps = d.max - d.min;
    y = std::round(y * steps) / steps;
  }
  return jlimit(0.f, 1.f, y);
}

int CurveCanvas::hitPoint(Point<float> s) const
{
  int best = -1;
  float bestD = 9.f;
  for (size_t i = 0; i < pts.size(); ++i)
  {
    const float d = toScreen(pts[i].x, pts[i].y).getDistanceFrom(s);
    if (d < bestD)
    {
      bestD = d;
      best = int(i);
    }
  }
  return best;
}

Point<float> CurveCanvas::handlePos(int seg) const
{
  const auto& a = pts[size_t(seg)];
  const auto& b = pts[size_t(seg + 1)];
  return toScreen(0.5f * (a.x + b.x), a.y + (b.y - a.y) * meta::tensionShape(0.5f, a.t));
}

int CurveCanvas::hitHandle(Point<float> s) const
{
  for (int i = 0; i + 1 < int(pts.size()); ++i)
  {
    const auto& a = pts[size_t(i)];
    const auto& b = pts[size_t(i + 1)];
    if (b.x - a.x < 0.015f || std::abs(b.y - a.y) < 0.01f) continue;
    if (handlePos(i).getDistanceFrom(s) < 7.f) return i;
  }
  return -1;
}

int CurveCanvas::segmentAt(float x) const
{
  for (int i = 0; i + 1 < int(pts.size()); ++i)
    if (pts[size_t(i)].x <= x && x < pts[size_t(i + 1)].x) return i;
  return -1;
}

float CurveCanvas::effective(float c) const
{
  const auto& d = meta::paramDefs()[size_t(fader)];
  const float n0 = (ui.get(fader) - d.min) / (d.max - d.min);
  const float depth = jlimit(-1.f, 1.f, ui.get(meta::curveParam(fader, meta::kCurveDepth)) / 100.f);
  float n;
  if (ui.curveMode(fader) == meta::kModeRelative) n = n0 + depth * (c - 0.5f);
  else n = n0 + std::abs(depth) * ((depth >= 0.f ? c : 1.f - c) - n0);
  n = jlimit(0.f, 1.f, n);
  // relative mode: the vertical axis is the offset around the fader, the
  // result is drawn on that axis (it only differs where the fader clips)
  if (ui.curveMode(fader) == meta::kModeRelative)
    return std::abs(depth) > 1e-4f ? jlimit(0.f, 1.f, (n - n0) / depth + 0.5f) : 0.5f;
  return n;
}

void CurveCanvas::commit()
{
  ui.proc.setCurve(fader, pts);
  shownVersion = ui.proc.curvesVersion();
  editedThisGesture = true;
  if (onEdit) onEdit();
  repaint();
}

void CurveCanvas::deletePoint(int i)
{
  if (i <= 0 || i >= int(pts.size()) - 1) return;
  pts.erase(pts.begin() + i);
  commit();
  reload();
}

void CurveCanvas::pencilTo(Point<float> c)
{
  c.y = snapY(c.y, false);
  if (grid > 0)
  {
    const int k0 = jlimit(0, grid - 1, int(lastDraw.x * float(grid)));
    const int k1 = jlimit(0, grid - 1, int(c.x * float(grid)));
    const int lo = std::min(k0, k1), hi = std::max(k0, k1);
    for (int k = lo; k <= hi; ++k)
    {
      const float u = hi == lo ? 1.f : float(k - k0) / float(k1 - k0);
      const float y = snapY(lastDraw.y + (c.y - lastDraw.y) * jlimit(0.f, 1.f, u), false);
      meta::paintRange(pts, float(k) / float(grid), y, float(k + 1) / float(grid), y);
    }
  }
  else
    meta::paintRange(pts, lastDraw.x, lastDraw.y, c.x, c.y);
  lastDraw = c;
}

// ---------------------------------------------------------------------------

void CurveCanvas::mouseMove(const MouseEvent& e)
{
  const int hp = tool == kPoints ? hitPoint(e.position) : -1;
  const int hh = tool == kPoints && hp < 0 ? hitHandle(e.position) : -1;
  if (hp != hoverPoint || hh != hoverHandle)
  {
    hoverPoint = hp;
    hoverHandle = hh;
    setMouseCursor(hp >= 0 ? MouseCursor::DraggingHandCursor
                           : hh >= 0 ? MouseCursor::UpDownResizeCursor : MouseCursor::CrosshairCursor);
    repaint();
  }
}

void CurveCanvas::mouseExit(const MouseEvent&)
{
  hoverPoint = hoverHandle = -1;
  repaint();
}

void CurveCanvas::mouseDown(const MouseEvent& e)
{
  editedThisGesture = false;
  const bool fine = e.mods.isShiftDown();
  if (tool == kPencil)
  {
    drag = kDraw;
    lastDraw = toCurve(e.position);
    pencilTo(lastDraw);
    commit();
    return;
  }
  const int i = hitPoint(e.position);
  if (e.mods.isPopupMenu())
  {
    if (i >= 0) deletePoint(i);
    return;
  }
  if (i >= 0)
  {
    drag = kMovePoint;
    dragIndex = i;
    return;
  }
  int h = hitHandle(e.position);
  if (h < 0 && e.mods.isAltDown()) h = segmentAt(toCurve(e.position).x);
  if (h >= 0)
  {
    drag = kBend;
    dragIndex = h;
    startTension = pts[size_t(h)].t;
    startPos = e.position;
    return;
  }
  // new point, dragged right away
  const auto c = toCurve(e.position);
  CurvePoint np{snapX(c.x, fine), snapY(c.y, fine), 0.f};
  int idx = 1;
  while (idx < int(pts.size()) - 1 && pts[size_t(idx)].x <= np.x) ++idx;
  np.t = pts[size_t(idx - 1)].t;
  pts.insert(pts.begin() + idx, np);
  drag = kMovePoint;
  dragIndex = idx;
  hoverPoint = idx;
  commit();
}

void CurveCanvas::mouseDrag(const MouseEvent& e)
{
  const bool fine = e.mods.isShiftDown();
  switch (drag)
  {
    case kMovePoint:
    {
      const int i = dragIndex, last = int(pts.size()) - 1;
      if (i < 0 || i > last) return;
      const auto c = toCurve(e.position);
      float x = snapX(c.x, fine);
      if (i == 0) x = 0.f;
      else if (i == last) x = 1.f;
      else x = jlimit(pts[size_t(i - 1)].x, pts[size_t(i + 1)].x, x);
      pts[size_t(i)].x = x;
      pts[size_t(i)].y = snapY(c.y, fine);
      commit();
      break;
    }
    case kBend:
    {
      const int i = dragIndex;
      if (i < 0 || i + 1 >= int(pts.size())) return;
      const bool rising = pts[size_t(i + 1)].y >= pts[size_t(i)].y;
      const float dy = e.position.y - startPos.y;
      pts[size_t(i)].t = jlimit(-1.f, 1.f, startTension + dy / (fine ? 400.f : 120.f) * (rising ? 1.f : -1.f));
      commit();
      break;
    }
    case kDraw:
      pencilTo(toCurve(e.position));
      commit();
      break;
    case kNone: break;
  }
}

void CurveCanvas::mouseUp(const MouseEvent&)
{
  if (drag == kDraw && grid == 0)
  {
    meta::simplify(pts, 0.004f);
    commit();
  }
  drag = kNone;
  dragIndex = -1;
  reload(); // the processor's copy is the sanitized one
}

void CurveCanvas::mouseDoubleClick(const MouseEvent& e)
{
  if (tool != kPoints) return;
  deletePoint(hitPoint(e.position));
}

// ---------------------------------------------------------------------------

void CurveCanvas::update()
{
  if (drag == kNone && ui.proc.curvesVersion() != shownVersion) reload();
  const float ph = ui.curveMode(fader) != meta::kModeOff ? ui.live().phase[size_t(fader)].load(std::memory_order_relaxed)
                                                          : -1.f;
  if (std::abs(ph - phase) > 0.0015f)
  {
    phase = ph;
    repaint();
  }
}

void CurveCanvas::paint(Graphics& g)
{
  const auto full = getLocalBounds().toFloat();
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(full, 6.f);
  g.setColour(col::line);
  g.drawRoundedRectangle(full.reduced(0.5f), 6.f, 1.f);

  const auto p = plot();
  const int mode = ui.curveMode(fader);
  const auto& d = meta::paramDefs()[size_t(fader)];
  const bool on = mode != meta::kModeOff;

  // grid
  const int vdiv = grid > 0 ? grid : 8;
  for (int k = 0; k <= vdiv; ++k)
  {
    const float x = p.getX() + float(k) / float(vdiv) * p.getWidth();
    const bool major = k == 0 || k == vdiv || (vdiv % 4 == 0 && k % (vdiv / 4) == 0);
    g.setColour(major ? col::line.brighter(0.25f) : (grid > 0 ? col::line : col::line.withAlpha(0.6f)));
    g.drawVerticalLine(int(x), p.getY(), p.getBottom());
  }
  for (int k = 0; k <= 4; ++k)
  {
    const float y = p.getBottom() - float(k) / 4.f * p.getHeight();
    g.setColour(k == 2 ? col::line.brighter(0.25f) : col::line.withAlpha(0.7f));
    g.drawHorizontalLine(int(y), p.getX(), p.getRight());
  }

  // axis labels
  g.setFont(monoFont(10.f));
  g.setColour(col::dim);
  const float depth = ui.get(meta::curveParam(fader, meta::kCurveDepth));
  const int steps = int(d.max - d.min);
  if (d.stepped && mode != meta::kModeRelative && steps <= 24)
  {
    // stepped fader (chords): one line and one name per step
    g.setFont(monoFont(9.5f));
    for (int k = 0; k <= steps; ++k)
    {
      const float yN = float(k) / float(steps);
      const int y = int(toScreen(0.f, yN).y);
      g.setColour(col::line.withAlpha(0.5f));
      g.drawHorizontalLine(y, p.getX(), p.getRight());
      g.setColour(col::dim);
      g.drawFittedText(meta::valueToText(fader, d.min + float(k)), Rectangle<int>(2, y - 6, 64, 12),
                       Justification::centredRight, 1);
    }
  }
  else
    for (int k = 0; k <= 2; ++k)
    {
      const float yN = float(k) / 2.f;
      String t;
      if (mode == meta::kModeRelative)
      {
        const float off = depth * (yN - 0.5f);
        t = off == 0.f ? String("fader") : (off > 0.f ? "+" : "") + String(roundToInt(off)) + "%";
      }
      else
        t = String(meta::valueToText(fader, d.min + yN * (d.max - d.min)));
      g.drawFittedText(t, Rectangle<int>(4, int(toScreen(0.f, yN).y) - 7, 62, 14), Justification::centredRight, 1);
    }
  g.setFont(monoFont(10.f));
  g.setColour(col::dim);
  const char* xl[5] = {"0", "1/4", "1/2", "3/4", "1"};
  for (int k = 0; k <= 4; ++k)
  {
    const float x = p.getX() + float(k) / 4.f * p.getWidth();
    g.drawText(xl[k], Rectangle<float>(x - 20.f, p.getBottom() + 4.f, 40.f, 14.f),
               k == 0 ? Justification::centredLeft : k == 4 ? Justification::centredRight : Justification::centred);
  }

  // fader position (absolute mode: what a partial depth blends with)
  if (mode == meta::kModeAbsolute)
  {
    const float n0 = (ui.get(fader) - d.min) / (d.max - d.min);
    const float y = toScreen(0.f, n0).y;
    Path dash;
    dash.startNewSubPath(p.getX(), y);
    dash.lineTo(p.getRight(), y);
    Path dashed;
    const float lengths[2] = {5.f, 4.f};
    PathStrokeType(1.f).createDashedStroke(dashed, dash, lengths, 2);
    g.setColour(col::text.withAlpha(0.35f));
    g.fillPath(dashed);
    g.setFont(uiFont(9.f));
    g.drawText("FADER", Rectangle<float>(p.getRight() - 50.f, y - 13.f, 48.f, 12.f), Justification::centredRight);
  }

  // the curve: pink line over a gradient, like the envelopes of evoPlugin
  const auto path = curvePath(pts, p, 32);
  Path fill(path);
  fill.lineTo(p.getRight(), p.getBottom());
  fill.lineTo(p.getX(), p.getBottom());
  fill.closeSubPath();
  const Colour cc = on ? col::accent : col::dim;
  g.setGradientFill(ColourGradient(cc.withAlpha(on ? 0.28f : 0.12f), 0.f, p.getY(), cc.withAlpha(0.02f), 0.f,
                                   p.getBottom(), false));
  g.fillPath(fill);
  if (on)
  {
    g.setColour(cc.withAlpha(0.15f));
    g.strokePath(path, PathStrokeType(6.f, PathStrokeType::curved, PathStrokeType::rounded));
  }
  g.setColour(cc);
  g.strokePath(path, PathStrokeType(2.f, PathStrokeType::curved, PathStrokeType::rounded));

  // what the fader really does (depth / relative mode)
  if (on && (mode == meta::kModeRelative || std::abs(depth) < 99.5f))
  {
    Path res;
    for (int k = 0; k <= 256; ++k)
    {
      const float x = float(k) / 256.f;
      const auto pt = toScreen(x, effective(meta::curveValueAt(pts, x)));
      if (k == 0) res.startNewSubPath(pt);
      else res.lineTo(pt);
    }
    g.setColour(col::mod.withAlpha(0.7f));
    g.strokePath(res, PathStrokeType(1.2f));
    g.setFont(uiFont(9.f));
    g.drawText("RESULT", Rectangle<float>(p.getX() + 6.f, p.getY() + 2.f, 60.f, 12.f), Justification::centredLeft);
  }

  // handles and points
  if (tool == kPoints && isMouseOver(true))
    for (int i = 0; i + 1 < int(pts.size()); ++i)
    {
      const auto& a = pts[size_t(i)];
      const auto& b = pts[size_t(i + 1)];
      if (b.x - a.x < 0.015f || std::abs(b.y - a.y) < 0.01f) continue;
      const auto hp = handlePos(i);
      const float hs = i == hoverHandle ? 9.f : 6.f;
      g.setColour(i == hoverHandle ? Colours::white : col::accent.withAlpha(0.55f));
      g.drawEllipse(Rectangle<float>(hs, hs).withCentre(hp), 1.2f);
    }
  if (tool == kPoints || pts.size() < 40)
    for (int i = 0; i < int(pts.size()); ++i)
    {
      const auto sp = toScreen(pts[size_t(i)].x, pts[size_t(i)].y);
      const bool hot = i == hoverPoint || (drag == kMovePoint && i == dragIndex);
      const float ps = hot ? 10.f : 8.f;
      if (hot)
      {
        g.setColour(cc.withAlpha(0.3f));
        g.fillEllipse(Rectangle<float>(18.f, 18.f).withCentre(sp));
      }
      g.setColour(col::ledBg);
      g.fillEllipse(Rectangle<float>(ps, ps).withCentre(sp));
      g.setColour(hot ? Colours::white : cc);
      g.drawEllipse(Rectangle<float>(ps, ps).withCentre(sp), 1.6f);
    }

  // playhead (live, cyan like every moving value)
  if (on && phase >= 0.f)
  {
    const float x = p.getX() + phase * p.getWidth();
    g.setColour(col::mod.withAlpha(0.4f));
    g.drawVerticalLine(int(x), p.getY(), p.getBottom());
    const auto pt = toScreen(phase, effective(meta::curveValueAt(pts, phase)));
    g.setColour(col::mod.withAlpha(0.35f));
    g.fillEllipse(Rectangle<float>(13.f, 13.f).withCentre(pt));
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(7.f, 7.f).withCentre(pt));
  }

  if (!on)
  {
    g.setColour(col::text.withAlpha(0.6f));
    g.setFont(uiFont(12.f));
    g.drawText("CURVE OFF  -  THE FADER STAYS STATIC. DRAW OR LOAD A SHAPE TO TURN IT ON.", p.reduced(10.f),
               Justification::centredTop);
  }
}

// ===========================================================================
// Editor popup
// ===========================================================================

CurveEditor::CurveEditor(UiContext& u)
    : ui(u), canvas(u), modeChoice(u, meta::curveParam(0, meta::kCurveMode), "MODE"),
      trigChoice(u, meta::curveParam(0, meta::kCurveTrig), "TRIGGER"),
      rateKnob(u, meta::curveParam(0, meta::kCurveRate), "RATE"),
      depthKnob(u, meta::curveParam(0, meta::kCurveDepth), "DEPTH")
{
  setVisible(false);
  setWantsKeyboardFocus(true);
  addAndMakeVisible(canvas);
  canvas.onEdit = [this] {
    if (ui.curveMode(fader) == meta::kModeOff)
    {
      ui.set(meta::curveParam(fader, meta::kCurveMode), float(meta::kModeAbsolute));
      if (ui.show) ui.show("CURVE ON", String(meta::paramDefs()[size_t(fader)].name).toUpperCase());
    }
  };

  for (auto* b : {&pointsBtn, &pencilBtn})
  {
    addAndMakeVisible(*b);
    b->setClickingTogglesState(false);
  }
  pointsBtn.setTooltip("Click: add a point. Drag: move. Double-click / right-click: delete. Drag a small circle "
                       "(or Alt + drag a segment): bend. Shift: no snapping.");
  pencilBtn.setTooltip("Draw freely (grid off) or in steps (grid on)");
  pointsBtn.onClick = [this] {
    canvas.setTool(CurveCanvas::kPoints);
    pointsBtn.setToggleState(true, dontSendNotification);
    pencilBtn.setToggleState(false, dontSendNotification);
  };
  pencilBtn.onClick = [this] {
    canvas.setTool(CurveCanvas::kPencil);
    pointsBtn.setToggleState(false, dontSendNotification);
    pencilBtn.setToggleState(true, dontSendNotification);
  };
  pointsBtn.setToggleState(true, dontSendNotification);

  gridBox.addItemList({"Grid off", "Grid 2", "Grid 3", "Grid 4", "Grid 6", "Grid 8", "Grid 12", "Grid 16", "Grid 24",
                       "Grid 32", "Grid 64"},
                      1);
  gridBox.setSelectedId(1, dontSendNotification);
  gridBox.onChange = [this] { canvas.setGrid(gridOf(gridBox.getSelectedId())); };
  addAndMakeVisible(gridBox);

  shapeBox.setTextWhenNothingSelected("Load shape...");
  for (int s = 0; s < meta::kNumShapes; ++s) shapeBox.addItem(meta::shapeName(s), s + 1);
  shapeBox.onChange = [this] {
    const int id = shapeBox.getSelectedId();
    if (id <= 0) return;
    shapeBox.setSelectedId(0, dontSendNotification);
    loadShape(id - 1);
  };
  addAndMakeVisible(shapeBox);

  invertBtn.onClick = [this] {
    auto p = ui.proc.curve(fader);
    meta::invertCurve(p);
    ui.proc.setCurve(fader, p);
    canvas.reload();
  };
  reverseBtn.onClick = [this] {
    auto p = ui.proc.curve(fader);
    meta::reverseCurve(p);
    ui.proc.setCurve(fader, p);
    canvas.reload();
  };
  copyBtn.onClick = [this] {
    clipboard = ui.proc.curve(fader);
    if (ui.show) ui.show("CURVE COPIED", String(meta::paramDefs()[size_t(fader)].name).toUpperCase());
  };
  pasteBtn.onClick = [this] {
    if (clipboard.empty()) return;
    ui.proc.setCurve(fader, clipboard);
    canvas.reload();
    canvas.onEdit();
  };
  closeBtn.onClick = [this] { close(); };
  prevBtn.onClick = [this] { step(-1); };
  nextBtn.onClick = [this] { step(1); };
  prevBtn.setTooltip("Previous fader");
  nextBtn.setTooltip("Next fader");
  for (auto* b : {&invertBtn, &reverseBtn, &copyBtn, &pasteBtn, &closeBtn, &prevBtn, &nextBtn}) addAndMakeVisible(*b);

  addAndMakeVisible(modeChoice);
  addAndMakeVisible(trigChoice);
  addAndMakeVisible(rateKnob);
  addAndMakeVisible(depthKnob);
}

void CurveEditor::open(int f)
{
  fader = jlimit(0, meta::kNumFaders - 1, f);
  canvas.setFader(fader);
  modeChoice.rebind(meta::curveParam(fader, meta::kCurveMode));
  trigChoice.rebind(meta::curveParam(fader, meta::kCurveTrig));
  rateKnob.rebind(meta::curveParam(fader, meta::kCurveRate));
  depthKnob.rebind(meta::curveParam(fader, meta::kCurveDepth));
  shownCycle = {};
  setVisible(true);
  toFront(true);
  grabKeyboardFocus();
  repaint();
}

void CurveEditor::close() { setVisible(false); }

void CurveEditor::step(int delta) { open((fader + delta + meta::kNumFaders) % meta::kNumFaders); }

void CurveEditor::loadShape(int shape)
{
  ui.proc.setCurve(fader, meta::makeShape(shape, unsigned(Random::getSystemRandom().nextInt())));
  canvas.reload();
  canvas.onEdit();
}

String CurveEditor::cycleText() const
{
  const float rate = ui.get(meta::curveParam(fader, meta::kCurveRate));
  if (meta::rateIsSync(rate)) return String("1 cycle = ") + meta::syncName(rate) + " (tempo)";
  const float hz = meta::rateHz(rate);
  const float s = 1.f / hz;
  String t = s >= 60.f ? String(s / 60.f, 1) + " min" : String(s, s >= 10.f ? 1 : 2) + " s";
  return "1 cycle = " + t + "  (" + String(hz, hz < 0.1f ? 4 : 2) + " Hz)";
}

void CurveEditor::update()
{
  if (!isVisible()) return;
  canvas.update();
  rateKnob.update();
  depthKnob.update();
  const auto c = cycleText();
  if (c != shownCycle)
  {
    shownCycle = c;
    repaint();
  }
  canvas.repaint(); // mode / depth / fader changes move the result line
}

Rectangle<int> CurveEditor::panel() const { return getLocalBounds().withSizeKeepingCentre(1000, 610); }

void CurveEditor::resized()
{
  auto r = panel().reduced(16);
  auto title = r.removeFromTop(30);
  closeBtn.setBounds(title.removeFromRight(80).reduced(0, 3));
  title.removeFromRight(10);
  nextBtn.setBounds(title.removeFromRight(28).reduced(0, 3));
  title.removeFromRight(4);
  prevBtn.setBounds(title.removeFromRight(28).reduced(0, 3));
  r.removeFromTop(8);
  auto tools = r.removeFromTop(26);
  pointsBtn.setBounds(tools.removeFromLeft(80));
  tools.removeFromLeft(4);
  pencilBtn.setBounds(tools.removeFromLeft(80));
  tools.removeFromLeft(16);
  gridBox.setBounds(tools.removeFromLeft(100));
  tools.removeFromLeft(8);
  shapeBox.setBounds(tools.removeFromLeft(150));
  tools.removeFromLeft(16);
  invertBtn.setBounds(tools.removeFromLeft(76));
  tools.removeFromLeft(4);
  reverseBtn.setBounds(tools.removeFromLeft(84));
  tools.removeFromLeft(16);
  copyBtn.setBounds(tools.removeFromLeft(64));
  tools.removeFromLeft(4);
  pasteBtn.setBounds(tools.removeFromLeft(64));
  r.removeFromTop(10);
  auto bottom = r.removeFromBottom(86);
  r.removeFromBottom(10);
  canvas.setBounds(r);
  bottom.removeFromTop(6);
  modeChoice.setBounds(bottom.removeFromLeft(140).withHeight(40));
  bottom.removeFromLeft(12);
  trigChoice.setBounds(bottom.removeFromLeft(140).withHeight(40));
  bottom.removeFromLeft(20);
  rateKnob.setBounds(bottom.removeFromLeft(96));
  bottom.removeFromLeft(8);
  depthKnob.setBounds(bottom.removeFromLeft(96));
}

void CurveEditor::paint(Graphics& g)
{
  g.fillAll(Colours::black.withAlpha(0.65f));
  const auto p = panel().toFloat();
  g.setColour(col::accent.withAlpha(0.12f));
  g.fillRoundedRectangle(p.expanded(6.f), 10.f);
  g.setColour(col::face);
  g.fillRoundedRectangle(p, 8.f);
  g.setColour(col::accent.withAlpha(0.8f));
  g.drawRoundedRectangle(p, 8.f, 1.2f);

  auto r = panel().reduced(16);
  auto title = r.removeFromTop(30);
  // the fader's curve icon + title
  const auto ic = title.removeFromLeft(46).toFloat().reduced(2.f, 3.f);
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(ic, 4.f);
  g.setColour(col::accent.withAlpha(0.7f));
  g.drawRoundedRectangle(ic, 4.f, 1.f);
  g.setColour(col::accent);
  g.strokePath(curvePath(ui.proc.curve(fader), ic.reduced(5.f, 4.f), 8), PathStrokeType(1.3f));
  title.removeFromLeft(10);
  g.setColour(col::accent);
  g.fillRoundedRectangle(float(title.getX()), float(title.getCentreY()) - 5.f, 3.f, 10.f, 1.5f);
  title.removeFromLeft(10);
  g.setColour(col::text);
  g.setFont(uiFont(15.f));
  g.drawText("CURVE   " + String(meta::paramDefs()[size_t(fader)].name).toUpperCase(), title.removeFromLeft(400),
             Justification::centredLeft);
  g.setColour(col::mod);
  g.setFont(monoFont(12.5f, true));
  g.drawText(shownCycle, title, Justification::centredLeft);

  // help, bottom right
  auto bottom = r.removeFromBottom(86);
  bottom.removeFromLeft(140 + 12 + 140 + 20 + 96 + 8 + 96 + 24);
  g.setColour(col::dim);
  g.setFont(FontOptions(11.f));
  const String help =
      "MODE  Absolute: the curve replaces the fader (depth < 100 blends with it)  -  Relative: around the fader\n"
      "TRIGGER  Free: loops (tempo rates follow the song)  -  Retrig: restarts on each note  -  One-shot: "
      "plays once per note, like an envelope\n"
      "POINTS  click add, drag move, double-click delete, drag circles to bend  -  PENCIL  draw (grid = steps)";
  g.drawFittedText(help, bottom.reduced(0, 6), Justification::topLeft, 4);
}

void CurveEditor::mouseDown(const MouseEvent& e)
{
  if (!panel().contains(e.getPosition())) close();
}

bool CurveEditor::keyPressed(const KeyPress& k)
{
  if (k == KeyPress::escapeKey)
  {
    close();
    return true;
  }
  if (k == KeyPress::leftKey)
  {
    step(-1);
    return true;
  }
  if (k == KeyPress::rightKey)
  {
    step(1);
    return true;
  }
  if (k == KeyPress('c', ModifierKeys::commandModifier, 0))
  {
    copyBtn.triggerClick();
    return true;
  }
  if (k == KeyPress('v', ModifierKeys::commandModifier, 0))
  {
    pasteBtn.triggerClick();
    return true;
  }
  return false;
}

} // namespace metaui
