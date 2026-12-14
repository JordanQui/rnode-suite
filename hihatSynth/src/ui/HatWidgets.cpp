#include "ui/HatWidgets.h"

#include <complex>

#include "PluginProcessor.h"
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
// Engine selector
// ===========================================================================

EngineSelector::EngineSelector(HihatProcessor& p, UiContext& u) : proc(p), ui(u)
{
  int lastGroup = -1;
  for (int i = 0; i < hht::kNumEngines; ++i)
  {
    const auto& e = hht::engineSpec(i);
    if (e.group != lastGroup)
    {
      box.addSectionHeading(hht::groupName(e.group));
      lastGroup = e.group;
    }
    box.addItem(e.name, i + 1);
  }
  box.onChange = [this] {
    const int id = box.getSelectedId();
    if (id > 0 && id - 1 != value) pick(id - 1);
  };
  prev.onClick = [this] { pick((value + hht::kNumEngines - 1) % hht::kNumEngines); };
  next.onClick = [this] { pick((value + 1) % hht::kNumEngines); };
  for (Component* c : {static_cast<Component*>(&box), static_cast<Component*>(&prev), static_cast<Component*>(&next)})
    addAndMakeVisible(*c);
  att = std::make_unique<ParameterAttachment>(*ui.param(hht::engine), [this](float v) {
    value = jlimit(0, hht::kNumEngines - 1, roundToInt(v));
    box.setSelectedId(value + 1, dontSendNotification);
    repaint();
  });
  att->sendInitialUpdate();
  setTooltip("The hi-hat / cymbal engines of the MDM1. Picking one loads its defaults (like the MDM1 track menu)");
}

void EngineSelector::pick(int index)
{
  proc.selectEngine(index);
  const auto& e = hht::engineSpec(index);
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
  const auto& e = hht::engineSpec(value);
  auto r = getLocalBounds().withTrimmedTop(34).toFloat();
  g.setColour(col::accent);
  g.setFont(uiFont(9.5f));
  g.drawText(hht::groupName(e.group), r.removeFromTop(13.f), Justification::centredLeft);
  g.setColour(col::text);
  g.setFont(FontOptions(13.f));
  g.drawFittedText(e.hint, r.removeFromTop(34.f).toNearestInt(), Justification::topLeft, 2);
  g.setColour(col::dim);
  g.setFont(monoFont(10.f));
  const String pitch = e.pitchUnit == hht::kPitchMidi ? "MIDI " + String(e.pitchRef, 0)
                                                      : String(e.pitchRef, 0) + " Hz";
  g.drawText(*e.synth == 0 ? String("Rnode model") : "MDM1 \\" + String(e.synth), r.removeFromTop(14.f), Justification::centredLeft);
  g.drawText("pitch " + pitch + " at C4 (MIDI 60)", r.removeFromTop(14.f), Justification::centredLeft);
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
    : ui(u), slot(s), paramId(hht::slotParam(s)), vel(u, hht::velParam(s), "VEL", velCol),
      wheel(u, hht::wheelParam(s), "MW", wheelCol)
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
      ui.apvts, hht::paramDefs()[size_t(paramId)].id, knob);
  knob.onValueChange = [this] {
    showValue();
    repaint();
  };
  knob.onHover = [this](bool in) {
    if (in) showValue();
  };
  vel.onShow = [this] {
    if (const auto* sp = spec(); sp && ui.show)
      ui.show("VEL > " + String(sp->name).toUpperCase(), ui.text(hht::velParam(slot)) + "  (soft hits move the knob)");
  };
  wheel.onShow = [this] {
    if (const auto* sp = spec(); sp && ui.show)
      ui.show("WHEEL > " + String(sp->name).toUpperCase(), ui.text(hht::wheelParam(slot)) + "  (CC1, live)");
  };
  vel.setTooltip("Velocity depth (MDM1 vel): at full velocity the knob, softer hits move it by -depth");
  wheel.setTooltip("Mod wheel depth (MDM1 mw): the wheel moves the knob by +depth, also on ringing hits");
  refresh();
}

const hht::SlotSpec* SlotCell::spec() const { return hht::slotSpec(ui.geti(hht::engine), slot); }

void SlotCell::showValue()
{
  if (const auto* sp = spec(); sp && ui.show) ui.show(String(sp->name).toUpperCase(), ui.text(paramId));
}

void SlotCell::refresh()
{
  const int e = ui.geti(hht::engine);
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
      const double def = slot < hht::kNumEngineSlots ? sp->pos(sp->def)
                                                      : (slot == hht::kSlotHpf ? hht::engineSpec(e).hpfDef : sp->def);
      knob.setDoubleClickReturnValue(true, def);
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
// Filter graph
// ===========================================================================

void FilterGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(8.f, 8.f).withTrimmedBottom(12.f);
  const float lo = std::log2(20.f), hi = std::log2(24000.f);
  auto X = [&](float hz) { return a.getX() + (std::log2(std::max(hz, 1.f)) - lo) / (hi - lo) * a.getWidth(); };
  const float dbTop = 18.f, dbBot = -48.f;
  auto Y = [&](float db) { return a.getY() + (dbTop - jlimit(dbBot, dbTop, db)) / (dbTop - dbBot) * a.getHeight(); };
  g.setColour(col::line.withAlpha(0.6f));
  for (float f : {100.f, 1000.f, 10000.f}) g.drawVerticalLine(int(X(f)), a.getY(), a.getBottom());
  for (float db : {0.f, -24.f}) g.drawHorizontalLine(int(Y(db)), a.getX(), a.getRight());
  g.setColour(col::dim);
  g.setFont(monoFont(9.f));
  g.drawText("100", Rectangle<float>(X(100.f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);
  g.drawText("1k", Rectangle<float>(X(1000.f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);
  g.drawText("10k", Rectangle<float>(X(10000.f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);

  // live cutoffs of the ringing hit (they move with FEnv), else the knobs
  const bool playing = ui.live.voices.load(std::memory_order_relaxed) > 0;
  const float fh = playing ? float(ui.live.hpf.load(std::memory_order_relaxed)) : ui.get(hht::hpf);
  const float fl = playing ? float(ui.live.lpf.load(std::memory_order_relaxed)) : ui.get(hht::lpf);
  const float rq = jlimit(0.01f, 1.f, 1.f / (1.f + ui.get(hht::res) * 20.f));
  const bool mdm1 = ui.geti(hht::modelRate) == hht::kRateMdm1;

  hht::Rate r48;
  r48.set(48000.f);
  hht::ScRhpf h;
  hht::ScRlpf l;
  h.set(std::min(fh, 21600.f), rq, r48);
  l.set(std::min(fl, 21600.f), rq, r48);
  auto response = [&](float hz) {
    if (mdm1)
    {
      // the SC biquads at 48 kHz, as the MDM1 plays them
      const std::complex<double> z1 = std::polar(1.0, -2.0 * 3.141592653589793 * double(std::min(hz, 23990.f)) / 48000.0);
      const auto z2 = z1 * z1;
      const auto den = [&](const auto& f) { return 1.0 - f.b1 * z1 - f.b2 * z2; };
      const auto H = h.a0 * (1.0 - 2.0 * z1 + z2) / den(h);
      const auto L = l.a0 * (1.0 + 2.0 * z1 + z2) / den(l);
      return float(std::abs(H * L));
    }
    const double xh = double(hz) / fh, xl = double(hz) / fl, q = rq;
    const double mh = xh * xh / std::sqrt((1.0 - xh * xh) * (1.0 - xh * xh) + q * q * xh * xh);
    const double ml = 1.0 / std::sqrt((1.0 - xl * xl) * (1.0 - xl * xl) + q * q * xl * xl);
    return float(mh * ml);
  };
  Path p;
  const int n = 180;
  for (int i = 0; i <= n; ++i)
  {
    const float hz = std::exp2(lo + (hi - lo) * float(i) / float(n));
    const float db = 20.f * std::log10(response(hz) + 1e-9f);
    if (i == 0) p.startNewSubPath(X(hz), Y(db));
    else p.lineTo(X(hz), Y(db));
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
  auto marker = [&](float hz, const String& name, int row) {
    if (hz < 21.f || hz > 23000.f) return;
    const float x = X(hz);
    g.setColour(col::mod.withAlpha(0.55f));
    g.drawVerticalLine(int(x), a.getY(), a.getBottom());
    g.setColour(col::mod);
    g.setFont(monoFont(9.f, true));
    const String t = name + " " + (hz < 1000.f ? String(roundToInt(hz)) : String(hz / 1000.f, 1) + "k");
    g.drawText(t, Rectangle<float>(x + 3.f, a.getY() + 2.f + 11.f * float(row), 64.f, 10.f), Justification::left);
  };
  marker(fh, "HP", 0);
  marker(fl, "LP", 1);
  g.setColour(col::dim);
  g.setFont(monoFont(9.f));
  g.drawText(mdm1 ? "SC RHPF > RLPF @48k" : "analog prototype (HD)", a.withTrimmedRight(2.f).removeFromBottom(10.f),
             Justification::right);
}

// ===========================================================================
// Envelope graph
// ===========================================================================

EnvGraph::EnvGraph(UiContext& u) : ui(u)
{
  setInterceptsMouseClicks(false, false);
  for (int e = 0; e < hht::kNumEngines; ++e) models[size_t(e)] = hht::makeModel(e);
}

void EnvGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(8.f, 8.f).withTrimmedBottom(12.f);
  const int e = ui.geti(hht::engine);
  hht::HitParams p;
  for (int s = 0; s < hht::kNumSlots; ++s)
    if (const auto* sp = hht::slotSpec(e, s))
      p.s[s] = s < hht::kNumEngineSlots ? sp->value(ui.get(hht::slotParam(s))) : ui.get(hht::slotParam(s));
  const hht::EnvSpec spec = models[size_t(e)]->envelope(p);
  // a 100 ms hit (a sequencer note), then the release
  constexpr float kHold = 0.1f;
  // the gate closes at kHold: the release starts there (from wherever the
  // envelope got, SC jumps to the release node)
  const float total = float(spec.releaseNode >= 0 ? double(kHold) + spec.releaseTime() : [&] {
    double t = 0.;
    for (int i = 0; i < spec.n; ++i) t += spec.t[i];
    return t;
  }());
  const float T = jlimit(0.03f, 16.f, total * 1.12f);
  const int N = 300;
  const float sr = float(N) / T;
  hht::ScEnv env;
  env.start(spec, sr);
  Path pth;
  pth.startNewSubPath(a.getX(), a.getBottom());
  for (int i = 0; i < N; ++i)
  {
    const float t = float(i) / sr;
    const float v = float(env.next(spec, t < kHold));
    pth.lineTo(a.getX() + a.getWidth() * float(i) / float(N - 1), a.getBottom() - jlimit(0.f, 1.f, v) * a.getHeight());
  }
  Path fill(pth);
  fill.lineTo(a.getRight(), a.getBottom());
  fill.closeSubPath();
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.25f), 0.f, a.getY(), col::accent.withAlpha(0.02f), 0.f,
                                   a.getBottom(), false));
  g.fillPath(fill);
  g.setColour(col::accent);
  g.strokePath(pth, PathStrokeType(1.5f));

  // filter envelope (no attack, FDec), scaled by |FEnv|
  const float fe = ui.get(hht::fenv);
  if (std::abs(fe) > 0.01f)
  {
    const float fd = std::max(ui.get(hht::fdec), 0.00001f);
    Path fp;
    for (int i = 0; i < N; ++i)
    {
      const float t = T * float(i) / float(N - 1);
      const float x = std::min(1.f, t / fd);
      const float v = 1.f - (1.f - std::exp(-4.f * x)) / (1.f - std::exp(-4.f)); // curve -4
      const float y = a.getBottom() - std::abs(fe) * v * a.getHeight();
      if (i == 0) fp.startNewSubPath(a.getX(), y);
      else fp.lineTo(a.getX() + a.getWidth() * float(i) / float(N - 1), y);
    }
    g.setColour(col::mod.withAlpha(0.85f));
    g.strokePath(fp, PathStrokeType(1.2f));
  }
  // note-off
  const float xOff = a.getX() + a.getWidth() * kHold / T;
  g.setColour(col::dim.withAlpha(0.6f));
  for (float y = a.getY(); y < a.getBottom(); y += 6.f) g.drawVerticalLine(int(xOff), y, y + 3.f);

  g.setFont(monoFont(9.f));
  g.setColour(col::accent);
  const String len = total < 1.f ? String(roundToInt(total * 1000.f)) + " ms" : String(total, 2) + " s";
  g.drawText("VCA  " + len, Rectangle<float>(a.getX(), a.getBottom() + 1.f, a.getWidth() * 0.5f, 10.f),
             Justification::left);
  if (std::abs(fe) > 0.01f)
  {
    g.setColour(col::mod);
    g.drawText("filter env", Rectangle<float>(a.getCentreX(), a.getBottom() + 1.f, a.getWidth() * 0.5f, 10.f),
               Justification::right);
  }
  const float live = float(ui.live.env.load(std::memory_order_relaxed));
  if (live > 0.002f && ui.live.voices.load(std::memory_order_relaxed) > 0)
  {
    const float y = a.getBottom() - jlimit(0.f, 1.f, live) * a.getHeight();
    g.setColour(Colours::white.withAlpha(0.7f));
    g.drawHorizontalLine(int(y), a.getX(), a.getRight());
    g.setColour(Colours::white);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({a.getRight() - 3.f, y}));
  }
}

// ===========================================================================
// Spectrum
// ===========================================================================

SpectrumView::SpectrumView(UiContext& u) : ui(u)
{
  setInterceptsMouseClicks(false, false);
  work.assign(size_t(2 * hht::LiveState::kSpecSize), 0.f);
  smooth.assign(size_t(hht::LiveState::kSpecSize / 2), -120.f);
}

void SpectrumView::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(6.f, 6.f).withTrimmedBottom(11.f);
  constexpr int N = hht::LiveState::kSpecSize;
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
  if (ui.geti(hht::engine) == hht::kAdditiveRide)
  {
    const auto& ride = hht::engineSpec(hht::kAdditiveRide);
    const double semitones = ride.slots[3].value(ui.get(hht::slotParam(3)));
    const float base = ui.live.voices.load() ? float(ui.live.pitchHz.load()) : 600.f;
    const int first = int(std::ceil(12.*std::log2(30./base)/semitones));
    g.setColour(col::dim);
    for (int i = first; ; ++i)
    {
      const float x = X(base*float(std::exp2(i*semitones/12.)));
      if (x > a.getRight()) break;
      g.drawVerticalLine(roundToInt(x), a.getBottom()-3.f, a.getBottom());
    }
    const float fold = float(ride.slots[4].value(ui.get(hht::slotParam(4))));
    if (fold < 23999.f && X(fold) < a.getRight())
    {
      g.setColour(col::accent);
      g.drawVerticalLine(roundToInt(X(fold)), a.getY()+12.f, a.getBottom());
      g.drawText("Fold " + String(fold/1000.f, 1) + "k", Rectangle<float>(a.getX(), a.getY(), 64.f, 11.f), Justification::left);
    }
  }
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
  if (ui.show) ui.show(String(hht::paramDefs()[size_t(paramId)].name).toUpperCase(), ui.text(paramId));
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
  const int amount = ui.geti(hht::distortion);
  const float drive = float(hht::DistortionGate::driveFor(double(amount)));
  const bool on = amount > 0, driven = amount >= 2;
  auto X = [&](float x) { return a.getCentreX() + 0.5f * x * a.getWidth(); };
  auto Y = [&](float y) { return a.getCentreY() - 0.5f * y * a.getHeight(); };
  auto shape = [&](float x) { return driven ? float(hht::DistortionGate::kMakeup) * std::tanh(drive * x) : x; };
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

TuningBox::TuningBox(HihatProcessor& p, UiContext& u)
    : proc(p), ui(u), system(u, hht::tuning, "Tuning"), root(u, hht::tuningRoot, "Root")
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
                         ui.set(hht::tuning, float(hht::kTunScala));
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
  const int sys = ui.geti(hht::tuning);
  const auto& info = proc.tuningInfo();
  if (sys == hht::kTunMtsEsp) s = String("MTS-ESP: ") + (proc.mtsMasterConnected() ? "master connected" : "no master");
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
