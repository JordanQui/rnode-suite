#include "PluginEditor.h"

using namespace juce;
using namespace ppg;
using gui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kBodyX = kCheek + 4;
constexpr int kBodyW = PpgEditor::kW - 2 * kBodyX;
constexpr int kKeysY = 812;

// n columns x rows grid inside a section; null = empty slot
void grid(Section& s, const std::vector<Component*>& items, int cols, int rows, Rectangle<int> r = {})
{
  if (r.isEmpty()) r = s.inner();
  const float cw = float(r.getWidth()) / float(cols), rh = float(r.getHeight()) / float(rows);
  for (size_t i = 0; i < items.size(); ++i)
    if (items[i] != nullptr)
    {
      const int c = int(i) % cols, w = int(i) / cols;
      items[i]->setBounds(Rectangle<int>(r.getX() + int(float(c) * cw), r.getY() + int(float(w) * rh), int(cw), int(rh))
                              .reduced(2, 1));
    }
}

// sections of a row share the width by weight
void row(int x, int y, int w, int h, const std::vector<std::pair<Section*, float>>& secs)
{
  float total = 0.f;
  for (auto& [s, c] : secs) total += c;
  float px = float(x);
  for (auto& [s, c] : secs)
  {
    const float sw = float(w) * c / total;
    s->setBounds(int(px), y, int(sw) - 3, h - 3);
    px += sw;
  }
}

// a column of choices stacked in a section, the rest of the area returned
Rectangle<int> choiceColumn(Rectangle<int> r, const std::vector<Component*>& items, int width)
{
  auto col = r.removeFromLeft(width);
  const int h = col.getHeight() / int(items.size());
  for (auto* c : items) c->setBounds(col.removeFromTop(h).reduced(3, 2));
  return r;
}
} // namespace

// ===========================================================================

void PpgEditor::Panel::paint(Graphics& g)
{
  using namespace gui;
  const int w = getWidth(), h = getHeight();
  g.fillAll(col::bg);
  // soft pink glow behind the header, violet in the far corner (RNODE look)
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
  g.drawText("WAVE", kCheek + 12, 24, 180, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("PPG 2.x WAVETABLE", kCheek + 48, 63, 150, 12, Justification::left);

  // header separator
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH + 2), float(w - 2 * kCheek), 1.f);

  // output meter
  const auto m = Rectangle<float>(float(w - kCheek - 20), 16.f, 6.f, 70.f);
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(m.expanded(2.f), 3.f);
  const float lvl = jlimit(0.f, 1.f, (20.f * std::log10(std::max(meter, 1e-5f)) + 48.f) / 48.f);
  if (lvl > 0.f)
  {
    const auto bar = m.withTop(m.getBottom() - lvl * m.getHeight());
    g.setColour((meter > 0.89f ? Colours::white : col::accent).withAlpha(0.25f));
    g.fillRoundedRectangle(bar.expanded(2.f, 0.f), 3.f);
    g.setColour(meter > 0.89f ? Colours::white : col::accent);
    g.fillRoundedRectangle(bar, 2.f);
  }
}

// ===========================================================================

PpgEditor::PpgEditor(PpgProcessor& p)
    : AudioProcessorEditor(p), proc(p), ui{p, nullptr},
      keyboard(p.keyboardState, MidiKeyboardComponent::horizontalKeyboard), tuningPopup(ui)
{
  setLookAndFeel(&look);
  ui.show = [this](const String& a, const String& b) { showText(a, b); };

  addAndMakeVisible(content);
  content.setBounds(0, 0, kW, kH);

  buildHeader();
  buildRow1(104, 228);
  buildRow2(334, 150);
  buildRow3(486, 150);
  buildRow4(638, 172);

  keyboard.setAvailableRange(24, 96);
  keyboard.setOctaveForMiddleC(4);
  keyboard.setKeyWidth(float(kW - 2 * kCheek - 8) / 43.f);
  keyboard.setColour(MidiKeyboardComponent::whiteNoteColourId, Colour(0xff1a1a22));
  keyboard.setColour(MidiKeyboardComponent::blackNoteColourId, Colour(0xff08080b));
  keyboard.setColour(MidiKeyboardComponent::keySeparatorLineColourId, Colour(0xff2a2a36));
  keyboard.setColour(MidiKeyboardComponent::shadowColourId, Colours::transparentBlack);
  keyboard.setColour(MidiKeyboardComponent::textLabelColourId, gui::col::dim);
  keyboard.setColour(MidiKeyboardComponent::keyDownOverlayColourId, gui::col::accent);
  keyboard.setColour(MidiKeyboardComponent::mouseOverKeyOverlayColourId, gui::col::accent.withAlpha(0.3f));
  content.addAndMakeVisible(keyboard);
  keyboard.setBounds(kCheek + 4, kKeysY, kW - 2 * kCheek - 8, kH - kKeysY - 6);

  content.addChildComponent(tuningPopup);
  tuningPopup.setBounds(0, 0, kW, kH);
  content.addChildComponent(dialog);
  dialog.setBounds(0, 0, kW, kH);

  setResizable(true, true);
  setResizeLimits(int(kW * 0.55), int(kH * 0.55), int(kW * 1.6), int(kH * 1.6));
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kW) / double(kH));
  setSize(int(kW * 0.9), int(kH * 0.9));
  lastTouch = 0;
  display.setText(proc.getProgramName(proc.getCurrentProgram()).toUpperCase(), idleLine2());
  timerCallback();
  startTimerHz(30);
}

PpgEditor::~PpgEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void PpgEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void PpgEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String PpgEditor::idleLine2() const
{
  const auto* b = proc.currentBank();
  String l = b != nullptr ? String(b->name) : String("-");
  const int arp = proc.live().arpNote.load(std::memory_order_relaxed);
  if (arp >= 0) l += "  ARP " + String(noteName(arp));
  return l;
}

// ===========================================================================
// Header
// ===========================================================================

void PpgEditor::buildHeader()
{
  content.addAndMakeVisible(display);
  display.live = &proc.live();
  display.setBounds(kCheek + 200, 12, 236, 72);

  programBox.onChange = [this] {
    const int id = programBox.getSelectedId();
    if (id > 0 && id - 1 != proc.getCurrentProgram()) proc.loadProgram(id - 1);
  };
  prevBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadProgram((proc.getCurrentProgram() + n - 1) % n);
  };
  nextBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadProgram((proc.getCurrentProgram() + 1) % n);
  };
  initBtn.onClick = [this] { initSound(); };
  saveBtn.onClick = [this] { savePresetDialog(); };
  replaceBtn.onClick = [this] { replacePreset(); };
  delBtn.onClick = [this] { deletePresetDialog(); };
  for (Component* c : {static_cast<Component*>(&programBox), static_cast<Component*>(&prevBtn),
                       static_cast<Component*>(&nextBtn), static_cast<Component*>(&initBtn),
                       static_cast<Component*>(&saveBtn), static_cast<Component*>(&replaceBtn),
                       static_cast<Component*>(&delBtn)})
    content.addAndMakeVisible(*c);
  programBox.setBounds(kCheek + 444, 16, 282, 26);
  prevBtn.setBounds(kCheek + 444, 50, 30, 26);
  nextBtn.setBounds(kCheek + 477, 50, 30, 26);
  initBtn.setBounds(kCheek + 510, 50, 44, 26);
  saveBtn.setBounds(kCheek + 557, 50, 62, 26);
  replaceBtn.setBounds(kCheek + 622, 50, 66, 26);
  delBtn.setBounds(kCheek + 691, 50, 35, 26);
  initBtn.setTooltip("Reset every parameter to the default sound");
  saveBtn.setTooltip("Save the current sound (parameters, matrix, imported table, Scala scale) under a new name");
  replaceBtn.setTooltip("Overwrite the selected user preset with the current sound (lit when the sound was modified)");
  delBtn.setTooltip("Move the selected user preset to the trash");
  refreshPresetList();

  auto* analog = make<Section>(content, "ANALOG");
  auto* drift = make<gui::Knob>(*analog, ui, ppg::drift, "DRIFT");
  auto* cvn = make<gui::Knob>(*analog, ui, cvNoise, "CV NOISE");
  auto* chr = make<gui::Knob>(*analog, ui, ppg::analog, "ANALOG");
  analog->layout = [drift, cvn, chr](Section& s) { grid(s, {drift, cvn, chr}, 3, 1); };
  analog->setBounds(kCheek + 734, 6, 130, 92);

  auto* tun = make<Section>(content, "TUNING");
  auto* sys = make<gui::Choice>(*tun, ui, tuning, "SCALE");
  auto* root = make<gui::Choice>(*tun, ui, tuningRoot, "ROOT");
  tun->addAndMakeVisible(tuningBtn);
  tuningBtn.setTooltip("Scala files (.scl / .kbm), MTS-ESP status and the tuning of each key");
  tuningBtn.onClick = [this] { tuningPopup.open(); };
  tun->layout = [this, sys, root](Section& s) {
    auto r = s.inner().reduced(2, 6);
    sys->setBounds(r.removeFromLeft(118));
    r.removeFromLeft(4);
    root->setBounds(r.removeFromLeft(56));
    r.removeFromLeft(6);
    tuningBtn.setBounds(r.withTrimmedTop(13).withSizeKeepingCentre(r.getWidth(), 22));
  };
  tun->setBounds(kCheek + 868, 6, 252, 92);

  auto* out = make<Section>(content, "OUTPUT");
  auto* ovs = make<gui::Choice>(*out, ui, oversampling, "OVERSAMPLE");
  auto* vol = make<gui::Knob>(*out, ui, volume, "VOLUME");
  out->layout = [ovs, vol](Section& s) {
    auto r = s.inner();
    ovs->setBounds(r.removeFromLeft(74).reduced(2, 6));
    vol->setBounds(r);
  };
  ovs->combo().setTooltip("Oversampling of the voices (oscillators, drive, SSM filter, VCA)");
  out->setBounds(kCheek + 1124, 6, 156, 92);
}

// ===========================================================================
// Row 1: wavetable screen, oscillators, envelope 3
// ===========================================================================

void PpgEditor::buildRow1(int y, int h)
{
  auto* wt = make<Section>(content, "WAVETABLE   64 WAVES x 128 STEPS");
  auto* table = make<gui::Choice>(*wt, ui, wavetable, "TABLE");
  auto* dac = make<gui::Choice>(*wt, ui, oscDac, "DAC");
  auto* scan = make<gui::Choice>(*wt, ui, waveScan, "SCAN");
  dac->combo().setTooltip("PPG 8-bit: 8 bit waves read 128 steps per cycle (staircase images, the PPG grit). "
                          "Clean: full resolution, no images");
  scan->combo().setTooltip("Stepped: the wave changes at the end of a cycle, in whole steps (as the PPG). "
                           "Smooth: crossfade between neighbouring waves");
  wt->addAndMakeVisible(importBtn);
  importBtn.setTooltip("Import single cycle waves from an audio file (2048 / 1024 / 512 / 256 / 128 samples "
                       "per cycle, Serum style tables) into the User table");
  importBtn.onClick = [this] { importTable(); };
  waves = make<gui::WaveView>(*wt, ui);
  wt->layout = [this, table, dac, scan](Section& s) {
    auto r = s.inner();
    auto top = r.removeFromTop(38);
    table->setBounds(top.removeFromLeft(190).reduced(2, 0));
    dac->setBounds(top.removeFromLeft(104).reduced(2, 0));
    scan->setBounds(top.removeFromLeft(96).reduced(2, 0));
    importBtn.setBounds(top.removeFromRight(110).withTrimmedTop(13).reduced(2, 0));
    r.removeFromTop(4);
    waves->setBounds(r.reduced(2, 0));
  };

  auto* osc = make<Section>(content, "OSCILLATORS   A + B");
  std::vector<Component*> oi = {make<gui::Knob>(*osc, ui, waveA, "WAVE A", kDstWaveA),
                                make<gui::Knob>(*osc, ui, waveB, "WAVE B", kDstWaveB),
                                make<gui::Knob>(*osc, ui, levelA, "LEVEL A"),
                                make<gui::Knob>(*osc, ui, levelB, "LEVEL B"),
                                make<gui::Knob>(*osc, ui, octave, "OCTAVE"),
                                make<gui::Knob>(*osc, ui, semiB, "SEMI B"),
                                make<gui::Knob>(*osc, ui, detuneB, "DETUNE B"),
                                make<gui::Knob>(*osc, ui, keyWave, "KEY>WAVES")};
  osc->layout = [oi](Section& s) { grid(s, oi, 4, 2); };

  auto* e3 = make<Section>(content, "ENV 3   ATTACK / DECAY");
  auto* dest = make<gui::Choice>(*e3, ui, env3Dest, "DEST");
  auto* clock = make<gui::Choice>(*e3, ui, envClock, "ENV CLOCK");
  clock->combo().setTooltip("PPG Steps: the envelopes run in 2 ms ticks with 8 bit levels, as the PPG's software "
                            "envelopes. Smooth: control rate");
  std::vector<Component*> ei = {make<gui::Knob>(*e3, ui, env3A, "ATTACK"), make<gui::Knob>(*e3, ui, env3D, "DECAY"),
                                make<gui::Knob>(*e3, ui, env3Amt, "AMOUNT")};
  e3->layout = [ei, dest, clock](Section& s) {
    auto r = s.inner();
    auto top = r.removeFromTop(40);
    dest->setBounds(top.removeFromLeft(top.getWidth() / 2).reduced(3, 0));
    clock->setBounds(top.reduced(3, 0));
    r.removeFromTop(6);
    grid(s, ei, 3, 1, r.withTrimmedBottom(20));
  };

  row(kBodyX, y, kBodyW, h, {{wt, 680.f}, {osc, 420.f}, {e3, 204.f}});
}

// ===========================================================================
// Row 2: envelope 1, envelope 2, VCF, VCA
// ===========================================================================

void PpgEditor::buildRow2(int y, int h)
{
  auto* e1 = make<Section>(content, "ENV 1   VCF / WAVES");
  std::vector<Component*> a = {make<gui::Knob>(*e1, ui, env1A, "ATTACK"),   make<gui::Knob>(*e1, ui, env1D, "DECAY"),
                               make<gui::Knob>(*e1, ui, env1S, "SUSTAIN"),  make<gui::Knob>(*e1, ui, env1R, "RELEASE"),
                               make<gui::Knob>(*e1, ui, env1Vcf, "> VCF"), make<gui::Knob>(*e1, ui, env1Wave, "> WAVES")};
  e1->layout = [a](Section& s) { grid(s, a, 6, 1); };

  auto* e2 = make<Section>(content, "ENV 2   LOUDNESS");
  std::vector<Component*> b = {make<gui::Knob>(*e2, ui, env2A, "ATTACK"), make<gui::Knob>(*e2, ui, env2D, "DECAY"),
                               make<gui::Knob>(*e2, ui, env2S, "SUSTAIN"), make<gui::Knob>(*e2, ui, env2R, "RELEASE")};
  e2->layout = [b](Section& s) { grid(s, b, 4, 1); };

  auto* vcf = make<Section>(content, "VCF   SSM 2044  24 dB");
  std::vector<Component*> c = {make<gui::Knob>(*vcf, ui, cutoff, "CUTOFF", kDstCutoff),
                               make<gui::Knob>(*vcf, ui, emphasis, "EMPHASIS", kDstEmph),
                               make<gui::Knob>(*vcf, ui, vcfKey, "KEY"), make<gui::Knob>(*vcf, ui, vcfVel, "VELOCITY"),
                               make<gui::Knob>(*vcf, ui, vcfDrive, "DRIVE")};
  vcf->layout = [c](Section& s) { grid(s, c, 5, 1); };

  auto* vca = make<Section>(content, "VCA");
  std::vector<Component*> d = {make<gui::Knob>(*vca, ui, vcaVel, "VELOCITY"),
                               make<gui::Knob>(*vca, ui, level, "LEVEL", kDstLevel),
                               make<gui::Knob>(*vca, ui, panSpread, "SPREAD")};
  vca->layout = [d](Section& s) { grid(s, d, 3, 1); };

  row(kBodyX, y, kBodyW, h, {{e1, 6.f}, {e2, 4.f}, {vcf, 5.f}, {vca, 3.f}});
}

// ===========================================================================
// Row 3: LFO, LFO 2, arpeggiator, play
// ===========================================================================

void PpgEditor::buildRow3(int y, int h)
{
  auto* lfo = make<Section>(content, "LFO   WAVES / PITCH / VCF / VCA");
  auto* shape = make<gui::Choice>(*lfo, ui, lfoShape, "SHAPE");
  auto* sync = make<gui::Choice>(*lfo, ui, lfoSync, "SYNC");
  auto* div = make<gui::Choice>(*lfo, ui, lfoDiv, "");
  sync->combo().setTooltip("Free: one clock for all voices. Key: restarts at every note. Tempo: locked to the DAW "
                           "tempo and song position (division below)");
  lfoDivSlot = div;
  lfoRateKnob = make<gui::Knob>(*lfo, ui, lfoRate, "RATE", kDstLfoRate);
  std::vector<Component*> li = {lfoRateKnob,
                                make<gui::Knob>(*lfo, ui, lfoDelay, "DELAY"),
                                make<gui::Knob>(*lfo, ui, lfoWave, "> WAVES"),
                                make<gui::Knob>(*lfo, ui, lfoPitch, "> PITCH"),
                                make<gui::Knob>(*lfo, ui, lfoVcf, "> VCF"),
                                make<gui::Knob>(*lfo, ui, lfoVca, "> VCA"),
                                make<gui::Knob>(*lfo, ui, lfoWheel, "WHEEL")};
  lfo->layout = [li, shape, sync, div](Section& s) {
    auto r = choiceColumn(s.inner(), {shape, sync, div}, 96);
    grid(s, li, 7, 1, r);
  };

  auto* l2 = make<Section>(content, "LFO 2   MATRIX");
  auto* l2shape = make<gui::Choice>(*l2, ui, lfo2Shape, "SHAPE");
  auto* l2key = make<gui::Toggle>(*l2, ui, lfo2Key, "", "KEY");
  auto* l2rate = make<gui::Knob>(*l2, ui, lfo2Rate, "RATE");
  l2->layout = [l2shape, l2key, l2rate](Section& s) {
    auto r = choiceColumn(s.inner(), {l2shape, l2key}, 92);
    l2rate->setBounds(r.reduced(2, 1));
  };

  auto* arp = make<Section>(content, "ARPEGGIATOR");
  auto* amode = make<gui::Choice>(*arp, ui, arpMode, "MODE");
  auto* adiv = make<gui::Choice>(*arp, ui, arpDiv, "RATE");
  adiv->combo().setTooltip("Step length, locked to the DAW tempo (runs at the host tempo when the transport is stopped)");
  std::vector<Component*> ai = {make<gui::Knob>(*arp, ui, arpOct, "OCTAVES"), make<gui::Knob>(*arp, ui, arpGate, "GATE"),
                                make<gui::Toggle>(*arp, ui, arpHold, "HOLD", "ON")};
  arp->layout = [ai, amode, adiv](Section& s) {
    auto r = choiceColumn(s.inner(), {amode, adiv}, 96);
    grid(s, ai, 3, 1, r);
  };

  auto* play = make<Section>(content, "PLAY   POLY / MPE / MONO");
  auto* mode = make<gui::Choice>(*play, ui, playMode, "MODE");
  mode->combo().setTooltip("MPE: every note on its own channel (bend X, pressure Z, timbre Y CC74 per note); "
                           "channel 1 is the master channel. The arpeggiator is off in MPE");
  std::vector<Component*> pi = {make<gui::Knob>(*play, ui, voices, "VOICES"), make<gui::Knob>(*play, ui, glide, "GLIDE"),
                                make<gui::Knob>(*play, ui, bendRange, "BEND"),
                                make<gui::Knob>(*play, ui, mpeBendRange, "MPE BEND")};
  play->layout = [pi, mode](Section& s) {
    auto r = choiceColumn(s.inner(), {mode}, 86);
    grid(s, pi, 4, 1, r);
  };

  row(kBodyX, y, kBodyW, h, {{lfo, 590.f}, {l2, 170.f}, {arp, 270.f}, {play, 274.f}});
}

// ===========================================================================
// Row 4: modulation matrix + effects
// ===========================================================================

void PpgEditor::buildRow4(int y, int h)
{
  auto* mm = make<Section>(content, "MOD MATRIX   SOURCES x DESTINATIONS");
  matrix = make<gui::ModMatrixView>(*mm, ui);
  mm->layout = [this](Section& s) { matrix->setBounds(s.inner().reduced(4, 0)); };

  auto* fx = make<Section>(content, "CHORUS / DELAY / REVERB");
  auto* cmode = make<gui::Choice>(*fx, ui, chorusMode, "CHORUS");
  std::vector<Component*> fi = {make<gui::Knob>(*fx, ui, chorusMix, "CH MIX"),  make<gui::Knob>(*fx, ui, dlyTime, "DLY TIME"),
                                make<gui::Knob>(*fx, ui, dlyFb, "FDBK"),        make<gui::Knob>(*fx, ui, dlyMix, "DLY MIX"),
                                make<gui::Knob>(*fx, ui, revSize, "REV SIZE"), make<gui::Knob>(*fx, ui, revDamp, "DAMP"),
                                make<gui::Knob>(*fx, ui, revMix, "REV MIX"),   nullptr};
  fx->layout = [fi, cmode](Section& s) {
    auto r = choiceColumn(s.inner(), {cmode}, 84);
    grid(s, fi, 4, 2, r);
  };

  row(kBodyX, y, kBodyW, h, {{mm, 850.f}, {fx, 454.f}});
}

// ===========================================================================
// Wavetable import
// ===========================================================================

void PpgEditor::importTable()
{
  chooser = std::make_unique<FileChooser>("Import a wavetable (single cycles)",
                                          File::getSpecialLocation(File::userHomeDirectory),
                                          "*.wav;*.aif;*.aiff;*.flac");
  chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                       [this](const FileChooser& fc) {
                         const auto f = fc.getResult();
                         if (!f.existsAsFile()) return;
                         if (proc.importWavetable(f)) showText("TABLE IMPORTED", f.getFileName().toUpperCase());
                         else showText("IMPORT FAILED", proc.importError());
                       });
}

// ===========================================================================
// Presets
// ===========================================================================

String PpgEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void PpgEditor::refreshPresetList()
{
  programBox.clear(dontSendNotification);
  const int n = proc.presets.size();
  bool userHeading = false;
  programBox.addSectionHeading("FACTORY");
  for (int i = 0; i < n; ++i)
  {
    if (!proc.presets.isFactory(i) && !userHeading)
    {
      programBox.addSectionHeading("USER");
      userHeading = true;
    }
    programBox.addItem(programLabel(i) + "  " + proc.presets.nameOf(i), i + 1);
  }
  programBox.setSelectedId(proc.getCurrentProgram() + 1, dontSendNotification);
  const bool user = !proc.presets.isFactory(proc.getCurrentProgram());
  delBtn.setEnabled(user);
  replaceBtn.setEnabled(user);
  shownPresetVersion = proc.presets.version();
  shownProgram = proc.getCurrentProgram();
}

void PpgEditor::savePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  const String suggestion = proc.presets.isFactory(cur) ? proc.presets.nameOf(cur) + " 2" : proc.presets.nameOf(cur);
  dialog.showTextInput(
      "SAVE PRESET AS", suggestion, "SAVE",
      [this](const String& name) -> String {
        if (name.isEmpty()) return "Type a name";
        return proc.presets.indexOf(name, true) >= 0 ? "A preset with this name exists: it will be replaced"
                                                     : "New preset (parameters, matrix, imported table)";
      },
      [this](String name) {
        const int index = proc.savePreset(name);
        refreshPresetList();
        if (index >= 0) showText("SAVED " + programLabel(index), name.toUpperCase());
        else showText("SAVE FAILED", proc.presets.userFolder().getFullPathName());
      });
}

void PpgEditor::replacePreset()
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

void PpgEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void PpgEditor::initSound()
{
  auto doInit = [this] {
    proc.initSound();
    showText("INIT", "default sound - SAVE AS to keep it");
  };
  if (proc.isPresetModified())
    dialog.showConfirm("INIT SOUND", "The current sound has unsaved changes. Reset every parameter?", "INIT", doInit);
  else
    doInit();
}

// ===========================================================================

void PpgEditor::refreshNow() { timerCallback(); }

void PpgEditor::timerCallback()
{
  const bool tempo = roundToInt(proc.get(lfoSync)) == kLfoTempo;
  if (lfoRateKnob != nullptr) lfoRateKnob->setDimmed(tempo); // tempo sync: RATE unused
  if (lfoDivSlot != nullptr) lfoDivSlot->setAlpha(tempo ? 1.f : 0.35f);
  for (auto* k : knobs) k->update();
  if (matrix != nullptr) matrix->refresh();
  if (waves != nullptr) waves->refresh();
  tuningPopup.update();

  const int prog = proc.getCurrentProgram();
  if (proc.presets.version() != shownPresetVersion || prog != shownProgram)
  {
    const bool changed = prog != shownProgram && shownProgram >= 0;
    refreshPresetList();
    if (changed) showText("PROGRAM " + programLabel(prog), proc.presets.nameOf(prog).toUpperCase());
  }
  const bool modified = proc.isPresetModified();
  if (modified != shownModified)
  {
    shownModified = modified;
    replaceBtn.setToggleState(modified && !proc.presets.isFactory(prog), dontSendNotification);
  }
  if (Time::getMillisecondCounter() - lastTouch > 2500)
    display.setText(proc.getProgramName(prog).toUpperCase() + (modified ? " *" : ""), idleLine2());
  display.repaint();

  const float m = float(proc.live().peak.load(std::memory_order_relaxed));
  if (std::abs(m - content.meter) > 1e-4f)
  {
    content.meter = m;
    content.repaint(kW - kCheek - 26, 10, 16, 82);
  }
}
