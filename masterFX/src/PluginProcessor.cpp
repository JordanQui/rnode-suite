#include "PluginProcessor.h"

#include "PluginEditor.h"

using namespace mfx;

MasterProcessor::MasterProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "MASTERFX", createLayout())
{
  for (const auto& d : paramDefs())
  {
    raw.push_back(apvts.getRawParameterValue(d.id));
    paramObjs.push_back(apvts.getParameter(d.id));
    jassert(raw.back() != nullptr && paramObjs.back() != nullptr);
  }
  pushParams();
  reportedLatency = engine.latencySamples();
  setLatencySamples(reportedLatency.load());
}

MasterProcessor::~MasterProcessor() { cancelPendingUpdate(); }

juce::AudioProcessorValueTreeState::ParameterLayout MasterProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
  {
    const auto& d = defs[i];
    const int id = int(i);
    const juce::ParameterID pid{d.id, 1};
    if (d.fmt == kOnOff)
      layout.add(std::make_unique<juce::AudioParameterBool>(pid, d.name, d.def >= 0.5f));
    else if (d.fmt == kChoice)
    {
      juce::StringArray items;
      for (const auto& c : d.choices) items.add(c);
      layout.add(std::make_unique<juce::AudioParameterChoice>(pid, d.name, items, int(d.def - d.min)));
    }
    else
    {
      juce::NormalisableRange<float> range(d.min, d.max);
      if (d.skewCentre > 0.f) range.setSkewForCentre(d.skewCentre);
      auto attrs = juce::AudioParameterFloatAttributes()
                       .withStringFromValueFunction([id](float v, int) { return juce::String(valueToText(id, v)); })
                       .withValueFromStringFunction([id](const juce::String& s) {
                         if (paramDefs()[size_t(id)].fmt == kHpf && s.trim().equalsIgnoreCase("off"))
                           return paramDefs()[size_t(id)].min;
                         const float v = s.getFloatValue();
                         return s.containsIgnoreCase("k") && paramDefs()[size_t(id)].fmt == kHz ? v * 1000.f : v;
                       });
      layout.add(std::make_unique<juce::AudioParameterFloat>(pid, d.name, range, d.def, attrs));
    }
  }
  return layout;
}

float MasterProcessor::get(int id) const
{
  auto* p = param(id);
  return p->convertFrom0to1(p->getValue());
}

void MasterProcessor::set(int id, float value)
{
  auto* p = param(id);
  p->beginChangeGesture();
  p->setValueNotifyingHost(p->convertTo0to1(value));
  p->endChangeGesture();
}

bool MasterProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
         && layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
}

void MasterProcessor::pushParams()
{
  for (size_t i = 0; i < raw.size(); ++i) engine.setParam(int(i), raw[i]->load(std::memory_order_relaxed));
}

void MasterProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
  pushParams();
  engine.prepare(sampleRate);
  const int lat = engine.latencySamples();
  reportedLatency = lat;
  setLatencySamples(lat);
  for (auto& line : bypassLine) line.assign(size_t(Engine::latencyFor(2) + 1), 0.f);
  bypassPos = 0;
  juce::ignoreUnused(samplesPerBlock);
}

void MasterProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear(c, 0, n);
  pushParams();
  jassert(buffer.getNumChannels() >= 2); // stereo only (isBusesLayoutSupported)
  float* L = buffer.getWritePointer(0);
  float* R = buffer.getWritePointer(1);

  // keep the bypass delay line fed, so switching bypass is seamless
  if (!bypassLine[0].empty())
  {
    const int size = int(bypassLine[0].size());
    int pos = bypassPos;
    for (int i = 0; i < n; ++i)
    {
      bypassLine[0][size_t(pos)] = L[i];
      bypassLine[1][size_t(pos)] = R[i];
      pos = pos + 1 >= size ? 0 : pos + 1;
    }
    bypassPos = pos;
  }
  engine.process(L, R, n);

  // the OVERSAMPLING setting changes the latency: told to the host from the
  // message thread
  if (engine.latencySamples() != reportedLatency.load())
  {
    reportedLatency = engine.latencySamples();
    triggerAsyncUpdate();
  }
}

// bypass with the same delay as the processed path (no comb filtering
// against parallel tracks, no jump when switching)
void MasterProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
  const int lat = reportedLatency.load();
  if (lat <= 0 || bypassLine[0].empty()) return;
  const int size = int(bypassLine[0].size());
  for (int i = 0; i < buffer.getNumSamples(); ++i)
  {
    int rd = bypassPos - lat;
    if (rd < 0) rd += size;
    for (int c = 0; c < std::min(2, buffer.getNumChannels()); ++c)
    {
      auto& line = bypassLine[size_t(c)];
      const float in = buffer.getSample(c, i);
      line[size_t(bypassPos)] = in;
      buffer.setSample(c, i, line[size_t(rd)]);
    }
    bypassPos = bypassPos + 1 >= size ? 0 : bypassPos + 1;
  }
}

void MasterProcessor::handleAsyncUpdate()
{
  setLatencySamples(reportedLatency.load());
  const int p = pendingProgram.exchange(-1);
  if (p >= 0) loadProgram(p);
}

// ===========================================================================
// Programs
// ===========================================================================

const juce::String MasterProcessor::getProgramName(int index)
{
  const auto& progs = factoryPrograms();
  return index >= 0 && index < int(progs.size()) ? juce::String(progs[size_t(index)].name) : juce::String("-");
}

void MasterProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back: reloading would throw edits away
  if (index < 0 || index >= getNumPrograms() || index == currentProgram.load()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadProgram(index);
  else
  {
    pendingProgram = index;
    triggerAsyncUpdate();
  }
}

void MasterProcessor::loadProgram(int index)
{
  if (index < 0 || index >= getNumPrograms()) return;
  const auto v = programValues(index);
  for (int i = 0; i < kNumParams; ++i)
    if (!isPerformanceSetting(i)) set(i, v[size_t(i)]);
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

bool MasterProcessor::isProgramModified() const
{
  const auto v = programValues(currentProgram.load());
  const auto& defs = paramDefs();
  for (int i = 0; i < kNumParams; ++i)
    if (!isPerformanceSetting(i)
        && std::abs(get(i) - v[size_t(i)]) > 1e-3f * (defs[size_t(i)].max - defs[size_t(i)].min))
      return true;
  return false;
}

// ===========================================================================
// State
// ===========================================================================

void MasterProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("program", currentProgram.load(), nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void MasterProcessor::setStateInformation(const void* data, int sizeInBytes)
{
  auto xml = getXmlFromBinary(data, sizeInBytes);
  if (xml == nullptr || !xml->hasTagName(apvts.state.getType())) return;
  auto state = juce::ValueTree::fromXml(*xml);
  const int prog = state.getProperty("program", 0);
  apvts.replaceState(state);
  currentProgram = juce::jlimit(0, getNumPrograms() - 1, prog);
}

juce::AudioProcessorEditor* MasterProcessor::createEditor() { return new MasterEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MasterProcessor(); }
