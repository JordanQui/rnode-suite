#include "PluginEditor.h"

#include "dsp/Synths.h"

using namespace juce;
using namespace evry;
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
  const float width = float(EvryEditor::kW - 2 * kCheek - 8);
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

void EvryEditor::Panel::paint(Graphics& g)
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
  g.drawText("EVRY-1", kCheek + 12, 24, 170, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("MPE SYNTH POOL", kCheek + 48, 63, 140, 12, Justification::left);
  g.setFont(FontOptions(8.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("STUDIO  SUPERCOLLIDER", kCheek + 48, 76, 140, 11, Justification::left);

  // header separator
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

EvryEditor::EvryEditor(EvryProcessor& p)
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
  keyboard.setOctaveForMiddleC(4); // C4 = MIDI 60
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

EvryEditor::~EvryEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void EvryEditor::paint(Graphics& g) { g.fillAll(Colours::black); }

void EvryEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void EvryEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String EvryEditor::idleLine2() const
{
  const int e = ui.geti(evry::synth);
  const int note = ui.live.note.load();
  static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  String line = String(synthSpec(e).name).toUpperCase();
  if (note >= 0) line << "  KEY " << names[note % 12] << String(note / 12 - 1);
  line << "  " << String(ui.live.voices.load()) << " VOICES";
  return line;
}

void EvryEditor::engineChanged(int e)
{
  const auto& spec = synthSpec(e);
  if (synthSection != nullptr)
  {
    synthSection->title = "SYNTH  -  " + String(spec.group).toUpperCase() + "  /  " + String(spec.def);
    synthSection->repaint();
  }
  if (hint != nullptr)
    hint->setText(String(spec.hint) + (spec.wheel ? "   (CC1 = wheel)" : "   (CC1 = slide)"), dontSendNotification);
  if (ctrl1Knob != nullptr) ctrl1Knob->setAlpha(spec.usesCtrl1 ? 1.f : 0.35f);
  if (ctrl2Knob != nullptr) ctrl2Knob->setAlpha(spec.usesCtrl2 ? 1.f : 0.35f);
  if (engineMenu != nullptr) engineMenu->refresh();
  shownEngine = e;
}

void EvryEditor::refreshNow()
{
  engineChanged(ui.geti(evry::synth));
  for (auto* k : knobs) k->refresh();
  for (auto* f : faders) f->refresh();
  if (tuningBox != nullptr) tuningBox->refresh();
  if (playMeters != nullptr) playMeters->tick();
  if (meter != nullptr) meter->tick();
  for (auto* gr : graphs) gr->repaint();
}

String EvryEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void EvryEditor::refreshPresetList()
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

void EvryEditor::savePresetDialog()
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

void EvryEditor::replacePreset()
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

void EvryEditor::initSound()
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

void EvryEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void EvryEditor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.getCurrentProgram() != shownProgram)
  {
    refreshPresetList();
    showText("PROGRAM " + programLabel(shownProgram), proc.presets.nameOf(shownProgram).toUpperCase());
  }
  const int e = ui.geti(evry::synth);
  if (e != shownEngine) engineChanged(e);
  for (auto* k : knobs)
    if (k->isShowing()) k->refresh();
  for (auto* f : faders)
    if (f->isShowing()) f->refresh();
  for (auto* gr : graphs)
    if (gr->isShowing()) gr->repaint();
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

void EvryEditor::buildHeader()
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

  // playing: MPE or standard keyboard, bends, voices, tune
  auto* kb = section(content, "PLAY");
  const int kx = px + 286;
  kb->setBounds(kx, 4, kW - kCheek - 4 - kx, kHeaderH - 6);
  auto* km = make<rnui::Choice>(*kb, ui, keyMode, "Keyboard");
  auto* mb = knob(*kb, mpeBendRange, "MPE Bend");
  auto* br = knob(*kb, bendRange, "Bend");
  auto* nv = knob(*kb, ParamId::voices, "Voices");
  auto* tu = knob(*kb, evry::tune, "Tune");
  km->setTooltip("Auto (default): channel 1 = standard keyboard (polyphonic, velocity = starting pressure, poly "
                 "aftertouch), channels 2..16 = MPE notes (one note per channel, pressure / slide / bend per note), "
                 "both at once: no switch needed in Live. MPE: every channel one note, like the studio. Standard: "
                 "every channel polyphonic");
  mb->setTooltip("Per note pitch bend range in MPE (the studio: +-48 semitones, the Seaboard)");
  br->setTooltip("Bend range of the master channel in MPE, of every note on a standard keyboard");
  nv->setTooltip("Polyphony: the oldest note fades out beyond this");
  tu->setTooltip("Transposition of every synth");
  kb->layout = [=](Section& s) {
    auto r = s.inner();
    km->setBounds(r.removeFromLeft(92).reduced(3, 6));
    auto kn = [&](Component* c) { c->setBounds(r.removeFromLeft(56)); };
    kn(mb);
    kn(br);
    kn(nv);
    kn(tu);
  };
  kb->resized();
}

// ===========================================================================
// Row 1: engine, its faders, distortion + output. Row 2: playing, strip, EQ,
// tuning.
// ===========================================================================

void EvryEditor::buildPanel()
{
  auto& P = content;

  // --- row 1 -------------------------------------------------------------------
  auto* sy = section(P, "SYNTH");
  synthSection = sy;
  {
    auto* menu = make<rnui::EngineMenu>(*sy, proc, ui);
    engineMenu = menu;
    auto* h = make<Label>(*sy);
    hint = h;
    h->setFont(rnui::uiFont(11.f));
    h->setColour(Label::textColourId, rnui::col::dim);
    h->setJustificationType(Justification::centredLeft);
    auto* c1 = knob(*sy, ctrl1, "Ctrl 1");
    auto* c2 = knob(*sy, ctrl2, "Ctrl 2");
    auto* rl = knob(*sy, release, "Release");
    ctrl1Knob = c1;
    ctrl2Knob = c2;
    c1->setTooltip("ctrl1 of the SynthDef: a fixed setting of the patch (resonance, ratio, sub level, position...). "
                   "Choosing a synth brings it back to its SynthDef default. Dimmed when the synth ignores it");
    c2->setTooltip("ctrl2 of the SynthDef (only the Oregonator synths use it: initial x of the map)");
    rl->setTooltip("Scales the release (rls) of the SynthDef: x1 = the studio");
    sy->layout = [menu, h, c1, c2, rl](Section& s) {
      auto r = s.inner();
      menu->setBounds(r.removeFromTop(28).reduced(2, 0));
      h->setBounds(r.removeFromTop(26));
      r.removeFromTop(4);
      across(r.removeFromTop(96), {c1, c2, rl});
    };
  }

  auto* ex = section(P, "EXPRESSION");
  {
    auto* pc = knob(*ex, pressCurve, "Press Curve");
    auto* sc = knob(*ex, slideCurve, "Slide Curve");
    auto* vp = knob(*ex, velPress, "Vel>Press");
    auto* sp = knob(*ex, spread, "Spread");
    auto* pm = make<rnui::PlayMeters>(*ex, ui);
    playMeters = pm;
    pc->setTooltip("Pressure (amp of the SynthDefs: volume + timbre). + = reaches the top sooner, Linear = studio");
    sc->setTooltip("Slide (CC74, mod of the SynthDefs). + = more sensitive at the start, Linear = studio");
    vp->setTooltip("Velocity as the starting pressure (the studio: amp = vel / 127 until the first aftertouch)");
    sp->setTooltip("Random position of each note in the stereo field (the studio's ~mpeNotePanSpread)");
    ex->layout = [pc, sc, vp, sp, pm](Section& s) {
      auto r = s.inner();
      across(r.removeFromTop(92), {pc, sc, vp, sp});
      r.removeFromTop(6);
      pm->setBounds(r.reduced(4, 0));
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
    d->setTooltip("The Evolver's distortion (evoPlugin): tanh up to +40 dB, anti-aliased, with its fast noise gate. "
                  "On every note after its VCA. 0 = off, 1 = gate only");
    f->setTooltip("Output level");
    auto* an = knob(*out, analog, "Analog");
    an->setTooltip("Analog character (evoPlugin): tolerances between the voices (tuning, envelope times, gain), VCO "
                   "jitter, OTA VCA, A/D front end of the distortion, output stage colour. 50 = nominal, 0 = ideal "
                   "(the studio to the sample), 100 = worn (default)");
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
  row(kRow1Y, kRow1H, {{sy, 4.2f}, {ex, 4.6f}, {out, 2.6f}});

  // --- row 2: the mpeStrip ------------------------------------------------------
  auto* st = section(P, "STRIP  -  CHORUS / HAAS / PAN");
  {
    auto* cm = knob(*st, chorusMix, "Chorus");
    auto* cd = knob(*st, chorusDepth, "Depth");
    auto* cf = knob(*st, chorusFb, "Fdbk");
    auto* hm = knob(*st, haasMix, "Haas");
    auto* hd = knob(*st, haasDelay, "Delay");
    auto* hf = knob(*st, haasFreq, "X-Freq");
    auto* pn = knob(*st, evry::pan, "Pan");
    cm->setTooltip("Chorus of the mpeStrip: two delays (0.23 / 0.27 Hz), equal power with the dry sound");
    cd->setTooltip("Chorus depth (the studio: 1 %)");
    cf->setTooltip("Chorus feedback into the delays");
    hm->setTooltip("Haas: above the crossover the right side is delayed (equal power with the dry sound)");
    hd->setTooltip("Haas delay");
    hf->setTooltip("Haas crossover: the lows below stay in place");
    pn->setTooltip("Moves the stereo field (the spread of the notes is kept)");
    st->layout = [=](Section& s) {
      auto r = s.inner();
      const int h = r.getHeight() / 2;
      across(r.removeFromTop(h), {cm, cd, cf, pn});
      across(r, {hm, hd, hf, nullptr});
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
      static_cast<rnui::Knob*>(grid[size_t(b)])->setTooltip(String(names[b]) + " gain (-24 .. +18 dB)");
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

  auto* tn = section(P, "TUNING");
  {
    auto* tb = make<rnui::TuningBox>(*tn, proc, ui);
    tuningBox = tb;
    tn->layout = [tb](Section& s) { tb->setBounds(s.inner()); };
  }
  row(kRow2Y, kRow2H, {{st, 3.4f}, {eq, 5.6f}, {tn, 2.4f}});

  engineChanged(ui.geti(evry::synth));
  for (auto& c : owned)
    if (auto* s = dynamic_cast<Section*>(c.get())) s->resized();
}
