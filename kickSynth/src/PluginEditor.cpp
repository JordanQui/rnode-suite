#include "PluginEditor.h"

#include "dsp/Kicks.h"

using namespace juce;
using namespace kck;
using rnui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kRow1Y = 104, kRow1H = 318;
constexpr int kRow2Y = kRow1Y + kRow1H, kRow2H = 214;
constexpr int kKeysY = kRow2Y + kRow2H + 6;

// sections of one row share the width according to their weight
void row(int y, int h, const std::vector<std::pair<Section*, float>>& secs)
{
  float total = 0.f;
  for (auto& [s, w] : secs) total += w;
  const float width = float(KickEditor::kW - 2 * kCheek - 8);
  float x = float(kCheek + 4);
  for (auto& [s, w] : secs)
  {
    const float sw = width * w / total;
    s->setBounds(int(x), y, int(sw) - 4, h - 4);
    x += sw;
  }
}

// components side by side in r (nullptr = empty cell)
void across(Rectangle<int> r, const std::vector<Component*>& items, int pad = 0)
{
  const int w = r.getWidth() / std::max(1, int(items.size()));
  for (auto* c : items)
  {
    auto cell = r.removeFromLeft(w);
    if (c != nullptr) c->setBounds(cell.reduced(pad, 0));
  }
}
} // namespace

// ===========================================================================

void KickEditor::Panel::paint(Graphics& g)
{
  using namespace rnui;
  const int w = getWidth(), h = getHeight();
  g.fillAll(col::bg);
  // soft pink glow behind the header, violet in the far corner
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.10f), float(kCheek + 60), 20.f, col::accent.withAlpha(0.f),
                                   float(kCheek + 60), 360.f, true));
  g.fillRect(0, 0, w, 360);
  g.setGradientFill(ColourGradient(Colour(0xff6b3cff).withAlpha(0.06f), float(w), float(h), Colour(0x006b3cff),
                                   float(w) - 500.f, float(h) - 400.f, true));
  g.fillRect(0, 0, w, h);
  // dot grid
  g.setColour(Colours::white.withAlpha(0.035f));
  for (int y = 8; y < h; y += 16)
    for (int x = 8; x < w; x += 16) g.fillRect(x, y, 1, 1);

  // RNODE wordmark + product
  g.setColour(col::accent);
  g.setFont(FontOptions(11.f, Font::bold).withKerningFactor(0.45f));
  g.drawText("RNODE", kCheek + 16, 12, 140, 14, Justification::left);
  g.setColour(col::text);
  g.setFont(FontOptions(40.f, Font::bold).withKerningFactor(0.08f));
  g.drawText("KCK-1", kCheek + 12, 24, 160, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("KICK ENGINES", kCheek + 48, 63, 140, 12, Justification::left);
  g.setFont(FontOptions(8.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("MDM1 DRUM MACHINE", kCheek + 48, 76, 140, 11, Justification::left);

  // header separator
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

KickEditor::KickEditor(KickProcessor& p)
    : AudioProcessorEditor(p), proc(p), ui{p.apvts, p.live(), nullptr},
      keyboard(p.keyboardState, MidiKeyboardComponent::horizontalKeyboard)
{
  setLookAndFeel(&look);
  ui.show = [this](const String& a, const String& b) { showText(a, b); };

  addAndMakeVisible(content);
  content.setBounds(0, 0, kW, kH);

  buildHeader();
  buildPanel();

  keyboard.setAvailableRange(24, 96);
  keyboard.setOctaveForMiddleC(4); // C4 = MIDI 60; the kicks sit at C1 = 36
  keyboard.setKeyWidth(float(kW - 2 * kCheek - 8) / 43.f); // 43 white keys, C1..C7
  keyboard.setColour(MidiKeyboardComponent::whiteNoteColourId, Colour(0xff1a1a22));
  keyboard.setColour(MidiKeyboardComponent::blackNoteColourId, Colour(0xff08080b));
  keyboard.setColour(MidiKeyboardComponent::keySeparatorLineColourId, Colour(0xff2a2a36));
  keyboard.setColour(MidiKeyboardComponent::shadowColourId, Colours::transparentBlack);
  keyboard.setColour(MidiKeyboardComponent::textLabelColourId, rnui::col::dim);
  keyboard.setColour(MidiKeyboardComponent::keyDownOverlayColourId, rnui::col::accent);
  keyboard.setColour(MidiKeyboardComponent::mouseOverKeyOverlayColourId, rnui::col::accent.withAlpha(0.3f));
  content.addAndMakeVisible(keyboard);
  keyboard.setBounds(kCheek + 4, kKeysY, kW - 2 * kCheek - 8, kH - kKeysY - 6);

  content.addChildComponent(dialog);
  dialog.setBounds(0, 0, kW, kH);

  setResizable(true, true);
  setResizeLimits(int(kW * 0.6), int(kH * 0.6), int(kW * 1.6), int(kH * 1.6));
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kW) / double(kH));
  setSize(int(kW * 0.9), int(kH * 0.9));
  startTimerHz(30);
}

KickEditor::~KickEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void KickEditor::paint(Graphics& g) { g.fillAll(Colours::black); }

void KickEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void KickEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String KickEditor::idleLine2() const
{
  const int e = ui.geti(kck::engine);
  const int note = ui.live.note.load();
  const float hz = ui.live.hz.load();
  static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  String line = String(engineSpec(e).name).toUpperCase();
  if (note >= 0) line << "  KEY " << names[note % 12] << String(note / 12 - 1);
  if (hz > 0.f) line << "  " << String(hz, hz < 100.f ? 1 : 0) << " Hz";
  return line;
}

void KickEditor::engineChanged(int e)
{
  const auto& spec = engineSpec(e);
  const int n = int(spec.params.size());
  for (int k = 0; k < kNumSlots; ++k)
  {
    slots[size_t(k)]->setVisible(k < n);
    if (k < n) slots[size_t(k)]->setEngine(e);
  }
  if (paramSection != nullptr)
  {
    paramSection->title = String(spec.name).toUpperCase() + "   -   FADERS  /  VEL  /  WHEEL";
    paramSection->resized();
    paramSection->repaint();
  }
  if (hint != nullptr) hint->setText(spec.hint, dontSendNotification);
  if (engineMenu != nullptr) engineMenu->refresh();
  shownEngine = e;
}

void KickEditor::refreshNow()
{
  engineChanged(ui.geti(kck::engine));
  for (auto* k : knobs) k->refresh();
  for (auto* f : faders) f->refresh();
  for (auto* s : slots) s->refresh();
  if (tuningBox != nullptr) tuningBox->refresh();
  if (playMeters != nullptr) playMeters->tick();
  if (meter != nullptr) meter->tick();
  for (auto* gr : graphs) gr->repaint();
}

String KickEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void KickEditor::refreshPresetList()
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

void KickEditor::savePresetDialog()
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

void KickEditor::replacePreset()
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

void KickEditor::initSound()
{
  auto doInit = [this] {
    proc.initSound();
    showText("INIT", "default sound - SAVE AS to keep it");
  };
  if (proc.isPresetModified())
    dialog.showConfirm("INIT SOUND", "The current sound has unsaved changes. Reset everything to the default sound?",
                       "INIT", doInit);
  else
    doInit();
}

void KickEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void KickEditor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.getCurrentProgram() != shownProgram)
  {
    refreshPresetList();
    showText("PROGRAM " + programLabel(shownProgram), proc.presets.nameOf(shownProgram).toUpperCase());
  }
  const int e = ui.geti(kck::engine);
  if (e != shownEngine) engineChanged(e);
  for (auto* k : knobs)
    if (k->isShowing()) k->refresh();
  for (auto* f : faders)
    if (f->isShowing()) f->refresh();
  for (auto* s : slots)
    if (s->isShowing()) s->refresh();
  for (auto* gr : graphs)
    if (gr->isShowing()) gr->repaint();
  if (trigger != nullptr) trigger->tick();
  if (meter != nullptr) meter->tick();
  if (playMeters != nullptr) playMeters->tick();
  if (tuningBox != nullptr) tuningBox->refresh();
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
// Header: LED display, programs, playing
// ===========================================================================

void KickEditor::buildHeader()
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
  initBtn.setTooltip("Reset the sound to the default (Init) settings");
  saveBtn.setTooltip("Save the current sound as a user preset");
  replaceBtn.setTooltip("Overwrite the selected user preset with the current sound (lit when modified)");
  delBtn.setTooltip("Move the selected user preset to the trash");
  refreshPresetList();

  // keyboard: pitch around C1, note off, velocity
  auto* kb = section(content, "KEYBOARD");
  const int kx = px + 286;
  kb->setBounds(kx, 4, kW - kCheek - 4 - kx, kHeaderH - 6);
  auto* tu = knob(*kb, kck::tune, "Tune");
  auto* kt = knob(*kb, keyTrack, "Key Track");
  auto* br = knob(*kb, bendRange, "Bend");
  auto* va = knob(*kb, velAmp, "Vel>Amp");
  auto* em = make<rnui::Choice>(*kb, ui, envMode, "Note Off");
  tu->setTooltip("Pitch offset of the engine. At 0 every engine plays its MDM1 pitch at C1 (36), +12 keys = one octave");
  kt->setTooltip("How much the keys move the pitch (100 % = MDM1: the note drives the fundamental, 0 % = fixed)");
  br->setTooltip("Pitch bend range (the bend also moves a ringing hit)");
  va->setTooltip("Velocity on the level: 100 % = MDM1 (amp = gain x velocity), 0 % = every hit at full level");
  em->setTooltip("Gate: the key holds the gate like the MDM1 (the body sustains while held, 2 s max), the release "
                 "starts at the note off. One Shot: the release starts at the hit");
  kb->layout = [=](Section& s) {
    auto r = s.inner();
    auto kn = [&](Component* c) { c->setBounds(r.removeFromLeft(58)); };
    kn(tu);
    kn(kt);
    kn(br);
    kn(va);
    em->setBounds(r.reduced(3, 6));
  };
  kb->resized();
}

// ===========================================================================
// Row 1: engine, its faders, distortion + output. Row 2: playing, strip, EQ,
// tuning.
// ===========================================================================

void KickEditor::buildPanel()
{
  auto& P = content;

  auto* en = section(P, "ENGINE");
  {
    auto* menu = make<rnui::EngineMenu>(*en, proc, ui);
    engineMenu = menu;
    auto* h = make<Label>(*en);
    hint = h;
    h->setFont(FontOptions(11.5f));
    h->setColour(Label::textColourId, rnui::col::dim.brighter(0.4f));
    h->setJustificationType(Justification::topLeft);
    h->setMinimumHorizontalScale(0.9f);
    auto* trig = make<rnui::TriggerPad>(*en, ui);
    trigger = trig;
    trig->onHit = [this] { proc.triggerFromUi(); };
    trig->setTooltip("Strikes a hit at full velocity, at the last key");
    auto* hg = make<rnui::HitGraph>(*en, ui);
    graphs.push_back(hg);
    en->layout = [menu, h, trig, hg](Section& s) {
      auto r = s.inner();
      menu->setBounds(r.removeFromTop(26));
      r.removeFromTop(4);
      h->setBounds(r.removeFromTop(32));
      trig->setBounds(r.removeFromTop(28).withSizeKeepingCentre(150, 28));
      r.removeFromTop(6);
      hg->setBounds(r);
    };
  }

  paramSection = section(P, "FADERS");
  {
    for (int k = 0; k < kNumSlots; ++k)
    {
      auto* c = make<rnui::SlotColumn>(*paramSection, ui, k);
      slots.push_back(c);
    }
    auto cols = slots;
    paramSection->layout = [cols, this](Section& s) {
      auto r = s.inner();
      const int n = int(engineSpec(ui.geti(kck::engine)).params.size());
      const int w = std::min(r.getWidth() / std::max(1, n), 92);
      auto area = r.withSizeKeepingCentre(w * n, r.getHeight());
      for (int k = 0; k < n; ++k) cols[size_t(k)]->setBounds(area.removeFromLeft(w));
    };
  }

  // the Evolver's distortion + gate after the VCA of every hit, the analog
  // character, then the level
  auto* out = section(P, "DIST  >  OUTPUT");
  {
    auto* d = knob(*out, distortion, "Distortion");
    auto* dg = make<rnui::DistGraph>(*out, ui);
    graphs.push_back(dg);
    auto* f = fader(*out, output, "Level");
    auto* mt = make<rnui::Meter>(*out, ui);
    meter = mt;
    d->setTooltip("The Evolver's distortion (evoPlugin): tanh up to +40 dB, anti-aliased, with its fast noise gate that "
                  "chops the tails. On every hit after its VCA, before the strip and the level. 0 = off, 1 = gate only");
    f->setTooltip("Output level (after the distortion: a volume, not a drive)");
    auto* an = knob(*out, analog, "Analog");
    an->setTooltip("Analog character (evoPlugin): component tolerances between the voices (tuning, times, "
                   "frequencies, gain), VCO jitter, OTA VCA, A/D front end of the distortion, output stage colour. "
                   "50 = nominal, 0 = ideal (the MDM1 to the sample), 100 = worn (default)");
    out->layout = [d, an, dg, f, mt](Section& s) {
      auto r = s.inner();
      mt->setBounds(r.removeFromRight(14).reduced(0, 16));
      f->setBounds(r.removeFromRight(70));
      r.removeFromRight(4);
      auto top = r.removeFromTop(96);
      d->setBounds(top.removeFromLeft(top.getWidth() / 2));
      an->setBounds(top);
      r.removeFromTop(6);
      dg->setBounds(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), r.getWidth() + 18)));
    };
  }
  row(kRow1Y, kRow1H, {{en, 2.55f}, {paramSection, 6.6f}, {out, 1.95f}});

  // --- row 2 -------------------------------------------------------------------
  auto* pl = section(P, "AFTERTOUCH  /  WHEEL");
  {
    auto* at = knob(*pl, touchDepth, "AT > VCA");
    auto* ht = knob(*pl, touchTime, "AT Hit");
    auto* pm = make<rnui::PlayMeters>(*pl, ui);
    playMeters = pm;
    at->setTooltip("Aftertouch on the VCA of the hit (MDM1 \"at\"). Right: after a hit of AT HIT, the pressure holds "
                   "the sound under the finger, whatever the engine. Left: the pressure chokes it. Centre = off");
    ht->setTooltip("Length of the hit before the pressure takes over (MDM1 \"hit\")");
    pl->layout = [at, ht, pm](Section& s) {
      auto r = s.inner();
      across(r.removeFromTop(78), {at, ht});
      r.removeFromTop(4);
      pm->setBounds(r.withSizeKeepingCentre(std::min(r.getWidth(), 150), r.getHeight()));
    };
  }

  auto* st = section(P, "STRIP  -  SPREAD / HAAS / PAN");
  {
    auto* sp = knob(*st, spread, "Spread");
    auto* pn = knob(*st, kck::pan, "Pan");
    auto* hm = knob(*st, haasMix, "Haas");
    auto* hd = knob(*st, haasDelay, "Delay");
    auto* hf = knob(*st, haasFreq, "X-Freq");
    sp->setTooltip("Random position of each hit within +-spread (drawn at the hit, the tail does not move)");
    pn->setTooltip("Moves the stereo field (doubled travel: at the ends a mono hit is fully on one side)");
    hm->setTooltip("Real Haas effect: above the crossover the right side is delayed (equal power with the dry sound)");
    hd->setTooltip("Haas delay of the right side");
    hf->setTooltip("Haas crossover: the lows below stay in place");
    st->layout = [=](Section& s) {
      auto r = s.inner();
      const int h = r.getHeight() / 2;
      auto top = r.removeFromTop(h);
      across(top.withSizeKeepingCentre(top.getWidth() * 2 / 3, top.getHeight()), {sp, pn});
      across(r, {hm, hd, hf});
    };
  }

  auto* eq = section(P, "EQ  -  4 BANDS");
  {
    auto* graph = make<rnui::EqGraph>(*eq, ui);
    graphs.push_back(graph);
    const int fq[4] = {lowFreq, mid1Freq, mid2Freq, highFreq};
    const int gn[4] = {lowGain, mid1Gain, mid2Gain, highGain};
    const int qq[4] = {lowQ, mid1Q, mid2Q, highQ};
    static const char* names[4] = {"Low", "Mid 1", "Mid 2", "High"};
    std::vector<Component*> grid;
    for (int b = 0; b < 4; ++b) grid.push_back(knob(*eq, gn[b], String(names[b])));
    for (int b = 0; b < 4; ++b) grid.push_back(knob(*eq, fq[b], "Freq"));
    for (int b = 0; b < 4; ++b) grid.push_back(knob(*eq, qq[b], "Q"));
    for (int b = 0; b < 4; ++b)
    {
      static_cast<rnui::Knob*>(grid[size_t(b)])->setTooltip(String(names[b]) + " gain (-60 .. +20 dB)");
      static_cast<rnui::Knob*>(grid[size_t(4 + b)])->setTooltip(String(names[b]) + " frequency, inside its band");
      static_cast<rnui::Knob*>(grid[size_t(8 + b)])->setTooltip(
          String(names[b]) + (b == 0 || b == 3 ? " shelf slope" : " Q"));
    }
    eq->layout = [graph, grid](Section& s) {
      auto r = s.inner();
      graph->setBounds(r.removeFromLeft(r.getWidth() * 42 / 100).reduced(0, 2));
      r.removeFromLeft(6);
      const int h = r.getHeight() / 3;
      for (int rr = 0; rr < 3; ++rr)
        across(r.removeFromTop(h), {grid.begin() + rr * 4, grid.begin() + rr * 4 + 4});
    };
  }

  auto* tn = section(P, "TUNING / ENGINE");
  {
    auto* tb = make<rnui::TuningBox>(*tn, proc, ui);
    tuningBox = tb;
    auto* os = make<rnui::Choice>(*tn, ui, oversampling, "Oversampling");
    os->setTooltip("Engine oversampling: 4x = cleanest sweeps, FM and clicks (default), 1x = lightest");
    tn->layout = [tb, os](Section& s) {
      auto r = s.inner();
      os->setBounds(r.removeFromBottom(40).reduced(2, 0));
      tb->setBounds(r);
    };
  }
  row(kRow2Y, kRow2H, {{pl, 1.9f}, {st, 2.6f}, {eq, 5.4f}, {tn, 2.0f}});

  engineChanged(ui.geti(kck::engine));
  for (auto& c : owned)
    if (auto* s = dynamic_cast<Section*>(c.get())) s->resized();
}
