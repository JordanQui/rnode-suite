#include "PluginEditor.h"

using namespace juce;
using namespace clp;
using rnui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kRow1Y = 104, kRow1H = 296;
constexpr int kBodyY = kRow1Y + kRow1H, kBodyH = 108;
constexpr int kRow2Y = kBodyY + kBodyH, kRow2H = 236;
constexpr int kKeysY = kRow2Y + kRow2H + 6;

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
  g.drawText("CLAP & RIM VOICE", kCheek + 48, 63, 140, 12, Justification::left);
  g.setFont(FontOptions(8.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("MDM1 ENGINES", kCheek + 48, 76, 140, 11, Justification::left);

  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

ClapEditor::ClapEditor(ClapProcessor& p)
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
  keyboard.setOctaveForMiddleC(4); // C4 = MIDI 60: every engine plays its MDM1 pitch there
  keyboard.setKeyWidth(float(kW - 2 * kCheek - 8) / 43.f);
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
  const int note = ui.live.note.load();
  const float hz = float(ui.live.pitchHz.load());
  static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  const String keyText = note >= 0 ? String(names[note % 12]) + String(note / 12 - 1) : String("--");
  const int voices = ui.live.voices.load();
  return String(engineSpec(ui.geti(engine)).name).toUpperCase() + "  KEY " + keyText + "  " +
         String(hz, hz < 100.f ? 1 : 0) + " Hz  " + String(voices) + " HIT" + (voices == 1 ? "" : "S");
}

// the sines belong to the hands: the other engines (rims, chaos, metal) have none
void ClapEditor::refreshBody()
{
  const bool on = hasHands(ui.geti(engine));
  if (bodySection != nullptr && bodySection->isEnabled() != on)
  {
    bodySection->setEnabled(on);
    bodySection->setAlpha(on ? 1.f : 0.35f);
  }
  for (auto* h : pickers) h->tick();
}

void ClapEditor::refreshNow()
{
  refreshBody();
  for (auto* k : knobs) k->refresh();
  for (auto* f : faders) f->refresh();
  for (auto* c : cells) c->refresh();
  if (tuningBox != nullptr) tuningBox->refresh();
  if (voiceLeds != nullptr) voiceLeds->tick();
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
    proc.initSound();
    showText("INIT", "default sound - SAVE AS to keep it");
  };
  if (proc.isPresetModified())
    dialog.showConfirm("INIT SOUND", "The current sound has unsaved changes. Reset everything to the default sound?",
                       "INIT", doInit);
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
  const int e = ui.geti(engine);
  if (e != shownEngine)
  {
    if (shownEngine >= 0) showText("ENGINE  " + String(engineSpec(e).name).toUpperCase(), engineSpec(e).hint);
    shownEngine = e;
  }
  refreshBody();
  for (auto* k : knobs)
    if (k->isShowing()) k->refresh();
  for (auto* f : faders)
    if (f->isShowing()) f->refresh();
  for (auto* c : cells) c->refresh();
  for (auto* gr : graphs)
    if (gr->isShowing()) gr->repaint();
  if (trigger != nullptr) trigger->tick();
  if (voiceLeds != nullptr) voiceLeds->tick();
  if (meter != nullptr) meter->tick();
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
  initBtn.setTooltip("Reset the sound to the default (Init) settings");
  saveBtn.setTooltip("Save the current sound as a user preset");
  replaceBtn.setTooltip("Overwrite the selected user preset with the current sound (lit when modified)");
  delBtn.setTooltip("Move the selected user preset to the trash");
  refreshPresetList();

  // playing: what the keyboard assignment adds to an MDM1 track
  auto* pl = section(content, "PLAY");
  const int kx = px + 286;
  pl->setBounds(kx, 4, kW - kCheek - 4 - kx, kHeaderH - 6);
  auto* tu = knob(*pl, tune, "Tune");
  auto* kt = knob(*pl, keyTrack, "Key Track");
  auto* va = knob(*pl, velAmp, "Vel>Amp");
  auto* br = knob(*pl, bendRange, "Bend");
  auto* vm = make<rnui::SegmentSwitch>(*pl, ui, voiceMode, StringArray{"CHOKE", "POLY"}, "Voices");
  tu->setTooltip("Pitch of the engine, +-4 octaves (C4 plays the MDM1 pitch). On a noise clap it moves the colour. "
                 "Shift = fine");
  kt->setTooltip("How much the keys move the pitch (MDM1: 100 %, every key a semitone). The noise claps "
                 "sound the same on every key");
  va->setTooltip("Velocity > level (MDM1: amp = gain x velocity)");
  br->setTooltip("Pitch bend range");
  vm->setTooltip("CHOKE: a new hit closes the previous one, which goes to its release (MDM1 track). POLY: each key has "
                 "its own hit");
  pl->layout = [=](Section& s) {
    auto r = s.inner();
    auto kn = [&](Component* c) { c->setBounds(r.removeFromLeft(62)); };
    kn(tu);
    kn(kt);
    kn(va);
    kn(br);
    vm->setBounds(r.reduced(3, 6));
  };
  pl->resized();
}

// ===========================================================================
// The engine and its slots, the contour, the channel strip, the back end
// ===========================================================================

void ClapEditor::buildPanel()
{
  auto& P = content;

  // --- row 1 -------------------------------------------------------------------
  auto* en = section(P, "ENGINE  -  MDM1");
  {
    auto* sel = make<rnui::EngineSelector>(*en, proc, ui);
    auto* trig = make<rnui::TriggerPad>(*en, ui);
    trigger = trig;
    trig->onHit = [this] { proc.triggerFromUi(); };
    trig->setTooltip("Strikes the engine at full velocity, at the last key");
    auto* leds = make<rnui::VoiceLeds>(*en, ui);
    voiceLeds = leds;
    leds->setTooltip("The 16 hits: tails ringing, piling up or choked");
    auto* spec = make<rnui::SpectrumView>(*en, ui);
    graphs.push_back(spec);
    en->layout = [sel, trig, leds, spec](Section& s) {
      auto r = s.inner().reduced(4, 2);
      leds->setBounds(r.removeFromBottom(16));
      r.removeFromBottom(6);
      trig->setBounds(r.removeFromBottom(30).withSizeKeepingCentre(170, 30));
      r.removeFromBottom(6);
      sel->setBounds(r.removeFromTop(112));
      spec->setBounds(r);
    };
  }

  auto* slots = section(P, "ENGINE PARAMETERS  -  VEL / MW DEPTHS");
  {
    std::vector<Component*> items;
    for (int s = 0; s < kNumSlots; ++s) items.push_back(make<rnui::SlotCell>(*slots, ui, s));
    slots->layout = [items](Section& s) {
      auto r = s.inner().reduced(0, 2);
      auto top = r.removeFromTop(r.getHeight() / 2);
      across(top.withTrimmedBottom(5), {items.begin(), items.begin() + 5}, 8);
      across(r.withTrimmedTop(5), {items.begin() + 5, items.end()}, 8);
    };
  }

  // the Evolver's distortion + gate, then the level (same order as the Evolver)
  auto* out = section(P, "DIST  >  OUTPUT");
  {
    auto* d = knob(*out, distortion, "Distortion");
    auto* dg = make<rnui::DistGraph>(*out, ui);
    graphs.push_back(dg);
    auto* f = make<rnui::Fader>(*out, ui, output, "Level");
    auto* mt = make<rnui::Meter>(*out, ui);
    meter = mt;
    d->setTooltip("The Evolver's distortion (evoPlugin): tanh up to +40 dB, anti-aliased, with its fast noise gate that "
                  "chops the tails. One per hit, after its VCA, before the level. 0 = off, 1 = gate only");
    f->setTooltip("Output level (after the distortion: a volume, not a drive)");
    out->layout = [d, dg, f, mt](Section& s) {
      auto r = s.inner();
      mt->setBounds(r.removeFromRight(14).reduced(0, 16));
      f->setBounds(r.removeFromRight(66));
      r.removeFromRight(4);
      d->setBounds(r.removeFromTop(92));
      r.removeFromTop(6);
      dg->setBounds(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), r.getWidth() + 18)));
    };
  }
  row(kRow1Y, kRow1H, {{en, 2.4f}, {slots, 7.7f}, {out, 1.9f}});

  // --- the two sines of the hands ------------------------------------------------
  auto* bd = section(P, "BODY  -  2 SINES IN EVERY HAND  (NOT IN THE TAIL)");
  bodySection = bd;
  {
    auto* pt = knob(*bd, bodyPitch, "Pitch");
    auto* h1 = make<rnui::HarmonicPicker>(*bd, ui, bodyHarm1, bodyLevel1, "SINE 1");
    auto* h2 = make<rnui::HarmonicPicker>(*bd, ui, bodyHarm2, bodyLevel2, "SINE 2");
    pickers = {h1, h2};
    auto* l1 = knob(*bd, bodyLevel1, "Level 1");
    auto* l2 = knob(*bd, bodyLevel2, "Level 2");
    auto* ln = knob(*bd, bodyLength, "Length");
    auto* bn = knob(*bd, bodyBend, "Bend");
    auto* cl = knob(*bd, bodyClimb, "Climb");
    auto* fm = knob(*bd, bodyFm, "FM 2>1");
    pt->setTooltip("Pitch of harmonic 1 at C4. It follows the keys (Key Track), Tune and the pitch bend");
    h1->setTooltip("Harmonic of sine 1: click or drag");
    h2->setTooltip("Harmonic of sine 2: click or drag");
    l1->setTooltip("Level of sine 1 in every hand. Both levels at 0 = the MDM1 engine alone");
    l2->setTooltip("Level of sine 2 in every hand. Both levels at 0 = the MDM1 engine alone");
    ln->setTooltip("Length of the sines after each hand. The tail of the clap never feeds them");
    bn->setTooltip("Pitch sweep at every hand, up to 2 octaves: + falls onto the pitch, - rises to it");
    cl->setTooltip("Every hand plays the harmonics this many steps further: the clap climbs (or goes down) the series");
    fm->setTooltip("Sine 2 modulates sine 1: metal, wood, growl. Works with Level 2 at 0 too");
    bd->layout = [=](Section& s) {
      auto r = s.inner();
      pt->setBounds(r.removeFromLeft(80));
      r.removeFromLeft(10);
      across(r.removeFromRight(6 * 80), {l1, l2, ln, bn, cl, fm});
      r.removeFromRight(10);
      h1->setBounds(r.removeFromTop(r.getHeight() / 2));
      h2->setBounds(r);
    };
  }
  row(kBodyY, kBodyH, {{bd, 1.f}});

  // --- row 2 -------------------------------------------------------------------
  auto* eq = section(P, "EQ  -  4 BANDS  (MDM1 STRIP)");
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
  auto* env = section(P, "HANDS  >  VCA  /  AFTERTOUCH");
  {
    auto* g = make<rnui::EnvGraph>(*env, ui);
    graphs.push_back(g);
    auto* atd = knob(*env, atDepth, "AT Depth");
    auto* att = knob(*env, atTime, "AT Hit");
    atd->setTooltip("Aftertouch > VCA (MDM1): + = the hit is shortened to AT Hit, then the pressure holds the sound "
                    "(even a dry clap, as long as the engine still makes noise). - = the pressure chokes it. 0 = the engine envelope alone");
    att->setTooltip("Length of the hit before the pressure takes over (AT Depth > 0)");
    env->layout = [g, atd, att](Section& s) {
      auto r = s.inner();
      auto bottom = r.removeFromBottom(64);
      across(bottom.withSizeKeepingCentre(std::min(bottom.getWidth(), 150), 64), {atd, att});
      r.removeFromBottom(2);
      g->setBounds(r);
    };
  }
  // the MDM1 mixer channel strip: spread and pan, the real Haas (as in hihatSynth)
  auto* st = section(P, "SPREAD  /  PAN  /  HAAS");
  {
    auto* sp = knob(*st, spread, "Spread");
    auto* pn = knob(*st, pan, "Pan");
    auto* hm = knob(*st, haasMix, "Haas");
    auto* hd = knob(*st, haasDelay, "Delay");
    auto* hf = knob(*st, haasFreq, "X-Freq");
    sp->setTooltip("Spread (MDM1 strip): every hit lands at a random place in the stereo field");
    pn->setTooltip("Moves the stereo field (doubled travel: at the ends a mono hit is fully on one side)");
    hm->setTooltip("Real Haas effect: above the crossover the right side is delayed (equal power with the dry sound). "
                   "0 = off");
    hd->setTooltip("Haas delay of the right side");
    hf->setTooltip("Haas crossover: the lows below stay in place");
    st->layout = [sp, pn, hm, hd, hf](Section& s) {
      auto r = s.inner();
      across(r.removeFromTop(r.getHeight() / 2), {sp, pn});
      across(r, {hm, hd, hf});
    };
  }
  auto* tn = section(P, "TUNING  /  ENGINE");
  {
    auto* tb = make<rnui::TuningBox>(*tn, proc, ui);
    tuningBox = tb;
    auto* mr = make<rnui::SegmentSwitch>(*tn, ui, modelRate, StringArray{"MDM1 48k", "HD"}, "Model Rate");
    auto* os = make<rnui::Choice>(*tn, ui, oversampling, "Oversampling");
    mr->setTooltip("MDM1 48k: the engines run at 48 kHz like in the studio "
                   "(SuperCollider as it sounds there), then up to the oversampled distortion. HD: the engines run oversampled, their tanh, combs and "
                   "chaos no longer alias (a little more top)");
    os->setTooltip("Rate of the back end (distortion, output) and of the engines in HD: 4x = cleanest, 1x = lightest");
    tn->layout = [tb, mr, os](Section& s) {
      auto r = s.inner();
      tb->setBounds(r.removeFromTop(90));
      r.removeFromTop(4);
      mr->setBounds(r.removeFromTop(40).reduced(2, 0));
      r.removeFromTop(2);
      os->setBounds(r.removeFromTop(40).reduced(2, 0));
    };
  }
  row(kRow2Y, kRow2H, {{eq, 4.7f}, {env, 3.2f}, {st, 2.0f}, {tn, 2.1f}});

  for (auto& c : owned)
    if (auto* s = dynamic_cast<Section*>(c.get())) s->resized();
}
