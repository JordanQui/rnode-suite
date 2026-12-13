#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"
#include "dsp/Presets.h"

using namespace meta;

MetaProcessor::MetaProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "METASYNTH", createLayout()), tables(std::make_unique<CurveTables>())
{
  const auto& defs = paramDefs();
  for (const auto& d : defs)
  {
    raw.push_back(apvts.getRawParameterValue(d.id));
    paramObjs.push_back(apvts.getParameter(d.id));
    // Analog Character has no host parameter: always 100 (see createLayout)
    jassert((raw.back() != nullptr && paramObjs.back() != nullptr) || paramObjs.size() == size_t(analog) + 1);
  }
  for (int f = 0; f < kNumFaders; ++f) setCurve(f, defaultCurve(f));
  engine.setCurves(tables.get());
  rebuildTuning();
  startTimerHz(15);
}

MetaProcessor::~MetaProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

// ===========================================================================
// Microtuning (as in evoPlugin)
// ===========================================================================

void MetaProcessor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

// message thread: (re)computes the tuning table when its settings change
void MetaProcessor::rebuildTuning()
{
  const int sys = juce::roundToInt(get(tuning)), root = juce::roundToInt(get(tuningRoot));
  if (sys == builtSystem && root == builtRoot && sclVersion == builtSclVersion) return;
  builtSystem = sys;
  builtRoot = root;
  builtSclVersion = sclVersion;
  TuningTable table;
  tuningResult = buildTuning(sys, root, sclText.toStdString(), kbmTextValue.toStdString(), table);
  {
    const juce::SpinLock::ScopedLockType l(tuningLock);
    pendingTable = table;
  }
  ++tableVersion;
  ++tuningInfoCounter;
}

void MetaProcessor::timerCallback()
{
  rebuildTuning();
  reportLatency();
}

juce::AudioProcessorValueTreeState::ParameterLayout MetaProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
  {
    // always fully analog: the engine keeps the default (100), no host parameter
    if (int(i) == analog) continue;
    const auto& d = defs[i];
    const int id = int(i);
    const juce::ParameterID pid{d.id, 1};
    if (d.fmt == kChoice)
    {
      juce::StringArray items;
      for (const auto& c : d.choices) items.add(c);
      layout.add(std::make_unique<juce::AudioParameterChoice>(pid, d.name, items, int(d.def - d.min)));
    }
    else if (d.stepped)
    {
      auto attrs = juce::AudioParameterIntAttributes()
                       .withStringFromValueFunction([id](int v, int) { return juce::String(valueToText(id, float(v))); })
                       .withValueFromStringFunction([id](const juce::String& s) {
                         const auto& dd = paramDefs()[size_t(id)];
                         for (int v = int(dd.min); v <= int(dd.max); ++v)
                           if (s.equalsIgnoreCase(juce::String(valueToText(id, float(v))))) return v;
                         return s.getIntValue();
                       });
      layout.add(std::make_unique<juce::AudioParameterInt>(pid, d.name, int(d.min), int(d.max), int(d.def), attrs));
    }
    else
    {
      auto attrs = juce::AudioParameterFloatAttributes()
                       .withStringFromValueFunction([id](float v, int) { return juce::String(valueToText(id, v)); })
                       .withValueFromStringFunction([](const juce::String& s) { return s.getFloatValue(); });
      layout.add(std::make_unique<juce::AudioParameterFloat>(pid, d.name, juce::NormalisableRange<float>(d.min, d.max),
                                                             d.def, attrs));
    }
  }
  return layout;
}

float MetaProcessor::get(int id) const
{
  auto* p = param(id);
  if (p == nullptr) return paramDefs()[size_t(id)].def;
  return p->convertFrom0to1(p->getValue());
}

void MetaProcessor::set(int id, float value)
{
  auto* p = param(id);
  if (p == nullptr) return;
  p->beginChangeGesture();
  p->setValueNotifyingHost(p->convertTo0to1(value));
  p->endChangeGesture();
}

bool MetaProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

// Told to the host so that it lines the track up with the others: the decimation filters of the oversampled engine are linear phase. Message thread.
void MetaProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), juce::roundToInt(raw[size_t(meta::oversampling)]->load())), {47, 11, 5, 3})));
}

void MetaProcessor::prepareToPlay(double sampleRate, int)
{
  for (size_t i = 0; i < raw.size(); ++i)
    if (raw[i] != nullptr) engine.setParam(int(i), raw[i]->load());
  engine.prepare(sampleRate);
  reportLatency();
}

// ===========================================================================
// Curves
// ===========================================================================

void MetaProcessor::setCurve(int f, CurvePoints pts)
{
  sanitize(pts);
  float table[kCurveTable + 1];
  renderTable(pts, table);
  tables->store(f, table);
  shapes[size_t(f)] = std::move(pts);
  ++curveCounter;
}

// ===========================================================================
// Audio
// ===========================================================================

void MetaProcessor::handleMidi(const juce::MidiMessage& m)
{
  if (m.isNoteOn()) engine.noteOn(m.getNoteNumber(), m.getFloatVelocity());
  else if (m.isNoteOff()) engine.noteOff(m.getNoteNumber());
  else if (m.isPitchWheel()) engine.pitchBend(float(m.getPitchWheelValue() - 8192) / 8192.f);
  else if (m.isSustainPedalOn()) engine.sustainPedal(true);
  else if (m.isSustainPedalOff()) engine.sustainPedal(false);
  else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
}

void MetaProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  keyboardState.processNextMidiBuffer(midi, 0, n, true);
  for (size_t i = 0; i < raw.size(); ++i)
    if (raw[i] != nullptr) engine.setParam(int(i), raw[i]->load(std::memory_order_relaxed));

  // tuning table: MTS-ESP is read live, the others come from the message thread
  const bool mtsOn = juce::roundToInt(engine.getParam(tuning)) == kTunMtsEsp;
  if (mtsOn)
  {
    if ((mtsPoll++ & 1023) == 0) mts.pollMaster();
    float table[128];
    for (int nn = 0; nn < 128; ++nn) table[nn] = float(nn) + mts.retuneSemitones(float(nn), ml::MTSTuning::kNoChannel);
    engine.setTuningTable(table);
    appliedTableVersion = -1;
  }
  else if (tableVersion.load() != appliedTableVersion)
  {
    const juce::SpinLock::ScopedTryLockType l(tuningLock);
    if (l.isLocked())
    {
      engine.setTuningTable(pendingTable.data());
      appliedTableVersion = tableVersion.load();
    }
  }

  bool playing = false;
  double bpm = 120.0, ppq = 0.0;
  if (auto* ph = getPlayHead())
    if (auto pos = ph->getPosition())
    {
      playing = pos->getIsPlaying();
      if (auto b = pos->getBpm()) bpm = *b;
      if (auto q = pos->getPpqPosition()) ppq = *q;
    }
  engine.setTransport(playing, bpm, ppq);

  float* L = buffer.getWritePointer(0);
  float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : L;
  int pos = 0;
  for (const auto meta : midi)
  {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos)
    {
      engine.process(L + pos, R + pos, at - pos);
      pos = at;
    }
    const auto m = meta.getMessage();
    if (m.isProgramChange()) programChangeFromMidi(bankMsb.load() * 128 + m.getProgramChangeNumber());
    else if (m.isController() && m.getControllerNumber() == 0) bankMsb = m.getControllerValue(); // Bank Select MSB
    else if (m.isSysEx()) mts.parseSysEx(m.getRawData(), m.getRawDataSize()); // MIDI Tuning Standard
    else if (mtsOn && m.isNoteOn() && mts.shouldFilterNote(m.getNoteNumber(), ml::MTSTuning::kNoChannel))
      continue; // key left unmapped by the MTS-ESP master
    else handleMidi(m);
  }
  if (pos < n) engine.process(L + pos, R + pos, n - pos);
}

// ===========================================================================
// Programs
// ===========================================================================

const juce::String MetaProcessor::getProgramName(int index)
{
  return index >= 0 && index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void MetaProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it,
  // reloading would throw away what was just edited
  if (index < 0 || index >= presets.size() || index == currentProgram.load()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadProgram(index);
  else
  {
    // curves allocate: loaded on the message thread
    pendingProgram = index;
    triggerAsyncUpdate();
  }
}

// MIDI Program Change: applied on the message thread right after
void MetaProcessor::programChangeFromMidi(int index)
{
  pendingProgram = index;
  triggerAsyncUpdate();
}

void MetaProcessor::handleAsyncUpdate()
{
  const int p = pendingProgram.exchange(-1);
  if (p >= 0 && p < presets.size()) loadProgram(p);
}

void MetaProcessor::initSound()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (!isPerformanceSetting(int(i))) set(int(i), defs[i].def);
  for (int f = 0; f < kNumFaders; ++f) setCurve(f, defaultCurve(f));
  rebuildTuning();
}

// the preset uses a Scala file it carries
bool MetaProcessor::presetScala(const MetaPreset& pr) const
{
  return juce::roundToInt(pr.values[size_t(tuning)]) == kTunScala && pr.scl.isNotEmpty();
}

void MetaProcessor::loadProgram(int index)
{
  MetaPreset pr;
  if (!presets.copy(index, pr)) return;
  for (size_t i = 0; i < pr.values.size(); ++i)
    if (!isPerformanceSetting(int(i))) set(int(i), pr.values[i]);
  for (int f = 0; f < kNumFaders; ++f) setCurve(f, pr.curves[size_t(f)]);
  if (presetScala(pr)) setScala(pr.scl, pr.kbm);
  currentProgram = index;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> MetaProcessor::captureValues() const
{
  std::vector<float> v(paramDefs().size());
  for (size_t i = 0; i < v.size(); ++i) v[i] = get(int(i));
  return v;
}

int MetaProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const bool scala = juce::roundToInt(get(tuning)) == kTunScala;
  if (presets.save(name, captureValues(), shapes, scala ? sclText : juce::String(),
                   scala ? kbmTextValue : juce::String())
      == juce::File())
    return -1;
  const int index = presets.indexOf(name.trim(), true);
  if (index >= 0)
  {
    currentProgram = index;
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
  }
  return index;
}

bool MetaProcessor::replacePreset(int index)
{
  const bool scala = juce::roundToInt(get(tuning)) == kTunScala;
  if (!presets.overwrite(index, captureValues(), shapes, scala ? sclText : juce::String(),
                         scala ? kbmTextValue : juce::String()))
    return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

bool MetaProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

bool MetaProcessor::isPresetModified() const
{
  MetaPreset pr;
  if (!presets.copy(currentProgram.load(), pr)) return false;
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (param(int(i)) != nullptr && !isPerformanceSetting(int(i)) && std::abs(get(int(i)) - pr.values[i]) > 1e-3f * (defs[i].max - defs[i].min))
      return true;
  for (int f = 0; f < kNumFaders; ++f)
  {
    const auto& a = shapes[size_t(f)];
    const auto& b = pr.curves[size_t(f)];
    if (a.size() != b.size()) return true;
    for (size_t k = 0; k < a.size(); ++k)
      if (std::abs(a[k].x - b[k].x) > 1e-4f || std::abs(a[k].y - b[k].y) > 1e-4f || std::abs(a[k].t - b[k].t) > 1e-3f)
        return true;
  }
  if (juce::roundToInt(get(tuning)) == kTunScala) return pr.scl != sclText || pr.kbm != kbmTextValue;
  return false;
}

// ===========================================================================
// State: parameters + curves
// ===========================================================================

void MetaProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  juce::ValueTree curves("CURVES");
  for (int f = 0; f < kNumFaders; ++f)
    curves.setProperty(juce::Identifier(paramDefs()[size_t(f)].id), juce::String(serialize(shapes[size_t(f)])),
                       nullptr);
  state.appendChild(curves, nullptr);
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void MetaProcessor::setStateInformation(const void* data, int sizeInBytes)
{
  auto xml = getXmlFromBinary(data, sizeInBytes);
  if (xml == nullptr || !xml->hasTagName(apvts.state.getType())) return;
  auto state = juce::ValueTree::fromXml(*xml);
  const auto curves = state.getChildWithName("CURVES");
  for (int f = 0; f < kNumFaders; ++f)
  {
    CurvePoints pts;
    if (curves.isValid())
      pts = parseCurve(curves.getProperty(juce::Identifier(paramDefs()[size_t(f)].id)).toString().toStdString());
    setCurve(f, pts.empty() ? defaultCurve(f) : pts);
  }
  if (curves.isValid()) state.removeChild(curves, nullptr);
  const auto name = state.getProperty("presetName").toString();
  setScala(state.getProperty("scl").toString(), state.getProperty("kbm").toString());
  apvts.replaceState(state);
  rebuildTuning();
  if (const int index = presets.indexOf(name); index >= 0) currentProgram = index;
}

juce::AudioProcessorEditor* MetaProcessor::createEditor() { return new MetaEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MetaProcessor(); }
