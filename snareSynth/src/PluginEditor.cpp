#include "PluginEditor.h"

#include "dsp/Circuits.h"

using namespace juce;
using namespace snr;
using rnui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kRow1Y = 104, kRow1H = 300;
constexpr int kRow2Y = kRow1Y + kRow1H, kRow2H = 214;
constexpr int kKeysY = kRow2Y + kRow2H + 6;

// sections of one row share the width according to their weight
void row(int y, int h, const std::vector<std::pair<Section*, float>>& secs)
{
  float total = 0.f;
  for (auto& [s, w] : secs) total += w;
  const float width = float(SnareEditor::kW - 2 * kCheek - 8);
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

void tip(Component* c, const char* text)
{
  if (auto* t = dynamic_cast<SettableTooltipClient*>(c)) t->setTooltip(text);
}
} // namespace

// ===========================================================================

void SnareEditor::Panel::paint(Graphics& g)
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
  g.drawText("SNR-1", kCheek + 12, 24, 160, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("SNARE DRUM VOICE", kCheek + 48, 63, 140, 12, Justification::left);
  g.setFont(FontOptions(8.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("MDM1 ENGINES", kCheek + 48, 76, 140, 11, Justification::left);

  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

SnareEditor::SnareEditor(SnareProcessor& p)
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
  keyboard.setOctaveForMiddleC(3); // 60 = C3, the reference key (MDM1 / Ableton)
  keyboard.setKeyWidth(float(kW - 2 * kCheek - 8) / 43.f); // 43 white keys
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

SnareEditor::~SnareEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void SnareEditor::paint(Graphics& g) { g.fillAll(Colours::black); }

void SnareEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void SnareEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String SnareEditor::idleLine2() const
{
  const int m = ui.geti(snr::model), w = ui.geti(snr::wireModel);
  const int note = ui.live.note.load();
  const float hz = ui.live.pitchHz.load();
  static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  // C3 = 60, as on the keyboard below
  const String keyText = note >= 0 ? String(names[note % 12]) + String(note / 12 - 2) : String("--");
  return String(headSpec(m).name) + " + " + wireSpec(w).name + "  KEY " + keyText + "  " + String(roundToInt(hz))
         + " Hz";
}

void SnareEditor::refreshNow()
{
  for (auto* k : knobs) k->refresh();
  for (auto* f : faders) f->refresh();
  for (auto* gr : graphs) gr->repaint();
}

String SnareEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void SnareEditor::refreshPresetList()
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

void SnareEditor::savePresetDialog()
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

void SnareEditor::replacePreset()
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

void SnareEditor::initSound()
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

void SnareEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void SnareEditor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.getCurrentProgram() != shownProgram)
  {
    refreshPresetList();
    showText("PROGRAM " + programLabel(shownProgram), proc.presets.nameOf(shownProgram).toUpperCase());
  }
  const int m = ui.geti(snr::model);
  if (m != shownModel)
  {
    if (shownModel >= 0) showText("HEAD " + String(headSpec(m).name), headSpec(m).hint);
    shownModel = m;
  }
  for (auto* k : knobs)
    if (k->isShowing()) k->refresh();
  for (auto* f : faders)
    if (f->isShowing()) f->refresh();
  for (auto* gr : graphs)
    if (gr->isShowing()) gr->repaint();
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
// Header: LED display, programs, keyboard
// ===========================================================================

void SnareEditor::buildHeader()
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

  auto* kb = section(content, "PLAY");
  const int kx = px + 286;
  kb->setBounds(kx, 4, kW - kCheek - 4 - kx, kHeaderH - 6);
  auto* kt = knob(*kb, keyTrack, "Key Track");
  auto* em = make<rnui::Choice>(*kb, ui, envMode, "Note Off");
  auto* rl = knob(*kb, release, "Release");
  auto* fl = knob(*kb, flam, "Flam");
  auto* br = knob(*kb, bendRange, "Bend");
  tip(kt, "How much the keys move the pitch around C3 (60). MDM1: 100 %, +12 = an octave up");
  tip(em, "One Shot: the drum rings out whatever the note off. Gate: the note off releases the VCA (MDM1)");
  tip(rl, "Gate mode: release of the VCA after the note off");
  tip(fl, "Flam: a soft grace note (45 % velocity) this long before every hit. Off at 0");
  tip(br, "Pitch bend range");
  kb->layout = [=](Section& s) {
    auto r = s.inner();
    auto kn = [&](Component* c) { c->setBounds(r.removeFromLeft(58)); };
    kn(kt);
    em->setBounds(r.removeFromLeft(96).reduced(3, 6));
    kn(rl);
    kn(fl);
    kn(br);
  };
  kb->resized();
}

// ===========================================================================
// Row 1: the drum (head model, head, bend, stick, snares, back end).
// Row 2: live displays, the MDM1 track, the inside of the drum.
// ===========================================================================

void SnareEditor::buildPanel()
{
  auto& P = content;

  auto* hm = section(P, "HEAD MODEL");
  {
    auto* sel = make<rnui::ModelSelector>(*hm, ui);
    auto* trig = make<rnui::TriggerPad>(*hm, ui);
    trigger = trig;
    trig->onHit = [this](float v) { proc.triggerFromUi(v); };
    trig->setTooltip("Strikes the drum at the last key. Click higher to hit harder");
    auto* dia = make<rnui::DrumDiagram>(*hm, ui);
    graphs.push_back(dia);
    hm->layout = [sel, trig, dia](Section& s) {
      auto r = s.inner();
      dia->setBounds(r.removeFromBottom(64).reduced(2, 0));
      r.removeFromBottom(6);
      trig->setBounds(r.removeFromBottom(30).withSizeKeepingCentre(170, 30));
      r.removeFromBottom(4);
      sel->setBounds(r.withSizeKeepingCentre(std::min(r.getWidth(), 200), r.getHeight()));
    };
  }

  auto* hd = section(P, "HEAD");
  {
    auto* tu = fader(*hd, tune, "Tune");
    auto* de = fader(*hd, decay, "Decay");
    auto* co = fader(*hd, color, "Color");
    auto* te = fader(*hd, tension, "Tension");
    auto* bo = fader(*hd, body, "Body");
    tip(tu, "Fundamental of the head at C3, 80 .. 640 Hz. Follows the keys (KEY TRACK). Shift = fine");
    tip(de, "Body decay to -40 dB at full hit (shorter with MUFFLE)");
    tip(co, "808: low / high resonator. 909: VCO 2 level. MI: high modes. MODAL: strike position (centre .. edge). "
            "FM: index. RING: ring amount");
    tip(te, "808: interval. 909: VCO 2 interval. MI: stretch. MODAL: head stiffness (inharmonic, highs decay faster). "
            "FM: ratio. RING: ring interval");
    tip(bo, "Level of the head (and of its crack)");
    hd->layout = [=](Section& s) { across(s.inner(), {tu, de, co, te, bo}); };
  }

  auto* bd = section(P, "BEND");
  {
    auto* am = fader(*bd, bend, "Amount");
    auto* ti = fader(*bd, bendTime, "Time");
    tip(am, "The hit stretches the head: pitch above TUNE at the hit, in semitones (909: its pitch envelope)");
    tip(ti, "How fast the head relaxes back to its pitch");
    bd->layout = [=](Section& s) { across(s.inner(), {am, ti}); };
  }

  auto* st = section(P, "STICK");
  {
    auto* sk = fader(*st, stick, "Stick");
    auto* sn = fader(*st, snap, "Snap");
    auto* ri = fader(*st, rim, "Rim");
    tip(sk, "Hardness: contact time from 6 ms (brush, soft mallet: dark) to 0.2 ms (wood tip: bright, rough)");
    tip(sn, "Click of the stick on the head");
    tip(ri, "Rimshot: the stick also hits the metal hoop (and the head nearer its edge, harder)");
    st->layout = [=](Section& s) { across(s.inner(), {sk, sn, ri}); };
  }

  auto* sn = section(P, "SNARES");
  {
    auto* sy = fader(*sn, snappy, "Snappy");
    auto* de = fader(*sn, wireDecay, "Decay");
    auto* to = fader(*sn, wireTone, "Tone");
    auto* te = fader(*sn, wireTension, "Tension");
    auto* wm = make<rnui::SegmentSwitch>(*sn, ui, wireModel, StringArray{"NOISE", "WIRES", "SPRING"});
    tip(sy, "Level of the snares");
    tip(de, "NOISE / SPRING: their envelope. WIRES: how long the resonant head swings (the wires follow it)");
    tip(to, "NOISE: band centre. WIRES: brightness. SPRING: high pass");
    tip(te, "NOISE: bandwidth (narrow when high). WIRES: tension: tight wires need a bigger swing to rattle, and "
            "slap more distinctly. SPRING: modulation rate");
    tip(wm, "NOISE: TR snares, own envelope. WIRES: steel wires rattling on the resonant head, above a threshold. "
            "SPRING: noise through modulated short delays");
    sn->layout = [=](Section& s) {
      auto r = s.inner();
      wm->setBounds(r.removeFromBottom(30).reduced(4, 2));
      r.removeFromBottom(4);
      across(r, {sy, de, to, te});
    };
  }

  auto* out = section(P, "DIST  >  OUTPUT");
  {
    auto* d = knob(*out, distortion, "Distortion");
    auto* dg = make<rnui::DistGraph>(*out, ui);
    graphs.push_back(dg);
    auto* f = fader(*out, output, "Level");
    auto* mt = make<rnui::Meter>(*out, ui);
    meter = mt;
    d->setTooltip("The Evolver's distortion (evoPlugin): tanh up to +40 dB, anti-aliased, with its fast noise gate that "
                  "chops the tails. After the VCA, before the level. 0 = off, 1 = gate only");
    f->setTooltip("Output level (after the distortion: a volume, not a drive)");
    out->layout = [d, dg, f, mt](Section& s) {
      auto r = s.inner();
      mt->setBounds(r.removeFromRight(14).reduced(0, 16));
      f->setBounds(r.removeFromRight(62));
      r.removeFromRight(2);
      d->setBounds(r.removeFromTop(96));
      r.removeFromTop(6);
      dg->setBounds(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), r.getWidth() + 18)));
    };
  }
  row(kRow1Y, kRow1H, {{hm, 2.6f}, {hd, 3.7f}, {bd, 1.55f}, {st, 2.25f}, {sn, 3.15f}, {out, 2.2f}});

  // --- row 2 --------------------------------------------------------------------
  auto* pg = section(P, "HEADS  (LIVE)");
  {
    auto* g = make<rnui::PartialsGraph>(*pg, ui);
    graphs.push_back(g);
    pg->layout = [=](Section& s) { g->setBounds(s.inner()); };
  }
  auto* eg = section(P, "BODY  /  SNARES");
  {
    auto* g = make<rnui::EnvGraph>(*eg, ui);
    graphs.push_back(g);
    eg->layout = [=](Section& s) { g->setBounds(s.inner()); };
  }
  auto* pf = section(P, "MDM1  PERFORMANCE");
  {
    std::vector<Component*> top = {knob(*pf, velLevel, "Vel>Level"), knob(*pf, velStick, "Vel>Stick"),
                                   knob(*pf, velBend, "Vel>Bend"), knob(*pf, velSnappy, "Vel>Snappy"),
                                   knob(*pf, spread, "Hit Spread")};
    auto* wd = make<rnui::Choice>(*pf, ui, wheelDest, "Wheel >");
    auto* wdp = knob(*pf, wheelDepth, "Depth");
    auto* td = knob(*pf, touchDepth, "Touch>VCA");
    auto* tt = knob(*pf, touchTime, "Touch Hit");
    auto* bars = make<rnui::PerfBars>(*pf, ui);
    graphs.push_back(bars);
    tip(top[0], "How much the velocity sets the strength of the hit (level, and through the heads' and wires' "
                "thresholds, the sound)");
    tip(top[1], "MDM1 depth: softer hits are softer sticks (darker). At full velocity the fader value");
    tip(top[2], "MDM1 depth: softer hits stretch the head less (smaller bend)");
    tip(top[3], "MDM1 depth: softer hits have less snares");
    tip(top[4], "MDM1 hit spread: every hit lands at its own random place in the stereo field");
    tip(wd, "The parameter the mod wheel moves");
    tip(wdp, "Mod wheel depth, bipolar (+-100 % = the whole travel of the fader)");
    tip(td, "Aftertouch (MDM1). Right: the hit lasts TOUCH HIT, then the pressure holds the sound. "
            "Left: the pressure chokes the drum (a hand on the head)");
    tip(tt, "Aftertouch hold: length of the hit before the pressure takes over");
    pf->layout = [top, wd, wdp, td, tt, bars](Section& s) {
      auto r = s.inner();
      const int h = r.getHeight() / 2;
      across(r.removeFromTop(h), top);
      auto b = r;
      const int w = b.getWidth() / 5;
      wd->setBounds(b.removeFromLeft(w + 10).reduced(4, 18));
      wdp->setBounds(b.removeFromLeft(w - 10));
      td->setBounds(b.removeFromLeft(w));
      tt->setBounds(b.removeFromLeft(w));
      bars->setBounds(b.reduced(2, 4));
    };
  }
  auto* in = section(P, "INSIDE  -  THE DRUM");
  {
    std::vector<Component*> items = {knob(*in, resoHead, "Reso Head"), knob(*in, muffle, "Muffle"),
                                     knob(*in, shell, "Shell"),        knob(*in, drive, "Drive"),
                                     knob(*in, drift, "Drift")};
    auto* os = make<rnui::Choice>(*in, ui, oversampling, "Oversampling");
    tip(items[0], "Tuning of the resonant (snare side) head against the batter head. Near x1.00 the two heads "
                  "beat (MODAL); it is the head that drives the WIRES");
    tip(items[1], "Muffling: shortens everything, the overtones even more (tape, a ring on the head)");
    tip(items[2], "Wooden shell resonance, excited by the stroke and the head");
    tip(items[3], "Summing / output transistor stage: from clean to saturated");
    tip(items[4], "Circuits wander with the temperature, and no two hits are the same (pitch, decay, strike "
                  "position, stick)");
    os->setTooltip("Engine oversampling: 4x = cleanest (default), 1x = lightest");
    in->layout = [items, os](Section& s) {
      auto r = s.inner();
      const int h = r.getHeight() / 2;
      across(r.removeFromTop(h), {items[0], items[1], items[2]});
      auto b = r;
      across(b.removeFromLeft(b.getWidth() * 2 / 3), {items[3], items[4]});
      os->setBounds(b.reduced(4, 18));
    };
  }
  // the MDM1 mixer channel strip: the real Haas (as in kickSynth)
  auto* hs = section(P, "STRIP  -  HAAS");
  {
    auto* hxMix = knob(*hs, haasMix, "Haas");
    auto* hxDelay = knob(*hs, haasDelay, "Delay");
    auto* hxFreq = knob(*hs, haasFreq, "X-Freq");
    tip(hxMix, "Real Haas effect: above the crossover the right side is delayed (equal power with the dry sound). "
            "0 = off");
    tip(hxDelay, "Haas delay of the right side");
    tip(hxFreq, "Haas crossover: the lows below stay in place");
    hs->layout = [hxMix, hxDelay, hxFreq](Section& s) {
      auto r = s.inner();
      const int h = r.getHeight() / 2;
      across(r.removeFromTop(h).withSizeKeepingCentre(r.getWidth() / 2, h), {hxMix});
      across(r, {hxDelay, hxFreq});
    };
  }
  row(kRow2Y, kRow2H, {{pg, 2.9f}, {eg, 2.2f}, {pf, 4.6f}, {in, 2.6f}, {hs, 1.6f}});

  for (auto& c : owned)
    if (auto* s = dynamic_cast<Section*>(c.get())) s->resized();
}
