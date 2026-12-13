#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"

juce::AudioProcessor::BusesProperties D1kProcessor::buses()
{
  auto b = BusesProperties().withOutput("Mix", juce::AudioChannelSet::stereo(), true);
  static const char* names[] = {"Drum 1", "Drum 2", "Snare", "Cymbal"};
  for (int v = 0; v < d1k::kNumVoices; ++v) b = b.withOutput(names[v], juce::AudioChannelSet::stereo(), false);
  return b;
}

D1kProcessor::D1kProcessor() : AudioProcessor(buses()), apvts(*this, nullptr, "D1K", createLayout())
{
  const auto& defs = d1k::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getRawParameterValue(defs[i].id))
    {
      bindings.emplace_back(int(i), v);
      paramObjs.emplace_back(int(i), apvts.getParameter(defs[i].id));
    }
  for (auto& p : pendingPad) p = 0.f;
  currentProgram = 0;
  startTimerHz(5);
}

D1kProcessor::~D1kProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout D1kProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  for (const auto& d : d1k::paramDefs())
  {
    const d1k::ParamDef def = d;
    if (d.isChoice())
    {
      juce::StringArray items;
      for (const auto& l : d1k::choiceLabels(d)) items.add(l);
      layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{d.id, 1}, d.name, items,
                                                              int(d.def - d.min)));
      continue;
    }
    auto attrs = juce::AudioParameterFloatAttributes()
                     .withStringFromValueFunction([def](float v, int) { return juce::String(d1k::valueToText(def, v)); })
                     .withValueFromStringFunction(
                         [def](const juce::String& s) { return d1k::textToValue(def, s.toStdString()); });
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{d.id, 1}, d.name,
                                                           juce::NormalisableRange<float>(d.min, d.max, d.step),
                                                           d.def, attrs));
  }
  return layout;
}

float D1kProcessor::paramValue(int id) const
{
  const auto& d = d1k::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    const float v = prm->convertFrom0to1(prm->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

bool D1kProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto main = layouts.getMainOutputChannelSet();
  if (main != juce::AudioChannelSet::stereo() && main != juce::AudioChannelSet::mono()) return false;
  for (int b = 1; b < layouts.outputBuses.size(); ++b)
  {
    const auto& s = layouts.outputBuses.getReference(b);
    if (!s.isDisabled() && s != juce::AudioChannelSet::stereo() && s != juce::AudioChannelSet::mono()) return false;
  }
  return layouts.inputBuses.isEmpty();
}

// Told to the host so that it lines the track up with the others: the decimation filters of the oversampled engine are linear phase. Message thread.
void D1kProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), juce::roundToInt(paramValue(d1k::oversampling))))));
}

void D1kProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
  for (auto& b : auxBuf) b.assign(size_t(std::max(1, samplesPerBlock)), 0.f);
  engine.prepare(sampleRate);
  reportLatency();
}

void D1kProcessor::hitFromUi(int voice, float velocity)
{
  if (voice >= 0 && voice < d1k::kNumVoices) pendingPad[size_t(voice)] = juce::jlimit(0.01f, 1.f, velocity);
}

// ===========================================================================
// Audio
// ===========================================================================

void D1kProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();

  for (auto& [id, value] : bindings)
  {
    const auto& d = d1k::paramDefs()[size_t(id)];
    const float v = value->load(std::memory_order_relaxed);
    engine.setParam(id, d.isChoice() ? d.min + v : v);
  }
  for (int v = 0; v < d1k::kNumVoices; ++v)
    if (const float vel = pendingPad[size_t(v)].exchange(0.f); vel > 0.f) engine.hit(v, vel);

  // direct outputs: only the enabled aux buses are rendered
  float* direct[d1k::kNumVoices]{};
  bool anyDirect = false;
  for (int v = 0; v < d1k::kNumVoices; ++v)
  {
    const int bus = v + 1;
    if (bus < getBusCount(false) && getBus(false, bus) != nullptr && getBus(false, bus)->isEnabled()
        && getBus(false, bus)->getNumberOfChannels() > 0)
    {
      if (int(auxBuf[v].size()) < n) auxBuf[v].assign(size_t(n), 0.f); // host exceeded the announced block
      direct[v] = auxBuf[v].data();
      anyDirect = true;
    }
  }

  auto main = getBusBuffer(buffer, false, 0);
  float* L = main.getWritePointer(0);
  float* R = main.getNumChannels() > 1 ? main.getWritePointer(1) : nullptr;
  int pos = 0;
  auto render = [&](int to) {
    if (to <= pos) return;
    float* d[d1k::kNumVoices];
    for (int v = 0; v < d1k::kNumVoices; ++v) d[v] = direct[v] ? direct[v] + pos : nullptr;
    engine.process(L + pos, R ? R + pos : nullptr, to - pos, anyDirect ? d : nullptr);
    pos = to;
  };
  for (const auto meta : midi)
  {
    render(juce::jlimit(0, n, meta.samplePosition));
    const auto m = meta.getMessage();
    if (m.isNoteOn())
    {
      int lv = learnVoice.load();
      if (lv >= 0 && learnVoice.compare_exchange_strong(lv, -1))
      {
        learnedVoice = lv;
        learnedNote = m.getNoteNumber();
        triggerAsyncUpdate();
      }
      engine.noteOn(m.getNoteNumber(), m.getFloatVelocity());
    }
    else if (m.isProgramChange())
      programChangeRealtime(bankMsb.load() * 128 + m.getProgramChangeNumber());
    else if (m.isController() && m.getControllerNumber() == 0)
      bankMsb = m.getControllerValue();
  }
  render(n);

  for (int v = 0; v < d1k::kNumVoices; ++v)
  {
    const int bus = v + 1;
    if (direct[v] == nullptr) continue;
    auto out = getBusBuffer(buffer, false, bus);
    for (int c = 0; c < out.getNumChannels(); ++c) out.copyFrom(c, 0, direct[v], n);
  }
}

// ===========================================================================
// Programs / presets
// ===========================================================================

void D1kProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const D1kPreset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const auto& d = d1k::paramDefs()[size_t(id)];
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

void D1kProcessor::handleAsyncUpdate()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  const int lv = learnedVoice.exchange(-1);
  if (lv >= 0)
    if (auto* prm = apvts.getParameter(d1k::paramDefs()[size_t(d1k::noteParam(lv))].id))
    {
      prm->beginChangeGesture();
      prm->setValueNotifyingHost(prm->convertTo0to1(float(learnedNote.load())));
      prm->endChangeGesture();
    }
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String D1kProcessor::getProgramName(int index)
{
  return index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void D1kProcessor::setCurrentProgram(int index)
{
  if (index == currentProgram.load() || index < 0 || index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void D1kProcessor::loadPreset(int index)
{
  std::vector<float> values;
  if (!presets.copyValues(index, values)) return;
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = d1k::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
  }
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> D1kProcessor::captureValues() const
{
  const auto& defs = d1k::paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = paramValue(int(i));
  return v;
}

int D1kProcessor::savePreset(const juce::String& name)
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

bool D1kProcessor::replacePreset(int index)
{
  if (!presets.overwrite(index, captureValues())) return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void D1kProcessor::initSound()
{
  const auto& defs = d1k::paramDefs();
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

bool D1kProcessor::isPresetModified() const
{
  std::vector<float> stored;
  if (!presets.copyValues(currentProgram.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = d1k::paramDefs();
  for (auto& [id, prm] : paramObjs)
    if (!isPerformanceSetting(id) && std::abs(now[size_t(id)] - stored[size_t(id)]) > 0.5f * defs[size_t(id)].step)
      return true;
  return false;
}

bool D1kProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void D1kProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void D1kProcessor::setStateInformation(const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* D1kProcessor::createEditor() { return new D1kEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new D1kProcessor(); }
