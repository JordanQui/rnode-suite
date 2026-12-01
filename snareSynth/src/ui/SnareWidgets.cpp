#include "ui/SnareWidgets.h"

#include "PluginProcessor.h"
#include "dsp/Circuits.h"
#include "dsp/Distortion.h"

namespace rnui
{

using namespace juce;

static void screen(Graphics& g, Rectangle<float> r)
{
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 4.f);
  g.setColour(col::line.withAlpha(0.7f));
  g.drawRoundedRectangle(r, 4.f, 1.f);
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
  if (ui.show)
  {
    String hint;
    if (paramId == snr::wireModel) hint = String(" - ") + snr::wireSpec(i).hint;
    ui.show(String(snr::paramDefs()[size_t(paramId)].name).toUpperCase(), ui.text(paramId) + hint);
  }
}

// ===========================================================================
// Head model selector
// ===========================================================================

ModelSelector::ModelSelector(UiContext& u) : ui(u)
{
  att = std::make_unique<ParameterAttachment>(*ui.param(snr::model), [this](float v) {
    value = roundToInt(v);
    repaint();
  });
  att->sendInitialUpdate();
  setTooltip("HEAD MODEL: the six snare engines of the MDM1. Click a name, drag or scroll the knob.");
}

Rectangle<float> ModelSelector::nameBox(int i) const
{
  const float h = float(getHeight()) / float(snr::kNumHeadModels);
  return {2.f, h * float(i) + 2.f, 50.f, h - 4.f};
}

Point<float> ModelSelector::knobCentre() const { return {float(getWidth()) * 0.68f, float(getHeight()) * 0.5f}; }
float ModelSelector::knobRadius() const { return std::min(float(getWidth()) * 0.24f, float(getHeight()) * 0.36f); }

void ModelSelector::select(int m)
{
  m = jlimit(0, snr::kNumHeadModels - 1, m);
  if (m != value) att->setValueAsCompleteGesture(float(m));
  if (ui.show) ui.show("HEAD " + String(snr::headSpec(m).name), snr::headSpec(m).hint);
}

void ModelSelector::paint(Graphics& g)
{
  const auto c = knobCentre();
  const float r = knobRadius();
  for (int i = 0; i < snr::kNumHeadModels; ++i)
  {
    const auto b = nameBox(i);
    const bool on = i == value;
    const float a = MathConstants<float>::pi * (1.2f - 0.08f * float(i)); // fan on the left of the knob
    const Point<float> tip(c.x + (r + 6.f) * std::cos(a), c.y + (r + 6.f) * std::sin(a));
    Path wire;
    wire.startNewSubPath(b.getRight() + 2.f, b.getCentreY());
    wire.lineTo(b.getRight() + 8.f, b.getCentreY());
    wire.lineTo(tip);
    g.setColour(on ? col::accent : col::line.brighter(0.25f));
    g.strokePath(wire, PathStrokeType(on ? 1.8f : 1.f));
    g.setColour(on ? col::accent.withAlpha(0.2f) : col::faceDark);
    g.fillRoundedRectangle(b, 3.f);
    g.setColour(on ? col::accent : col::line.brighter(0.3f));
    g.drawRoundedRectangle(b, 3.f, 1.f);
    g.setColour(on ? col::text : col::dim);
    g.setFont(uiFont(10.5f));
    g.drawText(snr::headSpec(i).name, b, Justification::centred);
  }
  g.setColour(col::accent.withAlpha(0.12f));
  g.fillEllipse(Rectangle<float>(2.f * r + 14.f, 2.f * r + 14.f).withCentre(c));
  g.setGradientFill(ColourGradient(Colour(0xff26262f), c.x, c.y - r, Colour(0xff101015), c.x, c.y + r, false));
  g.fillEllipse(Rectangle<float>(2.f * r, 2.f * r).withCentre(c));
  g.setColour(Colour(0xff34343f));
  g.drawEllipse(Rectangle<float>(2.f * r, 2.f * r).withCentre(c), 1.2f);
  g.setColour(Colour(0xff1c1c24));
  for (int k = 0; k < 24; ++k)
  {
    const float a = MathConstants<float>::twoPi * float(k) / 24.f;
    g.drawLine(c.x + r * 0.78f * std::cos(a), c.y + r * 0.78f * std::sin(a), c.x + r * 0.97f * std::cos(a),
               c.y + r * 0.97f * std::sin(a), 1.f);
  }
  const float a = MathConstants<float>::pi * (1.2f - 0.08f * float(value));
  g.setColour(col::accent);
  g.drawLine(c.x + r * 0.2f * std::cos(a), c.y + r * 0.2f * std::sin(a), c.x + r * 0.9f * std::cos(a),
             c.y + r * 0.9f * std::sin(a), 3.f);
}

void ModelSelector::mouseDown(const MouseEvent& e)
{
  dragStart = value;
  for (int i = 0; i < snr::kNumHeadModels; ++i)
    if (nameBox(i).expanded(2.f, 0.f).contains(e.position))
    {
      select(i);
      return;
    }
}

void ModelSelector::mouseDrag(const MouseEvent& e)
{
  if (e.mouseDownPosition.x < 56.f) return; // started on the names
  select(dragStart + roundToInt(float(e.getDistanceFromDragStartY()) / 18.f));
}

void ModelSelector::mouseWheelMove(const MouseEvent&, const MouseWheelDetails& w)
{
  wheelAcc += w.deltaY;
  if (std::abs(wheelAcc) > 0.12f)
  {
    select(value + (wheelAcc < 0.f ? 1 : -1));
    wheelAcc = 0.f;
  }
}

// ===========================================================================
// Drum diagram
// ===========================================================================

void DrumDiagram::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const int m = ui.geti(snr::model), w = ui.geti(snr::wireModel);
  const auto& hs = snr::headSpec(m);
  const auto& ws = snr::wireSpec(w);
  auto a = r.reduced(7.f, 5.f);
  auto text = a.removeFromBottom(24.f);
  const float bh = 15.f, gap = 6.f;
  const float bw = (a.getWidth() - 3.f * gap) / 4.f;
  const float y = a.getY() + 2.f;
  auto box = [&](int i) { return Rectangle<float>(a.getX() + float(i) * (bw + gap), y, bw, bh); };
  auto drawBox = [&](Rectangle<float> b, const String& t, bool on, Colour c) {
    g.setColour(on ? c.withAlpha(0.15f) : col::faceDark);
    g.fillRoundedRectangle(b, 3.f);
    g.setColour(on ? c : col::line.brighter(0.2f));
    g.drawRoundedRectangle(b, 3.f, 1.f);
    g.setColour(on ? col::text : col::dim.withAlpha(0.6f));
    g.setFont(uiFont(8.f));
    g.drawFittedText(t, b.toNearestInt(), Justification::centred, 1);
  };
  auto arrow = [&](Rectangle<float> from, Rectangle<float> to, Colour c) {
    const Point<float> p0(from.getRight() + 1.f, from.getCentreY()), p1(to.getX() - 1.f, to.getCentreY());
    g.setColour(c);
    g.drawLine(Line<float>(p0, p1), 1.2f);
    Path head;
    head.addTriangle(p1, p1.translated(-4.f, -2.5f), p1.translated(-4.f, 2.5f));
    g.fillPath(head);
  };
  const bool wiresCoupled = w == snr::kWireWires;
  const auto b0 = box(0), b1 = box(1), b2 = box(2), b3 = box(3);
  drawBox(b0, "STICK", true, col::accent);
  drawBox(b1, hs.name, true, col::accent);
  drawBox(b2, "RESO HEAD", wiresCoupled || m == snr::kHeadModal || m == snr::kHeadMi, col::mod);
  drawBox(b3, ws.name, true, col::mod);
  arrow(b0, b1, col::accent);
  arrow(b1, b2, wiresCoupled ? col::mod : col::line.brighter(0.3f));
  arrow(b2, b3, wiresCoupled ? col::mod : col::line.brighter(0.3f));
  if (!wiresCoupled)
  {
    // TR snares: their own envelope, triggered by the stick
    Path p;
    p.startNewSubPath(b0.getCentreX(), b0.getBottom());
    p.lineTo(b0.getCentreX(), b0.getBottom() + 6.f);
    p.lineTo(b3.getCentreX(), b3.getBottom() + 6.f);
    p.lineTo(b3.getCentreX(), b3.getBottom() + 1.f);
    g.setColour(col::mod.withAlpha(0.8f));
    g.strokePath(p, PathStrokeType(1.f));
  }
  g.setFont(monoFont(9.f));
  g.setColour(col::accent);
  g.drawFittedText(String("COLOR ") + hs.color + "  TENSION " + hs.tension, text.removeFromTop(12.f).toNearestInt(),
                   Justification::centredLeft, 1);
  g.setColour(col::mod);
  g.drawFittedText(String("W.TONE ") + ws.color + "  W.TENS " + ws.tension, text.toNearestInt(),
                   Justification::centredLeft, 1);
}

// ===========================================================================
// Trigger pad
// ===========================================================================

void TriggerPad::tick()
{
  const int t = ui.live.triggers.load(std::memory_order_relaxed);
  if (seen >= 0 && t != seen) glow = 1.f;
  seen = t;
  if (glow > 0.f)
  {
    glow = std::max(0.f, glow - 0.12f);
    repaint();
  }
}

void TriggerPad::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat();
  const auto led = Rectangle<float>(10.f, 10.f).withCentre({8.f, r.getCentreY()});
  g.setColour(col::accent.withAlpha(0.15f + 0.85f * glow));
  g.fillEllipse(led);
  if (glow > 0.f)
  {
    g.setColour(col::accent.withAlpha(0.35f * glow));
    g.fillEllipse(led.expanded(5.f * glow));
  }
  const auto btn = Rectangle<float>(r.getX() + 22.f, r.getY() + 2.f, r.getWidth() - 24.f, r.getHeight() - 4.f);
  g.setColour(down ? col::accent.withAlpha(0.15f + 0.3f * lastVel) : col::faceDark);
  g.fillRoundedRectangle(btn, 5.f);
  // velocity scale: harder towards the top
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.12f), 0.f, btn.getY(), col::accent.withAlpha(0.f), 0.f,
                                   btn.getBottom(), false));
  g.fillRoundedRectangle(btn, 5.f);
  g.setColour(down || isMouseOver() ? col::accent : col::line.brighter(0.3f));
  g.drawRoundedRectangle(btn, 5.f, 1.f);
  g.setColour(col::text);
  g.setFont(uiFont(10.f));
  g.drawText("HIT", btn, Justification::centred);
}

void TriggerPad::mouseDown(const MouseEvent& e)
{
  down = true;
  const float y = (e.position.y - 2.f) / std::max(1.f, float(getHeight()) - 4.f);
  lastVel = jlimit(0.05f, 1.f, 1.f - y * 0.95f);
  if (onHit) onHit(lastVel);
  if (ui.show) ui.show("HIT", "velocity " + String(roundToInt(lastVel * 127.f)));
  repaint();
}

void TriggerPad::mouseUp(const MouseEvent&)
{
  down = false;
  repaint();
}

// ===========================================================================
// Live partials
// ===========================================================================

void PartialsGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(8.f, 8.f).withTrimmedBottom(12.f);
  const float lo = std::log2(50.f), hi = std::log2(16000.f);
  auto X = [&](float hz) { return a.getX() + (std::log2(std::max(hz, 1.f)) - lo) / (hi - lo) * a.getWidth(); };
  const float dbTop = 0.f, dbBot = -60.f;
  auto Y = [&](float db) { return a.getY() + (dbTop - jlimit(dbBot, dbTop, db)) / (dbTop - dbBot) * a.getHeight(); };
  g.setColour(col::line.withAlpha(0.6f));
  for (float f : {100.f, 1000.f, 10000.f}) g.drawVerticalLine(int(X(f)), a.getY(), a.getBottom());
  for (float db : {-20.f, -40.f}) g.drawHorizontalLine(int(Y(db)), a.getX(), a.getRight());
  g.setColour(col::dim);
  g.setFont(monoFont(9.f));
  for (auto [f, t] : {std::pair<float, const char*>{100.f, "100"}, {1000.f, "1k"}, {10000.f, "10k"}})
    g.drawText(t, Rectangle<float>(X(f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);

  // bands: the snares and the crack of the head (from the settings)
  const float f0 = ui.live.pitchHz.load(std::memory_order_relaxed);
  const int w = ui.geti(snr::wireModel), m = ui.geti(snr::model);
  const float tone = ui.get(snr::wireTone);
  float bLo = 0.f, bHi = 0.f;
  if (w == snr::kWireNoise)
  {
    const float fc = std::min(800.f * std::exp2(0.45f * tone), 18000.f);
    const float q = 0.4f + 0.25f * ui.get(snr::wireTension);
    bLo = fc / (1.f + 0.5f / q);
    bHi = fc * (1.f + 0.5f / q);
  }
  else if (w == snr::kWireWires)
  {
    bLo = 300.f * std::exp2(0.35f * tone);
    bHi = std::min(4000.f * std::exp2(0.17f * tone), 14000.f);
  }
  else
  {
    bLo = 400.f * std::exp2(0.4f * tone);
    bHi = std::min(5000.f * std::exp2(0.15f * tone), 16000.f);
  }
  const float wl = ui.live.wires.load(std::memory_order_relaxed);
  g.setColour(col::mod.withAlpha(0.06f + 0.22f * std::min(1.f, wl)));
  g.fillRect(Rectangle<float>(X(bLo), a.getY(), X(bHi) - X(bLo), a.getHeight()));
  g.setColour(col::mod.withAlpha(0.7f));
  g.setFont(monoFont(8.5f, true));
  g.drawText("SNARES", Rectangle<float>(X(bLo) + 3.f, a.getY() + 2.f, 60.f, 10.f), Justification::left);
  if (m == snr::kHeadModal || m == snr::kHeadMi)
  {
    const float cf = jlimit(800.f, 12000.f, f0 * (8.f + 0.6f * ui.get(snr::tension)));
    g.setColour(col::accent.withAlpha(0.1f));
    g.fillRect(Rectangle<float>(X(cf / 1.5f), a.getY() + a.getHeight() * 0.5f, X(cf * 1.5f) - X(cf / 1.5f),
                                a.getHeight() * 0.5f));
    g.setColour(col::accent.withAlpha(0.6f));
    g.drawText("CRACK", Rectangle<float>(X(cf / 1.5f) + 3.f, a.getY() + a.getHeight() * 0.5f + 2.f, 60.f, 10.f),
               Justification::left);
  }

  // partials, with a short hold so that the lines are readable
  const int n = std::min(ui.live.partials.load(std::memory_order_relaxed), snr::LiveState::kMaxPartials);
  const int nb = ui.live.partialsBatter.load(std::memory_order_relaxed);
  for (int k = 0; k < n; ++k)
  {
    const float hz = ui.live.partialHz[size_t(k)].load(std::memory_order_relaxed);
    const float amp = ui.live.partialAmp[size_t(k)].load(std::memory_order_relaxed);
    hold[k] = std::max(amp, hold[k] * 0.8f);
    const float db = 20.f * std::log10(hold[k] + 1e-6f);
    if (db < dbBot || hz <= 0.f) continue;
    const float x = X(hz);
    const Colour c = k < nb ? col::accent : col::mod;
    g.setColour(c.withAlpha(0.25f));
    g.fillRect(Rectangle<float>(x - 2.f, Y(db), 4.f, a.getBottom() - Y(db)));
    g.setColour(c);
    g.fillRect(Rectangle<float>(x - 0.75f, Y(db), 1.5f, a.getBottom() - Y(db)));
    g.fillEllipse(Rectangle<float>(4.f, 4.f).withCentre({x, Y(db)}));
  }
  for (int k = n; k < snr::LiveState::kMaxPartials; ++k) hold[k] = 0.f;
  g.setColour(col::dim);
  g.setFont(monoFont(9.f));
  g.drawText(String(roundToInt(f0)) + " Hz  " + String(ui.live.bend.load(std::memory_order_relaxed), 1) + " st",
             a.withTrimmedLeft(2.f).removeFromTop(10.f), Justification::left);
}

// ===========================================================================
// Envelopes
// ===========================================================================

void EnvGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(8.f, 8.f).withTrimmedBottom(12.f);
  const float mu = ui.get(snr::muffle) / 100.f;
  const float damp = 1.f / (1.f + 4.f * mu);
  const float tBody = float(snr::decayTime40(ui.get(snr::decay))) * damp;
  const bool wires = ui.geti(snr::wireModel) == snr::kWireWires;
  const float tWire = float(snr::wireTime40(ui.get(snr::wireDecay))) * (wires ? std::sqrt(damp) : damp);
  const float tauBend = float(snr::bendTau(ui.get(snr::bendTime)));
  const float bendSt = float(snr::bendSemis(ui.get(snr::bend)));
  const float touch = ui.get(snr::touchDepth) / 100.f;
  const float tTouch = float(snr::touchSeconds(ui.get(snr::touchTime)));
  const float T = jlimit(0.05f, 3.f, std::max(tBody, tWire) * 1.15f);
  auto X = [&](float t) { return a.getX() + t / T * a.getWidth(); };
  auto Y = [&](float v) { return a.getBottom() - v * a.getHeight(); };
  // amplitude on a 40 dB scale, as heard
  auto dbv = [](float amp) { return jlimit(0.f, 1.f, 1.f + 20.f * std::log10(amp + 1e-9f) / 40.f); };
  auto curve = [&](float t40, Colour c, bool fillIt) {
    Path p;
    const int n = 100;
    p.startNewSubPath(X(0.f), Y(0.f));
    for (int i = 0; i <= n; ++i)
    {
      const float t = T * float(i) / float(n);
      p.lineTo(X(t), Y(dbv(std::exp(-t / (t40 / float(snr::kLn100))))));
    }
    if (fillIt)
    {
      Path f(p);
      f.lineTo(a.getRight(), a.getBottom());
      f.closeSubPath();
      g.setGradientFill(ColourGradient(c.withAlpha(0.22f), 0.f, a.getY(), c.withAlpha(0.02f), 0.f, a.getBottom(), false));
      g.fillPath(f);
    }
    g.setColour(c);
    g.strokePath(p, PathStrokeType(1.5f));
  };
  curve(tWire, col::mod.withAlpha(0.9f), false);
  curve(tBody, col::accent, true);
  // head relaxation (bend), on its own scale: 24 st = top
  if (bendSt > 0.05f)
  {
    Path p;
    for (int i = 0; i <= 80; ++i)
    {
      const float t = T * float(i) / 80.f;
      const float y = Y(bendSt / 24.f * std::exp(-t / tauBend));
      if (i == 0) p.startNewSubPath(X(t), y);
      else p.lineTo(X(t), y);
    }
    g.setColour(Colours::white.withAlpha(0.55f));
    const float dashes[] = {3.f, 3.f};
    Path dashed;
    PathStrokeType(1.f).createDashedStroke(dashed, p, dashes, 2);
    g.fillPath(dashed);
  }
  if (touch > 0.005f && tTouch < T)
  {
    g.setColour(Colour(0xffffd23a).withAlpha(0.7f));
    g.drawVerticalLine(int(X(tTouch)), a.getY(), a.getBottom());
  }
  g.setFont(monoFont(9.f));
  g.setColour(col::accent);
  g.drawText("BODY " + ui.text(snr::decay), Rectangle<float>(a.getX(), a.getBottom() + 1.f, a.getWidth() * 0.5f, 10.f),
             Justification::left);
  g.setColour(col::mod);
  g.drawText("SNARES " + ui.text(snr::wireDecay),
             Rectangle<float>(a.getCentreX(), a.getBottom() + 1.f, a.getWidth() * 0.5f, 10.f), Justification::right);
  // live levels
  auto dot = [&](float v, Colour c) {
    if (v < 0.002f) return;
    g.setColour(c.withAlpha(0.7f));
    g.drawHorizontalLine(int(Y(v)), a.getX(), a.getRight());
    g.setColour(c);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({a.getRight() - 3.f, Y(v)}));
  };
  dot(dbv(ui.live.body.load(std::memory_order_relaxed)), Colours::white);
  dot(dbv(ui.live.wires.load(std::memory_order_relaxed)), col::mod);
}

// ===========================================================================
// Distortion curve (as pearlSynth)
// ===========================================================================

void DistGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  auto a = r.reduced(8.f, 8.f).withTrimmedBottom(14.f);
  a = a.withSizeKeepingCentre(std::min(a.getWidth(), a.getHeight()), std::min(a.getWidth(), a.getHeight()));
  const int amount = ui.geti(snr::distortion);
  const float drive = float(snr::DistortionGate::driveFor(snr::real(amount)));
  const bool on = amount > 0, driven = amount >= 2;
  auto X = [&](float x) { return a.getCentreX() + 0.5f * x * a.getWidth(); };
  auto Y = [&](float y) { return a.getCentreY() - 0.5f * y * a.getHeight(); };
  auto shape = [&](float x) { return driven ? float(snr::DistortionGate::kMakeup) * std::tanh(drive * x) : x; };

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

  const float in = std::min(1.f, ui.live.distIn.load(std::memory_order_relaxed));
  if (on && in > 0.002f)
  {
    g.setColour(col::mod.withAlpha(0.5f));
    g.drawVerticalLine(int(X(in)), a.getY(), a.getBottom());
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({X(in), Y(shape(in))}));
  }

  auto foot = r.reduced(8.f, 0.f).removeFromBottom(16.f);
  const float gate = on ? ui.live.distGate.load(std::memory_order_relaxed) : 0.f;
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
  g.drawText(driven ? "+" + String(20.f * std::log10(drive), 0) + " dB" : (on ? "no drive" : "off"), foot,
             Justification::right);
}

// ===========================================================================
// Meter
// ===========================================================================

void Meter::tick()
{
  const float p = ui.live.peak.load(std::memory_order_relaxed);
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
    const bool lit = v <= level;
    const Colour c = i >= segs - 2 ? Colours::white : col::accent;
    g.setColour(lit ? c : c.withAlpha(0.08f));
    g.fillRect(s);
  }
}

// ===========================================================================
// Performance bars
// ===========================================================================

void PerfBars::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  auto a = r.reduced(8.f, 5.f);
  const float rowH = a.getHeight() / 4.f;
  auto bar = [&](const String& name, float v, Colour c, bool bipolar) {
    auto row = a.removeFromTop(rowH);
    g.setColour(col::dim);
    g.setFont(monoFont(9.f, true));
    g.drawText(name, row.removeFromLeft(42.f), Justification::centredLeft);
    const auto t = row.withSizeKeepingCentre(row.getWidth(), 5.f);
    g.setColour(col::faceDark);
    g.fillRoundedRectangle(t, 2.5f);
    g.setColour(c);
    if (bipolar)
    {
      const float x = t.getCentreX() + 0.5f * jlimit(-1.f, 1.f, v) * t.getWidth();
      g.fillEllipse(Rectangle<float>(7.f, 7.f).withCentre({x, t.getCentreY()}));
      g.setColour(col::line.brighter(0.4f));
      g.drawVerticalLine(int(t.getCentreX()), t.getY() - 2.f, t.getBottom() + 2.f);
    }
    else
      g.fillRoundedRectangle(t.withWidth(t.getWidth() * jlimit(0.f, 1.f, v)), 2.5f);
  };
  bar("WHEEL", ui.live.wheel.load(std::memory_order_relaxed), col::mod, false);
  bar("TOUCH", ui.live.touch.load(std::memory_order_relaxed), Colour(0xffffd23a), false);
  bar("VCA", ui.live.gate.load(std::memory_order_relaxed), col::accent, false);
  bar("PAN", ui.live.pan.load(std::memory_order_relaxed), col::text, true);
}

} // namespace rnui
