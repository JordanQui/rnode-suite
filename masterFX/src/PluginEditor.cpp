#include "PluginEditor.h"

using namespace juce;
using namespace mfx;
using mfxui::Knob;
using mfxui::Section;
using mfxui::Switch;
namespace col = mfxui::col;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 92;
constexpr int kRowY = 100;
constexpr int kRowH = 530;
} // namespace

// ===========================================================================

void MasterEditor::Panel::paint(Graphics& g)
{
  const int w = getWidth(), h = getHeight();
  g.fillAll(col::bg);
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.10f), float(kCheek + 60), 20.f, col::accent.withAlpha(0.f),
                                   float(kCheek + 60), 330.f, true));
  g.fillRect(0, 0, w, 330);
  g.setGradientFill(ColourGradient(col::warm.withAlpha(0.05f), float(w), float(h), col::warm.withAlpha(0.f),
                                   float(w) - 520.f, float(h) - 380.f, true));
  g.fillRect(0, 0, w, h);
  g.setColour(Colours::white.withAlpha(0.035f));
  for (int y = 8; y < h; y += 16)
    for (int x = 8; x < w; x += 16) g.fillRect(x, y, 1, 1);

  g.setColour(col::accent);
  g.setFont(FontOptions(11.f, Font::bold).withKerningFactor(0.45f));
  g.drawText("RNODE", kCheek + 16, 12, 140, 14, Justification::left);
  g.setColour(col::text);
  g.setFont(FontOptions(38.f, Font::bold).withKerningFactor(0.06f));
  g.drawText("MASTER", kCheek + 12, 24, 210, 40, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 67.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("BUS STRIP  /  VCA  /  8755", kCheek + 48, 62, 170, 12, Justification::left);

  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("OVERSAMPLING", 904, 8, 120, 14, Justification::left);
  g.drawText("ANALOG ENGINE", 1036, 8, 200, 14, Justification::left);
  g.drawText("LATENCY", 1290, 8, 100, 14, Justification::left);
  g.setColour(col::text.withAlpha(0.85f));
  g.setFont(FontOptions(Font::getDefaultMonospacedFontName(), 13.f, Font::bold));
  g.drawText(latencyText, 1290, 28, 130, 22, Justification::left);

  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH + 2), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

MasterEditor::MasterEditor(MasterProcessor& p) : AudioProcessorEditor(p), proc(p), ui{p, nullptr}
{
  setLookAndFeel(&look);
  ui.show = [this](const String& a, const String& b) { showText(a, b); };
  addAndMakeVisible(content);
  content.setBounds(0, 0, kW, kH);
  buildHeader();
  buildSections();

  setResizable(true, true);
  setResizeLimits(int(kW * 0.5), int(kH * 0.5), int(kW * 1.6), int(kH * 1.6));
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kW) / double(kH));
  setSize(int(kW * 0.85), int(kH * 0.85));
  lastTouch = 0;
  refreshNow();
  startTimerHz(30);
}

MasterEditor::~MasterEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void MasterEditor::resized() { content.setTransform(AffineTransform::scale(float(getWidth()) / float(kW))); }

void MasterEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String MasterEditor::idleLine1() const
{
  return proc.getProgramName(proc.getCurrentProgram()).toUpperCase() + (shownModified ? " *" : "");
}

String MasterEditor::idleLine2() const
{
  if (proc.get(compIn) < 0.5f) return "COMP OUT";
  return "GR " + String(shownGr, 1) + " dB  " + String(valueToText(ratio, proc.get(ratio)))
         + (int(std::lround(proc.get(ratio))) == kRatioLimit ? "" : ":1") + "  " + valueToText(attack, proc.get(attack))
         + " / " + valueToText(release, proc.get(release));
}

// ===========================================================================
// Header
// ===========================================================================

void MasterEditor::buildHeader()
{
  content.addAndMakeVisible(display);
  display.setBounds(250, 14, 300, 66);

  const auto& progs = factoryPrograms();
  for (size_t i = 0; i < progs.size(); ++i) programBox.addItem(progs[i].name, int(i) + 1);
  programBox.onChange = [this] {
    const int sel = programBox.getSelectedId() - 1;
    if (sel >= 0) proc.loadProgram(sel);
    lastTouch = 0;
  };
  content.addAndMakeVisible(programBox);
  programBox.setBounds(606, 24, 236, 28);
  auto step = [this](int d) {
    const int n = proc.getNumPrograms();
    proc.loadProgram((proc.getCurrentProgram() + d + n) % n);
    lastTouch = 0;
  };
  prevBtn.onClick = [step] { step(-1); };
  nextBtn.onClick = [step] { step(1); };
  content.addAndMakeVisible(prevBtn);
  content.addAndMakeVisible(nextBtn);
  prevBtn.setBounds(572, 24, 30, 28);
  nextBtn.setBounds(846, 24, 30, 28);

  for (const auto& c : paramDefs()[size_t(oversampling)].choices) osBox.addItem(c, osBox.getNumItems() + 1);
  content.addAndMakeVisible(osBox);
  osBox.setBounds(904, 26, 110, 28);
  osBox.setTooltip("Oversampling of the analog engine (latency: 0 / 55 / 61 samples)");
  osAtt = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, paramDefs()[size_t(oversampling)].id,
                                                                             osBox);
  make<Switch>(content, ui, analog, "TOLERANCE")->setBounds(1034, 26, 124, 28);
  make<Switch>(content, ui, noise, "NOISE")->setBounds(1162, 26, 100, 28);
}

// ===========================================================================
// Sections
// ===========================================================================

void MasterEditor::buildSections()
{
  // --- INPUT: line receiver trim, class A transistor drive, 18 dB/oct HPF
  auto* in = make<Section>(content, "INPUT");
  in->setBounds(kCheek, kRowY, 150, kRowH);
  {
    const auto r = in->inner();
    make<Knob>(*in, ui, inTrim, "TRIM")->setBounds(r.getX(), r.getY() + 4, r.getWidth(), 136);
    driveKnob = make<Knob>(*in, ui, drive, "DRIVE");
    driveKnob->setBounds(r.getX(), r.getY() + 150, r.getWidth(), 170);
    driveKnob->heat = 0.f;
    make<Knob>(*in, ui, hpf, "HPF")->setBounds(r.getX(), r.getY() + 336, r.getWidth(), 136);
  }

  // --- EQUALISER
  auto* eq = make<Section>(content, "EQUALISER", "E / G");
  eq->setBounds(kCheek + 156, kRowY, 400, kRowH);
  {
    make<Switch>(*eq, ui, eqIn, "IN")->setBounds(eq->titleSwitchArea());
    const auto r = eq->inner();
    const int cw = r.getWidth() / 4;
    struct Band
    {
      int gain, freq, third;
      const char* name;
      bool shelf;
    };
    const Band bands[4] = {{hfGain, hfFreq, hfBell, "HF", true},
                           {hmfGain, hmfFreq, hmfQ, "HMF", false},
                           {lmfGain, lmfFreq, lmfQ, "LMF", false},
                           {lfGain, lfFreq, lfBell, "LF", true}};
    for (int b = 0; b < 4; ++b)
    {
      const int x = r.getX() + b * cw;
      make<Knob>(*eq, ui, bands[b].gain, bands[b].name)->setBounds(x, r.getY() + 4, cw, 150);
      make<Knob>(*eq, ui, bands[b].freq, "FREQ")->setBounds(x + 6, r.getY() + 164, cw - 12, 122);
      if (bands[b].shelf) make<Switch>(*eq, ui, bands[b].third, "BELL")->setBounds(x, r.getY() + 330, cw, 28);
      else make<Knob>(*eq, ui, bands[b].third, "Q")->setBounds(x + 10, r.getY() + 296, cw - 20, 112);
    }
    make<Switch>(*eq, ui, eqType, "G-TYPE  (proportional Q)")->setBounds(r.getX(), r.getBottom() - 40, r.getWidth(), 28);
  }

  // --- BUS COMPRESSOR / LIMITER
  auto* comp = make<Section>(content, "BUS COMPRESSOR", "82E26 / 82E27  -  dbx 202");
  comp->setBounds(kCheek + 562, kRowY, 430, kRowH);
  {
    make<Switch>(*comp, ui, compIn, "IN")->setBounds(comp->titleSwitchArea());
    const auto r = comp->inner();
    grMeter = make<mfxui::GrMeter>(*comp);
    grMeter->setBounds(r.getX(), r.getY() + 4, 252, 178);
    transfer = make<mfxui::TransferView>(*comp, ui);
    transfer->setBounds(r.getX() + 260, r.getY() + 4, r.getWidth() - 260, 178);
    const int cw = r.getWidth() / 4;
    const int y1 = r.getY() + 192, y2 = r.getY() + 340;
    make<Knob>(*comp, ui, threshold, "THRESHOLD")->setBounds(r.getX(), y1, cw, 140);
    make<Knob>(*comp, ui, ratio, "RATIO", true)->setBounds(r.getX() + cw, y1, cw, 140);
    make<Knob>(*comp, ui, attack, "ATTACK", true)->setBounds(r.getX() + 2 * cw, y1, cw, 140);
    make<Knob>(*comp, ui, release, "RELEASE", true)->setBounds(r.getX() + 3 * cw, y1, cw, 140);
    const int cw3 = r.getWidth() / 3;
    make<Knob>(*comp, ui, makeup, "MAKE-UP")->setBounds(r.getX(), y2, cw3, 140);
    make<Knob>(*comp, ui, scHpf, "SC HPF", true)->setBounds(r.getX() + cw3, y2, cw3, 140);
    make<Knob>(*comp, ui, mix, "MIX")->setBounds(r.getX() + 2 * cw3, y2, cw3, 140);
  }

  // --- HARMONICS (Modular Channel 8755 saturation block)
  auto* hx = make<Section>(content, "HARMONICS", "8755");
  hx->setBounds(kCheek + 998, kRowY, 250, kRowH);
  {
    make<Switch>(*hx, ui, hxIn, "IN")->setBounds(hx->titleSwitchArea());
    const auto r = hx->inner();
    hxDriveKnob = make<Knob>(*hx, ui, hxDrive, "DRIVE");
    hxDriveKnob->setBounds(r.getX() + 20, r.getY() + 4, r.getWidth() - 40, 170);
    hxDriveKnob->heat = 0.f;
    const int half = r.getWidth() / 2;
    make<Knob>(*hx, ui, hxMas, "MAS", true)->setBounds(r.getX(), r.getY() + 184, half, 132);
    make<Switch>(*hx, ui, hxCurve, "CURVE")->setBounds(r.getX() + half, r.getY() + 196, half, 28);
    make<Switch>(*hx, ui, hxSat, "SAT")->setBounds(r.getX() + half, r.getY() + 236, half, 28);
    make<Switch>(*hx, ui, hxHex, "HEX")->setBounds(r.getX() + half, r.getY() + 276, half, 28);
    make<Knob>(*hx, ui, hxSatFeed, "SAT FEED")->setBounds(r.getX(), r.getY() + 336, half, 140);
    make<Knob>(*hx, ui, hxDryFeed, "DRY FEED")->setBounds(r.getX() + half, r.getY() + 336, half, 140);
  }

  // --- OUTPUT: level, transistor output stage at the ceiling, meters
  auto* out = make<Section>(content, "OUTPUT");
  out->setBounds(kCheek + 1254, kRowY, kW - 2 * kCheek - 1254, kRowH);
  {
    const auto r = out->inner();
    meters = make<mfxui::LevelMeters>(*out);
    meters->setBounds(r.getX(), r.getY() + 2, r.getWidth(), 236);
    make<Switch>(*out, ui, clip, "CLIP")->setBounds(r.getX(), r.getY() + 244, r.getWidth(), 26);
    make<Knob>(*out, ui, output, "OUTPUT")->setBounds(r.getX(), r.getY() + 276, r.getWidth(), 108);
    make<Knob>(*out, ui, ceiling, "CEILING")->setBounds(r.getX(), r.getY() + 386, r.getWidth(), 108);
  }
}

// ===========================================================================

void MasterEditor::refreshNow() { tick(1.f / 30.f); }

void MasterEditor::timerCallback() { tick(1.f / 30.f); }

void MasterEditor::tick(float dt)
{
  for (auto* k : knobs) k->update();
  auto& live = proc.liveState();
  const float inL = live.inPeak[0].exchange(0.f), inR = live.inPeak[1].exchange(0.f);
  const float outL = live.outPeak[0].exchange(0.f), outR = live.outPeak[1].exchange(0.f);
  meters->setValues(inL, inR, outL, outR, live.clipDb.exchange(0.f), proc.get(ceiling), dt);
  const float gr = proc.get(compIn) >= 0.5f ? live.grDb.load() : 0.f;
  shownGr += (gr - shownGr) * (1.f - std::exp(-dt / 0.15f));
  grMeter->setValue(gr, dt);
  transfer->setLevel(live.levelDb.load());
  transfer->repaint();

  auto heatOf = [](float h) { return jlimit(0.f, 1.f, std::sqrt(std::max(h, 0.f) * 25.f)); };
  const float dh = heatOf(live.driveHeat.load()), hh = heatOf(live.hxHeat.load());
  if (std::abs(dh - driveKnob->heat) > 0.01f)
  {
    driveKnob->heat = dh;
    driveKnob->repaint();
  }
  if (std::abs(hh - hxDriveKnob->heat) > 0.01f)
  {
    hxDriveKnob->heat = hh;
    hxDriveKnob->repaint();
  }

  const int prog = proc.getCurrentProgram();
  const bool modified = proc.isProgramModified();
  if (prog != shownProgram || modified != shownModified)
  {
    shownProgram = prog;
    shownModified = modified;
    programBox.setSelectedId(prog + 1, dontSendNotification);
    programBox.setText(proc.getProgramName(prog) + (modified ? " *" : ""), dontSendNotification);
  }
  const String lat = String(proc.latencyNow()) + " smp";
  if (lat != content.latencyText)
  {
    content.latencyText = lat;
    content.repaint(1280, 0, 160, 60);
  }
  if (Time::getMillisecondCounter() - lastTouch > 1600 || lastTouch == 0) display.setText(idleLine1(), idleLine2());
}
