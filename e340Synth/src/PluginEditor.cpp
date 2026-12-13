#include "PluginEditor.h"

using namespace juce;
using namespace e340;
using rnui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kRow1Y = 104, kRow1H = 222;
constexpr int kRow2Y = kRow1Y + kRow1H, kRow2H = 136;
constexpr int kRow3Y = kRow2Y + kRow2H, kRow3H = 136;
constexpr int kRow4Y = kRow3Y + kRow3H, kRow4H = 240;
constexpr int kKeysY = kRow4Y + kRow4H + 4;

// sections of one row share the width according to their weight
void row(int y, int h, const std::vector<std::pair<Section*, float>>& secs)
{
  float total = 0.f;
  for (auto& [s, w] : secs) total += w;
  const float width = float(E340Editor::kW - 2 * kCheek - 8);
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

void E340Editor::Panel::paint(Graphics& g)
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
  g.drawText("E340", kCheek + 12, 26, 170, 38, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("CLOUD GENERATOR", kCheek + 48, 63, 150, 12, Justification::left);
  g.setFont(FontOptions(8.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("8 VOICES, 64 OSCILLATORS", kCheek + 48, 76, 150, 11, Justification::left);

  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

E340Editor::E340Editor(E340Processor& p)
    : AudioProcessorEditor(p), proc(p), ui{p.apvts, p.live(), nullptr},
      keyboard(p.keyboardState, MidiKeyboardComponent::horizontalKeyboard)
{
  setLookAndFeel(&look);
  ui.show = [this](const String& a, const String& b) { showText(a, b); };

  addAndMakeVisible(content);
  content.setBounds(0, 0, kW, kH);

  buildHeader();
  buildModule();
  buildVoice();
  buildMods();
  for (auto& c : owned)
    if (auto* s = dynamic_cast<Section*>(c.get())) s->resized();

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
  setSize(int(kW * 0.86), int(kH * 0.86));
  startTimerHz(30);
}

E340Editor::~E340Editor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void E340Editor::paint(Graphics& g) { g.fillAll(Colours::black); }

void E340Editor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void E340Editor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String E340Editor::idleLine2() const
{
  const int note = ui.live.note.load();
  const float hz = float(ui.live.pitchHz.load());
  static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  const String keyText = note >= 0 ? String(names[note % 12]) + String(note / 12 - 1) : String("--");
  const int voices = ui.live.voices.load();
  return "KEY " + keyText + "  " + (hz < 100.f ? String(hz, 1) : String(roundToInt(hz))) + " Hz  DENSITY " + ui.text(density) + "  " +
         String(voices) + " VOICE" + (voices == 1 ? "" : "S");
}

void E340Editor::refreshNow()
{
  for (auto* k : knobs) k->refresh();
  for (auto* f : faders) f->refresh();
  if (cloud != nullptr) cloud->tick();
  if (matrix != nullptr) matrix->refresh();
  if (tuningBox != nullptr) tuningBox->refresh();
  if (meter != nullptr) meter->tick();
  for (auto* gr : graphs) gr->repaint();
}

String E340Editor::programLabel(int index) const
{
  // bank : program, both counted from 1 (bank 1 = CC0 0)
  return String(index / 128 + 1) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void E340Editor::refreshPresetList()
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
  if (n > 0) presetBox.setSelectedId(proc.currentPreset() + 1, dontSendNotification);
  const bool user = !proc.presets.isFactory(proc.currentPreset());
  delBtn.setEnabled(user);
  replaceBtn.setEnabled(user);
  prevBtn.setEnabled(n > 1);
  nextBtn.setEnabled(n > 1);
  shownPresetVersion = proc.presets.version();
  shownProgram = proc.currentPreset();
}

void E340Editor::savePresetDialog()
{
  const int cur = proc.currentPreset();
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

void E340Editor::replacePreset()
{
  const int cur = proc.currentPreset();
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

void E340Editor::initSound()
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

void E340Editor::deletePresetDialog()
{
  const int cur = proc.currentPreset();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void E340Editor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.currentPreset() != shownProgram)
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
  if (cloud != nullptr) cloud->tick();
  if (matrix != nullptr) matrix->refresh();
  if (meter != nullptr) meter->tick();
  if (tuningBox != nullptr) tuningBox->refresh();
  display.repaint();
  const bool modified = proc.isPresetModified();
  if (modified != shownModified)
  {
    shownModified = modified;
    replaceBtn.setToggleState(modified && !proc.presets.isFactory(proc.currentPreset()), dontSendNotification);
  }
  if (Time::getMillisecondCounter() - lastTouch > 2500)
    display.setText(proc.presets.nameOf(proc.currentPreset()).toUpperCase() + (modified ? " *" : ""), idleLine2());
}

// ===========================================================================
// Header: LED display, programs, playing
// ===========================================================================

void E340Editor::buildHeader()
{
  content.addAndMakeVisible(display);
  display.live = &ui.live;
  display.setBounds(kCheek + 180, 12, 250, 64);

  presetBox.onChange = [this] {
    const int id = presetBox.getSelectedId();
    if (id > 0 && id - 1 != proc.currentPreset()) proc.loadPreset(id - 1);
  };
  prevBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.currentPreset() + n - 1) % n);
  };
  nextBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.currentPreset() + 1) % n);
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
  auto* km = make<rnui::SegmentSwitch>(*pl, ui, keyMode, StringArray{"POLY", "MONO", "LEG"}, "Keys");
  auto* pm_ = make<rnui::SegmentSwitch>(*pl, ui, playMode, StringArray{"STD", "MPE"}, "Mode");
  auto* vo = knob(*pl, e340::voices, "Voices");
  auto* gl = knob(*pl, glide, "Glide");
  auto* br = knob(*pl, bendRange, "Bend");
  auto* mb = knob(*pl, mpeBendRange, "MPE Bend");
  km->setTooltip("POLY: up to eight voices. MONO: every key strikes again. LEG: a key played over another only moves the pitch");
  pm_->setTooltip("MPE: a note on channels 2 to 16 has its own bend, pressure and slide; channel 1 stays a plain keyboard. "
                  "STD: every channel is a plain keyboard. The presets do not change it");
  vo->setTooltip("Number of voices. Fewer voices: less CPU, notes cut each other");
  gl->setTooltip("Time from one pitch to the next");
  br->setTooltip("Range of the bend wheel");
  mb->setTooltip("Range of the bend of each note, as set on the controller (48 is the standard). The presets do not change it");
  pl->layout = [=](Section& s) {
    auto r = s.inner();
    across(r.removeFromRight(208), {vo, gl, br, mb});
    km->setBounds(r.removeFromLeft(r.getWidth() * 3 / 5).reduced(4, 8));
    pm_->setBounds(r.reduced(4, 8));
  };
  pl->resized();
}

// ===========================================================================
// Row 1: the module, its cloud, what is added to it
// ===========================================================================

void E340Editor::buildModule()
{
  auto& P = content;
  auto* md = make<rnui::ModuleSection>(P, "E340 CLOUD GENERATOR  -  THE MODULE");
  {
    auto* co = knob(*md, coarse, "Coarse");
    auto* fi = knob(*md, fine, "Fine");
    auto* fm = knob(*md, fmAmt, "FM");
    auto* sp = knob(*md, spread, "Spread");
    auto* ch = knob(*md, chaos, "Chaos");
    auto* bw = knob(*md, chaosBw, "Chaos BW");
    auto* sa = knob(*md, sawLevel, "Saw Out");
    auto* si = knob(*md, sineLevel, "Sine Out");
    auto* de = make<rnui::SegmentSwitch>(*md, ui, density, StringArray{"2", "4", "8"}, "Density");
    auto* sy = make<rnui::SegmentSwitch>(*md, ui, syncMode, StringArray{"OFF", "MOD OSC"}, "Sync");
    auto* route = make<rnui::SegmentSwitch>(*md, ui, outputRoute, StringArray{"MIX", "L / R"}, "Outputs");
    route->setTooltip("MIX: full instrument. L / R: saw left and sine right after reconstruction, with the note envelope and output gain.");
    co->setTooltip("Coarse: 8 octaves, in semitones here");
    fi->setTooltip("Fine: about half an octave");
    fm->setTooltip("FM input of the module: exponential, 10 = +-5 octaves. The second oscillator is plugged into it");
    sp->setTooltip("Spread detunes the oscillators around the pitch, each by a different amount, some up, some down. Very fine at "
                   "first (under 1 Hz), then faster and faster, up to 0 .. 200 % of the pitch");
    ch->setTooltip("Chaos adds filtered noise to the frequency of each oscillator, a different one for each");
    bw->setTooltip("Chaos BW: speed of the noise, in 6 steps as on the module (0.7 Hz to 700 Hz). BW LAW makes it continuous");
    sa->setTooltip("Level of the saw output");
    si->setTooltip("Level of the sine output. Both start at their lowest point after a sync, as on the module");
    de->setTooltip("Number of oscillators. The sum is divided by their number: 2 is louder than 8, as on the module");
    sy->setTooltip("Sync input: the second oscillator resets the eight phases");
    md->layout = [=](Section& s) {
      auto r = s.inner().reduced(8, 4);
      auto side = r.removeFromRight(92);
      const int slot = side.getHeight() / 3;
      de->setBounds(side.removeFromTop(slot).reduced(0, 3));
      sy->setBounds(side.removeFromTop(slot).reduced(0, 3));
      route->setBounds(side.reduced(0, 3));
      const int h = r.getHeight() / 2;
      across(r.removeFromTop(h), {co, fi, sp, sa});
      across(r, {fm, ch, bw, si});
    };
  }
  auto* cv = section(P, "CLOUD");
  {
    auto* v = make<rnui::CloudView>(*cv, ui);
    cloud = v;
    v->setTooltip("Left: phases of the oscillators of the last note, the arrow is their mean. Right: their frequencies over the last seconds, "
                  "around the pitch");
    cv->layout = [v](Section& s) { v->setBounds(s.inner().reduced(2, 2)); };
  }
  auto* ex = section(P, "CLOUD  -  EXTENSIONS");
  {
    auto* la = make<rnui::Choice>(*ex, ui, law, "Spread Law");
    auto* bl = make<rnui::SegmentSwitch>(*ex, ui, bwLaw, StringArray{"6 STEPS", "SMOOTH"}, "BW Law");
    auto* cs = make<rnui::SegmentSwitch>(*ex, ui, chaosSrc, StringArray{"NOISE", "RING"}, "Chaos From");
    auto* ph = make<rnui::SegmentSwitch>(*ex, ui, phaseMode, StringArray{"FREE", "ALIGN", "FAN"}, "Phases");
    auto* fo = knob(*ex, force, "Force");
    auto* cr = knob(*ex, corr, "Swarm");
    auto* lk = knob(*ex, lock, "Lock");
    auto* wi = knob(*ex, width, "Width");
    la->setTooltip("Where Spread takes the oscillators. E340: the module. Fourths, Fifths: equal intervals on both sides. Harmonics, Odd, "
                   "Undertones, Metal, Golden: from unison to a spectrum");
    bl->setTooltip("Chaos BW in 6 steps, as on the module, or continuous");
    cs->setTooltip("NOISE: the module, random. RING: eight equations in a ring (Lorenz-96), no chance involved: each oscillator is "
                   "pushed by its neighbours, and Force leads from rest to waves, then to chaos");
    ph->setTooltip("FREE: the phases run on, every note is different. ALIGN: all together at the start of the note, a hard attack. "
                   "FAN: evenly spread, the sound opens from almost nothing");
    fo->setTooltip("Force on the ring (Chaos From: RING): still under 5 %, repeating waves, then chaos");
    cr->setTooltip("Part of the chaos the oscillators share. 0: each on its own, as on the module. 100: the swarm moves as one");
    lk->setTooltip("The oscillators listen to each other. +: they pull together, and near the point where they lock (about the value of "
                   "Spread) the phases slip in bursts. -: they push each other away");
    wi->setTooltip("The oscillators from left to right. The sum stays mono compatible. 0: mono, as each output of the module");
    ex->layout = [=](Section& s) {
      auto r = s.inner().reduced(4, 2);
      auto top = r.removeFromTop(44);
      la->setBounds(top.removeFromLeft(top.getWidth() / 2).reduced(3, 2));
      bl->setBounds(top.reduced(3, 2));
      auto mid = r.removeFromTop(46);
      cs->setBounds(mid.removeFromLeft(mid.getWidth() / 2).reduced(3, 3));
      ph->setBounds(mid.reduced(3, 3));
      across(r, {fo, cr, lk, wi});
    };
  }
  row(kRow1Y, kRow1H, {{md, 4.2f}, {cv, 4.3f}, {ex, 3.6f}});
}

// ===========================================================================
// Rows 2 and 3: the voice, from left to right
// ===========================================================================

void E340Editor::buildVoice()
{
  auto& P = content;
  auto* mo = section(P, "SECOND OSCILLATOR");
  {
    auto* wv = make<rnui::Choice>(*mo, ui, mWave, "Wave");
    auto* ky = make<rnui::SegmentSwitch>(*mo, ui, mKey, StringArray{"FIXED", "KEY"});
    auto* ra = knob(*mo, mRatio, "Ratio");
    auto* fi = knob(*mo, mFine, "Fine");
    auto* ph = knob(*mo, pm, "Phase Mod");
    auto* li = knob(*mo, fmLin, "Linear FM");
    auto* ri = knob(*mo, ring, "Ring");
    auto* xm = knob(*mo, xmod, "Cloud>Mod");
    auto* lv = knob(*mo, modLevel, "Level");
    wv->setTooltip("Lorenz: a chaotic system turning at the pitch. S&H Noise: one random value per cycle");
    ky->setTooltip("KEY: ratio to the note. FIXED: ratio to C3 (130.8 Hz), the same for all the keys");
    ra->setTooltip("Frequency, as a ratio");
    fi->setTooltip("In cents");
    ph->setTooltip("The second oscillator moves the phase of the eight others: metal, glass, skin");
    li->setTooltip("Linear FM through zero: with a large depth the oscillators turn back");
    ri->setTooltip("Multiplies the cloud by the second oscillator");
    xm->setTooltip("The cloud modulates the second oscillator in return: from here on, no two cycles are alike");
    lv->setTooltip("Second oscillator in the mix");
    mo->layout = [=](Section& s) {
      auto r = s.inner();
      auto l = r.removeFromLeft(104).reduced(3, 2);
      wv->setBounds(l.removeFromTop(40));
      ky->setBounds(l.withTrimmedTop(10).removeFromTop(26));
      across(r, {ra, fi, ph, li, ri, xm, lv});
    };
  }
  auto* lo = section(P, "LOOP");
  {
    auto* f = knob(*lo, fb, "Feedback");
    auto* t = knob(*lo, fbTone, "Tone");
    f->setTooltip("From the end of the voice (behind the gate and the body) back to the phases, through a saturating amplifier. "
                  "The envelope closes it: the loop dies with the sound");
    t->setTooltip("Low pass in the loop. Low: growls; high: noise");
    lo->layout = [=](Section& s) { across(s.inner(), {f, t}); };
  }
  auto* sp = section(P, "SPECTRUM");
  {
    auto* dc = knob(*sp, crush, "Decimate");
    auto* sh = knob(*sp, shift, "Shift");
    auto* sm = knob(*sp, shiftMix, "Shift Mix");
    auto* fo = knob(*sp, fold, "Fold");
    auto* sy = knob(*sp, symm, "Symmetry");
    dc->setTooltip("The converters of the module, at a lower rate and with fewer bits");
    sh->setTooltip("Frequency shifter: adds the same number of Hz to every partial, a harmonic cloud stops being one. In the loop "
                   "(Feedback), the spectrum climbs or falls without end");
    sm->setTooltip("Shifted / direct");
    fo->setTooltip("Wave folder");
    sy->setTooltip("Folds one side before the other: even harmonics");
    sp->layout = [=](Section& s) { across(s.inner(), {dc, sh, sm, fo, sy}); };
  }
  row(kRow2Y, kRow2H, {{mo, 6.3f}, {lo, 1.5f}, {sp, 3.6f}});

  auto* st = section(P, "STRIKE");
  {
    auto* ty = make<rnui::Choice>(*st, ui, stMode, "Type");
    auto* lv = knob(*st, stLevel, "Level");
    auto* de = knob(*st, stDecay, "Decay");
    auto* to = knob(*st, stTone, "Tone");
    auto* dr = knob(*st, stDrop, "Drop");
    auto* ch = knob(*st, stChaos, "Chaos");
    ty->setTooltip("What hits the body at the start of the note. Crackle: a logistic map, grains that never repeat. Scatter: a handful of gravel");
    lv->setTooltip("Level of the strike, behind the gate: always sharp, whatever the gate does");
    de->setTooltip("Length of the strike. Drop and Chaos last 2.5 times longer");
    to->setTooltip("Band of the strike; density of the grains in Crackle and Scatter");
    dr->setTooltip("The pitch starts this far from the note and falls on it");
    ch->setTooltip("Chaos added at the impact: the cloud is thrown apart and comes back together");
    st->layout = [=](Section& s) {
      auto r = s.inner();
      ty->setBounds(r.removeFromLeft(90).reduced(3, 2).removeFromTop(40));
      across(r, {lv, de, to, dr, ch});
    };
  }
  auto* ga = section(P, "LOW PASS GATE");
  {
    auto* mo_ = make<rnui::Choice>(*ga, ui, gMode, "Mode");
    auto* dv = knob(*ga, drive, "Drive");
    auto* op = knob(*ga, gOpen, "Open");
    auto* va = knob(*ga, gVac, "Vactrol");
    mo_->setTooltip("Both: the envelope opens the filter and the level together, as a vactrol does. VCA: the level alone. Low Pass: the filter alone");
    dv->setTooltip("Into the circuits in front of the gate. The loudness is mostly kept, the colour follows the playing");
    op->setTooltip("How far the filter opens when the envelope is up");
    va->setTooltip("Inertia of the photocell: 0 follows the envelope exactly, more rounds the attack and lets the sound die slowly, more slowly in the dark");
    ga->layout = [=](Section& s) {
      auto r = s.inner();
      mo_->setBounds(r.removeFromLeft(84).reduced(3, 2).removeFromTop(40));
      across(r, {dv, op, va});
    };
  }
  auto* bo = section(P, "BODY");
  {
    auto* sh = make<rnui::Choice>(*bo, ui, bShape, "Shape");
    auto* mx = knob(*bo, bMix, "Mix");
    auto* tu = knob(*bo, bTune, "Tune");
    auto* de = knob(*bo, bDecay, "Decay");
    auto* da = knob(*bo, bDamp, "Damp");
    sh->setTooltip("Eight resonances behind the gate. Cloud: on the frequencies of the oscillators themselves, they follow Spread and its law");
    mx->setTooltip("Gate / body");
    tu->setTooltip("Transposes the body against the note");
    de->setTooltip("Time to fall by 60 dB");
    da->setTooltip("The higher resonances die sooner: 0 metal, 100 wood");
    bo->layout = [=](Section& s) {
      auto r = s.inner();
      sh->setBounds(r.removeFromLeft(92).reduced(3, 2).removeFromTop(40));
      across(r, {mx, tu, de, da});
    };
  }
  auto* out = section(P, "DIST  >  OUTPUT");
  {
    auto* d = knob(*out, distortion, "Distortion");
    auto* o = knob(*out, output, "Output");
    auto* mt = make<rnui::Meter>(*out, ui);
    meter = mt;
    d->setTooltip("The Evolver's distortion (evoPlugin) with its noise gate. 0 = off, 1 = gate only");
    o->setTooltip("Output level, after everything: a volume, not a drive");
    out->layout = [=](Section& s) {
      auto r = s.inner();
      mt->setBounds(r.removeFromRight(14).reduced(0, 4));
      r.removeFromRight(2);
      across(r, {d, o});
    };
  }
  row(kRow3Y, kRow3H, {{st, 4.1f}, {ga, 2.7f}, {bo, 3.3f}, {out, 1.65f}});
}

// ===========================================================================
// Row 4: envelopes, movement, matrix, tuning
// ===========================================================================

void E340Editor::buildMods()
{
  auto& P = content;
  auto env = [this, &P](const String& title, int base, std::function<float()> live, bool withVel) {
    auto* e = section(P, title);
    auto* g = make<rnui::EnvGraph>(*e, ui, base, std::move(live));
    graphs.push_back(g);
    auto* lp = make<rnui::SegmentSwitch>(*e, ui, base + 4, StringArray{"ONCE", "LOOP"});
    auto* a = knob(*e, base, "A");
    auto* d = knob(*e, base + 1, "D");
    auto* s_ = knob(*e, base + 2, "S");
    auto* r_ = knob(*e, base + 3, "R");
    auto* v = withVel ? knob(*e, velAmp, "Vel") : nullptr;
    a->setTooltip("Attack, from 0.2 ms");
    d->setTooltip("Decay");
    s_->setTooltip("Sustain");
    r_->setTooltip("Release");
    if (v != nullptr) v->setTooltip("Velocity > level of the voice and of the strike");
    lp->setTooltip("LOOP: attack and decay start again while the key is held. Short times: a third oscillator");
    e->layout = [=](Section& s) {
      auto r = s.inner();
      auto l = r.removeFromLeft(74).reduced(1, 0);
      lp->setBounds(l.removeFromBottom(26));
      g->setBounds(l.withTrimmedBottom(4));
      across(r, withVel ? std::vector<Component*>{a, d, s_, r_, v} : std::vector<Component*>{a, d, s_, r_});
    };
    return e;
  };
  auto* e1 = env("ENVELOPE 1  >  GATE", e1a, [this] { return ui.live.envelope.load(std::memory_order_relaxed); }, true);
  auto* e2 = env("ENVELOPE 2  >  MATRIX", e2a, [this] { return ui.live.voices.load() > 0 ? ui.live.src[kSrcEnv2].load(std::memory_order_relaxed) : 0.f; }, false);

  auto* mv = section(P, "MOVEMENT");
  {
    auto* r1 = knob(*mv, l1Rate, "LFO 1");
    auto* s1 = make<rnui::Choice>(*mv, ui, l1Shape, "Shape");
    auto* y1 = make<rnui::Choice>(*mv, ui, l1Sync, "Sync");
    auto* r2 = knob(*mv, l2Rate, "LFO 2");
    auto* s2 = make<rnui::Choice>(*mv, ui, l2Shape, "Shape");
    auto* y2 = make<rnui::Choice>(*mv, ui, l2Sync, "Sync");
    auto* ora = knob(*mv, oRate, "Orbit");
    auto* ore = knob(*mv, oRegime, "Regime");
    for (auto* k : {r1, r2}) k->setTooltip("Rate, when Sync is Free");
    for (auto* k : {y1, y2}) k->setTooltip("Period in time with the host");
    ora->setTooltip("A Lorenz system, struck again by every note: two sources of the matrix, X and Z. Rate of its turns, up to 400 Hz");
    ore->setTooltip("Under 55 %: it spirals into rest, a wobble that dies. Above: it never rests and never repeats");
    mv->layout = [=](Section& s) {
      auto r = s.inner();
      const int h = r.getHeight() / 3;
      auto lfo = [&](Component* k, Component* a, Component* b) {
        auto q = r.removeFromTop(h);
        k->setBounds(q.removeFromLeft(58));
        a->setBounds(q.removeFromLeft(q.getWidth() / 2).reduced(1, 6).withHeight(38));
        b->setBounds(q.reduced(1, 6).withHeight(38));
      };
      lfo(r1, s1, y1);
      lfo(r2, s2, y2);
      across(r, {ora, ore});
    };
  }
  auto* mx = section(P, "MODULATION MATRIX  -  NOTE BY NOTE IN MPE");
  {
    auto* m = make<rnui::ModMatrixView>(*mx, ui);
    matrix = m;
    m->setTooltip("Drag a cell up / down (Shift: fine), double-click: clear, right-click: values. VCA: + opens, - closes. HOLD: the "
                  "controller keeps a struck note alive without making the strike louder. Breath and foot count once they have sent something");
    mx->layout = [m](Section& s) { m->setBounds(s.inner().reduced(2, 0)); };
  }
  auto* tn = section(P, "TUNING  /  ENGINE");
  {
    auto* tb = make<rnui::TuningBox>(*tn, proc, ui);
    tuningBox = tb;
    auto* dg = make<rnui::DistGraph>(*tn, ui);
    graphs.push_back(dg);
    auto* os = make<rnui::SegmentSwitch>(*tn, ui, oversampling, StringArray{"1X", "2X", "4X"}, "Oversampling");
    os->setTooltip("Rate of the whole voice. 1X halves the CPU (aliases in extreme patches), 4X doubles it. The presets do not change it");
    tn->layout = [=](Section& s) {
      auto r = s.inner();
      tb->setBounds(r.removeFromTop(88));
      os->setBounds(r.removeFromTop(40).reduced(2, 0));
      r.removeFromTop(4);
      dg->setBounds(r);
    };
  }
  row(kRow4Y, kRow4H, {{e1, 2.75f}, {mv, 1.75f}, {mx, 5.6f}, {tn, 1.6f}});
  auto b = e1->getBounds();
  e1->setBounds(b.removeFromTop(kRow4H / 2 - 2));
  b.removeFromTop(0);
  e2->setBounds(b);
}
