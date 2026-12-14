#include "PluginEditor.h"

using namespace juce;
using namespace clp;
using rnui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kRow1Y = 104, kRow1H = 208;
constexpr int kRow2Y = kRow1Y + kRow1H, kRow2H = 142;

// sections of one row share the width according to their weight
void row(int y, int h, const std::vector<std::pair<Section*, float>>& secs)
{
  float total = 0.f;
  for (auto& [s, w] : secs) total += w;
  const float width = float(ClapEditor::kW - 2 * kCheek - 8);
  float x = float(kCheek + 4);
  for (auto& [s, w] : secs)
  {
    const float sw = width * w / total;
    s->setBounds(int(x), y, int(sw) - 4, h - 4);
    x += sw;
  }
}
} // namespace

// ===========================================================================

void ClapEditor::Panel::paint(Graphics& g)
{
  using namespace rnui;
  const int w = getWidth(), h = getHeight();
  g.fillAll(col::bg);
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.10f), float(kCheek + 60), 20.f, col::accent.withAlpha(0.f),
                                   float(kCheek + 60), 360.f, true));
  g.fillRect(0, 0, w, 360);
  g.setGradientFill(ColourGradient(Colour(0xff6b3cff).withAlpha(0.06f), float(w), float(h), Colour(0x006b3cff),
                                   float(w) - 500.f, float(h) - 400.f, true));
  g.fillRect(0, 0, w, h);
  g.setColour(Colours::white.withAlpha(0.035f));
  for (int y = 8; y < h; y += 16)
    for (int x = 8; x < w; x += 16) g.fillRect(x, y, 1, 1);

  // RNODE wordmark + product
  g.setColour(col::accent);
  g.setFont(FontOptions(11.f, Font::bold).withKerningFactor(0.45f));
  g.drawText("RNODE", kCheek + 16, 12, 140, 14, Justification::left);
  g.setColour(col::text);
  g.setFont(FontOptions(40.f, Font::bold).withKerningFactor(0.08f));
  g.drawText("CLP-1", kCheek + 12, 24, 160, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("909 CLAP", kCheek + 48, 63, 140, 12, Justification::left);
  g.setFont(FontOptions(8.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("ADDITIVE", kCheek + 48, 76, 140, 11, Justification::left);

  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

ClapEditor::ClapEditor(ClapProcessor& p)
    : AudioProcessorEditor(p), proc(p), ui{p.apvts, p.live(), nullptr}
{
  setLookAndFeel(&look);
  ui.show = [this](const String& a, const String& b) { showText(a, b); };

  addAndMakeVisible(content);
  content.setBounds(0, 0, kW, kH);

  buildHeader();
  buildPanel();

  content.addChildComponent(dialog);
  dialog.setBounds(0, 0, kW, kH);

  setResizable(true, true);
  setResizeLimits(int(kW * 0.6), int(kH * 0.6), int(kW * 2), int(kH * 2));
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kW) / double(kH));
  setSize(kW, kH);
  startTimerHz(30);
}

ClapEditor::~ClapEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void ClapEditor::paint(Graphics& g) { g.fillAll(Colours::black); }

void ClapEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void ClapEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String ClapEditor::idleLine2() const
{
  const int n = ui.geti(hands);
  return String(n) + (n == 1 ? " HAND" : " HANDS") + "  " + String(data::kPartials) + " SINES";
}

void ClapEditor::refreshNow()
{
  for (auto* k : knobs) k->refresh();
  if (meter != nullptr) meter->tick();
  for (auto* gr : graphs) gr->repaint();
}

String ClapEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void ClapEditor::refreshPresetList()
{
  presetBox.clear(dontSendNotification);
  const int n = proc.presets.size();
  bool userHeader = false;
  presetBox.addSectionHeading("FACTORY");
  for (int i = 0; i < n; ++i)
  {
    if (!proc.presets.isFactory(i) && !userHeader)
    {
      presetBox.addSectionHeading("USER");
      userHeader = true;
    }
    presetBox.addItem(programLabel(i) + "  " + proc.presets.nameOf(i), i + 1);
  }
  if (n > 0) presetBox.setSelectedId(proc.getCurrentProgram() + 1, dontSendNotification);
  const bool user = !proc.presets.isFactory(proc.getCurrentProgram());
  delBtn.setEnabled(user);
  replaceBtn.setEnabled(user);
  prevBtn.setEnabled(n > 1);
  nextBtn.setEnabled(n > 1);
  shownPresetVersion = proc.presets.version();
  shownProgram = proc.getCurrentProgram();
}

void ClapEditor::savePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  const String suggestion = proc.presets.isFactory(cur) ? proc.presets.nameOf(cur) + " 2" : proc.presets.nameOf(cur);
  dialog.showTextInput(
      "SAVE PRESET AS", suggestion, "SAVE",
      [this](const String& name) -> String {
        if (name.isEmpty()) return "Type a name";
        return proc.presets.indexOf(name, true) >= 0 ? "A user preset with this name exists: it will be replaced"
                                                     : "New user preset";
      },
      [this](String name) {
        const int index = proc.savePreset(name);
        refreshPresetList();
        if (index >= 0) showText("SAVED " + programLabel(index), name.toUpperCase());
        else showText("SAVE FAILED", proc.presets.userFolder().getFullPathName());
      });
}

void ClapEditor::replacePreset()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur))
  {
    savePresetDialog();
    return;
  }
  const auto name = proc.presets.nameOf(cur);
  if (proc.replacePreset(cur)) showText("REPLACED " + programLabel(cur), name.toUpperCase());
  else showText("REPLACE FAILED", name.toUpperCase());
  refreshPresetList();
}

void ClapEditor::initSound()
{
  auto doInit = [this] {
    proc.loadPreset(0);
    showText("INIT", "the reference clap");
  };
  if (proc.isPresetModified())
    dialog.showConfirm("INIT SOUND", "The current sound has unsaved changes. Go back to the reference clap?", "INIT",
                       doInit);
  else
    doInit();
}

void ClapEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void ClapEditor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.getCurrentProgram() != shownProgram)
  {
    refreshPresetList();
    showText("PROGRAM " + programLabel(shownProgram), proc.presets.nameOf(shownProgram).toUpperCase());
  }
  for (auto* k : knobs) k->refresh();
  for (auto* gr : graphs) gr->repaint();
  if (trigger != nullptr) trigger->tick();
  if (meter != nullptr) meter->tick();
  display.repaint();
  const bool modified = proc.isPresetModified();
  if (modified != shownModified)
  {
    shownModified = modified;
    replaceBtn.setToggleState(modified && !proc.presets.isFactory(proc.getCurrentProgram()), dontSendNotification);
  }
  if (Time::getMillisecondCounter() - lastTouch > 2500)
    display.setText(proc.getProgramName(proc.getCurrentProgram()).toUpperCase() + (modified ? " *" : ""), idleLine2());
}

// ===========================================================================
// Header: LED display, programs
// ===========================================================================

void ClapEditor::buildHeader()
{
  content.addAndMakeVisible(display);
  display.live = &ui.live;
  display.setBounds(kCheek + 180, 12, 250, 64);

  presetBox.onChange = [this] {
    const int id = presetBox.getSelectedId();
    if (id > 0 && id - 1 != proc.getCurrentProgram()) proc.loadPreset(id - 1);
  };
  prevBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.getCurrentProgram() + n - 1) % n);
  };
  nextBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.getCurrentProgram() + 1) % n);
  };
  saveBtn.onClick = [this] { savePresetDialog(); };
  replaceBtn.onClick = [this] { replacePreset(); };
  initBtn.onClick = [this] { initSound(); };
  delBtn.onClick = [this] { deletePresetDialog(); };
  for (Component* c : {static_cast<Component*>(&presetBox), static_cast<Component*>(&prevBtn),
                       static_cast<Component*>(&nextBtn), static_cast<Component*>(&saveBtn),
                       static_cast<Component*>(&replaceBtn), static_cast<Component*>(&delBtn),
                       static_cast<Component*>(&initBtn)})
    content.addAndMakeVisible(*c);
  const int px = kCheek + 440;
  presetBox.setBounds(px, 18, 275, 24);
  prevBtn.setBounds(px, 48, 30, 24);
  nextBtn.setBounds(px + 33, 48, 30, 24);
  initBtn.setBounds(px + 66, 48, 42, 24);
  saveBtn.setBounds(px + 111, 48, 60, 24);
  replaceBtn.setBounds(px + 174, 48, 64, 24);
  delBtn.setBounds(px + 241, 48, 34, 24);
  initBtn.setTooltip("Back to the reference clap");
  saveBtn.setTooltip("Save the current sound as a user preset");
  replaceBtn.setTooltip("Overwrite the selected user preset with the current sound (lit when modified)");
  delBtn.setTooltip("Move the selected user preset to the trash");
  refreshPresetList();
}

// ===========================================================================
// Panel: what will be played, and the settings
// ===========================================================================

void ClapEditor::buildPanel()
{
  auto& P = content;
  auto whole = [](Component* c) { return [c](Section& s) { c->setBounds(s.inner().reduced(4, 2)); }; };

  auto* time = section(P, "STRIKES");
  graphs.push_back(make<rnui::StrikesView>(*time, ui));
  time->layout = whole(graphs.back());
  auto* freq = section(P, "SINES");
  graphs.push_back(make<rnui::SinesView>(*freq, ui));
  freq->layout = whole(graphs.back());
  row(kRow1Y, kRow1H, {{time, 1.35f}, {freq, 1.f}});

  auto* colour = section(P, "COLOUR");
  {
    auto* t = knob(*colour, tone, "Tone");
    auto* a = knob(*colour, air, "Air");
    t->setTooltip("Moves the resonance of the clap (1 kHz at 0), +-1 octave. Length and volume stay");
    a->setTooltip("Level of the sines above the resonance: duller or brighter. The volume stays");
    colour->layout = [t, a](Section& s) {
      auto r = s.inner();
      t->setBounds(r.removeFromLeft(r.getWidth() / 2));
      a->setBounds(r);
    };
  }
  auto* hd = section(P, "HANDS");
  {
    auto* n = make<rnui::HandsPicker>(*hd, ui);
    auto* sp = knob(*hd, spacing, "Spacing");
    n->setTooltip("Number of strikes, the last one included (909: 4). 1 = the last strike and its tail alone");
    sp->setTooltip("Time between the strikes. 100 % = the reference, 11 ms on average");
    hd->layout = [n, sp](Section& s) {
      auto r = s.inner();
      sp->setBounds(r.removeFromRight(92));
      n->setBounds(r.reduced(6, 0).withSizeKeepingCentre(r.getWidth() - 12, 50));
    };
  }
  auto one = [&](const String& title, int id, const String& label, const String& tip) {
    auto* s = section(P, title);
    auto* k = knob(*s, id, label);
    k->setTooltip(tip);
    s->layout = [k](Section& sec) { k->setBounds(sec.inner()); };
    return s;
  };
  auto* tail = one("TAIL", decay, "Decay", "Length of the last strike. 100 % = the reference");
  auto* human = one("HUMAN", variation, "Variation",
                    "0 = every hit is the same, the reference. Higher: each hit draws its noise again and moves its "
                    "hands a little, like the real machine and beyond");
  auto* out = section(P, "OUTPUT");
  {
    auto* tr = make<rnui::TriggerPad>(*out, ui);
    trigger = tr;
    tr->onHit = [this] { proc.triggerFromUi(); };
    tr->setTooltip("Plays the clap at full velocity. Any MIDI key does it too, velocity = level");
    auto* l = knob(*out, level, "Level");
    l->setTooltip("0 dB = the level of the reference, which peaks at 0 dBFS");
    auto* mt = make<rnui::Meter>(*out, ui);
    meter = mt;
    out->layout = [tr, l, mt](Section& s) {
      auto r = s.inner();
      mt->setBounds(r.removeFromRight(14).reduced(0, 4));
      l->setBounds(r.removeFromRight(84));
      tr->setBounds(r.withSizeKeepingCentre(r.getWidth() - 8, 34));
    };
  }
  row(kRow2Y, kRow2H, {{colour, 1.75f}, {hd, 3.1f}, {tail, 1.f}, {human, 1.f}, {out, 2.2f}});

  for (auto& c : owned)
    if (auto* s = dynamic_cast<Section*>(c.get())) s->resized();
}
