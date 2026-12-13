#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"
#include "dsp/FactoryPresets.h"

ClapProcessor::ClapProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "CLAP", createLayout())
{
  const auto& defs = clp::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getRawParameterValue(defs[i].id))
    {
      bindings.emplace_back(int(i), v);
      paramObjs.emplace_back(int(i), apvts.getParameter(defs[i].id));
    }
  currentProgram = 0; // the first program is the Init sound
  textEngine = juce::roundToInt(paramValue(clp::engine));
  rebuildTuning();
  startTimerHz(15);
}

ClapProcessor::~ClapProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout ClapProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  for (const auto& d : clp::paramDefs())
  {
    const clp::ParamDef def = d;
    if (d.isChoice())
    {
      juce::StringArray items;
      for (const auto& l : clp::choiceLabels(d)) items.add(l);
      layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{d.id, 1}, d.name, items,
                                                              int(d.def - d.min)));
      continue;
    }
    // the slots read their meaning from the selected engine
    auto* eng = &textEngine;
    auto attrs = juce::AudioParameterFloatAttributes()
                     .withStringFromValueFunction(
                         [def, eng](float v, int) { return juce::String(clp::valueToText(def, v, eng->load())); })
                     .withValueFromStringFunction([def, eng](const juce::String& s) {
                       return clp::textToValue(def, s.toStdString(), eng->load());
                     });
    juce::NormalisableRange<float> range(d.min, d.max, d.step);
    if (d.isExp())
      range = juce::NormalisableRange<float>(
          d.min, d.max, [](float s, float e, float t) { return s * std::pow(e / s, t); },
          [](float s, float e, float v) { return std::log(juce::jlimit(s, e, v) / s) / std::log(e / s); },
          [](float s, float e, float v) { return juce::jlimit(s, e, v); });
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{d.id, 1}, d.name, range, d.def, attrs));
  }
  return layout;
}

// value in native units (choices: min + item index)
float ClapProcessor::paramValue(int id) const
{
  const auto& d = clp::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    const float v = prm->convertFrom0to1(prm->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

bool ClapProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto out = layouts.getMainOutputChannelSet();
  return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

// Told to the host so that it lines the track up with the others: the decimation filters of the oversampled engine are linear phase. Message thread.
void ClapProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), juce::roundToInt(paramValue(clp::oversampling))))));
}

void ClapProcessor::prepareToPlay(double sampleRate, int)
{
  engine.prepare(sampleRate);
  reportLatency();
}

// ===========================================================================
// Microtuning
// ===========================================================================

void ClapProcessor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

void ClapProcessor::rebuildTuning()
{
  const int sys = juce::roundToInt(paramValue(clp::tuning)), root = juce::roundToInt(paramValue(clp::tuningRoot));
  if (sys == builtSystem && root == builtRoot && sclVersion == builtSclVersion) return;
  builtSystem = sys;
  builtRoot = root;
  builtSclVersion = sclVersion;
  clp::TuningTable table;
  tuningResult = clp::buildTuning(sys, root, sclText.toStdString(), kbmTextValue.toStdString(), table);
  {
    const juce::SpinLock::ScopedLockType l(tuningLock);
    pendingTable = table;
  }
  ++tableVersion;
}

void ClapProcessor::timerCallback()
{
  reportLatency();
  rebuildTuning();
  textEngine = juce::roundToInt(paramValue(clp::engine));
}

// ===========================================================================
// Audio
// ===========================================================================

void ClapProcessor::handleMidi(const juce::MidiMessage& m)
{
  if (m.isNoteOn())
    engine.noteOn(m.getNoteNumber(), m.getFloatVelocity());
  else if (m.isNoteOff())
    engine.noteOff(m.getNoteNumber());
  else if (m.isPitchWheel())
    engine.pitchBend(double(m.getPitchWheelValue() - 8192) / 8192.0);
  else if (m.isController())
    engine.controller(m.getControllerNumber(), double(m.getControllerValue()) / 127.0);
  else if (m.isChannelPressure())
    engine.channelPressure(double(m.getChannelPressureValue()) / 127.0);
  else if (m.isAftertouch())
    engine.polyPressure(m.getNoteNumber(), double(m.getAfterTouchValue()) / 127.0);
  else if (m.isAllNotesOff() || m.isAllSoundOff())
    engine.allNotesOff();
}

template <class T>
void ClapProcessor::render(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  keyboardState.processNextMidiBuffer(midi, 0, n, true);

  for (auto& [id, value] : bindings)
  {
    const auto& d = clp::paramDefs()[size_t(id)];
    const float v = value->load(std::memory_order_relaxed);
    engine.setParam(id, d.isChoice() ? d.min + v : v);
  }
  textEngine.store(juce::roundToInt(engine.getParam(clp::engine)), std::memory_order_relaxed);

  // tuning table: MTS-ESP is read live, the others come from the message thread
  const bool mtsOn = juce::roundToInt(engine.getParam(clp::tuning)) == clp::kTunMtsEsp;
  if (mtsOn)
  {
    if ((mtsPoll++ & 1023) == 0) mts.pollMaster();
    double table[128];
    for (int nn = 0; nn < 128; ++nn) table[nn] = double(nn) + double(mts.retuneSemitones(float(nn), ml::MTSTuning::kNoChannel));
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

  for (int h = pendingHits.exchange(0); h > 0; --h) engine.hit(1.0);

  T* L = buffer.getWritePointer(0);
  T* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
  T scratch[512]; // mono bus: the right side is rendered aside and summed
  int pos = 0;
  auto renderTo = [&](int from, int to) {
    while (from < to)
    {
      const int len = std::min(512, to - from);
      engine.process(L + from, R != nullptr ? R + from : scratch, len);
      if (R == nullptr)
        for (int i = 0; i < len; ++i) L[from + i] = T(0.5) * (L[from + i] + scratch[i]);
      from += len;
    }
  };
  for (const auto meta : midi)
  {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos)
    {
      renderTo(pos, at);
      pos = at;
    }
    const auto m = meta.getMessage();
    if (m.isProgramChange())
      programChangeRealtime(bankMsb.load() * 128 + m.getProgramChangeNumber());
    else if (m.isController() && m.getControllerNumber() == 0)
      bankMsb = m.getControllerValue(); // Bank Select MSB
    else if (m.isSysEx())
      mts.parseSysEx(m.getRawData(), m.getRawDataSize()); // MIDI Tuning Standard
    else if (mtsOn && m.isNoteOn() && mts.shouldFilterNote(m.getNoteNumber(), ml::MTSTuning::kNoChannel))
      continue; // key left unmapped by the MTS-ESP master
    else
      handleMidi(m);
  }
  if (pos < n) renderTo(pos, n);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

void ClapProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer& m) { render(b, m); }
void ClapProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { render(b, m); }

// ===========================================================================
// Engine menu
// ===========================================================================

void ClapProcessor::applyValues(const std::vector<float>& values)
{
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = clp::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
    prm->endChangeGesture();
  }
}

void ClapProcessor::selectEngine(int index)
{
  index = juce::jlimit(0, clp::kNumEngines - 1, index);
  auto set = [this](int id, float v) {
    auto* prm = apvts.getParameter(clp::paramDefs()[size_t(id)].id);
    const auto& d = clp::paramDefs()[size_t(id)];
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
    prm->endChangeGesture();
  };
  textEngine = index;
  set(clp::engine, float(index));
  for (int s = 0; s < clp::kNumSlots; ++s)
  {
    const auto* spec = clp::slotSpec(index, s);
    set(clp::slotParam(s), float(spec ? spec->pos(spec->def) : 0.));
    set(clp::velParam(s), 0.f);
    set(clp::wheelParam(s), 0.f);
  }
}

// ===========================================================================
// Programs / presets
// ===========================================================================

void ClapProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const ClapPreset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const auto& d = clp::paramDefs()[size_t(id)];
      const float v = pr.values[size_t(id)];
      prm->setValue(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
      engine.setParam(id, v);
    }
  });
  if (ok)
  {
    currentProgram = index;
    pendingScalaProgram = index;
    triggerAsyncUpdate();
  }
}

void ClapProcessor::handleAsyncUpdate()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  const int pending = pendingScalaProgram.exchange(-1);
  if (pending >= 0 && juce::roundToInt(paramValue(clp::tuning)) == clp::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(pending, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String ClapProcessor::getProgramName(int index)
{
  return index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void ClapProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it
  if (index == currentProgram.load() || index < 0 || index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void ClapProcessor::loadPreset(int index)
{
  std::vector<float> values;
  if (!presets.copyValues(index, values)) return;
  textEngine = juce::roundToInt(values[size_t(clp::engine)]);
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = clp::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
  }
  if (juce::roundToInt(values[size_t(clp::tuning)]) == clp::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(index, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  currentProgram = index;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> ClapProcessor::captureValues() const
{
  const auto& defs = clp::paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = paramValue(int(i));
  return v;
}

int ClapProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(clp::tuning)]) == clp::kTunScala;
  if (presets.save(name, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String()) == juce::File())
    return -1;
  const int index = presets.indexOf(name.trim(), true);
  if (index >= 0)
  {
    currentProgram = index;
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
  }
  return index;
}

bool ClapProcessor::replacePreset(int index)
{
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(clp::tuning)]) == clp::kTunScala;
  if (!presets.overwrite(index, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String()))
    return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void ClapProcessor::initSound()
{
  const auto values = clp::factoryValues(clp::factoryPresets().front());
  textEngine = juce::roundToInt(values[size_t(clp::engine)]);
  applyValues(values);
  currentProgram = 0;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

bool ClapProcessor::isPresetModified() const
{
  std::vector<float> stored;
  if (!presets.copyValues(currentProgram.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = clp::paramDefs();
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = defs[size_t(id)];
    const float tol = d.step > 0.f ? 0.5f * d.step : 1e-4f * (d.max - d.min);
    const float a = now[size_t(id)], b = stored[size_t(id)];
    const bool diff = d.isExp() ? std::abs(clp::toPos(d, a) - clp::toPos(d, b)) > 1e-4f : std::abs(a - b) > tol;
    if (diff) return true;
  }
  if (juce::roundToInt(now[size_t(clp::tuning)]) == clp::kTunScala)
  {
    juce::String scl, kbm;
    presets.copyScala(currentProgram.load(), scl, kbm);
    return scl != sclText || kbm != kbmTextValue;
  }
  return false;
}

bool ClapProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void ClapProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void ClapProcessor::setStateInformation(const void* data, int sizeInBytes)
{
  if (auto xml = getXmlFromBinary(data, sizeInBytes))
    if (xml->hasTagName(apvts.state.getType()))
    {
      auto state = juce::ValueTree::fromXml(*xml);
      const auto name = state.getProperty("presetName").toString();
      setScala(state.getProperty("scl").toString(), state.getProperty("kbm").toString());
      // a project from before the sines of the hands: it was made without them
      for (const char* id : {"bodyLevel1", "bodyLevel2"})
        if (!state.getChildWithProperty("id", id).isValid())
          state.appendChild(juce::ValueTree("PARAM", {{"id", id}, {"value", 0.f}}), nullptr);
      apvts.replaceState(state);
      textEngine = juce::roundToInt(paramValue(clp::engine));
      rebuildTuning();
      const int index = presets.indexOf(name);
      if (index >= 0) currentProgram = index;
    }
}

juce::AudioProcessorEditor* ClapProcessor::createEditor() { return new ClapEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ClapProcessor(); }
