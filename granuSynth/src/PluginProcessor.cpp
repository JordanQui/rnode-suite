#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"
#include "dsp/Presets.h"

using namespace granu;

// ===========================================================================
// Background loader: the newest request wins, older results are dropped
// ===========================================================================

class GranuProcessor::Loader : public juce::Thread
{
public:
  Loader() : Thread("GranuSynth sample loader") { startThread(Thread::Priority::normal); }
  ~Loader() override
  {
    signalThreadShouldExit();
    notify();
    stopThread(10000);
  }

  void request(const juce::File& f)
  {
    {
      const juce::ScopedLock l(lock);
      next = f;
      ++requestId;
      waiting = true;
    }
    notify();
  }

  bool take(std::unique_ptr<SampleData>& out, juce::File& f, juce::String& err)
  {
    const juce::ScopedLock l(lock);
    if (!hasResult) return false;
    out = std::move(result);
    f = resultFile;
    err = resultError;
    hasResult = false;
    return true;
  }

  bool busy() const { return waiting.load() || working.load(); }

private:
  void run() override
  {
    while (!threadShouldExit())
    {
      juce::File f;
      int id = 0;
      {
        const juce::ScopedLock l(lock);
        f = next;
        id = requestId;
        next = juce::File();
        waiting = false;
      }
      if (f == juce::File())
      {
        wait(-1);
        continue;
      }
      working = true;
      juce::String err;
      auto s = SampleLibrary::load(f, err);
      {
        const juce::ScopedLock l(lock);
        if (id == requestId) // no newer request meanwhile
        {
          result = std::move(s);
          resultFile = f;
          resultError = err;
          hasResult = true;
        }
      }
      working = false;
    }
  }

  juce::CriticalSection lock;
  juce::File next, resultFile;
  int requestId = 0;
  std::unique_ptr<SampleData> result;
  juce::String resultError;
  bool hasResult = false;
  std::atomic<bool> waiting{false}, working{false};
};

// ===========================================================================

GranuProcessor::GranuProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "GRANUSYNTH", createLayout()), loader(std::make_unique<Loader>())
{
  const auto& defs = paramDefs();
  for (const auto& d : defs)
  {
    raw.push_back(apvts.getRawParameterValue(d.id));
    paramObjs.push_back(apvts.getParameter(d.id));
    // Analog Character has no host parameter: always 100 (see createLayout)
    jassert((raw.back() != nullptr && paramObjs.back() != nullptr) || paramObjs.size() == size_t(analog) + 1);
  }

  juce::PropertiesFile::Options opts;
  opts.applicationName = "GranuSynth";
  opts.filenameSuffix = ".settings";
  opts.folderName = "RNODE";
  opts.osxLibrarySubFolder = "Application Support";
  settings = std::make_unique<juce::PropertiesFile>(opts);
  juce::File folder(settings->getValue("sampleFolder"));
  if (const auto env = juce::SystemStats::getEnvironmentVariable("GRANUSYNTH_SAMPLE_DIR", {}); env.isNotEmpty())
    folder = juce::File(env);
  if (!folder.isDirectory()) folder = juce::File(GRANU_DEFAULT_SAMPLE_DIR);
  if (!folder.isDirectory()) folder = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
  library.setFolder(folder);

  rebuildTuning();
  startTimerHz(30);
}

GranuProcessor::~GranuProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

// ===========================================================================
// Parameters
// ===========================================================================

juce::AudioProcessorValueTreeState::ParameterLayout GranuProcessor::createLayout()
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
                       .withValueFromStringFunction([](const juce::String& s) { return s.getIntValue(); });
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

float GranuProcessor::get(int id) const
{
  auto* p = param(id);
  if (p == nullptr) return paramDefs()[size_t(id)].def;
  return p->convertFrom0to1(p->getValue());
}

void GranuProcessor::set(int id, float value)
{
  auto* p = param(id);
  if (p == nullptr) return;
  p->beginChangeGesture();
  p->setValueNotifyingHost(p->convertTo0to1(value));
  p->endChangeGesture();
}

bool GranuProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

// Told to the host so that it lines the track up with the others: one halfband chain up, one down, both linear phase. Message thread.
void GranuProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(2.0 * rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), juce::roundToInt(raw[size_t(granu::oversampling)]->load())))));
}

void GranuProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
  scratch.setSize(2, juce::jmax(1, samplesPerBlock));
  for (size_t i = 0; i < raw.size(); ++i)
    if (raw[i] != nullptr) engine.setParam(int(i), raw[i]->load());
  engine.prepare(sampleRate);
  reportLatency();
}

// ===========================================================================
// Samples
// ===========================================================================

void GranuProcessor::setLibraryFolder(const juce::File& folder)
{
  if (!folder.isDirectory()) return;
  library.setFolder(folder);
  settings->setValue("sampleFolder", folder.getFullPathName());
  settings->saveIfNeeded();
}

void GranuProcessor::loadSampleAsync(const juce::File& f)
{
  autoPick = false;
  loader->request(f);
  ++sampleCounter;
}

bool GranuProcessor::loadSampleNow(const juce::File& f)
{
  autoPick = false;
  juce::String err;
  auto s = SampleLibrary::load(f, err);
  if (s == nullptr)
  {
    loadError = f.getFileName() + ": " + err;
    ++sampleCounter;
    return false;
  }
  submitSample(std::move(s), f);
  return true;
}

bool GranuProcessor::sampleLoading() const { return loader->busy(); }

bool GranuProcessor::pumpLoader()
{
  std::unique_ptr<SampleData> s;
  juce::File f;
  juce::String err;
  if (!loader->take(s, f, err)) return false;
  if (s != nullptr) submitSample(std::move(s), f);
  else
  {
    loadError = f.getFileName() + ": " + err;
    ++sampleCounter;
  }
  return true;
}

void GranuProcessor::submitSample(std::unique_ptr<SampleData> s, const juce::File& f)
{
  s->seq = ++seqCounter;
  SampleData* rawPtr = s.get();
  pool.push_back(std::move(s));
  // a sample the audio thread never took can go right away
  if (SampleData* old = pending.exchange(rawPtr))
    pool.erase(std::remove_if(pool.begin(), pool.end(), [old](const auto& u) { return u.get() == old; }), pool.end());
  currentFile = f;
  loadError = {};
  ++sampleCounter;
  collectGarbage();
}

// frees the samples older than the one the audio thread plays
void GranuProcessor::collectGarbage()
{
  const auto inUse = inUseSeq.load();
  if (pool.size() < 2) return;
  pool.erase(std::remove_if(pool.begin(), pool.end() - 1, [inUse](const auto& u) { return u->seq < inUse; }),
             pool.end() - 1);
}

juce::File GranuProcessor::locate(const juce::String& path) const
{
  if (path.isEmpty()) return {};
  const juce::File f(path);
  if (f.existsAsFile()) return f;
  // moved: same file name in the database
  for (int i = 0; i < library.size(); ++i)
  {
    SampleLibrary::Entry e;
    if (library.entry(i, e) && e.file.getFileName() == f.getFileName()) return e.file;
  }
  const auto inFolder = library.folder().getChildFile(f.getFileName());
  return inFolder.existsAsFile() ? inFolder : juce::File();
}

// ===========================================================================
// Microtuning (as in evoPlugin)
// ===========================================================================

void GranuProcessor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

void GranuProcessor::rebuildTuning()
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

void GranuProcessor::timerCallback()
{
  reportLatency();
  rebuildTuning();
  pumpLoader();
  collectGarbage();
  if (autoPick && currentSample() == nullptr && !sampleLoading())
  {
    for (int i = 0; i < library.size(); ++i)
    {
      SampleLibrary::Entry e;
      if (library.entry(i, e) && e.ok && e.seconds > 1.0)
      {
        autoPick = false;
        loadSampleAsync(e.file);
        break;
      }
    }
    if (!library.isScanning()) autoPick = false;
  }
}

// ===========================================================================
// Audio
// ===========================================================================

void GranuProcessor::handleMidi(const juce::MidiMessage& m)
{
  const int ch = juce::jlimit(0, 15, m.getChannel() - 1);
  if (m.isNoteOn()) engine.noteOn(ch, m.getNoteNumber(), double(m.getVelocity()) / 127.0);
  else if (m.isNoteOff()) engine.noteOff(ch, m.getNoteNumber());
  else if (m.isPitchWheel()) engine.pitchBend(ch, double(m.getPitchWheelValue() - 8192) / 8192.0);
  else if (m.isController()) engine.controller(ch, m.getControllerNumber(), double(m.getControllerValue()) / 127.0);
  else if (m.isChannelPressure()) engine.channelPressure(ch, double(m.getChannelPressureValue()) / 127.0);
  else if (m.isAftertouch()) engine.polyPressure(ch, m.getNoteNumber(), double(m.getAfterTouchValue()) / 127.0);
  else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
}

void GranuProcessor::processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi)
{
  double* L = buffer.getWritePointer(0);
  double* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : L;
  render(L, R, buffer.getNumSamples(), midi);
}

void GranuProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
  const int n = buffer.getNumSamples();
  // a host may exceed the announced block size: grow (rare, allocates)
  if (scratch.getNumSamples() < n) scratch.setSize(2, n, false, false, true);
  double* L = scratch.getWritePointer(0);
  double* R = scratch.getWritePointer(1);
  render(L, R, n, midi);
  const int outs = buffer.getNumChannels();
  for (int c = 0; c < outs && c < 2; ++c)
  {
    const double* src = c == 0 ? L : R;
    float* dst = buffer.getWritePointer(c);
    for (int i = 0; i < n; ++i) dst[i] = float(src[i]);
  }
  for (int c = 2; c < outs; ++c) buffer.clear(c, 0, n);
}

// engine output is written (not added) into L / R
void GranuProcessor::render(double* L, double* R, int n, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  keyboardState.processNextMidiBuffer(midi, 0, n, true);
  for (size_t i = 0; i < raw.size(); ++i)
    if (raw[i] != nullptr) engine.setParam(int(i), raw[i]->load(std::memory_order_relaxed));

  // a new sample from the message thread
  if (SampleData* s = pending.exchange(nullptr))
  {
    engine.setSample(s);
    inUseSeq.store(s->seq);
  }

  // tuning table: MTS-ESP read live, the others come from the message thread
  const bool mtsOn = juce::roundToInt(engine.getParam(tuning)) == kTunMtsEsp;
  if (mtsOn)
  {
    if ((mtsPoll++ & 1023) == 0) mts.pollMaster();
    double table[128];
    for (int nn = 0; nn < 128; ++nn)
      table[nn] = double(nn) + double(mts.retuneSemitones(float(nn), ml::MTSTuning::kNoChannel));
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

  // tempo / song position for the synced grains
  bool playing = false;
  double bpm = 120.0, ppq = 0.0;
  if (auto* ph = getPlayHead())
    if (auto info = ph->getPosition())
    {
      playing = info->getIsPlaying();
      if (auto b = info->getBpm()) bpm = *b;
      if (auto q = info->getPpqPosition()) ppq = *q;
    }
  engine.setTransport(playing, bpm, ppq);
  lastBpm.store(bpm, std::memory_order_relaxed);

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
    else if (m.isController() && m.getControllerNumber() == 0) bankMsb = m.getControllerValue();
    else if (m.isSysEx()) mts.parseSysEx(m.getRawData(), m.getRawDataSize());
    else if (mtsOn && m.isNoteOn() && mts.shouldFilterNote(m.getNoteNumber(), ml::MTSTuning::kNoChannel))
      continue;
    else handleMidi(m);
  }
  if (pos < n) engine.process(L + pos, R + pos, n - pos);
}

// ===========================================================================
// Programs
// ===========================================================================

const juce::String GranuProcessor::getProgramName(int index)
{
  return index >= 0 && index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void GranuProcessor::setCurrentProgram(int index)
{
  if (index < 0 || index >= presets.size() || index == currentProgram.load()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadProgram(index);
  else
  {
    pendingProgram = index;
    triggerAsyncUpdate();
  }
}

void GranuProcessor::programChangeFromMidi(int index)
{
  pendingProgram = index;
  triggerAsyncUpdate();
}

void GranuProcessor::handleAsyncUpdate()
{
  const int p = pendingProgram.exchange(-1);
  if (p >= 0 && p < presets.size()) loadProgram(p);
}

void GranuProcessor::initSound()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (!isPerformanceSetting(int(i))) set(int(i), defs[i].def);
  rebuildTuning();
}

bool GranuProcessor::presetScala(const GranuPreset& pr) const
{
  return juce::roundToInt(pr.values[size_t(tuning)]) == kTunScala && pr.scl.isNotEmpty();
}

void GranuProcessor::loadProgram(int index)
{
  GranuPreset pr;
  if (!presets.copy(index, pr)) return;
  for (size_t i = 0; i < pr.values.size(); ++i)
    if (!isPerformanceSetting(int(i))) set(int(i), pr.values[i]);
  if (presetScala(pr)) setScala(pr.scl, pr.kbm);
  if (pr.sample.isNotEmpty())
  {
    const auto f = locate(pr.sample);
    if (f.existsAsFile() && f != currentFile) loadSampleNow(f);
    else if (!f.existsAsFile())
    {
      loadError = "preset sample not found: " + juce::File(pr.sample).getFileName();
      ++sampleCounter;
    }
  }
  currentProgram = index;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> GranuProcessor::captureValues() const
{
  std::vector<float> v(paramDefs().size());
  for (size_t i = 0; i < v.size(); ++i) v[i] = get(int(i));
  return v;
}

int GranuProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const bool scala = juce::roundToInt(get(tuning)) == kTunScala;
  if (presets.save(name, captureValues(), currentFile.getFullPathName(), scala ? sclText : juce::String(),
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

bool GranuProcessor::replacePreset(int index)
{
  const bool scala = juce::roundToInt(get(tuning)) == kTunScala;
  if (!presets.overwrite(index, captureValues(), currentFile.getFullPathName(), scala ? sclText : juce::String(),
                         scala ? kbmTextValue : juce::String()))
    return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

bool GranuProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

bool GranuProcessor::isPresetModified() const
{
  GranuPreset pr;
  if (!presets.copy(currentProgram.load(), pr)) return false;
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (param(int(i)) != nullptr && !isPerformanceSetting(int(i)) && std::abs(get(int(i)) - pr.values[i]) > 1e-3f * (defs[i].max - defs[i].min))
      return true;
  if (pr.sample.isNotEmpty() && juce::File(pr.sample).getFileName() != currentFile.getFileName()) return true;
  if (juce::roundToInt(get(tuning)) == kTunScala) return pr.scl != sclText || pr.kbm != kbmTextValue;
  return false;
}

// ===========================================================================
// State: parameters + sample + database folder + Scala
// ===========================================================================

void GranuProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  state.setProperty("sample", currentFile.getFullPathName(), nullptr);
  state.setProperty("folder", library.folder().getFullPathName(), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void GranuProcessor::setStateInformation(const void* data, int sizeInBytes)
{
  auto xml = getXmlFromBinary(data, sizeInBytes);
  if (xml == nullptr || !xml->hasTagName(apvts.state.getType())) return;
  auto state = juce::ValueTree::fromXml(*xml);
  autoPick = false; // a project decides its sample
  const auto name = state.getProperty("presetName").toString();
  const auto samplePath = state.getProperty("sample").toString();
  const juce::File folder(state.getProperty("folder").toString());
  setScala(state.getProperty("scl").toString(), state.getProperty("kbm").toString());
  apvts.replaceState(state);
  rebuildTuning();
  if (folder.isDirectory() && folder != library.folder()) library.setFolder(folder);
  // loaded right away: a host may render offline just after restoring
  if (const auto f = locate(samplePath); f.existsAsFile() && f != currentFile) loadSampleNow(f);
  if (const int index = presets.indexOf(name); index >= 0) currentProgram = index;
}

juce::AudioProcessorEditor* GranuProcessor::createEditor() { return new GranuEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GranuProcessor(); }
