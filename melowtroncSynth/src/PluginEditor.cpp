#include "PluginEditor.h"

using namespace juce;
using namespace mlt;
using rnui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kRow1Y = 104, kRow1H = 262;
constexpr int kRow2Y = kRow1Y + kRow1H, kRow2H = 170;
constexpr int kRow3Y = kRow2Y + kRow2H, kRow3H = 170;
constexpr int kKeysY = kRow3Y + kRow3H + 6;

// sections of one row share the width according to their weight
void row(int y, int h, const std::vector<std::pair<Section*, float>>& secs)
{
  float total = 0.f;
  for (auto& [s, w] : secs) total += w;
  const float width = float(MelowEditor::kW - 2 * kCheek - 8);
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

void MelowEditor::Panel::paint(Graphics& g)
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
  g.setFont(FontOptions(33.f, Font::bold).withKerningFactor(0.04f));
  g.drawText("MLT-400", kCheek + 12, 26, 170, 38, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("TAPE KEYBOARD", kCheek + 48, 63, 140, 12, Justification::left);
  g.setFont(FontOptions(8.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("35 KEYS, 105 TAPES", kCheek + 48, 76, 140, 11, Justification::left);

  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

MelowEditor::MelowEditor(MelowProcessor& p)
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
  keyboard.setOctaveForMiddleC(4);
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

MelowEditor::~MelowEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void MelowEditor::paint(Graphics& g) { g.fillAll(Colours::black); }

void MelowEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void MelowEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String MelowEditor::idleLine2() const
{
  const int note = ui.live.note.load();
  const float hz = float(ui.live.pitchHz.load());
  static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  const String keyText = note >= 0 ? String(names[note % 12]) + String(note / 12 - 1) : String("--");
  const int voices = ui.live.voices.load();
  return "HEAD " + ui.text(track).toUpperCase() + "  KEY " + keyText + "  " + (hz < 100.f ? String(hz, 1) : String(roundToInt(hz))) + " Hz  " +
         String(voices) + " TAPE" + (voices == 1 ? "" : "S");
}

void MelowEditor::refreshNow()
{
  for (auto* k : knobs) k->refresh();
  for (auto* f : faders) f->refresh();
  if (frame != nullptr) frame->tick();
  if (tuningBox != nullptr) tuningBox->refresh();
  if (meter != nullptr) meter->tick();
  for (auto* gr : graphs) gr->repaint();
}

String MelowEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void MelowEditor::refreshPresetList()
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

void MelowEditor::savePresetDialog()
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

void MelowEditor::replacePreset()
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

void MelowEditor::initSound()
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

void MelowEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void MelowEditor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.getCurrentProgram() != shownProgram)
  {
    refreshPresetList();
    showText("PROGRAM " + programLabel(shownProgram), proc.presets.nameOf(shownProgram).toUpperCase());
  }
  for (auto* k : knobs)
    if (k->isShowing()) k->refresh();
  for (auto* f : faders)
    if (f->isShowing()) f->refresh();
  for (auto* gr : graphs)
    if (gr->isShowing()) gr->repaint();
  if (frame != nullptr) frame->tick();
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

void MelowEditor::buildHeader()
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

  auto* pl = section(content, "PLAY");
  const int kx = px + 286;
  pl->setBounds(kx, 4, kW - kCheek - 4 - kx, kHeaderH - 6);
  auto* tu = knob(*pl, tune, "Transpose");
  auto* br = knob(*pl, bendRange, "Bend");
  auto* sp = knob(*pl, spread, "Spread");
  auto* kr = make<rnui::SegmentSwitch>(*pl, ui, range, StringArray{"35 KEYS", "FULL"}, "Keyboard");
  tu->setTooltip("Transposes by the speed of the tapes: the length and the colour follow, as with the Pitch knob");
  br->setTooltip("Pitch bend range");
  sp->setTooltip("Spreads the keys from left to right, low to high, through two sets of amplifiers. 0 = the mono machine");
  kr->setTooltip("35 KEYS: G2 to F5, as on the machine, the other keys are silent. FULL: the end tapes go on up and down");
  pl->layout = [=](Section& s) {
    auto r = s.inner();
    for (Component* k : {static_cast<Component*>(tu), static_cast<Component*>(br), static_cast<Component*>(sp)})
      k->setBounds(r.removeFromLeft(68));
    kr->setBounds(r.reduced(6, 6));
  };
  pl->resized();
}

// ===========================================================================
// Frame and control panel; motor, tapes, keys; electronics, expression, tuning
// ===========================================================================

void MelowEditor::buildPanel()
{
  auto& P = content;

  // --- row 1 -------------------------------------------------------------------
  auto* fr = section(P, "TAPE FRAME  -  3 TRACKS, 1 HEAD BLOCK");
  {
    auto* f = make<rnui::FrameView>(*fr, proc, ui);
    frame = f;
    auto* tv = make<rnui::TapesView>(*fr, ui);
    graphs.push_back(tv);
    tv->setTooltip("The 35 tapes: pink while the key plays (8 seconds), cyan while the spring pulls the tape back");
    fr->layout = [f, tv](Section& s) {
      auto r = s.inner().reduced(4, 2);
      tv->setBounds(r.removeFromBottom(76));
      r.removeFromBottom(6);
      f->setBounds(r);
    };
  }
  auto* cp = section(P, "CONTROL PANEL");
  {
    auto* v = knob(*cp, volume, "Volume");
    auto* t = knob(*cp, tone, "Tone");
    auto* pt = knob(*cp, pitch, "Pitch");
    auto* g = make<rnui::ToneGraph>(*cp, ui);
    graphs.push_back(g);
    v->setTooltip("Between the pre-amplifier and the line amplifier: it also sets how hard the line amplifier works");
    t->setTooltip("The other half of the tape equaliser, as on the M400: about 3 is flat, 10 is bare and bright");
    pt->setTooltip("Speed of the capstan, +-15 %");
    g->setTooltip("From the recording to the output jack, for this Tone");
    cp->layout = [=](Section& s) {
      auto r = s.inner();
      across(r.removeFromTop(106), {v, t, pt});
      r.removeFromTop(4);
      g->setBounds(r.reduced(4, 0));
    };
  }
  auto* out = section(P, "DIST  >  OUTPUT");
  {
    auto* d = knob(*out, distortion, "Distortion");
    auto* dg = make<rnui::DistGraph>(*out, ui);
    graphs.push_back(dg);
    auto* f = make<rnui::Fader>(*out, ui, output, "Level");
    auto* mt = make<rnui::Meter>(*out, ui);
    meter = mt;
    d->setTooltip("The Evolver's distortion (evoPlugin): tanh up to +40 dB, anti-aliased, with its fast noise gate. "
                  "After the swell pedal, before the level. 0 = off, 1 = gate only");
    f->setTooltip("Output level (after everything: a volume, not a drive)");
    out->layout = [d, dg, f, mt](Section& s) {
      auto r = s.inner();
      mt->setBounds(r.removeFromRight(14).reduced(0, 16));
      f->setBounds(r.removeFromRight(66));
      r.removeFromRight(4);
      d->setBounds(r.removeFromTop(86));
      r.removeFromTop(4);
      dg->setBounds(r);
    };
  }
  row(kRow1Y, kRow1H, {{fr, 6.6f}, {cp, 3.2f}, {out, 2.1f}});

  // --- row 2 -------------------------------------------------------------------
  auto* mo = section(P, "MOTOR  /  CAPSTAN");
  {
    auto* g = make<rnui::SpeedGraph>(*mo, ui);
    graphs.push_back(g);
    auto* w = knob(*mo, wow, "Wow");
    auto* f = knob(*mo, flutter, "Flutter");
    auto* m = make<rnui::SegmentSwitch>(*mo, ui, motor, StringArray{"CMC-10", "SMS-2"}, "Control");
    auto* sp = make<rnui::SegmentSwitch>(*mo, ui, speed, StringArray{"1/2", "7.5", "x2"}, "Speed");
    g->setTooltip("Speed of the capstan over the last seconds, in cents. All the keys share it");
    w->setTooltip("Eccentric capstan (3 Hz, 182 rpm) and belt: slow pitch movement");
    f->setTooltip("Motor, bearings, the pinch roller of each key: fast pitch movement");
    m->setTooltip("The motor control. CMC-10: the early one, it hunts and runs out of breath from 6 or 7 keys. "
                  "SMS-2: the later one, stiffer");
    sp->setTooltip("Speed of the tapes, in inches per second: an octave down or up, 16 s or 4 s");
    mo->layout = [=](Section& s) {
      auto r = s.inner().reduced(2, 2);
      auto sw = r.removeFromBottom(40);
      auto kn = r.removeFromRight(128);
      across(kn, {w, f});
      g->setBounds(r.withTrimmedRight(4).withTrimmedBottom(4));
      m->setBounds(sw.removeFromLeft(sw.getWidth() / 2).reduced(3, 0));
      sp->setBounds(sw.reduced(3, 0));
    };
  }
  auto* tp = section(P, "TAPES");
  {
    auto* st = knob(*tp, start, "Start");
    auto* e = make<rnui::SegmentSwitch>(*tp, ui, tapeEnd, StringArray{"8 S", "LOOP"}, "End");
    auto* d = make<rnui::SegmentSwitch>(*tp, ui, direction, StringArray{"FWD", "REV"}, "Direction");
    auto* rw = make<rnui::SegmentSwitch>(*tp, ui, mlt::rewind, StringArray{"INSTANT", "SPRING"}, "Rewind");
    st->setTooltip("Where the tapes wait, 0 = the beginning of the recording");
    e->setTooltip("8 S: the tape ends, as on the machine. LOOP: it goes on, cross-faded");
    d->setTooltip("Plays the recordings backwards");
    rw->setTooltip("SPRING: the tape needs up to 0.7 s to come back; struck again before, the key goes on from where "
                   "the tape is. INSTANT: always from the start");
    tp->layout = [=](Section& s) {
      auto r = s.inner().reduced(2, 2);
      st->setBounds(r.removeFromLeft(78).withSizeKeepingCentre(78, 88));
      const int h = r.getHeight() / 3;
      e->setBounds(r.removeFromTop(h).reduced(3, 1));
      d->setBounds(r.removeFromTop(h).reduced(3, 1));
      rw->setBounds(r.removeFromTop(h).reduced(3, 1));
    };
  }
  auto* ky = section(P, "KEYS  -  ROLLER AND PRESSURE PAD");
  {
    auto* a = knob(*ky, attack, "Attack");
    auto* re = knob(*ky, release, "Release");
    auto* va = knob(*ky, velAmp, "Vel>Level");
    auto* vp = knob(*ky, velPress, "Vel>Press");
    auto* we = knob(*ky, wear, "Wear");
    a->setTooltip("Time the pad takes to press the tape on the head (the machine: about 10 ms)");
    re->setTooltip("Time the pad takes to leave. Long = the tape goes on under a pad that lifts slowly");
    va->setTooltip("Velocity > level. The machine has none (0)");
    vp->setTooltip("Velocity > how firmly the key is pressed: soft notes start late, sliding, and darker");
    we->setTooltip("How far the 35 keys are from each other: level, highs, tuning, delay of the pad");
    ky->layout = [=](Section& s) {
      across(s.inner().withSizeKeepingCentre(s.inner().getWidth(), 92), {a, re, va, vp, we});
    };
  }
  row(kRow2Y, kRow2H, {{mo, 4.3f}, {tp, 3.1f}, {ky, 4.5f}});

  // --- row 3 -------------------------------------------------------------------
  auto* el = section(P, "TAPE  >  HEADS  >  AMPLIFIERS");
  {
    auto* rl = knob(*el, recLevel, "Rec Level");
    auto* hg = knob(*el, headGain, "Head Gain");
    auto* nz = knob(*el, noise, "Noise");
    auto* v = make<rnui::VoltsGraph>(*el, ui);
    graphs.push_back(v);
    rl->setTooltip("Level of the recording on the tape: above +6 dB the tape saturates, the highs first. The loudness "
                   "stays the same");
    hg->setTooltip("Gain in front of the pre-amplifier: how hard the circuits work. Far up it clips, then blocks for a "
                   "moment after a loud passage, as the circuit does");
    nz->setTooltip("Tape hiss, noise and hum of the heads and of the first transistor");
    v->setTooltip("Peak volts in both amplifiers, the mark is where they clip");
    el->layout = [=](Section& s) {
      auto r = s.inner().reduced(2, 2);
      v->setBounds(r.removeFromBottom(58));
      across(r, {rl, hg, nz});
    };
  }
  auto* ex = section(P, "EXPRESSION  -  NOTE BY NOTE IN MPE");
  {
    const String shared = ". VCA, Pad, Pitch, Head Pos, Wow and Flutter act on each note alone; Tone and Head Gain are shared";
    auto* at = make<rnui::ModCell>(*ex, ui, atDest, atAmt, "Aftertouch",
                                   "Aftertouch: channel, polyphonic or MPE (Z). On VCA, the pressure opens the note (+) or closes it (-)" + shared);
    auto* mw = make<rnui::ModCell>(*ex, ui, mwDest, mwAmt, "Mod Wheel", "Modulation wheel" + shared);
    auto* sl = make<rnui::ModCell>(*ex, ui, slDest, slAmt, "Slide CC74", "Slide of an MPE controller (Y), or CC74 of a keyboard" + shared);
    auto* bc = make<rnui::ModCell>(*ex, ui, brDest, brAmt, "Breath CC2", "Breath controller. Until it sends something, VCA and Pad stay open");
    auto* ft = make<rnui::ModCell>(*ex, ui, ftDest, ftAmt, "Foot CC4", "Foot controller. Until it sends something, VCA and Pad stay open");
    auto* pm = make<rnui::SegmentSwitch>(*ex, ui, playMode, StringArray{"STD", "MPE"}, "Mode");
    auto* mb = knob(*ex, mpeBendRange, "MPE Bend");
    pm->setTooltip("MPE: a note on channels 2 to 16 has its own bend, pressure and slide; channel 1 stays a plain keyboard. "
                   "STD: every channel is a plain keyboard. The presets do not change it");
    mb->setTooltip("Range of the bend of each note, as set on the controller (48 is the standard). The wheel of a plain "
                   "keyboard follows Bend, at the top. The presets do not change it");
    ex->layout = [=](Section& s) {
      auto r = s.inner().reduced(0, 4);
      auto top = r.removeFromTop(r.getHeight() / 2);
      across(top.withTrimmedBottom(3), {at, mw, sl}, 4);
      r.removeFromTop(3);
      const int w = r.getWidth() / 3;
      across(r.removeFromLeft(2 * w), {bc, ft}, 4);
      mb->setBounds(r.removeFromRight(64));
      pm->setBounds(r.reduced(3, 6));
    };
  }
  auto* tn = section(P, "TUNING  /  ENGINE");
  {
    auto* tb = make<rnui::TuningBox>(*tn, proc, ui);
    tuningBox = tb;
    auto* os = make<rnui::SegmentSwitch>(*tn, ui, oversampling, StringArray{"1X", "2X", "4X"}, "Oversampling");
    os->setTooltip("Rate of the amplifiers and of the distortion");
    tn->layout = [tb, os](Section& s) {
      auto r = s.inner();
      tb->setBounds(r.removeFromTop(90));
      r.removeFromTop(4);
      os->setBounds(r.reduced(2, 0));
    };
  }
  row(kRow3Y, kRow3H, {{el, 3.8f}, {ex, 4.7f}, {tn, 3.4f}});

  for (auto& c : owned)
    if (auto* s = dynamic_cast<Section*>(c.get())) s->resized();
}
