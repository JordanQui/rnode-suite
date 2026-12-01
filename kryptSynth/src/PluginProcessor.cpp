#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "dsp/Presets.h"

using namespace krypt;

// ===========================================================================
// Background loader: per pad, the newest request wins
// ===========================================================================

class KryptProcessor::Loader : public juce::Thread
{
public:
  struct Result
  {
    int pad = -1;
    std::unique_ptr<SampleData> data;
    juce::File file;
    juce::String error;
  };

  Loader() : Thread("KryptSynth sample loader") { startThread(Thread::Priority::normal); }
  ~Loader() override
  {
    signalThreadShouldExit();
    notify();
    stopThread(10000);
  }

  void request(int pad, const juce::File& f)
  {
    {
      const juce::ScopedLock l(lock);
      next[size_t(pad)] = f;
      ++ids[size_t(pad)];
      waiting[size_t(pad)] = true;
    }
    notify();
  }

  // a request that was not started yet is dropped (the pad was set another way)
  void cancel(int pad)
  {
    const juce::ScopedLock l(lock);
    next[size_t(pad)] = juce::File();
    ++ids[size_t(pad)];
    waiting[size_t(pad)] = false;
  }

  bool take(Result& out)
  {
    const juce::ScopedLock l(lock);
    if (results.empty()) return false;
    out = std::move(results.front());
    results.erase(results.begin());
    return true;
  }

  bool busy(int pad) const
  {
    const juce::ScopedLock l(lock);
    return waiting[size_t(pad)] || workingPad == pad;
  }
  bool busyAny() const
  {
    const juce::ScopedLock l(lock);
    if (workingPad >= 0 || !results.empty()) return true;
    for (bool w : waiting)
      if (w) return true;
    return false;
  }

private:
  void run() override
  {
    while (!threadShouldExit())
    {
      int pad = -1, id = 0;
      juce::File f;
      {
        const juce::ScopedLock l(lock);
        for (int i = 0; i < kNumPads; ++i)
          if (waiting[size_t(i)])
          {
            pad = i;
            f = next[size_t(i)];
            id = ids[size_t(i)];
            waiting[size_t(i)] = false;
            next[size_t(i)] = juce::File();
            workingPad = i;
            break;
          }
      }
      if (pad < 0)
      {
        wait(-1);
        continue;
      }
      juce::String err;
      auto s = SampleLibrary::load(f, err);
      {
        const juce::ScopedLock l(lock);
        if (id == ids[size_t(pad)]) // no newer request for this pad meanwhile
          results.push_back({pad, std::move(s), f, err});
        workingPad = -1;
      }
    }
  }

  juce::CriticalSection lock;
  std::array<juce::File, kNumPads> next;
  std::array<int, kNumPads> ids{};
  std::array<bool, kNumPads> waiting{};
  int workingPad = -1;
  std::vector<Result> results;
};

// ===========================================================================

KryptProcessor::KryptProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "KRYPTSYNTH", createLayout()), loader(std::make_unique<Loader>())
{
  const auto& defs = paramDefs();
  for (const auto& d : defs)
  {
    raw.push_back(apvts.getRawParameterValue(d.id));
    paramObjs.push_back(apvts.getParameter(d.id));
    jassert(raw.back() != nullptr && paramObjs.back() != nullptr);
  }

  juce::PropertiesFile::Options opts;
  opts.applicationName = "KryptSynth";
  opts.filenameSuffix = ".settings";
  opts.folderName = "RNODE";
  opts.osxLibrarySubFolder = "Application Support";
  settings = std::make_unique<juce::PropertiesFile>(opts);
  juce::File folder(settings->getValue("sampleFolder"));
  if (const auto env = juce::SystemStats::getEnvironmentVariable("KRYPTSYNTH_SAMPLE_DIR", {}); env.isNotEmpty())
    folder = juce::File(env);
  if (!folder.isDirectory()) folder = juce::File(KRYPT_DEFAULT_SAMPLE_DIR);
  if (!folder.isDirectory()) folder = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
  library.setFolder(folder);
  random.setSeedRandomly();
  startTimerHz(30);
}

KryptProcessor::~KryptProcessor()
{
  stopTimer();
  cancelPendingUpdate();
  loader.reset();
}

// ===========================================================================
// Parameters
// ===========================================================================

juce::AudioProcessorValueTreeState::ParameterLayout KryptProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
  {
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

float KryptProcessor::get(int id) const
{
  auto* p = param(id);
  return p->convertFrom0to1(p->getValue());
}

void KryptProcessor::set(int id, float value)
{
  auto* p = param(id);
  const float n = p->convertTo0to1(value);
  if (std::abs(n - p->getValue()) < 1e-7f) return;
  p->beginChangeGesture();
  p->setValueNotifyingHost(n);
  p->endChangeGesture();
}

bool KryptProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void KryptProcessor::prepareToPlay(double sampleRate, int)
{
  for (size_t i = 0; i < raw.size(); ++i) engine.setParam(int(i), raw[i]->load());
  engine.prepare(sampleRate);
}

// ===========================================================================
// Pads / samples
// ===========================================================================

void KryptProcessor::auditionPad(int pad, float velocity)
{
  const int note = padNote(pad);
  if (note >= 0 && note < 128) keyboardState.noteOn(1, note, velocity);
}

void KryptProcessor::releasePad(int pad)
{
  const int note = padNote(pad);
  if (note >= 0 && note < 128) keyboardState.noteOff(1, note, 0.f);
}

void KryptProcessor::setLibraryFolder(const juce::File& folder)
{
  if (!folder.isDirectory()) return;
  library.setFolder(folder);
  settings->setValue("sampleFolder", folder.getFullPathName());
  settings->saveIfNeeded();
}

void KryptProcessor::loadPadAsync(int pad, const juce::File& f)
{
  if (pad < 0 || pad >= kNumPads) return;
  autoPick = false;
  loader->request(pad, f);
  ++sampleCounter;
}

bool KryptProcessor::loadPadNow(int pad, const juce::File& f)
{
  if (pad < 0 || pad >= kNumPads) return false;
  autoPick = false;
  loader->cancel(pad);
  juce::String err;
  auto s = SampleLibrary::load(f, err);
  if (s == nullptr)
  {
    slots[size_t(pad)].error = f.getFileName() + ": " + err;
    ++sampleCounter;
    return false;
  }
  submitSample(pad, std::move(s), f);
  return true;
}

void KryptProcessor::clearPad(int pad)
{
  if (pad < 0 || pad >= kNumPads) return;
  loader->cancel(pad);
  auto& sl = slots[size_t(pad)];
  if (sl.current == nullptr) return;
  if (sl.pending.exchange(nullptr) != nullptr) sl.current.reset(); // never reached the audio thread
  else sl.retired.push_back(std::move(sl.current));
  sl.clearReq.store(++seqCounter);
  sl.file = juce::File();
  sl.error = {};
  ++sampleCounter;
  collectGarbage();
}

bool KryptProcessor::padLoading(int pad) const { return loader->busy(pad); }
bool KryptProcessor::anyLoading() const { return loader->busyAny(); }

bool KryptProcessor::pumpLoader()
{
  bool any = false;
  Loader::Result r;
  while (loader->take(r))
  {
    any = true;
    if (r.data != nullptr) submitSample(r.pad, std::move(r.data), r.file);
    else
    {
      slots[size_t(r.pad)].error = r.file.getFileName() + ": " + r.error;
      ++sampleCounter;
    }
  }
  return any;
}

void KryptProcessor::submitSample(int pad, std::unique_ptr<SampleData> s, const juce::File& f)
{
  auto& sl = slots[size_t(pad)];
  s->seq = ++seqCounter;
  sl.clearReq.store(0);
  // the previous sample: freed now if the audio thread never took it,
  // retired until the audio thread plays a newer one otherwise
  if (sl.pending.exchange(s.get()) != nullptr) sl.current.reset();
  else if (sl.current != nullptr) sl.retired.push_back(std::move(sl.current));
  sl.current = std::move(s);
  sl.file = f;
  sl.error = {};
  ++sampleCounter;
  collectGarbage();
}

void KryptProcessor::collectGarbage()
{
  for (auto& sl : slots)
  {
    const auto inUse = sl.inUse.load();
    sl.retired.erase(std::remove_if(sl.retired.begin(), sl.retired.end(),
                                    [inUse](const auto& u) { return u->seq < inUse; }),
                     sl.retired.end());
  }
}

int KryptProcessor::retiredCount() const
{
  int n = 0;
  for (const auto& sl : slots) n += int(sl.retired.size());
  return n;
}

juce::File KryptProcessor::locate(const juce::String& path) const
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

std::vector<juce::File> KryptProcessor::candidates(double maxSeconds) const
{
  std::vector<juce::File> out;
  for (int i = 0; i < library.size(); ++i)
  {
    SampleLibrary::Entry e;
    if (library.entry(i, e) && e.ok && e.seconds >= 0.1 && e.seconds <= maxSeconds) out.push_back(e.file);
  }
  return out;
}

uint32_t KryptProcessor::nextSeed() { return uint32_t(random.nextInt()) | 1u; }

// first start: 16 short samples spread over the whole database (variety)
bool KryptProcessor::autoKit()
{
  auto c = candidates(8.0);
  if (c.empty()) c = candidates(SampleLibrary::kMaxSeconds);
  if (c.empty()) return false;
  for (int pad = 0; pad < kNumPads; ++pad)
  {
    const size_t i = c.size() >= size_t(kNumPads) ? size_t(pad) * c.size() / size_t(kNumPads) : size_t(pad) % c.size();
    loadPadAsync(pad, c[i]);
  }
  return true;
}

void KryptProcessor::randomKit()
{
  auto c = candidates(12.0);
  if (c.empty()) return;
  for (size_t i = c.size(); i > 1; --i) std::swap(c[i - 1], c[size_t(random.nextInt(int(i)))]);
  for (int pad = 0; pad < kNumPads; ++pad) loadPadAsync(pad, c[size_t(pad) % c.size()]);
}

void KryptProcessor::randomPadSample(int pad)
{
  auto c = candidates(12.0);
  if (c.empty()) return;
  loadPadAsync(pad, c[size_t(random.nextInt(int(c.size())))]);
}

void KryptProcessor::stepPadSample(int pad, int delta)
{
  const int n = library.size();
  if (n == 0) return;
  int cur = library.indexOf(padFile(pad));
  int next = cur < 0 ? (delta > 0 ? -1 : 0) : cur;
  for (int i = 0; i < n; ++i)
  {
    next = (next + delta + n) % n;
    SampleLibrary::Entry e;
    if (library.entry(next, e) && (!e.scanned || e.ok))
    {
      loadPadAsync(pad, e.file);
      return;
    }
  }
}

void KryptProcessor::timerCallback()
{
  pumpLoader();
  collectGarbage();
  if (autoPick && !library.isScanning())
  {
    autoPick = false;
    bool empty = true;
    for (int i = 0; i < kNumPads; ++i) empty = empty && padSample(i) == nullptr;
    if (empty) autoKit();
  }
}

// ===========================================================================
// Krypt Val / Mod
// ===========================================================================

void KryptProcessor::randomValues(int group)
{
  auto& r = random;
  for (int pad = 0; pad < kNumPads; ++pad)
  {
    auto put = [&](int field, float v) { set(padParam(pad, field), v); };
    if (group == 0)
    {
      put(pf_start, r.nextFloat() < 0.4f ? 0.f : r.nextFloat() * 100.f);
      put(pf_pitch, r.nextFloat() < 0.5f ? 0.f : (r.nextFloat() - 0.5f) * 24.f * r.nextFloat());
      const float u = r.nextFloat();
      put(pf_speed, u < 0.4f ? 100.f : u < 0.8f ? 25.f + 125.f * r.nextFloat() : u < 0.9f ? 0.f : -25.f - 75.f * r.nextFloat());
      put(pf_grain, 25.f + 65.f * r.nextFloat());
    }
    else
    {
      put(pf_pan, (r.nextFloat() - 0.5f) * 140.f);
      put(pf_cutoff, r.nextFloat() < 0.3f ? 100.f : 50.f + 50.f * r.nextFloat());
      put(pf_size, r.nextFloat() * 100.f);
      put(pf_send, r.nextFloat() < 0.5f ? 0.f : 10.f + 60.f * r.nextFloat());
    }
  }
}

void KryptProcessor::randomMods(int group)
{
  for (int d = group * 4; d < group * 4 + 4; ++d)
  {
    set(modRange(d), random.nextFloat() < 0.5f ? 0.f : 10.f + 60.f * random.nextFloat());
    set(modPhase(d), random.nextFloat() * 100.f);
  }
}

// ===========================================================================
// Audio
// ===========================================================================

void KryptProcessor::handleMidi(const juce::MidiMessage& m)
{
  const int ch = juce::jlimit(0, 15, m.getChannel() - 1);
  if (m.isNoteOn()) engine.noteOn(ch, m.getNoteNumber(), m.getFloatVelocity());
  else if (m.isNoteOff()) engine.noteOff(ch, m.getNoteNumber());
  else if (m.isController()) engine.controller(ch, m.getControllerNumber(), float(m.getControllerValue()) / 127.f);
  else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
}

void KryptProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  keyboardState.processNextMidiBuffer(midi, 0, n, true);
  for (size_t i = 0; i < raw.size(); ++i) engine.setParam(int(i), raw[i]->load(std::memory_order_relaxed));

  // new pad samples from the message thread
  for (int pad = 0; pad < kNumPads; ++pad)
  {
    auto& sl = slots[size_t(pad)];
    if (const auto cs = sl.clearReq.exchange(0); cs != 0)
    {
      engine.setPadSample(pad, nullptr);
      sl.inUse.store(cs);
    }
    if (SampleData* s = sl.pending.exchange(nullptr))
    {
      engine.setPadSample(pad, s);
      sl.inUse.store(s->seq);
    }
  }

  // tempo / song position: slice mode, LFOs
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
  lastPlaying.store(playing, std::memory_order_relaxed);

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
    else if (m.isController() && m.getControllerNumber() == 0) bankMsb = m.getControllerValue();
    else handleMidi(m);
  }
  if (pos < n) engine.process(L + pos, R + pos, n - pos);
}

// ===========================================================================
// Programs (kits)
// ===========================================================================

const juce::String KryptProcessor::getProgramName(int index)
{
  return index >= 0 && index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void KryptProcessor::setCurrentProgram(int index)
{
  if (index < 0 || index >= presets.size() || index == currentProgram.load()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadProgram(index);
  else
  {
    pendingProgram = index;
    triggerAsyncUpdate();
  }
}

void KryptProcessor::programChangeFromMidi(int index)
{
  pendingProgram = index;
  triggerAsyncUpdate();
}

void KryptProcessor::handleAsyncUpdate()
{
  const int p = pendingProgram.exchange(-1);
  if (p >= 0 && p < presets.size()) loadProgram(p);
}

void KryptProcessor::initSound()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (!isPerformanceSetting(int(i))) set(int(i), defs[i].def);
}

void KryptProcessor::loadProgram(int index)
{
  KitPreset kit;
  if (!presets.copy(index, kit)) return;
  for (size_t i = 0; i < kit.values.size(); ++i)
    if (!isPerformanceSetting(int(i))) set(int(i), kit.values[i]);
  for (int pad = 0; pad < kNumPads; ++pad)
  {
    const auto& path = kit.samples[size_t(pad)];
    if (path.isEmpty()) continue;
    const auto f = locate(path);
    if (f.existsAsFile())
    {
      if (f != padFile(pad)) loadPadAsync(pad, f);
    }
    else
    {
      slots[size_t(pad)].error = "kit sample not found: " + juce::File(path).getFileName();
      ++sampleCounter;
    }
  }
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

KitPreset KryptProcessor::capture() const
{
  KitPreset k;
  PresetManager::setDefaults(k);
  for (size_t i = 0; i < k.values.size(); ++i) k.values[i] = get(int(i));
  for (int pad = 0; pad < kNumPads; ++pad) k.samples[size_t(pad)] = padFile(pad).getFullPathName();
  return k;
}

int KryptProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  if (presets.save(name, capture()) == juce::File()) return -1;
  const int index = presets.indexOf(name.trim(), true);
  if (index >= 0)
  {
    currentProgram = index;
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
  }
  return index;
}

bool KryptProcessor::replacePreset(int index)
{
  if (!presets.overwrite(index, capture())) return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

bool KryptProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

bool KryptProcessor::isPresetModified() const
{
  KitPreset kit;
  if (!presets.copy(currentProgram.load(), kit)) return false;
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (!isPerformanceSetting(int(i)) && std::abs(get(int(i)) - kit.values[i]) > 1e-3f * (defs[i].max - defs[i].min))
      return true;
  for (int pad = 0; pad < kNumPads; ++pad)
    if (kit.samples[size_t(pad)].isNotEmpty()
        && juce::File(kit.samples[size_t(pad)]).getFileName() != padFile(pad).getFileName())
      return true;
  return false;
}

// ===========================================================================
// State: parameters + pad samples + database folder
// ===========================================================================

void KryptProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  state.setProperty("folder", library.folder().getFullPathName(), nullptr);
  state.setProperty("selectedPad", selectedPad.load(), nullptr);
  for (auto old = state.getChildWithName("SAMPLES"); old.isValid(); old = state.getChildWithName("SAMPLES"))
    state.removeChild(old, nullptr);
  juce::ValueTree smp("SAMPLES");
  for (int pad = 0; pad < kNumPads; ++pad)
    if (padFile(pad) != juce::File())
    {
      juce::ValueTree s("PAD");
      s.setProperty("index", pad, nullptr);
      s.setProperty("path", padFile(pad).getFullPathName(), nullptr);
      smp.appendChild(s, nullptr);
    }
  state.appendChild(smp, nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void KryptProcessor::setStateInformation(const void* data, int sizeInBytes)
{
  auto xml = getXmlFromBinary(data, sizeInBytes);
  if (xml == nullptr || !xml->hasTagName(apvts.state.getType())) return;
  auto state = juce::ValueTree::fromXml(*xml);
  autoPick = false; // a project decides its samples
  const auto name = state.getProperty("presetName").toString();
  const juce::File folder(state.getProperty("folder").toString());
  selectedPad = juce::jlimit(0, kNumPads - 1, int(state.getProperty("selectedPad", 0)));

  KitPreset kit;
  PresetManager::setDefaults(kit);
  const auto smp = state.getChildWithName("SAMPLES");
  for (int i = 0; i < smp.getNumChildren(); ++i)
  {
    const auto s = smp.getChild(i);
    const int pad = s.getProperty("index", -1);
    if (pad >= 0 && pad < kNumPads) kit.samples[size_t(pad)] = s.getProperty("path").toString();
  }
  apvts.replaceState(state);
  if (folder.isDirectory() && folder != library.folder()) library.setFolder(folder);
  // loaded right away: a host may render offline just after restoring
  for (int pad = 0; pad < kNumPads; ++pad)
  {
    const auto f = locate(kit.samples[size_t(pad)]);
    if (f.existsAsFile())
    {
      if (f != padFile(pad)) loadPadNow(pad, f);
    }
    else if (kit.samples[size_t(pad)].isEmpty())
      clearPad(pad);
    else
    {
      slots[size_t(pad)].error = "sample not found: " + juce::File(kit.samples[size_t(pad)]).getFileName();
      ++sampleCounter;
    }
  }
  if (const int index = presets.indexOf(name); index >= 0) currentProgram = index;
}

juce::AudioProcessorEditor* KryptProcessor::createEditor() { return new KryptEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KryptProcessor(); }
