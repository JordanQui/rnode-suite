#include "RackView.h"

using namespace juce;
using namespace serge;

namespace
{
// rows of the panel: module index of serge::rack() and width in units
struct Place { const char* id; float units; };
const std::vector<std::vector<Place>>& rows()
{
  static const std::vector<std::vector<Place>> r = {
      {{"key", 3.1f}, {"ext", 1.1f}, {"ntoA", 6.4f}, {"ntoB", 6.4f}, {"rnd", 4.7f}, {"ring", 2.8f}},
      {{"dsg1", 4}, {"dsg2", 4}, {"dtg1", 3}, {"dtg2", 3}, {"ssg", 6}, {"com1", 1.9f}, {"com2", 1.9f}, {"smt", 1.5f}},
      {{"vcmT", 2.3f}, {"vcmM", 2.1f}, {"vcmB", 2.7f}, {"vcfA", 5}, {"vcfB", 5}, {"req", 6.4f}, {"pkt", 2.5f}},
      {{"prc1", 2.8f}, {"prc2", 2.8f}, {"prc3", 2.8f}, {"mix1", 3.4f}, {"mix2", 3.4f}, {"vca1", 1.9f}, {"vca2", 1.9f}, {"uap", 4.6f}, {"out", 1.9f}}};
  return r;
}
int moduleIndex(const char* id)
{
  for (int m = 0; m < kModules; ++m)
    if (String(rack()[size_t(m)].id) == id) return m;
  return -1;
}
Colour kindColour(Jack k) { return k == Jack::Audio ? Colour(0xff8a8a9c) : (k == Jack::Dc ? rnui::col::mod : rnui::col::accent); }
const PortDef& portDef(bool output, int port)
{
  const auto& r = output ? ports().out[size_t(port)] : ports().in[size_t(port)];
  const auto& t = typeDef(rack()[size_t(r.module)].type);
  return output ? t.out[size_t(r.index)] : t.in[size_t(r.index)];
}
constexpr float kJackR = 7.5f;
constexpr int kTitle = 18, kJackRow = 36;
String percent(float a) { return String(roundToInt(a * 100.f)) + "%"; }
// cord colours: shades of the suite's two colours and of white, by output
Colour cordColour(int src)
{
  static const Colour c[] = {Colour(0xffff2d8a), Colour(0xff2de2ff), Colour(0xffb58cff), Colour(0xffffa14a), Colour(0xff7de38f), Colour(0xffecebf3), Colour(0xffff6b6b), Colour(0xff6f9bff)};
  return c[size_t(src * 5 + src / 8) % 8];
}
} // namespace

// ================================================================= controls
RackView::MiniKnob::MiniKnob(SergeProcessor& p, const String& id, const String& l) : label(l)
{
  slider.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  slider.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
  slider.setMouseDragSensitivity(300);
  slider.setVelocityModeParameters(0.4, 1, 0.09, true, ModifierKeys::shiftModifier);   // shift: fine
  auto* prm = p.state.getParameter(id);
  slider.setDoubleClickReturnValue(true, prm->getNormalisableRange().convertFrom0to1(prm->getDefaultValue()));
  slider.onValueChange = [this] { repaint(); };
  addAndMakeVisible(slider);
  attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(p.state, id, slider);
}
void RackView::MiniKnob::paint(Graphics& g)
{
  g.setColour(rnui::col::dim);
  g.setFont(rnui::font(9.f));
  g.drawFittedText(label, getLocalBounds().removeFromTop(11), Justification::centred, 1, 0.7f);
  g.setColour(rnui::col::mod.withAlpha(.85f));
  g.setFont(FontOptions(Font::getDefaultMonospacedFontName(), 9.f, Font::plain));
  g.drawText(slider.getTextFromValue(slider.getValue()), getLocalBounds().removeFromBottom(10), Justification::centred);
}
void RackView::MiniKnob::resized()
{
  auto a = getLocalBounds().withTrimmedTop(10).withTrimmedBottom(9);
  const int s = std::min(a.getWidth() + 4, a.getHeight());
  slider.setBounds(a.withSizeKeepingCentre(s, s));
}

RackView::MiniSwitch::MiniSwitch(SergeProcessor& p, const String& id, const String& l)
    : label(l), names(dynamic_cast<AudioParameterChoice*>(p.state.getParameter(id))->choices),
      attachment(*p.state.getParameter(id), [this](float v) { value = roundToInt(v); repaint(); })
{
  attachment.sendInitialUpdate();
}
void RackView::MiniSwitch::paint(Graphics& g)
{
  g.setColour(rnui::col::dim);
  g.setFont(rnui::font(9.f));
  auto a = getLocalBounds();
  g.drawFittedText(label, a.removeFromTop(11), Justification::centred, 1, 0.7f);
  a = a.reduced(2, 3);
  const int h = std::min(14, a.getHeight() / names.size());
  a = a.withSizeKeepingCentre(std::min(a.getWidth(), 46), h * names.size());
  for (int i = 0; i < names.size(); ++i)
  {
    auto r = a.removeFromTop(h).toFloat().reduced(.5f);
    g.setColour(i == value ? rnui::col::accent.withAlpha(.22f) : rnui::col::faceDark);
    g.fillRoundedRectangle(r, 2.5f);
    g.setColour(i == value ? rnui::col::accent : rnui::col::line);
    g.drawRoundedRectangle(r, 2.5f, 1.f);
    g.setColour(i == value ? rnui::col::text : rnui::col::dim);
    g.setFont(rnui::font(8.5f));
    g.drawFittedText(names[i], r.toNearestInt(), Justification::centred, 1, 0.7f);
  }
}
void RackView::MiniSwitch::mouseDown(const MouseEvent&) { attachment.setValueAsCompleteGesture(float((value + 1) % names.size())); }

// ==================================================================== panel
RackView::RackView(SergeProcessor& p) : proc(p), panels(size_t(kModules)), cords(*this)
{
  inPos.resize(size_t(numIn()));
  outPos.resize(size_t(numOut()));
  glow.assign(size_t(numOut()), 0.f);
  for (int m = 0; m < kModules; ++m)
    for (const auto& k : typeDef(rack()[size_t(m)].type).knobs)
    {
      const String id = String(rack()[size_t(m)].id) + k.id;
      std::unique_ptr<Component> c;
      if (k.choices) c = std::make_unique<MiniSwitch>(p, id, k.name);
      else c = std::make_unique<MiniKnob>(p, id, k.name);
      addAndMakeVisible(*c);
      panels[size_t(m)].controls.push_back(std::move(c));
    }
  addAndMakeVisible(cords);
}

void RackView::resized()
{
  const int gap = 7, w = getWidth();
  const int rh = (getHeight() - gap * (int(rows().size()) - 1)) / int(rows().size());
  int y = 0;
  for (const auto& row : rows())
  {
    float units = 0;
    for (const auto& p : row) units += p.units;
    const float uw = float(w - gap * (int(row.size()) - 1)) / units;
    float x = 0;
    for (const auto& pl : row)
    {
      const int m = moduleIndex(pl.id);
      auto& pn = panels[size_t(m)];
      const int x1 = roundToInt(x + pl.units * uw);
      pn.area = {roundToInt(x), y, x1 - roundToInt(x), rh};
      x += pl.units * uw + float(gap);

      const auto& t = typeDef(rack()[size_t(m)].type);
      const int nk = int(t.knobs.size()), nIn = int(t.in.size()), nOut = int(t.out.size()), nj = nIn + nOut;
      auto a = pn.area.reduced(4, 0).withTrimmedTop(kTitle).withTrimmedBottom(3);
      // the equalizer has two rows of knobs and one of jacks, the modules
      // without knobs fill the panel with jacks
      const int knobRows = nk > 8 ? 2 : (nk > 0 ? 1 : 0);
      const int jackRows = knobRows == 2 ? 1 : (knobRows == 1 ? 2 : std::min(3, nj));
      auto ja = nk > 0 ? a.removeFromBottom(jackRows * kJackRow) : a.withSizeKeepingCentre(a.getWidth(), jackRows * kJackRow + (jackRows - 1) * 2);
      if (knobRows > 0)
      {
        const int perRow = (nk + knobRows - 1) / knobRows;
        const int kh = a.getHeight() / knobRows;
        for (int i = 0; i < nk; ++i)
        {
          const int r = i / perRow, inRow = r == knobRows - 1 ? nk - perRow * r : perRow;
          const float cw = float(a.getWidth()) / float(inRow);
          pn.controls[size_t(i)]->setBounds(a.getX() + roundToInt(cw * float(i % perRow)), a.getY() + r * kh, roundToInt(cw), kh);
        }
      }
      const int cols = std::max((nj + jackRows - 1) / jackRows, jackRows == 2 && nIn <= 4 ? nIn : 1);
      const float cw = float(ja.getWidth()) / float(cols), ch = float(ja.getHeight()) / float(jackRows);
      for (int i = 0; i < nj; ++i)
      {
        // inputs from the top left, outputs packed to the bottom right
        const int cell = i < nIn ? i : cols * jackRows - nOut + (i - nIn);
        const Point<float> pos(float(ja.getX()) + cw * (float(cell % cols) + .5f), float(ja.getY()) + ch * float(cell / cols) + 22.f);
        (i < nIn ? inPos[size_t(ports().firstIn[m] + i)] : outPos[size_t(ports().firstOut[m] + i - nIn)]) = pos;
      }
    }
    y += rh + gap;
  }
  cords.setBounds(getLocalBounds());
}

Point<float> RackView::jackPos(JackRef j) const { return j.output ? outPos[size_t(j.port)] : inPos[size_t(j.port)]; }

String RackView::describe(JackRef j) const
{
  const auto& r = j.output ? ports().out[size_t(j.port)] : ports().in[size_t(j.port)];
  const auto& d = portDef(j.output, j.port);
  return String(rack()[size_t(r.module)].title) + "  " + d.name + (j.output ? "  (output" : "  (input") +
         (d.kind == Jack::Audio ? ", AC coupled)" : d.kind == Jack::Dc ? ", DC coupled)" : ", pulse)");
}

void RackView::paint(Graphics& g)
{
  for (int m = 0; m < kModules; ++m)
  {
    const auto& pn = panels[size_t(m)];
    auto r = pn.area.toFloat().reduced(.5f);
    g.setColour(rnui::col::face);
    g.fillRoundedRectangle(r, 5.f);
    g.setColour(rnui::col::line);
    g.drawRoundedRectangle(r, 5.f, 1.f);
    g.setColour(rnui::col::accent);
    g.fillRect(r.getX() + 6.f, r.getY() + 6.f, 2.f, 8.f);
    g.setColour(rnui::col::text);
    g.setFont(rnui::font(10.5f));
    g.drawFittedText(rack()[size_t(m)].title, pn.area.withHeight(20).withTrimmedLeft(12).withTrimmedRight(3), Justification::centredLeft, 1, 0.65f);
  }
  auto jack = [&](bool output, int port) {
    const auto p = output ? outPos[size_t(port)] : inPos[size_t(port)];
    const auto& d = portDef(output, port);
    const auto col = kindColour(d.kind);
    // outputs sit on a light plate, as on the original panels
    if (output)
    {
      g.setColour(Colours::white.withAlpha(.07f));
      g.fillRoundedRectangle(p.x - 16.f, p.y - 20.f, 32.f, 30.f, 4.f);
    }
    g.setColour(output ? rnui::col::text : rnui::col::dim);
    g.setFont(rnui::font(8.5f));
    g.drawFittedText(d.name, Rectangle<float>(p.x - 21.f, p.y - 20.f, 42.f, 11.f).toNearestInt(), Justification::centred, 1, 0.6f);
    g.setColour(col.withAlpha(.9f));
    g.drawEllipse(p.x - kJackR + 1, p.y - kJackR + 1, 2 * kJackR - 2, 2 * kJackR - 2, 2.2f);
    g.setColour(Colour(0xff050508));
    g.fillEllipse(p.x - 4.f, p.y - 4.f, 8.f, 8.f);
    if (output && glow[size_t(port)] > .02f)
    {
      g.setColour(col.withAlpha(glow[size_t(port)]));
      g.fillEllipse(p.x - 3.4f, p.y - 3.4f, 6.8f, 6.8f);
    }
  };
  for (int i = 0; i < numIn(); ++i) jack(false, i);
  for (int i = 0; i < numOut(); ++i) jack(true, i);
}

void RackView::refresh()
{
  if (shownPatch != proc.patchVersion() && cords.dragBead < 0)
  {
    shownPatch = proc.patchVersion();
    cords.patch = proc.getPatch();
    cords.hoverBead = -1;
    cords.repaint();
  }
  for (int i = 0; i < numOut(); ++i)
  {
    const float v = jlimit(0.f, 1.f, std::abs(proc.jackLevel(i)) / 5.f);
    const float n = std::max(v, glow[size_t(i)] * .6f);
    if (std::abs(n - glow[size_t(i)]) > .03f)
    {
      glow[size_t(i)] = n;
      repaint(Rectangle<float>(outPos[size_t(i)].x - 5, outPos[size_t(i)].y - 5, 10, 10).getSmallestIntegerContainer());
    }
  }
}

// ==================================================================== cords
// the two control points of a hanging cord; they stay inside the panel, so does the cord
static std::pair<Point<float>, Point<float>> hang(Point<float> a, Point<float> b, int seed, float bottom)
{
  const float sag = 14.f + a.getDistanceFrom(b) * .16f + float((seed * 37) % 11) * 1.6f;
  return {{a.x + (b.x - a.x) * .2f, std::min(a.y + sag, bottom)}, {a.x + (b.x - a.x) * .8f, std::min(b.y + sag, bottom)}};
}

Path RackView::Cords::cordPath(Point<float> a, Point<float> b, int seed) const
{
  const auto [p1, p2] = hang(a, b, seed, float(getHeight()) - 4.f);
  Path p;
  p.startNewSubPath(a);
  p.cubicTo(p1, p2, b);
  return p;
}

Point<float> RackView::Cords::bead(int i) const
{
  const auto& c = patch.c[size_t(i)];
  const auto a = rack.jackPos({true, c.src}), b = rack.jackPos({false, c.dst});
  const auto [p1, p2] = hang(a, b, c.src, float(getHeight()) - 4.f);
  // cords that leave the same jack carry their bead at different places
  const float t = .38f + .24f * float((i * 5) % 7) / 6.f, u = 1 - t;
  return a * (u * u * u) + p1 * (3 * u * u * t) + p2 * (3 * u * t * t) + b * (t * t * t);
}

RackView::JackRef RackView::Cords::jackAt(Point<float> p) const
{
  for (int o = 0; o < 2; ++o)
    for (int i = 0; i < (o ? numOut() : numIn()); ++i)
      if (rack.jackPos({o == 1, i}).getDistanceFrom(p) < 11.f) return {o == 1, i};
  return {};
}
int RackView::Cords::beadAt(Point<float> p) const
{
  if (rack.view == Hidden) return -1;
  for (int i = patch.n - 1; i >= 0; --i)
    if (bead(i).getDistanceFrom(p) < 8.f) return i;
  return -1;
}
bool RackView::Cords::hitTest(int x, int y)
{
  const Point<float> p{float(x), float(y)};
  return from.valid() || dragBead >= 0 || jackAt(p).valid() || beadAt(p) >= 0;
}

void RackView::Cords::paint(Graphics& g)
{
  const bool focus = hover.valid() || hoverBead >= 0;
  const float base = rack.view == Full ? .8f : (rack.view == Soft ? .25f : 0.f);
  for (int i = 0; i < patch.n; ++i)
  {
    const auto& c = patch.c[size_t(i)];
    const bool lit = i == hoverBead || i == dragBead || (hover.valid() && (hover.output ? hover.port == c.src : hover.port == c.dst));
    float al = lit ? 1.f : (focus ? base * .3f : base);
    if (al < .02f) continue;
    const auto a = rack.jackPos({true, c.src}), b = rack.jackPos({false, c.dst});
    const auto col = cordColour(c.src);
    const auto path = cordPath(a, b, c.src);
    const float level = .45f + .55f * std::abs(c.amount);
    g.setColour(Colours::black.withAlpha(al * .5f));
    g.strokePath(path, PathStrokeType(4.6f, PathStrokeType::curved, PathStrokeType::rounded), AffineTransform::translation(0.f, 1.5f));
    g.setColour(col.withMultipliedBrightness(lit ? 1.f : .8f).withAlpha(al * level));
    g.strokePath(path, PathStrokeType(lit ? 3.2f : 2.6f, PathStrokeType::curved, PathStrokeType::rounded));
    for (auto p : {a, b})
    {
      g.setColour(col.withAlpha(al));
      g.fillEllipse(p.x - 4.6f, p.y - 4.6f, 9.2f, 9.2f);
      g.setColour(Colours::black.withAlpha(al * .6f));
      g.fillEllipse(p.x - 1.8f, p.y - 1.8f, 3.6f, 3.6f);
    }
    // bead: a small attenuverter
    const auto m = bead(i);
    g.setColour(Colour(0xff101016).withAlpha(std::min(1.f, al * 1.2f)));
    g.fillEllipse(m.x - 6.f, m.y - 6.f, 12.f, 12.f);
    Path arc;
    arc.addCentredArc(m.x, m.y, 5.f, 5.f, 0.f, std::min(0.f, c.amount * 2.5f), std::max(0.f, c.amount * 2.5f), true);
    g.setColour(rnui::col::line.withAlpha(al));
    g.drawEllipse(m.x - 5.f, m.y - 5.f, 10.f, 10.f, 1.4f);
    g.setColour((c.amount < 0 ? Colours::white : col).withAlpha(al));
    g.strokePath(arc, PathStrokeType(2.2f));
  }
  if (hoverBead >= 0 && hoverBead < patch.n)
  {
    const auto m = bead(hoverBead);
    auto r = Rectangle<float>(m.x - 20.f, m.y - 24.f, 40.f, 15.f);
    g.setColour(Colour(0xff101016));
    g.fillRoundedRectangle(r, 3.f);
    g.setColour(rnui::col::mod);
    g.setFont(FontOptions(Font::getDefaultMonospacedFontName(), 10.f, Font::plain));
    g.drawText(percent(patch.c[size_t(hoverBead)].amount), r, Justification::centred);
  }
  if (from.valid())
  {
    // where this cord can go
    g.setColour(rnui::col::accent.withAlpha(.55f));
    for (int i = 0; i < (from.output ? numIn() : numOut()); ++i)
    {
      const auto p = rack.jackPos({!from.output, i});
      g.drawEllipse(p.x - 9.5f, p.y - 9.5f, 19.f, 19.f, 1.f);
    }
    const auto a = rack.jackPos(from);
    g.setColour(cordColour(from.output ? from.port : 1));
    g.strokePath(cordPath(a, mouse, from.port), PathStrokeType(3.f, PathStrokeType::curved, PathStrokeType::rounded));
  }
  if (hover.valid())
  {
    const auto p = rack.jackPos(hover);
    g.setColour(rnui::col::text);
    g.drawEllipse(p.x - 9.5f, p.y - 9.5f, 19.f, 19.f, 1.5f);
  }
}

void RackView::Cords::hint()
{
  if (!rack.onHint) return;
  String s;
  if (hoverBead >= 0 && hoverBead < patch.n)
  {
    const auto& c = patch.c[size_t(hoverBead)];
    s = rack.describe({true, c.src}).upToFirstOccurrenceOf("  (", false, false) + "   >   " +
        rack.describe({false, c.dst}).upToFirstOccurrenceOf("  (", false, false) + "   " + percent(c.amount) + "     drag: amount / double click: invert / right click: unplug";
  }
  else if (hover.valid()) s = rack.describe(hover) + "     drag: patch / right click: its cables";
  rack.onHint(s);
}
void RackView::Cords::mouseMove(const MouseEvent& e)
{
  const auto b = beadAt(e.position);
  const auto j = b >= 0 ? JackRef{} : jackAt(e.position);
  if (!(j == hover) || b != hoverBead)
  {
    hover = j;
    hoverBead = b;
    hint();
    repaint();
  }
}
void RackView::Cords::mouseExit(const MouseEvent&)
{
  if (from.valid() || dragBead >= 0) return;
  hover = {};
  hoverBead = -1;
  hint();
  repaint();
}
void RackView::Cords::mouseDown(const MouseEvent& e)
{
  mouse = e.position;
  const int b = beadAt(e.position);
  const auto j = jackAt(e.position);
  if (e.mods.isPopupMenu())
  {
    if (b >= 0)
    {
      auto p = patch;
      p.remove(b);
      hoverBead = -1;
      rack.proc.setPatch(p);
      rack.refresh();
    }
    else if (j.valid()) jackMenu(j);
    return;
  }
  if (b >= 0)
  {
    dragBead = hoverBead = b;
    dragStart = patch.c[size_t(b)].amount;
  }
  else if (j.valid()) from = j;
  repaint();
}
void RackView::Cords::mouseDrag(const MouseEvent& e)
{
  mouse = e.position;
  if (dragBead >= 0 && dragBead < patch.n)
  {
    const float k = e.mods.isShiftDown() ? .0008f : .006f;
    patch.c[size_t(dragBead)].amount = jlimit(-1.f, 1.f, dragStart + k * float(e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY()));
    rack.proc.setPatch(patch);
    hint();
  }
  else if (from.valid())
  {
    const auto j = jackAt(e.position);
    hover = j.valid() && j.output != from.output ? j : JackRef{};
    hint();
  }
  repaint();
}
void RackView::Cords::mouseUp(const MouseEvent& e)
{
  if (from.valid())
  {
    const auto j = jackAt(e.position);
    if (j.valid() && j.output != from.output)
    {
      const int s = from.output ? from.port : j.port, d = from.output ? j.port : from.port;
      auto p = patch;
      if (p.find(s, d) < 0 && p.add(s, d, 1.f)) rack.proc.setPatch(p);
    }
  }
  from = {};
  dragBead = -1;
  rack.refresh();
  repaint();
}
void RackView::Cords::mouseDoubleClick(const MouseEvent& e)
{
  const int b = beadAt(e.position);
  if (b < 0) return;
  patch.c[size_t(b)].amount = patch.c[size_t(b)].amount > .999f ? -1.f : 1.f;
  rack.proc.setPatch(patch);
  repaint();
}
void RackView::Cords::jackMenu(JackRef j)
{
  PopupMenu m;
  m.addSectionHeader(rack.describe(j));
  int n = 0;
  for (int i = 0; i < patch.n; ++i)
  {
    const auto& c = patch.c[size_t(i)];
    if ((j.output ? c.src : c.dst) != j.port) continue;
    m.addItem(i + 1, "Unplug " + rack.describe({!j.output, j.output ? c.dst : c.src}).upToFirstOccurrenceOf("  (", false, false) + "   " + percent(c.amount));
    ++n;
  }
  if (n == 0) m.addItem(-1, "no cable", false);
  if (n > 1) m.addItem(1000, "Unplug all");
  Component::SafePointer<Cords> self(this);
  m.showMenuAsync(PopupMenu::Options().withMousePosition(), [self, j](int r) {
    if (self == nullptr || r <= 0) return;
    auto p = self->patch;
    if (r == 1000)
    {
      for (int i = p.n - 1; i >= 0; --i)
        if ((j.output ? p.c[size_t(i)].src : p.c[size_t(i)].dst) == j.port) p.remove(i);
    }
    else p.remove(r - 1);
    self->rack.proc.setPatch(p);
    self->rack.refresh();
  });
}
