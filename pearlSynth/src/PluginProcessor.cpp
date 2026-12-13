#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"

PearlProcessor::PearlProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PEARL", createLayout())
{
  const auto& defs = prl::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getRawParameterValue(defs[i].id))
    {
      bindings.emplace_back(int(i), v);
      paramObjs.emplace_back(int(i), apvts.getParameter(defs[i].id));
    }
  // the first program is the Init sound
  currentProgram = 0;
  rebuildTuning();
  startTimerHz(15);
}

PearlProcessor::~PearlProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout PearlProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  for (const auto& d : prl::paramDefs())
  {
    const prl::ParamDef def = d;
    if (d.isChoice())
    {
      juce::StringArray items;
      for (const auto& l : prl::choiceLabels(d)) items.add(l);
      layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{d.id, 1}, d.name, items,
                                                              int(d.def - d.min)));
      continue;
    }
    auto attrs = juce::AudioParameterFloatAttributes()
                     .withStringFromValueFunction([def](float v, int) { return juce::String(prl::valueToText(def, v)); })
                     .withValueFromStringFunction(
                         [def](const juce::String& s) { return prl::textToValue(def, s.toStdString()); });
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{d.id, 1}, d.name,
                                                           juce::NormalisableRange<float>(d.min, d.max, d.step),
                                                           d.def, attrs));
  }
  return layout;
}

// value in native units (choices: min + item index)
float PearlProcessor::paramValue(int id) const
{
  const auto& d = prl::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    const float v = prm->convertFrom0to1(prm->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

bool PearlProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto out = layouts.getMainOutputChannelSet();
  return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

// Told to the host so that it lines the track up with the others: the decimation filters of the oversampled engine are linear phase. Message thread.
void PearlProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), juce::roundToInt(paramValue(prl::oversampling))))));
}

void PearlProcessor::prepareToPlay(double sampleRate, int)
{
  engine.prepare(sampleRate);
  reportLatency();
}

// ===========================================================================
// Microtuning
// ===========================================================================

void PearlProcessor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

void PearlProcessor::rebuildTuning()
{
  const int sys = juce::roundToInt(paramValue(prl::tuning)), root = juce::roundToInt(paramValue(prl::tuningRoot));
  if (sys == builtSystem && root == builtRoot && sclVersion == builtSclVersion) return;
  builtSystem = sys;
  builtRoot = root;
  builtSclVersion = sclVersion;
  prl::TuningTable table;
  tuningResult = prl::buildTuning(sys, root, sclText.toStdString(), kbmTextValue.toStdString(), table);
  {
    const juce::SpinLock::ScopedLockType l(tuningLock);
    pendingTable = table;
  }
  ++tableVersion;
}

void PearlProcessor::timerCallback()
{
  rebuildTuning();
  reportLatency();
}

// ===========================================================================
// Audio
// ===========================================================================

void PearlProcessor::handleMidi(const juce::MidiMessage& m)
{
  if (m.isNoteOn())
    engine.noteOn(m.getNoteNumber(), m.getFloatVelocity());
  else if (m.isNoteOff())
    engine.noteOff(m.getNoteNumber());
  else if (m.isPitchWheel())
    engine.pitchBend(float(m.getPitchWheelValue() - 8192) / 8192.f);
  else if (m.isController())
    engine.controller(m.getControllerNumber(), float(m.getControllerValue()) / 127.f);
  else if (m.isAllNotesOff() || m.isAllSoundOff())
    engine.allNotesOff();
}

void PearlProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  keyboardState.processNextMidiBuffer(midi, 0, n, true);

  for (auto& [id, value] : bindings)
  {
    const auto& d = prl::paramDefs()[size_t(id)];
    const float v = value->load(std::memory_order_relaxed);
    engine.setParam(id, d.isChoice() ? d.min + v : v);
  }

  // tuning table: MTS-ESP is read live, the others come from the message thread
  const bool mtsOn = juce::roundToInt(engine.getParam(prl::tuning)) == prl::kTunMtsEsp;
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

  for (int h = pendingHits.exchange(0); h > 0; --h) engine.hit(1.f);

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
  if (pos < n) engine.process(L + pos, R + pos, n - pos);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

// ===========================================================================
// Programs / presets
// ===========================================================================

void PearlProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const PearlPreset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const auto& d = prl::paramDefs()[size_t(id)];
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

void PearlProcessor::handleAsyncUpdate()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  const int pending = pendingScalaProgram.exchange(-1);
  if (pending >= 0 && juce::roundToInt(paramValue(prl::tuning)) == prl::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(pending, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String PearlProcessor::getProgramName(int index)
{
  return index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void PearlProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it
  if (index == currentProgram.load() || index < 0 || index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void PearlProcessor::loadPreset(int index)
{
  std::vector<float> values;
  if (!presets.copyValues(index, values)) return;
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = prl::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
  }
  if (juce::roundToInt(values[size_t(prl::tuning)]) == prl::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(index, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  currentProgram = index;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> PearlProcessor::captureValues() const
{
  const auto& defs = prl::paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = paramValue(int(i));
  return v;
}

int PearlProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(prl::tuning)]) == prl::kTunScala;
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

bool PearlProcessor::replacePreset(int index)
{
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(prl::tuning)]) == prl::kTunScala;
  if (!presets.overwrite(index, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String()))
    return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void PearlProcessor::initSound()
{
  const auto& defs = prl::paramDefs();
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = defs[size_t(id)];
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? d.def - d.min : d.def));
    prm->endChangeGesture();
  }
  currentProgram = 0;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

bool PearlProcessor::isPresetModified() const
{
  std::vector<float> stored;
  if (!presets.copyValues(currentProgram.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = prl::paramDefs();
  for (auto& [id, prm] : paramObjs)
    if (!isPerformanceSetting(id) && std::abs(now[size_t(id)] - stored[size_t(id)]) > 0.5f * defs[size_t(id)].step)
      return true;
  if (juce::roundToInt(now[size_t(prl::tuning)]) == prl::kTunScala)
  {
    juce::String scl, kbm;
    presets.copyScala(currentProgram.load(), scl, kbm);
    return scl != sclText || kbm != kbmTextValue;
  }
  return false;
}

bool PearlProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void PearlProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void PearlProcessor::setStateInformation(const void* data, int sizeInBytes)
{
  if (auto xml = getXmlFromBinary(data, sizeInBytes))
    if (xml->hasTagName(apvts.state.getType()))
    {
      auto state = juce::ValueTree::fromXml(*xml);
      const auto name = state.getProperty("presetName").toString();
      setScala(state.getProperty("scl").toString(), state.getProperty("kbm").toString());
      apvts.replaceState(state);
      rebuildTuning();
      const int index = presets.indexOf(name);
      if (index >= 0) currentProgram = index;
    }
}

juce::AudioProcessorEditor* PearlProcessor::createEditor() { return new PearlEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PearlProcessor(); }
