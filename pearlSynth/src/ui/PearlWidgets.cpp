#include "ui/PearlWidgets.h"

#include "PluginProcessor.h"
#include "dsp/Circuits.h"
#include "dsp/Distortion.h"
#include "dsp/Voice.h"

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
  if (ui.show) ui.show(String(prl::paramDefs()[size_t(paramId)].name).toUpperCase(), ui.text(paramId));
}

// ===========================================================================
// Mode selector
// ===========================================================================

ModeSelector::ModeSelector(UiContext& u) : ui(u)
{
  att = std::make_unique<ParameterAttachment>(*ui.param(prl::mode), [this](float v) {
    value = roundToInt(v);
    repaint();
  });
  att->sendInitialUpdate();
  setTooltip("OSC MODE: the six internal patches of the SY-1. Click a letter, drag or scroll the knob.");
}

Rectangle<float> ModeSelector::letterBox(int i) const
{
  const float h = float(getHeight()) / float(prl::kNumModes);
  return {2.f, h * float(i) + 2.f, 22.f, h - 4.f};
}

Point<float> ModeSelector::knobCentre() const { return {float(getWidth()) * 0.62f, float(getHeight()) * 0.5f}; }
float ModeSelector::knobRadius() const { return std::min(float(getWidth()) * 0.3f, float(getHeight()) * 0.36f); }

void ModeSelector::select(int m)
{
  m = jlimit(0, prl::kNumModes - 1, m);
  if (m != value) att->setValueAsCompleteGesture(float(m));
  if (ui.show) ui.show("OSC MODE " + String(prl::modeSpec(m).name), prl::modeSpec(m).hint);
}

void ModeSelector::paint(Graphics& g)
{
  const auto c = knobCentre();
  const float r = knobRadius();
  // wiring from each letter to the knob, the selected one lit
  for (int i = 0; i < prl::kNumModes; ++i)
  {
    const auto b = letterBox(i);
    const bool on = i == value;
    const float a = MathConstants<float>::pi * (1.2f - 0.08f * float(i)); // fan on the left of the knob
    const Point<float> tip(c.x + (r + 6.f) * std::cos(a), c.y + (r + 6.f) * std::sin(a));
    Path wire;
    wire.startNewSubPath(b.getRight() + 2.f, b.getCentreY());
    wire.lineTo(b.getRight() + 10.f, b.getCentreY());
    wire.lineTo(tip);
    g.setColour(on ? col::accent : col::line.brighter(0.25f));
    g.strokePath(wire, PathStrokeType(on ? 1.8f : 1.f));
    g.setColour(on ? col::accent.withAlpha(0.2f) : col::faceDark);
    g.fillRoundedRectangle(b, 3.f);
    g.setColour(on ? col::accent : col::line.brighter(0.3f));
    g.drawRoundedRectangle(b, 3.f, 1.f);
    g.setColour(on ? col::text : col::dim);
    g.setFont(uiFont(12.f));
    g.drawText(prl::modeSpec(i).name, b, Justification::centred);
  }
  // knob
  g.setColour(col::accent.withAlpha(0.12f));
  g.fillEllipse(Rectangle<float>(2.f * r + 14.f, 2.f * r + 14.f).withCentre(c));
  g.setGradientFill(ColourGradient(Colour(0xff26262f), c.x, c.y - r, Colour(0xff101015), c.x, c.y + r, false));
  g.fillEllipse(Rectangle<float>(2.f * r, 2.f * r).withCentre(c));
  g.setColour(Colour(0xff34343f));
  g.drawEllipse(Rectangle<float>(2.f * r, 2.f * r).withCentre(c), 1.2f);
  // grip ridges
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

void ModeSelector::mouseDown(const MouseEvent& e)
{
  dragStart = value;
  for (int i = 0; i < prl::kNumModes; ++i)
    if (letterBox(i).expanded(2.f, 0.f).contains(e.position))
    {
      select(i);
      return;
    }
}

void ModeSelector::mouseDrag(const MouseEvent& e)
{
  if (e.mouseDownPosition.x < 30.f) return; // started on the letters
  select(dragStart + roundToInt(float(e.getDistanceFromDragStartY()) / 18.f));
}

void ModeSelector::mouseWheelMove(const MouseEvent&, const MouseWheelDetails& w)
{
  wheelAcc += w.deltaY;
  if (std::abs(wheelAcc) > 0.12f)
  {
    select(value + (wheelAcc < 0.f ? 1 : -1));
    wheelAcc = 0.f;
  }
}

// ===========================================================================
// Mode diagram
// ===========================================================================

void ModeDiagram::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const int m = ui.geti(prl::mode);
  const auto& spec = prl::modeSpec(m);
  const auto a = r.reduced(8.f, 6.f);
  const float bw = 50.f, bh = 16.f;
  const float colX = a.getX(), vcfX = a.getX() + a.getWidth() * 0.5f - bw * 0.5f, vcaX = a.getRight() - bw;
  const float rowH = a.getHeight() / 3.f;
  auto box = [&](float x, int row) { return Rectangle<float>(x, a.getY() + rowH * float(row) + (rowH - bh) * 0.5f, bw, bh); };
  const auto b1 = box(colX, 0), b2 = box(colX, 1), bn = box(colX, 2), bf = box(vcfX, 1), ba = box(vcaX, 1);
  auto drawBox = [&](Rectangle<float> b, const String& t, bool on) {
    g.setColour(on ? col::accent.withAlpha(0.15f) : col::faceDark);
    g.fillRoundedRectangle(b, 3.f);
    g.setColour(on ? col::accent : col::line.brighter(0.2f));
    g.drawRoundedRectangle(b, 3.f, 1.f);
    g.setColour(on ? col::text : col::dim.withAlpha(0.6f));
    g.setFont(uiFont(8.5f));
    g.drawText(t, b, Justification::centred);
  };
  auto arrow = [&](Point<float> p0, Point<float> p1, Colour c, const String& lab = {}) {
    Path p;
    p.startNewSubPath(p0);
    p.lineTo(p1);
    g.setColour(c);
    g.strokePath(p, PathStrokeType(1.4f));
    Path head;
    const auto d = (p1 - p0) / std::max(1.f, p0.getDistanceFrom(p1));
    const Point<float> n(-d.y, d.x);
    head.addTriangle(p1, p1 - d * 6.f + n * 3.f, p1 - d * 6.f - n * 3.f);
    g.fillPath(head);
    if (lab.isNotEmpty())
    {
      g.setFont(uiFont(8.f));
      const auto mid = (p0 + p1) * 0.5f;
      g.drawText(lab, Rectangle<float>(mid.x + 5.f, mid.y - 5.f, 30.f, 10.f), Justification::centredLeft);
    }
  };
  const bool fm = spec.fm;
  drawBox(b1, "VCO 1", spec.osc1 || fm || spec.eg2Pitch);
  drawBox(b2, spec.pseudoSaw ? "VCO 2 /|" : "VCO 2", spec.osc2);
  drawBox(bn, "NOISE", spec.noise);
  drawBox(bf, "VCF", true);
  drawBox(ba, "VCA", true);
  const auto inF = Point<float>(bf.getX(), bf.getCentreY());
  if (spec.osc1) arrow({b1.getRight(), b1.getCentreY()}, inF.translated(0.f, -3.f), col::accent);
  if (spec.osc2) arrow({b2.getRight(), b2.getCentreY()}, inF, col::accent);
  if (spec.noise) arrow({bn.getRight(), bn.getCentreY()}, inF.translated(0.f, 3.f), col::accent);
  if (fm) arrow({b1.getCentreX(), b1.getBottom()}, {b2.getCentreX(), b2.getY()}, col::mod, "FM");
  if (spec.eg2Pitch)
  {
    g.setColour(col::mod);
    g.setFont(uiFont(8.f));
    g.drawText("EG2 > PITCH", Rectangle<float>(b1.getRight() + 4.f, b1.getY() - 1.f, 80.f, 10.f), Justification::left);
  }
  arrow({bf.getRight(), bf.getCentreY()}, {ba.getX(), ba.getCentreY()}, col::accent);
  g.setColour(col::dim);
  g.setFont(monoFont(9.5f));
  g.drawText(String(spec.name) + ": " + spec.hint, Rectangle<float>(a.getX(), a.getBottom() - 11.f, a.getWidth(), 11.f),
             Justification::centredRight);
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
  g.setColour(down ? col::accent.withAlpha(0.35f) : col::faceDark);
  g.fillRoundedRectangle(btn, 5.f);
  g.setColour(down || isMouseOver() ? col::accent : col::line.brighter(0.3f));
  g.drawRoundedRectangle(btn, 5.f, 1.f);
  g.setColour(col::text);
  g.setFont(uiFont(10.f));
  g.drawText("TRIGGER", btn, Justification::centred);
}

void TriggerPad::mouseDown(const MouseEvent&)
{
  down = true;
  if (onHit) onHit();
  repaint();
}

void TriggerPad::mouseUp(const MouseEvent&)
{
  down = false;
  repaint();
}

// ===========================================================================
// VCF graph
// ===========================================================================

void VcfGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(8.f, 8.f).withTrimmedBottom(12.f);
  const float lo = std::log2(20.f), hi = std::log2(20000.f);
  auto X = [&](float hz) { return a.getX() + (std::log2(std::max(hz, 1.f)) - lo) / (hi - lo) * a.getWidth(); };
  const float dbTop = 12.f, dbBot = -48.f;
  auto Y = [&](float db) { return a.getY() + (dbTop - jlimit(dbBot, dbTop, db)) / (dbTop - dbBot) * a.getHeight(); };
  // grid
  g.setColour(col::line.withAlpha(0.6f));
  for (float f : {100.f, 1000.f, 10000.f}) g.drawVerticalLine(int(X(f)), a.getY(), a.getBottom());
  for (float db : {0.f, -24.f}) g.drawHorizontalLine(int(Y(db)), a.getX(), a.getRight());
  g.setColour(col::dim);
  g.setFont(monoFont(9.f));
  g.drawText("100", Rectangle<float>(X(100.f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);
  g.drawText("1k", Rectangle<float>(X(1000.f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);
  g.drawText("10k", Rectangle<float>(X(10000.f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);

  const float f1 = ui.live.cut1.load(std::memory_order_relaxed);
  const float f2 = ui.live.cut2.load(std::memory_order_relaxed);
  const float k = ui.live.res.load(std::memory_order_relaxed);
  if (f1 <= 0.f || f2 <= 0.f) return;
  Path p;
  const int n = 160;
  for (int i = 0; i <= n; ++i)
  {
    const float hz = std::exp2(lo + (hi - lo) * float(i) / float(n));
    // the resonance mod lowers the passband: show it like the circuit does
    const float db = 20.f * std::log10(prl::PoleSpreadVcf::magnitude(hz, f1, f2, k) * (1.f + k) + 1e-9f);
    const float x = X(hz), y = Y(db);
    if (i == 0) p.startNewSubPath(x, y);
    else p.lineTo(x, y);
  }
  Path fill(p);
  fill.lineTo(a.getRight(), a.getBottom());
  fill.lineTo(a.getX(), a.getBottom());
  fill.closeSubPath();
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.25f), 0.f, a.getY(), col::accent.withAlpha(0.02f), 0.f,
                                   a.getBottom(), false));
  g.fillPath(fill);
  g.setColour(col::accent);
  g.strokePath(p, PathStrokeType(1.6f));
  // the two poles
  auto pole = [&](float hz, const String& name, int row) {
    if (hz > 20000.f) return;
    const float x = X(hz);
    g.setColour(col::mod.withAlpha(0.6f));
    g.drawVerticalLine(int(x), a.getY(), a.getBottom());
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({x, Y(-3.f)}));
    g.setFont(monoFont(9.f, true));
    const String t = name + " " + (hz < 1000.f ? String(roundToInt(hz)) : String(hz / 1000.f, 1) + "k");
    g.drawText(t, Rectangle<float>(x + 3.f, a.getY() + 2.f + 11.f * float(row), 60.f, 10.f), Justification::left);
  };
  pole(f1, "P1", 0);
  pole(f2, "P2", 1);
  g.setColour(col::dim);
  g.setFont(monoFont(9.f));
  g.drawText("spread " + String(f2 / std::max(f1, 1.f), 1) + ":1", a.withTrimmedRight(2.f).removeFromBottom(10.f),
             Justification::right);
}

// ===========================================================================
// Envelope graph
// ===========================================================================

void EnvGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(8.f, 8.f).withTrimmedBottom(12.f);
  const float tuneOct = prl::tuneSemis(ui.get(prl::tune)) / 12.f;
  const float tauD = prl::decayTauAt(ui.get(prl::decay), tuneOct);
  const float tauS = prl::sweepTau(ui.get(prl::sweepSpeed));
  const bool sweepOn = ui.geti(prl::sweepDir) != prl::kSweepOff && !prl::modeSpec(ui.geti(prl::mode)).eg2Pitch;
  const bool gate = ui.geti(prl::envMode) == prl::kEnvGate;
  // EG2 drawn as heard: through the VCA current source threshold
  const float audible = tauD * prl::vca::consts().decayLog;
  const float T = jlimit(0.03f, 6.f, std::max(audible, sweepOn ? 2.3f * tauS : 0.f) * 1.1f + (gate ? 0.3f * audible : 0.f));
  auto X = [&](float t) { return a.getX() + t / T * a.getWidth(); };
  auto Y = [&](float v) { return a.getBottom() - v * a.getHeight(); };
  auto curve = [&](float tau, float hold, Colour c, bool fillIt, bool throughVca) {
    Path p;
    const int n = 120;
    for (int i = 0; i <= n; ++i)
    {
      const float t = T * float(i) / float(n);
      const float attack = 1.f - std::exp(-t / 0.00025f);
      float v = t < hold ? attack : attack * std::exp(-(t - hold) / tau);
      if (throughVca) v = prl::vca::gain(v);
      if (i == 0) p.startNewSubPath(X(t), Y(0.f));
      p.lineTo(X(t), Y(v));
    }
    if (fillIt)
    {
      Path f(p);
      f.lineTo(a.getRight(), a.getBottom());
      f.closeSubPath();
      g.setGradientFill(ColourGradient(c.withAlpha(0.25f), 0.f, a.getY(), c.withAlpha(0.02f), 0.f, a.getBottom(), false));
      g.fillPath(f);
    }
    g.setColour(c);
    g.strokePath(p, PathStrokeType(1.5f));
  };
  if (sweepOn) curve(tauS, 0.0015f, col::mod.withAlpha(0.85f), false, false);
  curve(tauD, gate ? 0.3f * audible : 0.0015f, col::accent, true, true);
  g.setFont(monoFont(9.f));
  g.setColour(col::accent);
  g.drawText("EG2 " + prl::valueToText(prl::paramDefs()[prl::decay], ui.get(prl::decay)) + (gate ? " (gate)" : ""),
             Rectangle<float>(a.getX(), a.getBottom() + 1.f, a.getWidth() * 0.5f, 10.f), Justification::left);
  if (sweepOn)
  {
    g.setColour(col::mod);
    g.drawText("EG1 sweep", Rectangle<float>(a.getCentreX(), a.getBottom() + 1.f, a.getWidth() * 0.5f, 10.f),
               Justification::right);
  }
  // live levels
  auto dot = [&](float v, Colour c) {
    if (v < 0.002f) return;
    g.setColour(c.withAlpha(0.7f));
    g.drawHorizontalLine(int(Y(v)), a.getX(), a.getRight());
    g.setColour(c);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({a.getRight() - 3.f, Y(v)}));
  };
  dot(std::min(1.f, prl::vca::gain(ui.live.eg2.load(std::memory_order_relaxed))), Colours::white);
  if (sweepOn) dot(ui.live.eg1.load(std::memory_order_relaxed), col::mod);
}

// ===========================================================================
// Distortion curve
// ===========================================================================

void DistGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  auto a = r.reduced(8.f, 8.f).withTrimmedBottom(14.f);
  a = a.withSizeKeepingCentre(std::min(a.getWidth(), a.getHeight()), std::min(a.getWidth(), a.getHeight()));
  const int amount = ui.geti(prl::distortion);
  const float drive = prl::DistortionGate::driveFor(float(amount));
  const bool on = amount > 0, driven = amount >= 2;
  auto X = [&](float x) { return a.getCentreX() + 0.5f * x * a.getWidth(); };
  auto Y = [&](float y) { return a.getCentreY() - 0.5f * y * a.getHeight(); };
  auto shape = [&](float x) { return driven ? prl::DistortionGate::kMakeup * std::tanh(drive * x) : x; };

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

  // live input peak on the curve
  const float in = std::min(1.f, ui.live.distIn.load(std::memory_order_relaxed));
  if (on && in > 0.002f)
  {
    g.setColour(col::mod.withAlpha(0.5f));
    g.drawVerticalLine(int(X(in)), a.getY(), a.getBottom());
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({X(in), Y(shape(in))}));
  }

  // footer: gate LED, drive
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
// Tuning
// ===========================================================================

TuningBox::TuningBox(PearlProcessor& p, UiContext& u)
    : proc(p), ui(u), system(u, prl::tuning, "Tuning"), root(u, prl::tuningRoot, "Root")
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
                         ui.set(prl::tuning, float(prl::kTunScala));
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
  const int sys = ui.geti(prl::tuning);
  const auto& info = proc.tuningInfo();
  if (sys == prl::kTunMtsEsp) s = String("MTS-ESP: ") + (proc.mtsMasterConnected() ? "master connected" : "no master");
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
