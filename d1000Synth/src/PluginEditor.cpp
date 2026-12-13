#include "PluginEditor.h"

using namespace juce;
using namespace d1k;
using rnui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kRowY = 104;

// components side by side in r (nullptr = empty cell), knobs capped in size
void across(Rectangle<int> r, const std::vector<Component*>& items, int maxW = 86, int maxH = 104)
{
  const int w = r.getWidth() / std::max(1, int(items.size()));
  for (auto* c : items)
  {
    auto cell = r.removeFromLeft(w);
    if (c != nullptr) c->setBounds(cell.withSizeKeepingCentre(std::min(cell.getWidth(), maxW), std::min(cell.getHeight(), maxH)));
  }
}
} // namespace

// ===========================================================================

void D1kEditor::Panel::paint(Graphics& g)
{
  using namespace rnui;
  const int w = getWidth(), h = getHeight();
  g.fillAll(col::bg);
  // warm glow behind the header (tubes), violet in the far corner
  g.setGradientFill(ColourGradient(Colour(0xffff7a2e).withAlpha(0.07f), float(kCheek + 60), 20.f,
                                   Colour(0x00ff7a2e), float(kCheek + 60), 340.f, true));
  g.fillRect(0, 0, w, 340);
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.06f), float(w), float(h), col::accent.withAlpha(0.f),
                                   float(w) - 500.f, float(h) - 400.f, true));
  g.fillRect(0, 0, w, h);
  g.setColour(Colours::white.withAlpha(0.035f));
  for (int y = 8; y < h; y += 16)
    for (int x = 8; x < w; x += 16) g.fillRect(x, y, 1, 1);

  g.setColour(col::accent);
  g.setFont(FontOptions(11.f, Font::bold).withKerningFactor(0.45f));
  g.drawText("RNODE", kCheek + 16, 12, 140, 14, Justification::left);
  g.setColour(col::text);
  g.setFont(FontOptions(40.f, Font::bold).withKerningFactor(0.08f));
  g.drawText("D-1K", kCheek + 12, 24, 160, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("VACUUM TUBE DRUMS", kCheek + 48, 63, 150, 12, Justification::left);
  g.setFont(FontOptions(8.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("D-1000 CIRCUIT MODEL", kCheek + 48, 76, 150, 11, Justification::left);

  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

D1kEditor::D1kEditor(D1kProcessor& p) : AudioProcessorEditor(p), proc(p), ui{p.apvts, p.live(), nullptr}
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
  setResizeLimits(int(kW * 0.6), int(kH * 0.6), int(kW * 1.6), int(kH * 1.6));
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kW) / double(kH));
  setSize(int(kW * 0.9), int(kH * 0.9));
  startTimerHz(30);
}

D1kEditor::~D1kEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void D1kEditor::paint(Graphics& g) { g.fillAll(Colours::black); }

void D1kEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void D1kEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String D1kEditor::idleLine2() const
{
  String s;
  for (int v = 0; v < 3; ++v)
  {
    const float hz = ui.live.ringHz[size_t(v)].load();
    s << (hz < 100.f ? String(hz, 1) : String(juce::roundToInt(hz))) << (v < 2 ? " / " : " Hz");
  }
  return s + "   B+ " + String(ui.live.supply.load(), 1) + " V";
}

void D1kEditor::refreshNow()
{
  for (auto* k : knobs) k->refresh();
  for (auto* gr : graphs) gr->repaint();
  for (auto* t : tubes) t->tick();
  for (auto* pd : pads) pd->tick();
}

String D1kEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void D1kEditor::refreshPresetList()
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

void D1kEditor::savePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  const String suggestion = proc.presets.isFactory(cur) ? proc.presets.nameOf(cur) + " 2" : proc.presets.nameOf(cur);
  dialog.showTextInput(
      "SAVE KIT AS", suggestion, "SAVE",
      [this](const String& name) -> String {
        if (name.isEmpty()) return "Type a name";
        return proc.presets.indexOf(name, true) >= 0 ? "A user kit with this name exists: it will be replaced"
                                                     : "New user kit";
      },
      [this](String name) {
        const int index = proc.savePreset(name);
        refreshPresetList();
        if (index >= 0) showText("SAVED " + programLabel(index), name.toUpperCase());
        else showText("SAVE FAILED", proc.presets.userFolder().getFullPathName());
      });
}

void D1kEditor::replacePreset()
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

void D1kEditor::initSound()
{
  auto doInit = [this] {
    proc.initSound();
    showText("INIT", "default kit - SAVE AS to keep it");
  };
  if (proc.isPresetModified())
    dialog.showConfirm("INIT KIT", "The current kit has unsaved changes. Reset everything to the default kit?", "INIT",
                       doInit);
  else
    doInit();
}

void D1kEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE KIT", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void D1kEditor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.getCurrentProgram() != shownProgram)
  {
    refreshPresetList();
    showText("KIT " + programLabel(shownProgram), proc.presets.nameOf(shownProgram).toUpperCase());
  }
  for (auto* k : knobs)
    if (k->isShowing()) k->refresh();
  for (auto* gr : graphs)
    if (gr->isShowing()) gr->repaint();
  for (auto* t : tubes) t->tick();
  for (auto* pd : pads) pd->tick();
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
// Header
// ===========================================================================

void D1kEditor::buildHeader()
{
  content.addAndMakeVisible(display);
  display.live = &ui.live;
  display.setBounds(kCheek + 190, 12, 300, 64);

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
  const int px = kCheek + 504;
  presetBox.setBounds(px, 18, 275, 24);
  prevBtn.setBounds(px, 48, 30, 24);
  nextBtn.setBounds(px + 33, 48, 30, 24);
  initBtn.setBounds(px + 66, 48, 42, 24);
  saveBtn.setBounds(px + 111, 48, 60, 24);
  replaceBtn.setBounds(px + 174, 48, 64, 24);
  delBtn.setBounds(px + 241, 48, 34, 24);
  initBtn.setTooltip("Reset the kit to the default settings");
  saveBtn.setTooltip("Save the current kit as a user preset");
  replaceBtn.setTooltip("Overwrite the selected user kit with the current sound (lit when modified)");
  delBtn.setTooltip("Move the selected user kit to the trash");
  refreshPresetList();

  // inside of the box
  auto* in = section(content, "INSIDE");
  const int ix = px + 290;
  in->setBounds(ix, 4, kW - kCheek - 4 - ix, kHeaderH - 6);
  auto* vs = knob(*in, velSens, "Vel Sens",
                  "How much the pad velocity sets the trigger voltage (the hardware input is a fixed 5 V: 0 %)");
  auto* hm = knob(*in, hum, "Hum",
                  "Tired reservoir capacitor and heater leakage: supply ripple and mains hum on the mix (0 = clean)");
  auto* mn = make<rnui::SegmentSwitch>(*in, ui, mains, StringArray{"50", "60"}, "Mains Hz");
  auto* os = make<rnui::SegmentSwitch>(*in, ui, oversampling, StringArray{"1x", "2x", "4x"}, "Oversampl.");
  mn->setTooltip("Mains frequency of the adapter: ripple at 100 / 120 Hz, heater hum at 50 / 60 Hz");
  os->setTooltip("Engine oversampling. 2x = default; 4x = cleanest overdrive, twice the CPU");
  in->layout = [=](Section& s) {
    auto r = s.inner();
    vs->setBounds(r.removeFromLeft(62));
    hm->setBounds(r.removeFromLeft(62));
    r.removeFromLeft(6);
    mn->setBounds(r.removeFromLeft(74).reduced(2, 6));
    os->setBounds(r.reduced(2, 6));
  };
  in->resized();
}

// ===========================================================================
// The four voices, the mix preamp
// ===========================================================================

void D1kEditor::buildPanel()
{
  auto& P = content;
  const int rowH = kH - kRowY - 8;
  const float totalW = float(kW - 2 * kCheek - 8);
  const float weights[5] = {1.f, 1.f, 1.f, 0.9f, 1.15f};
  float wsum = 0.f;
  for (float w : weights) wsum += w;
  float x = float(kCheek + 4);
  auto place = [&](Section* s, int i) {
    const float sw = totalW * weights[i] / wsum;
    s->setBounds(int(x), kRowY, int(sw) - 6, rowH);
    x += sw;
  };

  static const char* tubeTypes[] = {"ECF82", "ECF82", "ECF82", "6AS6"};
  for (int v = 0; v < 3; ++v)
  {
    auto* s = section(P, String(voiceName(v)) + (v == 2 ? "  -  HARD" : ""));
    auto* tube = make<rnui::TubeView>(*s, ui, v, tubeTypes[v]);
    tubes.push_back(tube);
    auto* tu = knob(*s, drumParam(v, kSlotTune), "Tune",
                    "LDR-tuned twin-T: the ringing frequency, 20 Hz .. 2 kHz (the CV range of the hardware). Type a value in Hz");
    auto* de = knob(*s, drumParam(v, kSlotDecay), "Decay",
                    "Resonance trimmer brought to the panel: 60 dB ring time at the knob's pitch (small signal: loud hits "
                    "are squashed by the tube)");
    auto* lv = knob(*s, drumParam(v, kSlotLevel), "Level",
                    "Mix level pot: also how hard this voice drives the tube preamp");
    auto* sw = knob(*s, drumParam(v, kSlotSweep), "Sweep",
                    "Mod: a decaying envelope patched into the tune CV, up to 4 octaves above. The LDRs follow it with "
                    "their lag (fast up, slow down)");
    auto* st = knob(*s, drumParam(v, kSlotSweepTime), "Sweep T", "Time constant of the sweep envelope");
    auto* pu = knob(*s, drumParam(v, kSlotPunch), "Punch",
                    "Trigger coupling capacitor: how long the trigger transistor pulls the plate down. Short = click, "
                    "long = thump and more drive");
    Component* extra = nullptr;
    if (v == 2)
      extra = knob(*s, snSnap, "Snap",
                   "Mod: snare wires - the noise source through its own pentode gate, decaying with the drum");
    auto* pad = make<rnui::Pad>(*s, proc, ui, v);
    pads.push_back(pad);
    pad->setTooltip("Click to hit (higher = harder). LEARN: the next MIDI note plays this voice");
    s->layout = [=](Section& sec) {
      auto r = sec.inner();
      pad->setBounds(r.removeFromBottom(70).reduced(2, 0));
      r.removeFromBottom(6);
      tube->setBounds(r.removeFromTop(118));
      r.removeFromTop(4);
      const int kh = r.getHeight() / 2;
      across(r.removeFromTop(kh), {tu, de, lv});
      if (extra != nullptr) across(r, {pu, sw, st, extra});
      else across(r, {sw, st, pu});
    };
    place(s, v);
  }

  auto* cy = section(P, "CYMBAL");
  {
    auto* tube = make<rnui::TubeView>(*cy, ui, 3, tubeTypes[3]);
    tubes.push_back(tube);
    auto* at = knob(*cy, cyAttack, "Attack",
                    "RC on the suppressor grid of the gate pentode: from a click to a slow 'whoosh' (the hardware's "
                    "knob + CV)");
    auto* de = knob(*cy, cyDecay, "Decay", "Release of the gate (60 dB)");
    auto* to = knob(*cy, cyTone, "Tone", "Coupling capacitors after the gate: highpass from dark to sizzling");
    auto* lv = knob(*cy, cyLevel, "Level", "Mix level pot (also drives the preamp)");
    auto* pad = make<rnui::Pad>(*cy, proc, ui, 3);
    pads.push_back(pad);
    pad->setTooltip("Click to hit (higher = harder). LEARN: the next MIDI note plays this voice");
    cy->layout = [=](Section& sec) {
      auto r = sec.inner();
      pad->setBounds(r.removeFromBottom(70).reduced(2, 0));
      r.removeFromBottom(6);
      tube->setBounds(r.removeFromTop(118));
      r.removeFromTop(4);
      const int kh = r.getHeight() / 2;
      across(r.removeFromTop(kh), {at, de});
      across(r, {to, lv});
    };
    place(cy, 3);
  }

  auto* mix = section(P, "MIX  -  TUBE PREAMP");
  {
    auto* tube = make<rnui::TubeView>(*mix, ui, -1, "12AX7");
    tubes.push_back(tube);
    auto* dr = knob(*mix, drive, "Drive",
                    "Input trimmer of the single triode preamp (starved at ~45 V): with the level pots, how hard the "
                    "mix overdrives it");
    auto* ds = knob(*mix, distortion, "Distortion",
                    "The Evolver's distortion (our synths' back end): tanh up to +40 dB with its noise gate. 0 = off, "
                    "1 = gate only");
    auto* dg = make<rnui::DistGraph>(*mix, ui);
    graphs.push_back(dg);
    auto* ou = knob(*mix, output, "Output", "Output volume (after the preamp: not a drive)");
    auto* mt = make<rnui::Meter>(*mix, ui);
    meter = mt;
    mix->layout = [=](Section& sec) {
      auto r = sec.inner();
      mt->setBounds(r.removeFromRight(12).reduced(0, 6));
      r.removeFromRight(4);
      tube->setBounds(r.removeFromTop(118));
      r.removeFromTop(4);
      auto top = r.removeFromTop(r.getHeight() / 2);
      across(top, {dr, ou});
      auto bottom = r;
      across(bottom.removeFromLeft(bottom.getWidth() / 2), {ds});
      dg->setBounds(bottom.reduced(4, 10).withSizeKeepingCentre(std::min(bottom.getWidth() - 8, 110),
                                                                 std::min(bottom.getHeight() - 20, 120)));
    };
    place(mix, 4);
  }

  for (auto& c : owned)
    if (auto* s = dynamic_cast<Section*>(c.get())) s->resized();
}
