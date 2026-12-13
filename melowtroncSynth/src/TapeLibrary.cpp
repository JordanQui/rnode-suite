#include "TapeLibrary.h"

#include "dsp/Params.h"

using namespace juce;
using mlt::kFirstKey;
using mlt::kKeys;
using mlt::kTapeLength;
using mlt::TapeData;

TapeLibrary::TapeLibrary() { formats.registerBasicFormats(); }

File TapeLibrary::tapeFolder()
{
  // plug-in or application bundle: Contents/MacOS/x -> Contents/Resources/Tapes
  const auto exe = File::getSpecialLocation(File::currentExecutableFile);
  auto f = exe.getParentDirectory().getParentDirectory().getChildFile("Resources/Tapes");
  if (f.isDirectory()) return f;
#ifdef MLT_TAPE_DIR // the tools run from the build folder
  f = File(MLT_TAPE_DIR);
#endif
  return f;
}

static String numbered(int index) { return String(index + 1).paddedLeft('0', 2) + " " + mlt::tapeName(index) + ".ogg"; }

TapeLibrary::Tape TapeLibrary::builtIn(int index, String& error)
{
  index = jlimit(0, mlt::kNumTapes - 1, index);
  const auto file = tapeFolder().getChildFile(numbered(index));
  const auto id = "tape " + String(index);
  std::shared_ptr<CriticalSection> mine;
  {
    const ScopedLock l(lock);
    if (auto t = cache[id].lock()) return t;
    auto& b = busy[id];
    if (b == nullptr) b = std::make_shared<CriticalSection>();
    mine = b;
  }
  const ScopedLock l2(*mine);
  {
    const ScopedLock l(lock);
    if (auto t = cache[id].lock()) return t;
  }
  Tape t = decode(file, index, error);
  const ScopedLock l(lock);
  if (t != nullptr) cache[id] = t;
  return t;
}

TapeLibrary::Tape TapeLibrary::user(const File& folder, String& error)
{
  const auto id = "user " + folder.getFullPathName() + String(folder.getLastModificationTime().toMilliseconds());
  {
    const ScopedLock l(lock);
    if (auto t = cache[id].lock()) return t;
  }
  Tape t = readUser(folder, error);
  const ScopedLock l(lock);
  if (t != nullptr) cache[id] = t;
  return t;
}

static int16_t toInt16(float x) { return int16_t(roundToInt(jlimit(-1.f, 1.f, x) * 32767.f)); }

std::unique_ptr<TapeData> TapeLibrary::decode(const File& f, int index, String& error)
{
  std::unique_ptr<AudioFormatReader> r(formats.createReaderFor(f));
  if (r == nullptr || r->lengthInSamples < int64(kKeys - 1) * kTapeLength || r->sampleRate != mlt::kTapeRate)
  {
    error = "tape not found: " + f.getFullPathName();
    return nullptr;
  }
  auto t = std::make_unique<TapeData>();
  t->name = mlt::tapeName(index);
  AudioBuffer<float> b(1, 65536);
  for (int64 pos = 0; pos < r->lengthInSamples; pos += b.getNumSamples())
  {
    b.clear();
    r->read(&b, 0, int(std::min<int64>(b.getNumSamples(), r->lengthInSamples - pos)), pos, true, false);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
      const int64 at = pos + i;
      const int key = int(at / kTapeLength);
      if (key < kKeys) t->key(key)[at % kTapeLength] = toInt16(b.getSample(0, i));
    }
  }
  t->length.fill(kTapeLength);
  return t;
}

// ---------------------------------------------------------------------------
// User folders
// ---------------------------------------------------------------------------

bool TapeLibrary::noteInName(const String& name, int& midi)
{
  static const int step[] = {9, 11, 0, 2, 4, 5, 7}; // A..G
  const auto s = name.toStdString();
  const auto isWord = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
  // a letter, an accidental, an octave, alone between separators
  for (size_t i = s.size(); i-- > 0;)
  {
    const char c = char(std::toupper(static_cast<unsigned char>(s[i])));
    if (c < 'A' || c > 'G' || (i > 0 && isWord(s[i - 1]))) continue;
    size_t j = i + 1;
    int n = step[c - 'A'];
    if (j < s.size() && (s[j] == '#' || s[j] == 's')) ++n, ++j;
    else if (j < s.size() && s[j] == 'b') --n, ++j;
    const bool neg = j < s.size() && s[j] == '-';
    if (neg) ++j;
    if (j >= s.size() || !std::isdigit(static_cast<unsigned char>(s[j])) || (j + 1 < s.size() && isWord(s[j + 1]))) continue;
    const int oct = (neg ? -1 : 1) * (s[j] - '0');
    midi = n + 12 * (oct + 1);
    if (midi >= 0 && midi < 128) return true;
  }
  // else a MIDI number at the end or at the start
  const auto trimmed = name.trim();
  for (const auto& token : {trimmed.fromLastOccurrenceOf("_", false, false), trimmed.fromLastOccurrenceOf(" ", false, false),
                            trimmed.upToFirstOccurrenceOf("_", false, false), trimmed.upToFirstOccurrenceOf(" ", false, false)})
    if (token.isNotEmpty() && token.containsOnly("0123456789") && token.length() <= 3)
    {
      midi = token.getIntValue();
      if (midi >= 12 && midi < 128) return true;
    }
  return false;
}

bool TapeLibrary::readMono(const File& f, AudioBuffer<float>& out, double& rate)
{
  AudioFormatManager local;
  local.registerBasicFormats();
  std::unique_ptr<AudioFormatReader> r(local.createReaderFor(f));
  if (r == nullptr || r->lengthInSamples < 16 || r->sampleRate < 1000.0) return false;
  const int n = int(std::min<int64>(r->lengthInSamples, int64(r->sampleRate * 40.0))); // enough for 8 s two octaves down
  const int chans = int(jmin(2u, r->numChannels));
  AudioBuffer<float> b(2, n);
  b.clear();
  r->read(&b, 0, n, 0, true, true);
  out.setSize(1, n);
  out.copyFrom(0, 0, b, 0, 0, n);
  if (chans > 1)
  {
    out.applyGain(0.5f);
    out.addFrom(0, 0, b, 1, 0, n, 0.5f);
  }
  rate = r->sampleRate;
  return true;
}

std::unique_ptr<TapeData> TapeLibrary::readUser(const File& folder, String& error)
{
  if (!folder.isDirectory())
  {
    error = folder == File() ? "no folder chosen" : "folder not found: " + folder.getFullPathName();
    return nullptr;
  }
  Array<File> files;
  for (const auto& e : RangedDirectoryIterator(folder, true, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a"))
    if (!e.isHidden()) files.add(e.getFile());
  if (files.isEmpty())
  {
    error = "no audio file in " + folder.getFileName();
    return nullptr;
  }
  std::sort(files.begin(), files.end(), [](const File& a, const File& b) {
    return a.getFullPathName().compareNatural(b.getFullPathName()) < 0;
  });
  std::multimap<int, File> byNote;
  for (const auto& f : files)
  {
    int m = 0;
    if (noteInName(f.getFileNameWithoutExtension(), m)) byNote.emplace(m, f);
  }

  auto t = std::make_unique<TapeData>();
  t->name = folder.getFileName().toStdString();
  File shown;
  AudioBuffer<float> src;
  double rate = 0.0, level = 1.0;
  std::vector<float> dst(static_cast<size_t>(kTapeLength));
  int good = 0;
  for (int k = 0; k < kKeys; ++k)
  {
    const int note = kFirstKey + k;
    File f;
    int root = note;
    if (!byNote.empty())
    {
      auto best = byNote.begin();
      for (auto it = byNote.begin(); it != byNote.end(); ++it)
        if (std::abs(it->first - note) < std::abs(best->first - note)) best = it;
      f = best->second;
      root = best->first;
    }
    else if (files.size() == 1)
    {
      f = files[0];
      root = 60;
    }
    else if (k < files.size())
      f = files[k];
    else
      continue; // blank tape
    if (f != shown)
    {
      if (!readMono(f, src, rate)) continue;
      shown = f;
      // recorded at the operating level: the loudest 400 ms of the file
      const int w = std::min(src.getNumSamples(), int(rate * 0.4));
      double loud = 0.0;
      for (int at = 0; at + w <= src.getNumSamples(); at += std::max(1, w / 2))
        loud = std::max(loud, double(src.getRMSLevel(0, at, w)));
      level = loud > 1e-5 ? 0.1 / loud : 0.0;
      level = std::min(level, 0.98 / std::max(1e-5, double(src.getMagnitude(0, src.getNumSamples()))));
    }
    // to 32 kHz and to the pitch of the key (anti-aliased by averaging first)
    const double ratio = rate / mlt::kTapeRate * std::exp2(double(note - root) / 12.0);
    const int avail = int(double(src.getNumSamples()) / ratio);
    const int n = std::min(kTapeLength, avail);
    const float* in = src.getReadPointer(0);
    const int total = src.getNumSamples();
    const int half = 12;
    const double cut = std::min(1.0, 1.0 / ratio) * 0.95, span = double(half) / cut;
    for (int i = 0; i < n; ++i)
    {
      const double x = double(i) * ratio;
      const int a = std::max(0, int(std::ceil(x - span))), b = std::min(total - 1, int(std::floor(x + span)));
      double y = 0.0;
      for (int j = a; j <= b; ++j)
      {
        const double d = (double(j) - x), z = d * cut * MathConstants<double>::pi;
        const double win = 0.5 + 0.5 * std::cos(MathConstants<double>::pi * d / span);
        y += double(in[j]) * (std::abs(z) < 1e-9 ? 1.0 : std::sin(z) / z) * win;
      }
      dst[size_t(i)] = float(y * cut * level);
    }
    const int fade = std::min(n / 4, 160);
    for (int i = 0; i < fade; ++i) dst[size_t(n - 1 - i)] *= float(i) / float(fade);
    for (int i = 0; i < n; ++i) t->key(k)[i] = toInt16(dst[size_t(i)]);
    t->length[size_t(k)] = n;
    ++good;
  }
  if (good == 0)
  {
    error = "no readable audio in " + folder.getFileName();
    return nullptr;
  }
  return t;
}

// ===========================================================================
// Loader
// ===========================================================================

void TapeLoader::request(const std::array<int, 3>& t, const std::array<String, 3>& f)
{
  {
    const ScopedLock l(lock);
    bool same = t == tapes;
    for (size_t i = 0; i < 3 && same; ++i) same = t[i] != mlt::kUserTape || f[i] == folders[i];
    folders = f;
    if (same) return;
    tapes = t;
    ++wanted;
  }
  notify();
}

bool TapeLoader::waitUntilReady(int ms) const
{
  const auto end = Time::getMillisecondCounter() + uint32(ms);
  while (isLoading() && Time::getMillisecondCounter() < end) Thread::sleep(2);
  return !isLoading();
}

void TapeLoader::run()
{
  while (!threadShouldExit())
  {
    const int job = wanted.load();
    if (job == done.load())
    {
      wait(500);
      continue;
    }
    std::array<int, 3> t;
    std::array<String, 3> f, err;
    {
      const ScopedLock l(lock);
      t = tapes;
      f = folders;
    }
    auto s = std::make_shared<Set>();
    // three tracks at once: a tape takes about half a second
    struct Job : Thread
    {
      std::function<void()> f;
      explicit Job(std::function<void()> fn) : Thread("Melowtronc track"), f(std::move(fn)) { startThread(); }
      ~Job() override { stopThread(-1); }
      void run() override { f(); }
    };
    {
      std::vector<std::unique_ptr<Job>> jobs;
      for (size_t i = 0; i < 3; ++i)
        jobs.push_back(std::make_unique<Job>([&, i] {
          s->tape[i] = t[i] == mlt::kUserTape ? library->user(File::isAbsolutePath(f[i]) ? File(f[i]) : File(), err[i])
                                              : library->builtIn(t[i], err[i]);
        }));
    }
    s->version = job;
    {
      const ScopedLock l(lock);
      errors = err;
      sets.push_back(s);
    }
    {
      const SpinLock::ScopedLockType l(setLock);
      ready = s.get();
    }
    done = job;
  }
}

bool TapeLoader::fetch(std::array<const TapeData*, 3>& out, int& version)
{
  const SpinLock::ScopedTryLockType l(setLock);
  if (!l.isLocked() || ready == nullptr || ready->version == fetched) return false;
  for (size_t i = 0; i < 3; ++i) out[i] = ready->tape[i].get();
  version = fetched = ready->version;
  return true;
}

void TapeLoader::release(const std::function<int()>& versionInUse)
{
  std::vector<std::shared_ptr<Set>> old; // freed after the locks
  const ScopedLock l(lock);
  if (sets.size() < 2) return;
  std::vector<std::shared_ptr<Set>> keep;
  const SpinLock::ScopedLockType l2(setLock);
  // while the lock is held the engine can only go from `used` to `fetched`
  const int used = versionInUse();
  for (auto& s : sets)
  {
    const bool needed = s == sets.back() || s.get() == ready || s->version == used || s->version == fetched;
    (needed ? keep : old).push_back(s);
  }
  sets.swap(keep);
}

String TapeLoader::errorOf(int track) const
{
  const ScopedLock l(lock);
  return errors[size_t(track)];
}

std::shared_ptr<const TapeData> TapeLoader::current(int track) const
{
  const ScopedLock l(lock);
  return sets.empty() ? nullptr : sets.back()->tape[size_t(track)];
}
