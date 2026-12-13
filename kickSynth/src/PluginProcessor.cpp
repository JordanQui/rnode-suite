#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"

KickProcessor::KickProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "KICK", createLayout())
{
  const auto& defs = kck::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getRawParameterValue(defs[i].id))
    {
      bindings.emplace_back(int(i), v);
      paramObjs.emplace_back(int(i), apvts.getParameter(defs[i].id));
    }
  engineRaw = apvts.getRawParameterValue(kck::paramDefs()[kck::engine].id);
  // the first program is the Init sound
  currentProgram = 0;
  rebuildTuning();
  startTimerHz(15);
}

KickProcessor::~KickProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout KickProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  const auto& defs = kck::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
  {
    // always fully analog: the engine keeps the default (100), no host parameter
    if (int(i) == kck::analog) continue;
    const kck::ParamDef def = defs[i];
    if (def.isChoice())
    {
      juce::StringArray items;
      for (const auto& l : kck::choiceLabels(def)) items.add(l);
      layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{def.id, 1}, def.name, items,
                                                              int(def.def - def.min)));
      continue;
    }
    const int id = int(i);
    // the slots read and print their value in the units of the selected engine
    auto toText = [this, def, id](float v, int) {
      if (kck::isSlot(id) && engineRaw != nullptr)
        return juce::String(kck::slotText(juce::roundToInt(engineRaw->load()), id - kck::p1, v));
      return juce::String(kck::valueToText(def, v));
    };
    auto fromText = [this, def, id](const juce::String& t) {
      if (kck::isSlot(id) && engineRaw != nullptr)
        return kck::slotTextToPosition(juce::roundToInt(engineRaw->load()), id - kck::p1, t.toStdString());
      return kck::textToValue(def, t.toStdString());
    };
    auto attrs = juce::AudioParameterFloatAttributes().withStringFromValueFunction(toText).withValueFromStringFunction(fromText);
    juce::NormalisableRange<float> range(def.min, def.max, def.step);
    if (def.expo)
      range = juce::NormalisableRange<float>(
          def.min, def.max, [def](float, float, float n) { return def.fromNorm(n); },
          [def](float, float, float v) { return def.toNorm(v); },
          [def](float, float, float v) { return juce::jlimit(def.min, def.max, v); });
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{def.id, 1}, def.name, range, def.def, attrs));
  }
  return layout;
}

int KickProcessor::currentEngine() const { return juce::roundToInt(paramValue(kck::engine)); }

void KickProcessor::setParamValue(int id, float value)
{
  const auto& d = kck::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? value - d.min : value));
    prm->endChangeGesture();
  }
}

void KickProcessor::selectEngine(int index)
{
  index = juce::jlimit(0, int(kck::kNumEngines) - 1, index);
  setParamValue(kck::engine, float(index));
  const auto& spec = kck::engineSpec(index);
  for (int k = 0; k < kck::kNumSlots; ++k)
  {
    const float pos = k < int(spec.params.size()) ? kck::slotPosition(spec.params[size_t(k)], spec.params[size_t(k)].def)
                                                  : 0.5f;
    setParamValue(kck::slotParam(k), pos);
    setParamValue(kck::velParam(k), 0.f);
    setParamValue(kck::wheelParam(k), 0.f);
  }
}

// value in native units (choices: min + item index)
float KickProcessor::paramValue(int id) const
{
  const auto& d = kck::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    const float v = prm->convertFrom0to1(prm->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

bool KickProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto out = layouts.getMainOutputChannelSet();
  return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

// Told to the host so that it lines the track up with the others: the decimation filters of the oversampled engine are linear phase. Message thread.
void KickProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), juce::roundToInt(paramValue(kck::oversampling))))));
}

void KickProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
  scratchL.assign(size_t(std::max(samplesPerBlock, 512)), 0.0);
  scratchR.assign(scratchL.size(), 0.0);
  engine.prepare(sampleRate);
  reportLatency();
}

// ===========================================================================
// Microtuning
// ===========================================================================

void KickProcessor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

void KickProcessor::rebuildTuning()
{
  const int sys = juce::roundToInt(paramValue(kck::tuning)), root = juce::roundToInt(paramValue(kck::tuningRoot));
  if (sys == builtSystem && root == builtRoot && sclVersion == builtSclVersion) return;
  builtSystem = sys;
  builtRoot = root;
  builtSclVersion = sclVersion;
  kck::TuningTable table;
  tuningResult = kck::buildTuning(sys, root, sclText.toStdString(), kbmTextValue.toStdString(), table);
  {
    const juce::SpinLock::ScopedLockType l(tuningLock);
    pendingTable = table;
  }
  ++tableVersion;
}

void KickProcessor::timerCallback()
{
  rebuildTuning();
  reportLatency();
}

// ===========================================================================
// Audio
// ===========================================================================

void KickProcessor::handleMidi(const juce::MidiMessage& m)
{
  if (m.isNoteOn())
    engine.noteOn(m.getNoteNumber(), m.getFloatVelocity());
  else if (m.isNoteOff())
    engine.noteOff(m.getNoteNumber());
  else if (m.isChannelPressure())
    engine.channelPressure(float(m.getChannelPressureValue()) / 127.f);
  else if (m.isAftertouch())
    engine.polyPressure(m.getNoteNumber(), float(m.getAfterTouchValue()) / 127.f);
  else if (m.isPitchWheel())
    engine.pitchBend(float(m.getPitchWheelValue() - 8192) / 8192.f);
  else if (m.isController())
    engine.controller(m.getControllerNumber(), float(m.getControllerValue()) / 127.f);
  else if (m.isAllNotesOff() || m.isAllSoundOff())
    engine.allNotesOff();
}

// the engine renders in kck::real (64 bits): straight into a 64-bit host
// buffer, through the scratch buffers into a 32-bit one
template <typename T>
void KickProcessor::renderSpan(T* L, T* R, int n)
{
  if constexpr (std::is_same_v<T, kck::real>)
    engine.process(L, R, n);
  else
  {
    const bool mono = R == L;
    int done = 0;
    while (done < n)
    {
      const int m = std::min(n - done, int(scratchL.size()));
      engine.process(scratchL.data(), mono ? scratchL.data() : scratchR.data(), m);
      for (int i = 0; i < m; ++i) L[done + i] = T(scratchL[size_t(i)]);
      if (!mono)
        for (int i = 0; i < m; ++i) R[done + i] = T(scratchR[size_t(i)]);
      done += m;
    }
  }
}

void KickProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) { renderBlock(buffer, midi); }
void KickProcessor::processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi) { renderBlock(buffer, midi); }

template <typename T>
void KickProcessor::renderBlock(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  keyboardState.processNextMidiBuffer(midi, 0, n, true);

  for (auto& [id, value] : bindings)
  {
    const auto& d = kck::paramDefs()[size_t(id)];
    const float v = value->load(std::memory_order_relaxed);
    engine.setParam(id, d.isChoice() ? d.min + v : v);
  }

  // tuning table: MTS-ESP is read live, the others come from the message thread
  const bool mtsOn = juce::roundToInt(engine.getParam(kck::tuning)) == kck::kTunMtsEsp;
  if (mtsOn)
  {
    if ((mtsPoll++ & 1023) == 0) mts.pollMaster();
    kck::real table[128];
    for (int nn = 0; nn < 128; ++nn) table[nn] = kck::real(nn) + mts.retuneSemitones(float(nn), ml::MTSTuning::kNoChannel);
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

  if (scratchL.empty())
  {
    scratchL.assign(512, 0.0);
    scratchR.assign(512, 0.0);
  }
  T* L = buffer.getWritePointer(0);
  T* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : L;
  int pos = 0;
  for (const auto meta : midi)
  {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos)
    {
      renderSpan(L + pos, R + pos, at - pos);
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
  if (pos < n) renderSpan(L + pos, R + pos, n - pos);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

// ===========================================================================
// Programs / presets
// ===========================================================================

void KickProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const KickPreset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const auto& d = kck::paramDefs()[size_t(id)];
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

void KickProcessor::handleAsyncUpdate()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  const int pending = pendingScalaProgram.exchange(-1);
  if (pending >= 0 && juce::roundToInt(paramValue(kck::tuning)) == kck::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(pending, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String KickProcessor::getProgramName(int index)
{
  return index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void KickProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it
  if (index == currentProgram.load() || index < 0 || index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void KickProcessor::loadPreset(int index)
{
  std::vector<float> values;
  if (!presets.copyValues(index, values)) return;
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = kck::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
  }
  if (juce::roundToInt(values[size_t(kck::tuning)]) == kck::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(index, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  currentProgram = index;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> KickProcessor::captureValues() const
{
  const auto& defs = kck::paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = paramValue(int(i));
  return v;
}

int KickProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(kck::tuning)]) == kck::kTunScala;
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

bool KickProcessor::replacePreset(int index)
{
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(kck::tuning)]) == kck::kTunScala;
  if (!presets.overwrite(index, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String()))
    return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void KickProcessor::initSound()
{
  const auto& defs = kck::paramDefs();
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

bool KickProcessor::isPresetModified() const
{
  std::vector<float> stored;
  if (!presets.copyValues(currentProgram.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = kck::paramDefs();
  for (auto& [id, prm] : paramObjs)
    if (!isPerformanceSetting(id) && std::abs(now[size_t(id)] - stored[size_t(id)]) > 0.5f * defs[size_t(id)].step)
      return true;
  if (juce::roundToInt(now[size_t(kck::tuning)]) == kck::kTunScala)
  {
    juce::String scl, kbm;
    presets.copyScala(currentProgram.load(), scl, kbm);
    return scl != sclText || kbm != kbmTextValue;
  }
  return false;
}

bool KickProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void KickProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void KickProcessor::setStateInformation(const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* KickProcessor::createEditor() { return new KickEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KickProcessor(); }
