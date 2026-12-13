#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"

SnareProcessor::SnareProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "SNARE", createLayout())
{
  const auto& defs = snr::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getRawParameterValue(defs[i].id))
    {
      bindings.emplace_back(int(i), v);
      paramObjs.emplace_back(int(i), apvts.getParameter(defs[i].id));
    }
  // the first program is the Init sound
  currentProgram = 0;
  startTimerHz(5);
}

SnareProcessor::~SnareProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout SnareProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  for (const auto& d : snr::paramDefs())
  {
    // always fully analog: the engine keeps the default (100), no host parameter
    if (&d == &snr::paramDefs()[size_t(snr::analog)]) continue;
    const snr::ParamDef def = d;
    if (d.isChoice())
    {
      juce::StringArray items;
      for (const auto& l : snr::choiceLabels(d)) items.add(l);
      layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{d.id, 1}, d.name, items,
                                                              int(d.def - d.min)));
      continue;
    }
    auto attrs = juce::AudioParameterFloatAttributes()
                     .withStringFromValueFunction([def](float v, int) { return juce::String(snr::valueToText(def, v)); })
                     .withValueFromStringFunction(
                         [def](const juce::String& s) { return snr::textToValue(def, s.toStdString()); });
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{d.id, 1}, d.name,
                                                           juce::NormalisableRange<float>(d.min, d.max, d.step),
                                                           d.def, attrs));
  }
  return layout;
}

// value in native units (choices: min + item index)
float SnareProcessor::paramValue(int id) const
{
  const auto& d = snr::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    const float v = prm->convertFrom0to1(prm->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

bool SnareProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto out = layouts.getMainOutputChannelSet();
  return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

// Told to the host so that it lines the track up with the others: the decimation filters of the oversampled engine are linear phase. Message thread.
void SnareProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), juce::roundToInt(paramValue(snr::oversampling))))));
}

void SnareProcessor::prepareToPlay(double sampleRate, int)
{
  engine.prepare(sampleRate);
  reportLatency();
}

// ===========================================================================
// Audio
// ===========================================================================

void SnareProcessor::handleMidi(const juce::MidiMessage& m)
{
  if (m.isNoteOn())
    engine.noteOn(m.getNoteNumber(), snr::real(m.getFloatVelocity()));
  else if (m.isNoteOff())
    engine.noteOff(m.getNoteNumber());
  else if (m.isPitchWheel())
    engine.pitchBend(snr::real(m.getPitchWheelValue() - 8192) / 8192.0);
  else if (m.isChannelPressure())
    engine.channelPressure(snr::real(m.getChannelPressureValue()) / 127.0);
  else if (m.isAftertouch())
    engine.polyPressure(m.getNoteNumber(), snr::real(m.getAfterTouchValue()) / 127.0);
  else if (m.isController())
    engine.controller(m.getControllerNumber(), snr::real(m.getControllerValue()) / 127.0);
  else if (m.isAllNotesOff() || m.isAllSoundOff())
    engine.allNotesOff();
}

void SnareProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
  processAny(buffer, midi);
}

void SnareProcessor::processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi)
{
  processAny(buffer, midi);
}

// The engine computes in snr::real (64-bit by default). A host buffer of the
// same type is written directly, any other one through a scratch buffer.
template <typename T>
void SnareProcessor::processAny(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  keyboardState.processNextMidiBuffer(midi, 0, n, true);

  for (auto& [id, value] : bindings)
  {
    const auto& d = snr::paramDefs()[size_t(id)];
    const float v = value->load(std::memory_order_relaxed);
    engine.setParam(id, snr::real(d.isChoice() ? d.min + v : v));
  }

  for (int h = pendingHits.exchange(0); h > 0; --h) engine.hit(snr::real(padVelocity.load()));

  T* L = buffer.getWritePointer(0);
  T* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr; // mono bus: fold
  constexpr int kScratch = 256;
  snr::real sL[kScratch], sR[kScratch];
  int pos = 0;
  auto render = [&](int from, int to) {
    if constexpr (std::is_same_v<T, snr::real>)
      if (R != nullptr)
      {
        engine.process(L + from, R + from, to - from);
        return;
      }
    for (int s = from; s < to;)
    {
      const int len = std::min(kScratch, to - s);
      engine.process(sL, sR, len);
      if (R != nullptr)
        for (int i = 0; i < len; ++i)
        {
          L[s + i] = T(sL[i]);
          R[s + i] = T(sR[i]);
        }
      else
        for (int i = 0; i < len; ++i) L[s + i] = T(0.5 * (sL[i] + sR[i]));
      s += len;
    }
  };
  for (const auto meta : midi)
  {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos)
    {
      render(pos, at);
      pos = at;
    }
    const auto m = meta.getMessage();
    if (m.isProgramChange())
      programChangeRealtime(bankMsb.load() * 128 + m.getProgramChangeNumber());
    else if (m.isController() && m.getControllerNumber() == 0)
      bankMsb = m.getControllerValue(); // Bank Select MSB
    else
      handleMidi(m);
  }
  if (pos < n) render(pos, n);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

// ===========================================================================
// Programs / presets
// ===========================================================================

void SnareProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const SnarePreset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const auto& d = snr::paramDefs()[size_t(id)];
      const float v = pr.values[size_t(id)];
      prm->setValue(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
      engine.setParam(id, v);
    }
  });
  if (ok)
  {
    currentProgram = index;
    triggerAsyncUpdate();
  }
}

void SnareProcessor::handleAsyncUpdate()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String SnareProcessor::getProgramName(int index)
{
  return index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void SnareProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it
  if (index == currentProgram.load() || index < 0 || index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void SnareProcessor::loadPreset(int index)
{
  std::vector<float> values;
  if (!presets.copyValues(index, values)) return;
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = snr::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
  }
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> SnareProcessor::captureValues() const
{
  const auto& defs = snr::paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = paramValue(int(i));
  return v;
}

int SnareProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  if (presets.save(name, captureValues()) == juce::File()) return -1;
  const int index = presets.indexOf(name.trim(), true);
  if (index >= 0)
  {
    currentProgram = index;
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
  }
  return index;
}

bool SnareProcessor::replacePreset(int index)
{
  if (!presets.overwrite(index, captureValues())) return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void SnareProcessor::initSound()
{
  const auto& defs = snr::paramDefs();
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = defs[size_t(id)];
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? d.def - d.min : d.def));
    prm->endChangeGesture();
  }
  currentProgram = 0;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

bool SnareProcessor::isPresetModified() const
{
  std::vector<float> stored;
  if (!presets.copyValues(currentProgram.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = snr::paramDefs();
  for (auto& [id, prm] : paramObjs)
    if (!isPerformanceSetting(id) && std::abs(now[size_t(id)] - stored[size_t(id)]) > 0.5f * defs[size_t(id)].step)
      return true;
  return false;
}

bool SnareProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void SnareProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void SnareProcessor::setStateInformation(const void* data, int sizeInBytes)
{
  if (auto xml = getXmlFromBinary(data, sizeInBytes))
    if (xml->hasTagName(apvts.state.getType()))
    {
      auto state = juce::ValueTree::fromXml(*xml);
      const auto name = state.getProperty("presetName").toString();
      apvts.replaceState(state);
      const int index = presets.indexOf(name);
      if (index >= 0) currentProgram = index;
    }
}

juce::AudioProcessorEditor* SnareProcessor::createEditor() { return new SnareEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SnareProcessor(); }
