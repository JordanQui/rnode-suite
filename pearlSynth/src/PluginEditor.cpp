#include "PluginEditor.h"

#include "dsp/Voice.h"

using namespace juce;
using namespace prl;
using rnui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kRow1Y = 104, kRow1H = 304;
constexpr int kRow2Y = kRow1Y + kRow1H, kRow2H = 214;
constexpr int kKeysY = kRow2Y + kRow2H + 6;

// sections of one row share the width according to their weight
void row(int y, int h, const std::vector<std::pair<Section*, float>>& secs)
{
  float total = 0.f;
  for (auto& [s, w] : secs) total += w;
  const float width = float(PearlEditor::kW - 2 * kCheek - 8);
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

void PearlEditor::Panel::paint(Graphics& g)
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
  g.drawText("PRL-1", kCheek + 12, 24, 160, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("DRUM SYNTH VOICE", kCheek + 48, 63, 140, 12, Justification::left);
  g.setFont(FontOptions(8.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("SY-1 CIRCUIT MODEL", kCheek + 48, 76, 140, 11, Justification::left);

  // header separator
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

PearlEditor::PearlEditor(PearlProcessor& p)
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
  keyboard.setOctaveForMiddleC(4); // C4 = MIDI 60, like the display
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

PearlEditor::~PearlEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void PearlEditor::paint(Graphics& g) { g.fillAll(Colours::black); }

void PearlEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void PearlEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String PearlEditor::idleLine2() const
{
  const int m = ui.geti(prl::mode);
  const int note = ui.live.note.load();
  const float hz = ui.live.pitchHz.load();
  static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  String keyText = note >= 0 ? String(names[note % 12]) + String(note / 12 - 1) : String("--");
  return "MODE " + String(prl::modeSpec(m).name) + "  KEY " + keyText + "  " + String(hz, hz < 100.f ? 1 : 0) + " Hz";
}

void PearlEditor::refreshNow()
{
  for (auto* k : knobs) k->refresh();
  for (auto* f : faders) f->refresh();
  if (tuningBox != nullptr) tuningBox->refresh();
  for (auto* gr : graphs) gr->repaint();
}

String PearlEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void PearlEditor::refreshPresetList()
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

void PearlEditor::savePresetDialog()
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

void PearlEditor::replacePreset()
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

void PearlEditor::initSound()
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

void PearlEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void PearlEditor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.getCurrentProgram() != shownProgram)
  {
    refreshPresetList();
    showText("PROGRAM " + programLabel(shownProgram), proc.presets.nameOf(shownProgram).toUpperCase());
  }
  const int m = ui.geti(prl::mode);
  if (m != shownMode)
  {
    if (shownMode >= 0) showText("OSC MODE " + String(prl::modeSpec(m).name), prl::modeSpec(m).hint);
    shownMode = m;
  }
  for (auto* k : knobs)
    if (k->isShowing()) k->refresh();
  for (auto* f : faders)
    if (f->isShowing()) f->refresh();
  for (auto* gr : graphs)
    if (gr->isShowing()) gr->repaint();
  if (trigger != nullptr) trigger->tick();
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
// Header: LED display, programs, keyboard assignment
// ===========================================================================

void PearlEditor::buildHeader()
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

  // keyboard assignment: what the original (trigger pads) did not need
  auto* kb = section(content, "KEYBOARD");
  const int kx = px + 286;
  kb->setBounds(kx, 4, kW - kCheek - 4 - kx, kHeaderH - 6);
  auto* kt = knob(*kb, keyTrack, "Key Track");
  auto* gl = knob(*kb, glide, "Glide");
  auto* em = make<rnui::Choice>(*kb, ui, envMode, "Env");
  auto* br = knob(*kb, bendRange, "Bend");
  auto* wl = knob(*kb, wheelLfo, "Wheel>LFO");
  auto* lr = make<rnui::Toggle>(*kb, ui, lfoRetrig, "LFO Sync");
  kt->setTooltip("How much the keys move the TUNE CV (0 % = fixed pitch, like the hardware)");
  em->setTooltip("Trigger: EG2 is a one-shot (original). Gate: EG2 holds while the key is down");
  wl->setTooltip("Mod wheel adds LFO depth");
  lr->setTooltip("Restart the LFO on each hit");
  kb->layout = [=](Section& s) {
    auto r = s.inner();
    auto kn = [&](Component* c) { c->setBounds(r.removeFromLeft(58)); };
    kn(kt);
    kn(gl);
    em->setBounds(r.removeFromLeft(84).reduced(3, 6));
    kn(br);
    kn(wl);
    lr->setBounds(r.reduced(2, 10));
  };
  kb->resized();
}

// ===========================================================================
// The SY-1 channel: OSC MODE, VCO/VCF/VCA, SWEEP, LFO + S&H, OUTPUT, then the
// live displays, the inside of the box (trimmers / mods) and the tuning.
// ===========================================================================

void PearlEditor::buildPanel()
{
  auto& P = content;

  // --- row 1: the front panel of a channel -------------------------------------
  auto* om = section(P, "OSC MODE");
  {
    auto* sel = make<rnui::ModeSelector>(*om, ui);
    auto* trig = make<rnui::TriggerPad>(*om, ui);
    trigger = trig;
    trig->onHit = [this] { proc.triggerFromUi(); };
    trig->setTooltip("Strikes the voice at full strength, at the last key");
    auto* dia = make<rnui::ModeDiagram>(*om, ui);
    graphs.push_back(dia);
    om->layout = [sel, trig, dia](Section& s) {
      auto r = s.inner();
      dia->setBounds(r.removeFromBottom(92).reduced(2, 0));
      r.removeFromBottom(6);
      trig->setBounds(r.removeFromBottom(28).withSizeKeepingCentre(150, 28));
      r.removeFromBottom(4);
      sel->setBounds(r.withSizeKeepingCentre(std::min(r.getWidth(), 190), r.getHeight()));
    };
  }

  auto* vco = section(P, "VCO  /  VCF  /  VCA");
  {
    auto* tu = fader(*vco, tune, "Tune");
    auto* de = fader(*vco, decay, "Decay");
    auto* wi = fader(*vco, width, "Width");
    tu->setTooltip("Both VCOs over 8 octaves; also opens the VCF and shortens the decay. Shift = fine");
    de->setTooltip("EG2 discharge (VCA, VCF via WIDTH): 6 ms .. 2.6 s to -40 dB at full hit, shorter when tuned higher or hit softer");
    wi->setTooltip("EG2 > VCF amount: opens the two poles and spreads them apart");
    vco->layout = [=](Section& s) { across(s.inner(), {tu, de, wi}); };
  }

  auto* sw = section(P, "SWEEP  EG1");
  {
    auto* sp = fader(*sw, sweepSpeed, "Speed");
    auto* ra = fader(*sw, sweepRange, "Range");
    auto* dir = make<rnui::SegmentSwitch>(*sw, ui, sweepDir, StringArray{"UP", "OFF", "DOWN"});
    sp->setTooltip("EG1 speed: how fast the pitch sweep returns (independent of the hit strength)");
    ra->setTooltip("EG1 amount: up to 4.5 octaves on the VCOs (and half of it on the VCF)");
    dir->setTooltip("DOWN: starts high and falls (kicks, toms, beeyoo). UP: starts low and rises");
    sw->layout = [=](Section& s) {
      auto r = s.inner();
      dir->setBounds(r.removeFromBottom(30).reduced(4, 2));
      r.removeFromBottom(4);
      across(r, {sp, ra});
    };
  }

  auto* lf = section(P, "LFO  /  S&H");
  {
    auto* sp = fader(*lf, lfoSpeed, "Speed");
    auto* de = fader(*lf, lfoDepth, "Depth");
    auto* wv = make<rnui::SegmentSwitch>(*lf, ui, lfoWave, StringArray{"SQR", "OFF", "TRI"});
    auto* sh = make<rnui::SegmentSwitch>(*lf, ui, sampleHold, StringArray{"OFF", "ON"}, "S&H");
    sp->setTooltip("0.4 .. 50 Hz. Also clocks the S&H (even with the LFO wave off)");
    de->setTooltip("LFO amount on the VCOs (and the VCF)");
    sh->setTooltip("Sample & hold: random steps (sampled noise) at the LFO rate on the pitch");
    lf->layout = [=](Section& s) {
      auto r = s.inner();
      wv->setBounds(r.removeFromBottom(30).reduced(4, 2));
      r.removeFromBottom(4);
      auto right = r.removeFromRight(r.getWidth() / 3);
      sh->setBounds(right.withSizeKeepingCentre(right.getWidth() - 4, 44));
      across(r, {sp, de});
    };
  }

  // the Evolver's distortion + gate, then the level (same order as the Evolver)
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
    f->setTooltip("Channel output level (after the distortion: a volume, not a drive)");
    out->layout = [d, dg, f, mt](Section& s) {
      auto r = s.inner();
      mt->setBounds(r.removeFromRight(14).reduced(0, 16));
      f->setBounds(r.removeFromRight(70));
      r.removeFromRight(4);
      d->setBounds(r.removeFromTop(96));
      r.removeFromTop(6);
      dg->setBounds(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), r.getWidth() + 18)));
    };
  }
  row(kRow1Y, kRow1H, {{om, 2.6f}, {vco, 2.4f}, {sw, 1.85f}, {lf, 2.2f}, {out, 1.95f}});

  // --- row 2: live displays, the inside of the box, tuning -----------------------
  auto* vg = section(P, "VCF  POLE SPREADING  (LIVE)");
  {
    auto* g = make<rnui::VcfGraph>(*vg, ui);
    graphs.push_back(g);
    vg->layout = [=](Section& s) { g->setBounds(s.inner()); };
  }
  auto* eg = section(P, "EG2 DYNAMIC  /  EG1 SWEEP");
  {
    auto* g = make<rnui::EnvGraph>(*eg, ui);
    graphs.push_back(g);
    eg->layout = [=](Section& s) { g->setBounds(s.inner()); };
  }
  auto* in = section(P, "INSIDE  -  TRIMMERS & MODS");
  {
    std::vector<Component*> items = {
      knob(*in, osc2Offset, "Osc2 Offset"), knob(*in, fmDepth, "FM Depth"), knob(*in, cmos, "CMOS Bias"),
      knob(*in, spread, "Pole Spread"),     knob(*in, resonance, "Res (mod)"), knob(*in, drive, "VCF Drive"),
      knob(*in, drift, "Drift"),            knob(*in, vintage, "Vintage Trk"), knob(*in, noiseBlend, "Noise>VCA"),
      knob(*in, shLevel, "S&H Level"),      knob(*in, velSens, "Vel Sens"),    make<rnui::Toggle>(*in, ui, oscReset, "Osc Rst")};
    static const char* tips[] = {
      "Trimmer: VCO 2 tuning against VCO 1 (FM ratio in modes B / E)",
      "FM depth of VCO 1 on VCO 2 (modes B, E). 50 % = factory",
      "4069 bias defect and buffer drive (transistor level CD4069UB): 0 = ideal triangle, 25 % = the hardware, 100 % = over the top",
      "Distance of the two VCF poles. 50 % = factory (4:1, CV ratio 2.13:1). 0 = plain 2-pole",
      "Resonance mod (the original has none)",
      "Level into the VCF transistor pairs: more = rounder, saturated",
      "Thermal drift: room and junction temperatures (the octave itself moves), offsets, per-hit variation",
      "Expo converters: V/oct mistrim (FM ratio moves along the keyboard), emitter resistance and comparator delay (flat top, squashed FM), supply sag chirp",
      "Noise straight into the VCA, unfiltered (snares with one voice)",
      "Range of the random pitch steps of the S&H",
      "How much the key velocity sets the hit strength (EG2 level: loudness, length through the VCA threshold, mode D sweep)",
      "Classic mod: the trigger resets the VCO capacitors (same attack on every hit)"};
    for (size_t i = 0; i < items.size(); ++i)
      if (auto* t = dynamic_cast<SettableTooltipClient*>(items[i])) t->setTooltip(tips[i]);
    in->layout = [items](Section& s) {
      auto r = s.inner();
      const int h = r.getHeight() / 2;
      across(r.removeFromTop(h), {items.begin(), items.begin() + 6});
      auto bottom = r;
      across(bottom, {items.begin() + 6, items.end()});
      items.back()->setBounds(items.back()->getBounds().withSizeKeepingCentre(items.back()->getWidth(), 24));
    };
  }
  auto* tn = section(P, "TUNING / ENGINE");
  {
    auto* tb = make<rnui::TuningBox>(*tn, proc, ui);
    tuningBox = tb;
    auto* os = make<rnui::Choice>(*tn, ui, oversampling, "Oversampling");
    os->setTooltip("Engine oversampling: 4x = cleanest FM and sweeps (default), 1x = lightest");
    tn->layout = [tb, os](Section& s) {
      auto r = s.inner();
      os->setBounds(r.removeFromBottom(40).reduced(2, 0));
      tb->setBounds(r);
    };
  }
  row(kRow2Y, kRow2H, {{vg, 2.9f}, {eg, 2.3f}, {in, 4.9f}, {tn, 1.9f}});

  for (auto& c : owned)
    if (auto* s = dynamic_cast<Section*>(c.get())) s->resized();
}
