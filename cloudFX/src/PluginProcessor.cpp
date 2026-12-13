#include "PluginProcessor.h"

#include "PluginEditor.h"

CloudProcessor::CloudProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "CLOUD", createLayout())
{
  const auto& defs = cld::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getRawParameterValue(defs[i].id))
    {
      bindings.emplace_back(int(i), v);
      paramObjs.emplace_back(int(i), apvts.getParameter(defs[i].id));
    }
  currentProgram = 0; // Init
  setLatencySamples(engine.latencySamples());
}

CloudProcessor::~CloudProcessor() { cancelPendingUpdate(); }

juce::AudioProcessorValueTreeState::ParameterLayout CloudProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  for (const auto& def : cld::paramDefs())
  {
    if (def.isChoice())
    {
      juce::StringArray items;
      for (const auto& l : cld::choiceLabels(def)) items.add(l);
      layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{def.id, 1}, def.name, items,
                                                              int(def.def - def.min)));
      continue;
    }
    if (def.format == cld::kToggle)
    {
      layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{def.id, 1}, def.name, def.def > 0.5f));
      continue;
    }
    auto toText = [def](float v, int) { return juce::String(cld::valueToText(def, v)); };
    auto fromText = [def](const juce::String& t) { return cld::textToValue(def, t.toStdString()); };
    auto attrs = juce::AudioParameterFloatAttributes().withStringFromValueFunction(toText).withValueFromStringFunction(fromText);
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{def.id, 1}, def.name, juce::NormalisableRange<float>(def.min, def.max, def.step), def.def,
        attrs));
  }
  return layout;
}

// value in native units (choices: min + item index)
float CloudProcessor::paramValue(int id) const
{
  const auto& d = cld::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    const float v = prm->convertFrom0to1(prm->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

bool CloudProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
  const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
  return (out == stereo && (in == stereo || in == mono)) || (out == mono && in == mono);
}

void CloudProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
  engine.prepare(sampleRate);
  pushParams();
  engine.reset(); // starts on the current mode / quality
  monoIn.assign(size_t(std::max(samplesPerBlock, 512)), 0.f);
  heldNotes = 0;
  setLatencySamples(engine.latencySamples());
}

void CloudProcessor::pushParams()
{
  for (auto& [id, value] : bindings)
  {
    const auto& d = cld::paramDefs()[size_t(id)];
    const float v = value->load(std::memory_order_relaxed);
    engine.setParam(id, d.isChoice() ? d.min + v : v);
  }
}

// ===========================================================================
// Audio
// ===========================================================================

void CloudProcessor::handleMidi(const juce::MidiMessage& m)
{
  if (m.isNoteOn())
  {
    engine.trigger();
    ++heldNotes;
  }
  else if (m.isNoteOff())
    heldNotes = std::max(0, heldNotes - 1);
  else if (m.isAllNotesOff() || m.isAllSoundOff())
    heldNotes = 0;
  else if (m.isProgramChange())
    programChangeRealtime(bankMsb.load() * 128 + m.getProgramChangeNumber());
  else if (m.isController() && m.getControllerNumber() == 0)
    bankMsb = m.getControllerValue(); // Bank Select MSB
}

void CloudProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  const int inChannels = getTotalNumInputChannels();
  pushParams();

  float* L = buffer.getWritePointer(0);
  float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
  const float* inR = R;
  if (inChannels < 2 || R == nullptr)
  {
    // mono input: the same signal on both inputs of the module
    if (R == nullptr)
    {
      if (int(monoIn.size()) < n) monoIn.resize(size_t(n)); // only if the host breaks its block size
      R = monoIn.data();
    }
    std::copy(L, L + n, R);
    inR = R;
  }

  // MIDI splits the block, so a trigger lands on its sample (to the 32-frame
  // block of the module, 1 ms)
  int pos = 0;
  for (const auto meta : midi)
  {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos)
    {
      engine.setGate(heldNotes > 0 || padGate.load());
      engine.process(L + pos, inR + pos, L + pos, R + pos, at - pos);
      pos = at;
    }
    handleMidi(meta.getMessage());
  }
  if (pos < n)
  {
    engine.setGate(heldNotes > 0 || padGate.load());
    engine.process(L + pos, inR + pos, L + pos, R + pos, n - pos);
  }
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

// bypass with the same delay as the processed path (no comb filtering)
void CloudProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
  const int n = buffer.getNumSamples();
  float* L = buffer.getWritePointer(0);
  if (buffer.getNumChannels() > 1)
  {
    float* R = buffer.getWritePointer(1);
    engine.processBypassed(L, R, L, R, n);
  }
  else
  {
    if (int(monoIn.size()) < n) monoIn.resize(size_t(n));
    std::copy(L, L + n, monoIn.data());
    engine.processBypassed(L, monoIn.data(), L, monoIn.data(), n);
  }
}

// ===========================================================================
// Programs / presets
// ===========================================================================

void CloudProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const CloudPreset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const auto& d = cld::paramDefs()[size_t(id)];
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

void CloudProcessor::handleAsyncUpdate()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String CloudProcessor::getProgramName(int index)
{
  return index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void CloudProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it
  if (index == currentProgram.load() || index < 0 || index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void CloudProcessor::loadPreset(int index)
{
  std::vector<float> values;
  if (!presets.copyValues(index, values)) return;
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = cld::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
  }
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> CloudProcessor::captureValues() const
{
  const auto& defs = cld::paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = isPerformanceSetting(int(i)) ? defs[i].def : paramValue(int(i));
  return v;
}

int CloudProcessor::savePreset(const juce::String& name)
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

bool CloudProcessor::replacePreset(int index)
{
  if (!presets.overwrite(index, captureValues())) return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void CloudProcessor::initSound()
{
  const auto& defs = cld::paramDefs();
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

bool CloudProcessor::isPresetModified() const
{
  std::vector<float> stored;
  if (!presets.copyValues(currentProgram.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = cld::paramDefs();
  for (auto& [id, prm] : paramObjs)
    if (!isPerformanceSetting(id) && std::abs(now[size_t(id)] - stored[size_t(id)]) > 0.5f * defs[size_t(id)].step)
      return true;
  return false;
}

bool CloudProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void CloudProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void CloudProcessor::setStateInformation(const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* CloudProcessor::createEditor() { return new CloudEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CloudProcessor(); }
