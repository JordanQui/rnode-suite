#include "PluginEditor.h"

using namespace juce;
using namespace granu;
using gui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kLeftX = kCheek + 4, kLeftW = 316;
constexpr int kRightX = kLeftX + kLeftW + 6;
constexpr int kRightW = GranuEditor::kW - kCheek - 4 - kRightX;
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

// tempo sync: switch + division
struct SyncSlot : public Component
{
  SyncSlot(gui::UiContext& ui, int toggleId, int divId, const String& label, const String& text, const String& tip)
      : toggle(ui, toggleId, label, text), div(ui, divId, "")
  {
    addAndMakeVisible(toggle);
    addAndMakeVisible(div);
    div.combo().setTooltip(tip);
  }
  void resized() override
  {
    auto r = getLocalBounds();
    toggle.setBounds(r.removeFromTop(r.getHeight() / 2 + 4));
    div.setBounds(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 24)));
  }
  gui::Toggle toggle;
  gui::Choice div;
};

// a choice laid out in a knob slot (vertically centred)
struct ChoiceSlot : public Component
{
  explicit ChoiceSlot(Component* c) : child(c) { addAndMakeVisible(child); }
  void resized() override { child->setBounds(getLocalBounds().withSizeKeepingCentre(getWidth(), 40)); }
  Component* child;
};
} // namespace

// ===========================================================================

void GranuEditor::Panel::paint(Graphics& g)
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
  g.drawText("GRANU", kCheek + 12, 24, 180, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("GRANULAR / SPECTRAL", kCheek + 48, 63, 150, 12, Justification::left);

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

GranuEditor::GranuEditor(GranuProcessor& p)
    : AudioProcessorEditor(p), proc(p), ui{p, nullptr},
      keyboard(p.keyboardState, MidiKeyboardComponent::horizontalKeyboard), tuningPopup(ui)
{
  setLookAndFeel(&look);
  ui.show = [this](const String& a, const String& b) { showText(a, b); };

  addAndMakeVisible(content);
  content.setBounds(0, 0, kW, kH);

  buildHeader();
  buildLeft();
  wave = make<gui::WaveformView>(content, ui);
  wave->setBounds(kRightX, 104, kRightW, 196);
  buildRowA(304, 170);
  buildRowB(476, 134);
  buildRowC(612, 196);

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

GranuEditor::~GranuEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void GranuEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void GranuEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String GranuEditor::idleLine2() const
{
  const auto* s = proc.currentSample();
  if (proc.sampleLoading()) return "loading sample...";
  return s != nullptr ? String(s->name) : String("no sample - pick one in the database");
}

// ===========================================================================
// Header
// ===========================================================================

void GranuEditor::buildHeader()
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
  initBtn.setTooltip("Reset every parameter to the default sound (the sample stays)");
  saveBtn.setTooltip("Save the current sound (parameters, matrix, sample) under a new name");
  replaceBtn.setTooltip("Overwrite the selected user preset with the current sound (lit when the sound was modified)");
  delBtn.setTooltip("Move the selected user preset to the trash");
  refreshPresetList();

  auto* analog = make<Section>(content, "ANALOG");
  auto* drift = make<gui::Knob>(*analog, ui, granu::drift, "DRIFT");
  auto* cvn = make<gui::Knob>(*analog, ui, cvNoise, "CV NOISE");
  auto* chr = make<gui::Knob>(*analog, ui, granu::analog, "ANALOG");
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
  ovs->combo().setTooltip("Oversampling of the analog stage (drive, filter, VCA) of every voice");
  out->setBounds(kCheek + 1124, 6, 156, 92);
}

// ===========================================================================
// Left column: sample database + play
// ===========================================================================

void GranuEditor::buildLeft()
{
  auto* samples = make<Section>(content, "SAMPLES   DATABASE");
  browser = make<gui::SampleBrowser>(*samples, ui);
  samples->layout = [this](Section& s) { browser->setBounds(s.inner().reduced(4, 2)); };
  samples->setBounds(kLeftX, 104, kLeftW, 540);

  auto* play = make<Section>(content, "PLAY   POLY / MPE / MONO");
  auto* mode = make<gui::Choice>(*play, ui, playMode, "MODE");
  mode->combo().setTooltip("MPE: every note on its own channel (bend X, pressure Z, timbre Y CC74 per note); "
                   "channel 1 is the master channel");
  auto* modeSlot = make<ChoiceSlot>(*play, mode);
  std::vector<Component*> items = {modeSlot,
                                   make<gui::Knob>(*play, ui, voices, "VOICES"),
                                   make<gui::Knob>(*play, ui, glide, "GLIDE"),
                                   make<gui::Knob>(*play, ui, velSens, "VELOCITY"),
                                   make<gui::Knob>(*play, ui, bendRange, "BEND"),
                                   make<gui::Knob>(*play, ui, mpeBendRange, "MPE BEND")};
  play->layout = [items](Section& s) { grid(s, items, 3, 2); };
  play->setBounds(kLeftX, 646, kLeftW, 164);
}

// ===========================================================================
// Row A: playhead, grain / spectral engine, window, pitch
// ===========================================================================

void GranuEditor::buildRowA(int y, int h)
{
  auto* head = make<Section>(content, "PLAYHEAD");
  auto* eng = make<gui::Choice>(*head, ui, engine, "ENGINE");
  eng->combo().setTooltip("Granular: clouds of grains. Spectral: phase vocoder blocks (GR-2 style)");
  auto* sync = make<gui::Choice>(*head, ui, scanSync, "SCAN KEY");
  sync->combo().setTooltip("Key: the scan restarts at every note. Legato: only on the first note. Free: shared by "
                           "all voices (locked to the song when TEMPO is on)");
  auto* scanKnob = make<gui::Knob>(*head, ui, scan, "SCAN", kDstScan);
  // tempo synced scan: the knob only gives the direction
  scanKnob->textOverride = [this]() -> String {
    if (roundToInt(proc.get(scanTempo)) == 0) return {};
    return proc.get(scan) < 0.f ? "REV" : "FWD";
  };
  std::vector<Component*> hi = {make<gui::Knob>(*head, ui, position, "POSITION", kDstPosition),
                                make<gui::Knob>(*head, ui, spray, "SPRAY", kDstSpray),
                                scanKnob,
                                make<SyncSlot>(*head, ui, scanTempo, scanDiv, "SCAN SYNC", "TEMPO",
                                               "Time to scan the whole sample, in bars of the DAW tempo (a loop of N "
                                               "bars stays in time). SCAN sign = direction; the SCAN column of the "
                                               "matrix steps through the divisions"),
                                make<gui::Knob>(*head, ui, panSpray, "PAN SPRAY", kDstPanSpray),
                                make<ChoiceSlot>(*head, eng),
                                make<ChoiceSlot>(*head, sync),
                                nullptr};
  head->layout = [hi](Section& s) { grid(s, hi, 4, 2); };

  // granular engine
  grainSec = make<Section>(content, "GRAIN");
  auto* gScreen = make<gui::EngineScreen>(*grainSec, ui);
  screens.push_back(gScreen);
  rateKnob = make<gui::Knob>(*grainSec, ui, grainRate, "RATE", kDstRate);
  std::vector<Component*> gi = {make<gui::Knob>(*grainSec, ui, grainSize, "SIZE", kDstSize),
                                rateKnob,
                                make<gui::Knob>(*grainSec, ui, direction, "DIRECTION"),
                                make<gui::Knob>(*grainSec, ui, pitchSpray, "PITCH SPRAY"),
                                make<gui::Toggle>(*grainSec, ui, compress, "COMPRESS"),
                                make<SyncSlot>(*grainSec, ui, grainSync, grainDiv, "SYNC", "DAW",
                                               "Grain rate as a note division of the DAW tempo (grains on the song "
                                               "grid). The RATE column of the matrix steps through the divisions")};
  grainSec->layout = [gi, gScreen](Section& s) {
    auto r = s.inner();
    gScreen->setBounds(r.removeFromLeft(168).reduced(2, 4));
    grid(s, gi, 3, 2, r);
  };

  // spectral engine (same place, shown instead of GRAIN)
  specSec = make<Section>(content, "SPECTRAL   PHASE VOCODER");
  auto* sScreen = make<gui::EngineScreen>(*specSec, ui);
  screens.push_back(sScreen);
  auto* fft = make<gui::Choice>(*specSec, ui, fftSize, "FFT");
  std::vector<Component*> si = {make<ChoiceSlot>(*specSec, fft),
                                make<gui::Knob>(*specSec, ui, threshold, "THRESH", kDstThreshold),
                                make<gui::Knob>(*specSec, ui, phaseSmear, "PH SMEAR", kDstSmear),
                                make<gui::Knob>(*specSec, ui, ampSmear, "AMP SMEAR"),
                                make<gui::Knob>(*specSec, ui, freeze, "FREEZE", kDstFreeze),
                                make<gui::Knob>(*specSec, ui, specBend, "BEND"),
                                make<gui::Knob>(*specSec, ui, fold, "FOLD", kDstFold),
                                make<gui::Knob>(*specSec, ui, formant, "FORMANT"),
                                make<gui::Toggle>(*specSec, ui, formantLock, "F. LOCK"),
                                make<gui::Knob>(*specSec, ui, specDepth, "SPEC WIN")};
  specSec->layout = [si, sScreen](Section& s) {
    auto r = s.inner();
    sScreen->setBounds(r.removeFromLeft(150).reduced(2, 4));
    grid(s, si, 5, 2, r);
  };
  specSec->setVisible(false);

  auto* win = make<Section>(content, "WINDOW");
  std::vector<Component*> wi = {make<gui::Knob>(*win, ui, winTilt, "TILT"), make<gui::Knob>(*win, ui, winCurve, "CURVE")};
  win->layout = [wi](Section& s) { grid(s, wi, 1, 2); };

  auto* pitch = make<Section>(content, "PITCH");
  std::vector<Component*> pi = {make<gui::Knob>(*pitch, ui, rootKey, "ROOT KEY"),
                                make<gui::Knob>(*pitch, ui, transpose, "TRANSPOSE"),
                                make<gui::Knob>(*pitch, ui, fine, "FINE"),
                                make<gui::Toggle>(*pitch, ui, normalize, "NORMALIZE")};
  pitch->layout = [pi](Section& s) { grid(s, pi, 2, 2); };

  row(kRightX, y, kRightW, h, {{head, 318.f}, {grainSec, 420.f}, {win, 78.f}, {pitch, 166.f}});
  specSec->setBounds(grainSec->getBounds());
}

// ===========================================================================
// Row B: filter, amp, aux envelope, LFOs
// ===========================================================================

void GranuEditor::buildRowB(int y, int h)
{
  auto* flt = make<Section>(content, "FILTER   ANALOG");
  auto* type = make<gui::Choice>(*flt, ui, fltType, "TYPE");
  auto* typeSlot = make<ChoiceSlot>(*flt, type);
  std::vector<Component*> fi = {make<gui::Knob>(*flt, ui, cutoff, "CUTOFF", kDstCutoff),
                                make<gui::Knob>(*flt, ui, reso, "RESO", kDstReso),
                                make<gui::Knob>(*flt, ui, drive, "DRIVE"),
                                make<gui::Knob>(*flt, ui, keyTrack, "KEY")};
  flt->layout = [fi, typeSlot](Section& s) {
    auto r = s.inner();
    typeSlot->setBounds(r.removeFromLeft(76).reduced(3, 0));
    grid(s, fi, 4, 1, r);
  };

  auto* amp = make<Section>(content, "AMP");
  std::vector<Component*> ai = {make<gui::Knob>(*amp, ui, ampA, "ATTACK"), make<gui::Knob>(*amp, ui, ampD, "DECAY"),
                                make<gui::Knob>(*amp, ui, ampS, "SUSTAIN"), make<gui::Knob>(*amp, ui, ampR, "RELEASE"),
                                make<gui::Knob>(*amp, ui, level, "LEVEL", kDstLevel)};
  amp->layout = [ai](Section& s) { grid(s, ai, 5, 1); };

  auto* aux = make<Section>(content, "AUX ENV");
  std::vector<Component*> xi = {make<gui::Knob>(*aux, ui, auxA, "ATTACK"), make<gui::Knob>(*aux, ui, auxD, "DECAY"),
                                make<gui::Knob>(*aux, ui, auxS, "SUSTAIN"), make<gui::Knob>(*aux, ui, auxR, "RELEASE")};
  aux->layout = [xi](Section& s) { grid(s, xi, 4, 1); };

  // LFO: rate knob, or the division when synced to the tempo
  auto lfo = [&](const String& title, int base) {
    auto* sec = make<Section>(content, title);
    auto* k = make<gui::Knob>(*sec, ui, base + kLfRate, "RATE");
    auto* dv = make<gui::Choice>(*sec, ui, base + kLfDiv, "RATE");
    dv->combo().setTooltip("LFO cycle in note divisions of the DAW tempo. Without KEY the LFO follows the song "
                           "position; with KEY it restarts at every note");
    auto* sh = make<gui::Choice>(*sec, ui, base + kLfShape, "SHAPE");
    auto* ky = make<gui::Toggle>(*sec, ui, base + kLfKey, "", "KEY");
    auto* sy = make<gui::Toggle>(*sec, ui, base + kLfSync, "", "SYNC");
    lfoRate.push_back({k, dv, base});
    sec->layout = [k, dv, sh, ky, sy](Section& s) {
      auto r = s.inner();
      auto left = r.removeFromLeft(r.getWidth() * 12 / 25);
      k->setBounds(left.reduced(1, 1));
      dv->setBounds(left.withSizeKeepingCentre(left.getWidth(), 40));
      sh->setBounds(r.removeFromTop(40).reduced(2, 2));
      r.removeFromTop(4);
      ky->setBounds(r.removeFromTop(r.getHeight() / 2).reduced(2, 1));
      sy->setBounds(r.reduced(2, 1));
    };
    return sec;
  };
  auto* l1 = lfo("LFO 1", lfo1Rate);
  auto* l2 = lfo("LFO 2", lfo2Rate);

  row(kRightX, y, kRightW, h, {{flt, 6.2f}, {amp, 5.f}, {aux, 4.f}, {l1, 3.2f}, {l2, 3.2f}});
}

// ===========================================================================
// Row C: modulation matrix + effects
// ===========================================================================

void GranuEditor::buildRowC(int y, int h)
{
  auto* mm = make<Section>(content, "MOD MATRIX   SOURCES x DESTINATIONS");
  matrix = make<gui::ModMatrixView>(*mm, ui);
  mm->layout = [this](Section& s) { matrix->setBounds(s.inner().reduced(4, 0)); };

  auto* fx = make<Section>(content, "DELAY / REVERB");
  std::vector<Component*> fi = {make<gui::Knob>(*fx, ui, dlyTime, "DLY TIME"), make<gui::Knob>(*fx, ui, dlyFb, "FDBK"),
                                make<gui::Knob>(*fx, ui, dlyMix, "DLY MIX"), make<gui::Knob>(*fx, ui, revSize, "REV SIZE"),
                                make<gui::Knob>(*fx, ui, revDamp, "DAMP"), make<gui::Knob>(*fx, ui, revMix, "REV MIX")};
  fx->layout = [fi](Section& s) { grid(s, fi, 3, 2); };

  row(kRightX, y, kRightW, h, {{mm, 708.f}, {fx, 274.f}});
}

// ===========================================================================
// Presets
// ===========================================================================

String GranuEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void GranuEditor::refreshPresetList()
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

void GranuEditor::savePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  const String suggestion = proc.presets.isFactory(cur) ? proc.presets.nameOf(cur) + " 2" : proc.presets.nameOf(cur);
  dialog.showTextInput(
      "SAVE PRESET AS", suggestion, "SAVE",
      [this](const String& name) -> String {
        if (name.isEmpty()) return "Type a name";
        return proc.presets.indexOf(name, true) >= 0 ? "A preset with this name exists: it will be replaced"
                                                     : "New preset (parameters, matrix and sample)";
      },
      [this](String name) {
        const int index = proc.savePreset(name);
        refreshPresetList();
        if (index >= 0) showText("SAVED " + programLabel(index), name.toUpperCase());
        else showText("SAVE FAILED", proc.presets.userFolder().getFullPathName());
      });
}

void GranuEditor::replacePreset()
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

void GranuEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void GranuEditor::initSound()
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

void GranuEditor::refreshNow() { timerCallback(); }

void GranuEditor::timerCallback()
{
  if (rateKnob != nullptr) rateKnob->setDimmed(roundToInt(proc.get(grainSync)) != 0); // tempo sync: RATE unused
  for (auto& l : lfoRate)
  {
    const bool synced = roundToInt(proc.get(l.base + kLfSync)) != 0;
    l.knob->setVisible(!synced);
    l.div->setVisible(synced);
  }
  for (auto* k : knobs) k->update();
  if (browser != nullptr) browser->refresh();
  if (matrix != nullptr) matrix->refresh();
  if (wave != nullptr) wave->refresh();
  for (auto* s : screens) s->repaint();
  tuningPopup.update();

  const int eng = roundToInt(proc.get(engine));
  if (eng != shownEngine && grainSec != nullptr)
  {
    shownEngine = eng;
    grainSec->setVisible(eng == kEngineGranular);
    specSec->setVisible(eng == kEngineSpectral);
  }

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
