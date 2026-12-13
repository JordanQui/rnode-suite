#include "ui/ClapWidgets.h"

#include "PluginProcessor.h"
#include "dsp/Distortion.h"
#include "dsp/Strip.h"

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
// Engine selector
// ===========================================================================

EngineSelector::EngineSelector(ClapProcessor& p, UiContext& u) : proc(p), ui(u)
{
  int lastGroup = -1;
  for (int k = 0; k < clp::kNumEngines; ++k)
  {
    const int i = clp::menuEngine(k);
    const auto& e = clp::engineSpec(i);
    if (e.group != lastGroup)
    {
      box.addSectionHeading(clp::groupName(e.group));
      lastGroup = e.group;
    }
    box.addItem(e.name, i + 1);
  }
  box.onChange = [this] {
    const int id = box.getSelectedId();
    if (id > 0 && id - 1 != value) pick(id - 1);
  };
  prev.onClick = [this] { pick(clp::menuEngine(clp::menuPosition(value) - 1)); };
  next.onClick = [this] { pick(clp::menuEngine(clp::menuPosition(value) + 1)); };
  for (Component* c : {static_cast<Component*>(&box), static_cast<Component*>(&prev), static_cast<Component*>(&next)})
    addAndMakeVisible(*c);
  att = std::make_unique<ParameterAttachment>(*ui.param(clp::engine), [this](float v) {
    value = jlimit(0, clp::kNumEngines - 1, roundToInt(v));
    box.setSelectedId(value + 1, dontSendNotification);
    repaint();
  });
  att->sendInitialUpdate();
  setTooltip("The engines of the MDM1 Clap track. Picking one loads its defaults (like the MDM1 track menu)");
}

void EngineSelector::pick(int index)
{
  proc.selectEngine(index);
  const auto& e = clp::engineSpec(index);
  if (ui.show) ui.show("ENGINE  " + String(e.name).toUpperCase(), e.hint);
}

void EngineSelector::resized()
{
  auto r = getLocalBounds();
  auto top = r.removeFromTop(28);
  next.setBounds(top.removeFromRight(28));
  top.removeFromRight(3);
  prev.setBounds(top.removeFromRight(28));
  top.removeFromRight(4);
  box.setBounds(top);
}

void EngineSelector::paint(Graphics& g)
{
  const auto& e = clp::engineSpec(value);
  auto r = getLocalBounds().withTrimmedTop(34).toFloat();
  g.setColour(col::accent);
  g.setFont(uiFont(9.5f));
  g.drawText(clp::groupName(e.group), r.removeFromTop(13.f), Justification::centredLeft);
  g.setColour(col::text);
  g.setFont(FontOptions(13.f));
  g.drawFittedText(e.hint, r.removeFromTop(34.f).toNearestInt(), Justification::topLeft, 2);
  g.setColour(col::dim);
  g.setFont(monoFont(10.f));
  const String pitch = e.pitchUnit == clp::kPitchMidi ? "MIDI " + String(e.pitchRef, 0)
                                                      : String(e.pitchRef, 0) + " Hz";
  g.drawText("MDM1 \\" + String(e.synth), r.removeFromTop(14.f), Justification::centredLeft);
  g.drawText(e.pitchUnit == clp::kPitchNone ? String("noise: every key alike, TUNE = colour")
                                            : "pitch " + pitch + " at C4 (MIDI 60)", r.removeFromTop(14.f), Justification::centredLeft);
}

// ===========================================================================
// Depth bar
// ===========================================================================

DepthBar::DepthBar(UiContext& u, int id, const String& t, Colour c) : ui(u), paramId(id), tag(t), colour(c)
{
  att = std::make_unique<ParameterAttachment>(*ui.param(id), [this](float v) {
    value = v;
    repaint();
  });
  att->sendInitialUpdate();
}

Rectangle<float> DepthBar::bar() const { return getLocalBounds().toFloat().withTrimmedLeft(22.f).reduced(1.f, 4.f); }

void DepthBar::paint(Graphics& g)
{
  const bool on = isEnabled();
  const bool hot = isMouseOverOrDragging() && on;
  g.setColour((hot ? colour : colour.withAlpha(on ? 0.75f : 0.25f)));
  g.setFont(uiFont(8.f));
  g.drawText(tag, getLocalBounds().withWidth(22), Justification::centredLeft);
  const auto b = bar();
  g.setColour(Colour(0xff0b0b10));
  g.fillRoundedRectangle(b, 2.f);
  g.setColour(col::line.withAlpha(on ? 1.f : 0.4f));
  g.drawRoundedRectangle(b, 2.f, 1.f);
  const float cx = b.getCentreX();
  g.setColour(col::dim.withAlpha(0.6f));
  g.drawVerticalLine(int(cx), b.getY() + 1.f, b.getBottom() - 1.f);
  if (std::abs(value) > 0.004f && on)
  {
    const float x = cx + value * b.getWidth() * 0.5f;
    const auto fill = Rectangle<float>::leftTopRightBottom(std::min(cx, x), b.getY() + 1.f, std::max(cx, x),
                                                           b.getBottom() - 1.f);
    g.setColour(colour.withAlpha(0.85f));
    g.fillRoundedRectangle(fill, 1.5f);
  }
}

void DepthBar::setFromX(float x)
{
  const auto b = bar();
  const float v = jlimit(-1.f, 1.f, (x - b.getCentreX()) / (b.getWidth() * 0.5f));
  att->setValueAsPartOfGesture(std::abs(v) < 0.03f ? 0.f : v);
  if (onShow) onShow();
}

void DepthBar::mouseDown(const MouseEvent& e)
{
  if (!isEnabled()) return;
  att->beginGesture();
  dragStartValue = value;
  if (!e.mods.isShiftDown()) setFromX(e.position.x);
}

void DepthBar::mouseDrag(const MouseEvent& e)
{
  if (!isEnabled()) return;
  if (e.mods.isShiftDown()) // fine
  {
    const auto b = bar();
    att->setValueAsPartOfGesture(
        jlimit(-1.f, 1.f, dragStartValue + 0.25f * float(e.getDistanceFromDragStartX()) / (b.getWidth() * 0.5f)));
    if (onShow) onShow();
  }
  else
    setFromX(e.position.x);
}

void DepthBar::mouseUp(const MouseEvent&)
{
  if (isEnabled()) att->endGesture();
}

void DepthBar::mouseDoubleClick(const MouseEvent&)
{
  if (!isEnabled()) return;
  att->setValueAsCompleteGesture(0.f);
  if (onShow) onShow();
}

void DepthBar::mouseEnter(const MouseEvent&)
{
  repaint();
  if (onShow && isEnabled()) onShow();
}

// ===========================================================================
// Slot cell
// ===========================================================================

SlotCell::SlotCell(UiContext& u, int s)
    : ui(u), slot(s), paramId(clp::slotParam(s)), vel(u, clp::velParam(s), "VEL", velCol),
      wheel(u, clp::wheelParam(s), "MW", wheelCol)
{
  knob.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  knob.setRotaryParameters(MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
  knob.setMouseDragSensitivity(220);
  knob.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
  knob.setPopupMenuEnabled(false);
  knob.setVelocityModeParameters(0.25, 1, 0.0, true, ModifierKeys::shiftModifier);
  addAndMakeVisible(knob);
  addAndMakeVisible(vel);
  addAndMakeVisible(wheel);
  att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(
      ui.apvts, clp::paramDefs()[size_t(paramId)].id, knob);
  knob.onValueChange = [this] {
    showValue();
    repaint();
  };
  knob.onHover = [this](bool in) {
    if (in) showValue();
  };
  vel.onShow = [this] {
    if (const auto* sp = spec(); sp && ui.show)
      ui.show("VEL > " + String(sp->name).toUpperCase(), ui.text(clp::velParam(slot)) + "  (soft hits move the knob)");
  };
  wheel.onShow = [this] {
    if (const auto* sp = spec(); sp && ui.show)
      ui.show("WHEEL > " + String(sp->name).toUpperCase(), ui.text(clp::wheelParam(slot)) + "  (CC1, live)");
  };
  vel.setTooltip("Velocity depth (MDM1 vel): at full velocity the knob, softer hits move it by -depth");
  wheel.setTooltip("Mod wheel depth (MDM1 mw): the wheel moves the knob by +depth, also on ringing hits");
  refresh();
}

const clp::SlotSpec* SlotCell::spec() const { return clp::slotSpec(ui.geti(clp::engine), slot); }

void SlotCell::showValue()
{
  if (const auto* sp = spec(); sp && ui.show) ui.show(String(sp->name).toUpperCase(), ui.text(paramId));
}

void SlotCell::refresh()
{
  const int e = ui.geti(clp::engine);
  if (e != shownEngine)
  {
    shownEngine = e;
    const auto* sp = spec();
    const bool on = sp != nullptr;
    knob.setVisible(on);
    vel.setVisible(on);
    wheel.setVisible(on);
    if (on)
    {
      // double click: the engine default
      knob.setDoubleClickReturnValue(true, sp->pos(sp->def));
      setTooltip(String(sp->name) + ": " + sp->tip);
    }
    else
      setTooltip({});
    repaint();
  }
  const auto t = ui.text(paramId);
  if (t != lastText)
  {
    lastText = t;
    repaint();
  }
  vel.repaint();
  wheel.repaint();
}

void SlotCell::resized()
{
  auto r = getLocalBounds();
  r.removeFromTop(14);
  wheel.setBounds(r.removeFromBottom(16).reduced(2, 0));
  r.removeFromBottom(2);
  vel.setBounds(r.removeFromBottom(16).reduced(2, 0));
  r.removeFromBottom(4);
  r.removeFromBottom(15);
  const int s = std::min(r.getWidth(), r.getHeight());
  knob.setBounds(r.withSizeKeepingCentre(s, s));
}

void SlotCell::paint(Graphics& g)
{
  auto r = getLocalBounds();
  const auto* sp = spec();
  const bool hot = knob.isMouseOverOrDragging();
  g.setColour(hot ? col::text : col::dim.brighter(0.35f));
  g.setFont(uiFont(9.5f));
  g.drawFittedText(sp ? String(sp->label).toUpperCase() : String("-"), r.removeFromTop(13), Justification::centred, 1);
  if (sp == nullptr) return;
  auto v = r.withTrimmedBottom(16 + 2 + 16 + 4).removeFromBottom(15);
  g.setColour(hot ? col::accent : col::text.withAlpha(0.8f));
  g.setFont(monoFont(10.5f, true));
  g.drawFittedText(lastText, v.reduced(1, 0), Justification::centred, 1);
}

// ===========================================================================
// EQ
// ===========================================================================

static const int kEqFreq[4] = {clp::lowFreq, clp::mid1Freq, clp::mid2Freq, clp::highFreq};
static const int kEqGain[4] = {clp::lowGain, clp::mid1Gain, clp::mid2Gain, clp::highGain};
static const int kEqQ[4] = {clp::lowQ, clp::mid1Q, clp::mid2Q, clp::highQ};
static const char* const kEqNames[4] = {"LOW", "MID 1", "MID 2", "HIGH"};
static constexpr float kDbTop = 20.f, kDbBottom = -36.f;

EqGraph::EqGraph(UiContext& u) : ui(u)
{
  setTooltip("EQ of the MDM1 strip: drag a point (frequency in its band / gain), wheel = Q, double click = 0 dB");
}

Rectangle<float> EqGraph::plot() const { return getLocalBounds().toFloat().reduced(8.f, 8.f).withTrimmedBottom(10.f); }

float EqGraph::xOf(float hz) const
{
  const auto a = plot();
  const float lo = std::log2(20.f), hi = std::log2(20000.f);
  return a.getX() + (std::log2(std::max(hz, 1.f)) - lo) / (hi - lo) * a.getWidth();
}

float EqGraph::yOf(float db) const
{
  const auto a = plot();
  return a.getY() + (kDbTop - jlimit(kDbBottom, kDbTop, db)) / (kDbTop - kDbBottom) * a.getHeight();
}

int EqGraph::nodeAt(Point<float> p) const
{
  int best = -1;
  float bestD = 14.f;
  for (int b = 0; b < 4; ++b)
  {
    const float d = p.getDistanceFrom({xOf(ui.get(kEqFreq[b])), yOf(ui.get(kEqGain[b]))});
    if (d < bestD)
    {
      bestD = d;
      best = b;
    }
  }
  if (best >= 0) return best;
  // else the band whose frequency range is under the mouse
  for (int b = 0; b < 4; ++b)
  {
    const auto& d = clp::paramDefs()[size_t(kEqFreq[b])];
    if (p.x >= xOf(d.min) && p.x <= xOf(d.max)) return b;
  }
  return -1;
}

void EqGraph::showBand(int b)
{
  if (b < 0 || !ui.show) return;
  ui.show("EQ " + String(kEqNames[b]),
          ui.text(kEqFreq[b]) + "  " + ui.text(kEqGain[b]) + "  Q " + ui.text(kEqQ[b]));
}

void EqGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = plot();
  g.setColour(col::line.withAlpha(0.6f));
  for (float f : {100.f, 1000.f, 10000.f}) g.drawVerticalLine(int(xOf(f)), a.getY(), a.getBottom());
  for (float db : {12.f, 0.f, -12.f, -24.f}) g.drawHorizontalLine(int(yOf(db)), a.getX(), a.getRight());
  g.setColour(col::dim);
  g.setFont(monoFont(8.5f));
  g.drawText("100", Rectangle<float>(xOf(100.f) - 15.f, a.getBottom(), 30.f, 10.f), Justification::centred);
  g.drawText("1k", Rectangle<float>(xOf(1000.f) - 15.f, a.getBottom(), 30.f, 10.f), Justification::centred);
  g.drawText("10k", Rectangle<float>(xOf(10000.f) - 15.f, a.getBottom(), 30.f, 10.f), Justification::centred);

  clp::EqSettings s;
  for (int b = 0; b < 4; ++b)
  {
    s.freq[b] = ui.get(kEqFreq[b]);
    s.gain[b] = ui.get(kEqGain[b]);
    s.q[b] = ui.get(kEqQ[b]);
  }
  clp::EqBand bq[4];
  clp::eqDesign(s, 48000.0, bq);
  Path p;
  const int n = 140;
  for (int i = 0; i <= n; ++i)
  {
    const float hz = std::exp2(std::log2(20.f) + (std::log2(20000.f) - std::log2(20.f)) * float(i) / float(n));
    double mag = 1.0;
    for (auto& b : bq) mag *= b.magnitude(hz, 48000.0);
    const float db = float(20.0 * std::log10(mag + 1e-9));
    if (i == 0) p.startNewSubPath(a.getX(), yOf(db));
    else p.lineTo(xOf(hz), yOf(db));
  }
  Path fill(p);
  fill.lineTo(a.getRight(), yOf(0.f));
  fill.lineTo(a.getX(), yOf(0.f));
  fill.closeSubPath();
  g.setColour(col::accent.withAlpha(0.12f));
  g.fillPath(fill);
  g.setColour(col::accent);
  g.strokePath(p, PathStrokeType(1.6f));

  static const char* tags[4] = {"L", "M1", "M2", "H"};
  for (int b = 0; b < 4; ++b)
  {
    const Point<float> c(xOf(s.freq[b]), yOf(s.gain[b]));
    const bool hot = b == drag || b == hover;
    const bool on = std::abs(s.gain[b]) > 0.05f;
    if (hot)
    {
      g.setColour(col::mod.withAlpha(0.25f));
      g.fillEllipse(Rectangle<float>(18.f, 18.f).withCentre(c));
    }
    g.setColour(on ? col::mod : col::dim);
    g.fillEllipse(Rectangle<float>(8.f, 8.f).withCentre(c));
    g.setColour(hot ? col::text : col::dim);
    g.setFont(monoFont(8.5f, true));
    g.drawText(tags[b], Rectangle<float>(c.x - 12.f, c.y - 17.f, 24.f, 10.f), Justification::centred);
  }
}

void EqGraph::mouseDown(const MouseEvent& e)
{
  drag = nodeAt(e.position);
  if (drag < 0) return;
  ui.param(kEqFreq[drag])->beginChangeGesture();
  ui.param(kEqGain[drag])->beginChangeGesture();
  mouseDrag(e);
}

void EqGraph::mouseDrag(const MouseEvent& e)
{
  if (drag < 0) return;
  const auto a = plot();
  const auto& fd = clp::paramDefs()[size_t(kEqFreq[drag])];
  const float lo = std::log2(20.f), hi = std::log2(20000.f);
  const float hz = jlimit(fd.min, fd.max, std::exp2(lo + (e.position.x - a.getX()) / a.getWidth() * (hi - lo)));
  const float db = jlimit(-60.f, 20.f, kDbTop - (e.position.y - a.getY()) / a.getHeight() * (kDbTop - kDbBottom));
  auto* pf = ui.param(kEqFreq[drag]);
  auto* pg = ui.param(kEqGain[drag]);
  pf->setValueNotifyingHost(pf->convertTo0to1(hz));
  pg->setValueNotifyingHost(pg->convertTo0to1(std::abs(db) < 0.4f ? 0.f : db));
  showBand(drag);
  repaint();
}

void EqGraph::mouseUp(const MouseEvent&)
{
  if (drag < 0) return;
  ui.param(kEqFreq[drag])->endChangeGesture();
  ui.param(kEqGain[drag])->endChangeGesture();
  drag = -1;
  repaint();
}

void EqGraph::mouseDoubleClick(const MouseEvent& e)
{
  const int b = nodeAt(e.position);
  if (b < 0) return;
  ui.set(kEqGain[b], 0.f);
  showBand(b);
  repaint();
}

void EqGraph::mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& w)
{
  const int b = nodeAt(e.position);
  if (b < 0) return;
  const auto& qd = clp::paramDefs()[size_t(kEqQ[b])];
  ui.set(kEqQ[b], jlimit(qd.min, qd.max, ui.get(kEqQ[b]) * std::exp2(w.deltaY * 2.f)));
  showBand(b);
  repaint();
}

void EqGraph::mouseMove(const MouseEvent& e)
{
  const int b = nodeAt(e.position);
  if (b != hover)
  {
    hover = b;
    showBand(b);
    repaint();
  }
}

void EqGraph::mouseExit(const MouseEvent&)
{
  hover = -1;
  repaint();
}

// ===========================================================================
// Envelope graph
// ===========================================================================

EnvGraph::EnvGraph(UiContext& u) : ui(u)
{
  setInterceptsMouseClicks(false, false);
  for (int e = 0; e < clp::kNumEngines; ++e) models[size_t(e)] = clp::makeModel(e);
}

void EnvGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(8.f, 8.f).withTrimmedBottom(12.f);
  const int e = ui.geti(clp::engine);
  clp::HitParams p;
  for (int s = 0; s < clp::kNumSlots; ++s)
    if (const auto* sp = clp::slotSpec(e, s)) p.s[s] = sp->value(ui.get(clp::slotParam(s)));
  const auto& model = *models[size_t(e)];
  const clp::EnvSpec spec = model.envelope(p);
  // a 100 ms note (a sequencer step): the release starts there
  constexpr double kHold = 0.1;
  const double vcaLen = kHold + spec.releaseTime(), inner = model.contourLength(p);
  const double total = inner > 0. ? std::min(vcaLen, inner) : vcaLen;
  const double T = jlimit(0.02, 8., total * 1.1);
  constexpr int N = 420, M = 2048;
  clp::ScEnv env;
  env.start(spec, double(M) / T);
  env.next(spec, true); // (the silent first sample of an envelope without attack)
  std::array<float, M + 1> vca{};
  for (int i = 0; i <= M; ++i) vca[size_t(i)] = float(env.next(spec, T * double(i) / double(M) < kHold));
  auto X = [&](double t) { return a.getX() + a.getWidth() * float(std::sqrt(t / T)); };
  auto Y = [&](float v) { return a.getBottom() - jlimit(0.f, 1.f, v) * a.getHeight(); };

  // time grid
  g.setFont(monoFont(8.5f));
  for (double t : {0.001, 0.01, 0.1, 1.})
    if (t < T * 0.97)
    {
      g.setColour(col::line.withAlpha(0.6f));
      g.drawVerticalLine(int(X(t)), a.getY(), a.getBottom());
    }

  Path hit, level;
  hit.startNewSubPath(a.getX(), a.getBottom());
  for (int i = 0; i <= N; ++i)
  {
    const double u = double(i) / double(N), t = T * u * u;
    const float v = vca[size_t(int(u * u * double(M)))];
    const float x = a.getX() + a.getWidth() * float(u);
    hit.lineTo(x, Y(v * float(model.contour(p, t))));
    if (i == 0) level.startNewSubPath(x, Y(1.f));
    else level.lineTo(x, Y(v));
  }
  hit.lineTo(a.getRight(), a.getBottom());
  hit.closeSubPath();
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.4f), 0.f, a.getY(), col::accent.withAlpha(0.05f), 0.f,
                                   a.getBottom(), false));
  g.fillPath(hit);
  g.setColour(col::accent);
  g.strokePath(hit, PathStrokeType(1.3f));
  g.setColour(col::mod.withAlpha(0.7f));
  g.strokePath(level, PathStrokeType(1.1f));
  // note-off
  if (kHold < T)
  {
    g.setColour(col::dim.withAlpha(0.8f));
    for (float y = a.getY(); y < a.getBottom(); y += 6.f) g.drawVerticalLine(int(X(kHold)), y, y + 3.f);
  }

  g.setFont(monoFont(9.f));
  const auto foot = Rectangle<float>(a.getX(), a.getBottom() + 1.f, a.getWidth(), 10.f);
  const String len = total < 1. ? String(roundToInt(total * 1000.)) + " ms" : String(total, 2) + " s";
  g.setColour(col::accent);
  g.drawText((inner > 0. ? "HIT  " : "VCA  ") + len, foot, Justification::left);
  g.setColour(col::mod);
  g.drawText("VCA", foot, Justification::right);
  const float live = float(ui.live.env.load(std::memory_order_relaxed));
  if (live > 0.002f && ui.live.voices.load(std::memory_order_relaxed) > 0)
  {
    g.setColour(Colours::white);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({a.getRight() - 3.f, Y(live)}));
  }
}

// ===========================================================================
// Spectrum
// ===========================================================================

SpectrumView::SpectrumView(UiContext& u) : ui(u)
{
  setInterceptsMouseClicks(false, false);
  work.assign(size_t(2 * clp::LiveState::kSpecSize), 0.f);
  smooth.assign(size_t(clp::LiveState::kSpecSize / 2), -120.f);
}

void SpectrumView::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(6.f, 6.f).withTrimmedBottom(11.f);
  constexpr int N = clp::LiveState::kSpecSize;
  const int pos = ui.live.specPos.load(std::memory_order_relaxed);
  std::fill(work.begin(), work.end(), 0.f);
  for (int i = 0; i < N; ++i)
  {
    const float w = 0.5f - 0.5f * std::cos(MathConstants<float>::twoPi * float(i) / float(N - 1));
    work[size_t(i)] = float(ui.live.spec[size_t((pos + i) & (N - 1))].load(std::memory_order_relaxed)) * w;
  }
  fft.performFrequencyOnlyForwardTransform(work.data());
  const float sr = float(ui.live.sampleRate.load(std::memory_order_relaxed));
  for (int k = 1; k < N / 2; ++k)
  {
    const float db = 20.f * std::log10(work[size_t(k)] * (4.f / float(N)) + 1e-7f);
    auto& s = smooth[size_t(k)];
    s = db > s ? db : s - 1.8f; // peak hold, falling
  }
  const float lo = std::log2(30.f), hi = std::log2(std::min(24000.f, 0.5f * sr));
  auto X = [&](float hz) { return a.getX() + (std::log2(hz) - lo) / (hi - lo) * a.getWidth(); };
  auto Y = [&](float db) { return a.getBottom() - jlimit(0.f, 1.f, (db + 84.f) / 84.f) * a.getHeight(); };
  g.setColour(col::line.withAlpha(0.5f));
  for (float f : {100.f, 1000.f, 10000.f}) g.drawVerticalLine(int(X(f)), a.getY(), a.getBottom());
  Path p;
  bool started = false;
  float bestDb = -200.f, bestHz = 0.f;
  for (int k = 1; k < N / 2; ++k)
  {
    const float hz = float(k) * sr / float(N);
    if (hz < 30.f || hz > 0.5f * sr) continue;
    const float db = smooth[size_t(k)];
    if (db > bestDb)
    {
      bestDb = db;
      bestHz = hz;
    }
    if (!started)
    {
      p.startNewSubPath(X(hz), Y(db));
      started = true;
    }
    else
      p.lineTo(X(hz), Y(db));
  }
  Path fill(p);
  fill.lineTo(a.getRight(), a.getBottom());
  fill.lineTo(a.getX(), a.getBottom());
  fill.closeSubPath();
  g.setGradientFill(ColourGradient(col::mod.withAlpha(0.22f), 0.f, a.getY(), col::mod.withAlpha(0.02f), 0.f,
                                   a.getBottom(), false));
  g.fillPath(fill);
  g.setColour(col::mod.withAlpha(0.9f));
  g.strokePath(p, PathStrokeType(1.2f));
  g.setFont(monoFont(9.f));
  g.setColour(col::dim);
  g.drawText("100", Rectangle<float>(X(100.f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);
  g.drawText("1k", Rectangle<float>(X(1000.f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);
  g.drawText("10k", Rectangle<float>(X(10000.f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);
  if (bestDb > -80.f)
  {
    g.setColour(col::mod);
    g.drawText("peak " + (bestHz < 1000.f ? String(roundToInt(bestHz)) + " Hz" : String(bestHz / 1000.f, 1) + " kHz"),
               a.withTrimmedRight(2.f).removeFromTop(10.f), Justification::right);
  }
}

// ===========================================================================
// Trigger pad / voices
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

void VoiceLeds::tick()
{
  const unsigned m = ui.live.voiceMask.load(std::memory_order_relaxed);
  if (m != shown)
  {
    shown = m;
    repaint();
  }
}

void VoiceLeds::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat();
  g.setColour(col::dim.brighter(0.35f));
  g.setFont(uiFont(8.5f));
  g.drawText("HITS", r.withWidth(30.f), Justification::centredLeft);
  const float x0 = r.getX() + 32.f, w = (r.getWidth() - 32.f) / 16.f;
  for (int i = 0; i < 16; ++i)
  {
    const bool on = (shown >> i) & 1u;
    const auto d = Rectangle<float>(7.f, 7.f).withCentre({x0 + w * (float(i) + 0.5f), r.getCentreY()});
    if (on)
    {
      g.setColour(col::accent.withAlpha(0.3f));
      g.fillEllipse(d.expanded(2.f));
    }
    g.setColour(on ? col::accent : col::accent.withAlpha(0.12f));
    g.fillEllipse(d);
  }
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
  if (ui.show) ui.show(String(clp::paramDefs()[size_t(paramId)].name).toUpperCase(), ui.text(paramId));
}

// ===========================================================================
// Harmonics of the sines
// ===========================================================================

HarmonicPicker::HarmonicPicker(UiContext& u, int harm, int level, const String& t)
    : ui(u), harmParam(harm), levelParam(level), title(t)
{
  att = std::make_unique<ParameterAttachment>(*ui.param(harm), [this](float v) {
    value = roundToInt(v);
    repaint();
  });
  att->sendInitialUpdate();
}

Rectangle<float> HarmonicPicker::cells() const
{
  return getLocalBounds().toFloat().withTrimmedLeft(50.f).withTrimmedRight(62.f).reduced(0.f, 4.f);
}

unsigned HarmonicPicker::climbMask() const
{
  const int climb = ui.geti(clp::bodyClimb);
  if (climb == 0) return 0;
  // the LFO Clap has no Hands slot: its first 4 bursts
  const int e = ui.geti(clp::engine);
  const auto* hands = clp::slotSpec(e, 1);
  const int n = e == clp::kLfo || hands == nullptr ? 4 : roundToInt(hands->value(ui.get(clp::slotParam(1))));
  unsigned m = 0;
  for (int k = 1; k < n; ++k) m |= 1u << clp::Body::harmonic(value, climb, k);
  return m;
}

void HarmonicPicker::tick()
{
  const unsigned mask = climbMask();
  const float pitch = ui.get(clp::bodyPitch);
  const bool on = ui.get(levelParam) > 0.f;
  if (mask == shownMask && pitch == shownPitch && on == shownOn) return;
  shownMask = mask;
  shownPitch = pitch;
  shownOn = on;
  repaint();
}

void HarmonicPicker::paint(Graphics& g)
{
  const auto c = cells();
  const bool on = ui.get(levelParam) > 0.f;
  const unsigned mask = climbMask();
  g.setColour(on ? col::text : col::dim);
  g.setFont(uiFont(9.5f));
  g.drawText(title, getLocalBounds().removeFromLeft(48), Justification::centredLeft);
  const float w = c.getWidth() / float(clp::Body::kMaxHarm);
  g.setFont(monoFont(10.f, true));
  for (int h = 1; h <= clp::Body::kMaxHarm; ++h)
  {
    const auto cell = Rectangle<float>(c.getX() + w * float(h - 1), c.getY(), w, c.getHeight()).reduced(1.5f, 0.f);
    const bool sel = h == value, climbs = ((mask >> h) & 1u) != 0;
    g.setColour(sel ? col::accent.withAlpha(on ? 0.85f : 0.3f) : climbs ? col::accent.withAlpha(on ? 0.25f : 0.1f) : col::faceDark);
    g.fillRoundedRectangle(cell, 3.f);
    g.setColour(sel || climbs ? col::accent : col::line.brighter(0.15f));
    g.drawRoundedRectangle(cell, 3.f, 1.f);
    g.setColour(sel ? Colours::white : climbs ? col::text : col::dim);
    g.drawText(String(h), cell, Justification::centred);
  }
  g.setColour(on ? col::mod : col::dim);
  g.drawText(String(clp::hzText(double(ui.get(clp::bodyPitch)) * value)), getLocalBounds().removeFromRight(58),
             Justification::centredRight);
}

void HarmonicPicker::pick(float x)
{
  const auto c = cells();
  const int n = clp::Body::kMaxHarm;
  const int h = jlimit(1, n, 1 + int(std::floor((x - c.getX()) / c.getWidth() * float(n))));
  if (h != value) att->setValueAsPartOfGesture(float(h));
  if (ui.show)
    ui.show(String(clp::paramDefs()[size_t(harmParam)].name).toUpperCase(),
            "H" + String(h) + "  " + String(clp::hzText(double(ui.get(clp::bodyPitch)) * h)) + " at C4");
}

void HarmonicPicker::mouseDown(const MouseEvent& e)
{
  if (!cells().contains(e.position)) return;
  dragging = true;
  att->beginGesture();
  pick(e.position.x);
}

void HarmonicPicker::mouseDrag(const MouseEvent& e)
{
  if (dragging) pick(e.position.x);
}

void HarmonicPicker::mouseUp(const MouseEvent&)
{
  if (!dragging) return;
  dragging = false;
  att->endGesture();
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
  const int amount = ui.geti(clp::distortion);
  const float drive = float(clp::DistortionGate::driveFor(double(amount)));
  const bool on = amount > 0, driven = amount >= 2;
  auto X = [&](float x) { return a.getCentreX() + 0.5f * x * a.getWidth(); };
  auto Y = [&](float y) { return a.getCentreY() - 0.5f * y * a.getHeight(); };
  auto shape = [&](float x) { return driven ? float(clp::DistortionGate::kMakeup) * std::tanh(drive * x) : x; };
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
  g.drawText(driven ? "+" + String(20.f * std::log10(drive), 0) + " dB" : (on ? "no drive" : "off"), foot,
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

TuningBox::TuningBox(ClapProcessor& p, UiContext& u)
    : proc(p), ui(u), system(u, clp::tuning, "Tuning"), root(u, clp::tuningRoot, "Root")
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
                         ui.set(clp::tuning, float(clp::kTunScala));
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
  const int sys = ui.geti(clp::tuning);
  const auto& info = proc.tuningInfo();
  if (sys == clp::kTunMtsEsp) s = String("MTS-ESP: ") + (proc.mtsMasterConnected() ? "master connected" : "no master");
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
