#include "SampleLibrary.h"

using namespace juce;

SampleLibrary::SampleLibrary() : Thread("KryptSynth sample library")
{
  formats.registerBasicFormats();
  startThread(Thread::Priority::low);
}

SampleLibrary::~SampleLibrary()
{
  signalThreadShouldExit();
  notify();
  stopThread(4000);
}

String SampleLibrary::wildcard() { return "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.caf"; }

bool SampleLibrary::isAudioFile(const File& f)
{
  const auto ext = f.getFileExtension().toLowerCase();
  for (auto* e : {".wav", ".aif", ".aiff", ".flac", ".ogg", ".mp3", ".m4a", ".caf"})
    if (ext == e) return true;
  return false;
}

void SampleLibrary::setFolder(const File& f)
{
  {
    const ScopedLock l(lock);
    dir = f;
  }
  rescan();
}

File SampleLibrary::folder() const
{
  const ScopedLock l(lock);
  return dir;
}

void SampleLibrary::rescan()
{
  rescanRequested = true;
  notify();
}

int SampleLibrary::size() const
{
  const ScopedLock l(lock);
  return int(list.size());
}

bool SampleLibrary::entry(int index, Entry& out) const
{
  const ScopedLock l(lock);
  if (index < 0 || index >= int(list.size())) return false;
  out = list[size_t(index)];
  return true;
}

int SampleLibrary::indexOf(const File& f) const
{
  const ScopedLock l(lock);
  for (size_t i = 0; i < list.size(); ++i)
    if (list[i].file == f) return int(i);
  return -1;
}

void SampleLibrary::requestThumb(int index)
{
  {
    const ScopedLock l(lock);
    if (index < 0 || index >= int(list.size())) return;
    auto& e = list[size_t(index)];
    if (e.thumbReady || e.thumbRequested) return;
    e.thumbRequested = true;
    thumbQueue.push_back(index);
  }
  notify();
}

// ===========================================================================

void SampleLibrary::run()
{
  while (!threadShouldExit())
  {
    if (rescanRequested.exchange(false))
    {
      scanFolder();
      continue;
    }
    int index = -1;
    {
      const ScopedLock l(lock);
      if (!thumbQueue.empty())
      {
        // most recent requests first: the rows on screen now
        index = thumbQueue.back();
        thumbQueue.pop_back();
      }
    }
    if (index >= 0) computeThumb(index);
    else wait(250);
  }
}

void SampleLibrary::scanFolder()
{
  scanning = true;
  const File root = folder();
  std::vector<Entry> fresh;
  if (root.isDirectory())
    for (const auto& it : RangedDirectoryIterator(root, true, wildcard(), File::findFiles))
    {
      if (threadShouldExit() || rescanRequested.load()) break;
      const auto f = it.getFile();
      if (f.getFileName().startsWithChar('.')) continue;
      Entry e;
      e.file = f;
      e.name = f.getFileNameWithoutExtension();
      const auto parent = f.getParentDirectory();
      e.folder = parent == root ? String() : parent.getRelativePathFrom(root);
      fresh.push_back(std::move(e));
    }
  std::sort(fresh.begin(), fresh.end(), [](const Entry& a, const Entry& b) {
    if (a.folder != b.folder) return a.folder.compareNatural(b.folder) < 0;
    return a.name.compareNatural(b.name) < 0;
  });
  {
    const ScopedLock l(lock);
    list.swap(fresh);
    thumbQueue.clear();
  }
  ++listVersion;

  // headers (fast): duration, rate, channels
  const int n = size();
  for (int i = 0; i < n; ++i)
  {
    if (threadShouldExit() || rescanRequested.load()) break;
    File f;
    {
      const ScopedLock l(lock);
      if (i >= int(list.size())) break;
      f = list[size_t(i)].file;
    }
    std::unique_ptr<AudioFormatReader> r(f.getSize() > 0 ? formats.createReaderFor(f) : nullptr);
    {
      const ScopedLock l(lock);
      if (i >= int(list.size()) || list[size_t(i)].file != f) break;
      auto& e = list[size_t(i)];
      e.scanned = true;
      if (r != nullptr && r->lengthInSamples > 0 && r->sampleRate > 0.0)
      {
        e.ok = true;
        e.rate = r->sampleRate;
        e.channels = int(r->numChannels);
        e.seconds = double(r->lengthInSamples) / r->sampleRate;
      }
      else
        e.thumbReady = true; // nothing to draw
    }
    if ((i & 31) == 31) ++listVersion;
  }
  ++listVersion;
  scanning = false;
}

void SampleLibrary::computeThumb(int index)
{
  File f;
  {
    const ScopedLock l(lock);
    if (index < 0 || index >= int(list.size())) return;
    f = list[size_t(index)].file;
  }
  std::array<float, kThumb> t{};
  std::unique_ptr<AudioFormatReader> r(f.getSize() > 0 ? formats.createReaderFor(f) : nullptr);
  if (r != nullptr && r->lengthInSamples > 0)
  {
    const int ch = std::min(2, int(r->numChannels));
    const int64 len = r->lengthInSamples;
    for (int s = 0; s < kThumb && !threadShouldExit(); ++s)
    {
      const int64 a = len * s / kThumb, b = len * (s + 1) / kThumb;
      Range<float> res[2];
      r->readMaxLevels(a, std::max<int64>(1, b - a), res, ch);
      float m = 0.f;
      for (int c = 0; c < ch; ++c) m = std::max(m, std::max(std::abs(res[c].getStart()), std::abs(res[c].getEnd())));
      t[size_t(s)] = m;
    }
  }
  {
    const ScopedLock l(lock);
    if (index < int(list.size()) && list[size_t(index)].file == f)
    {
      list[size_t(index)].thumb = t;
      list[size_t(index)].thumbReady = true;
    }
  }
  ++listVersion;
}

// ===========================================================================

std::unique_ptr<krypt::SampleData> SampleLibrary::load(const File& f, String& error)
{
  if (!f.existsAsFile())
  {
    error = "file not found";
    return nullptr;
  }
  if (f.getSize() == 0)
  {
    error = "empty file (0 bytes)";
    return nullptr;
  }
  AudioFormatManager fm;
  fm.registerBasicFormats();
  std::unique_ptr<AudioFormatReader> r(fm.createReaderFor(f));
  if (r == nullptr)
  {
    error = "unreadable audio file";
    return nullptr;
  }
  if (r->lengthInSamples <= 0 || r->sampleRate <= 0.0)
  {
    error = "no audio in this file";
    return nullptr;
  }
  // a pad keeps the first kMaxSeconds (16 pads stay reasonable in memory)
  const auto maxLen = int64(kMaxSeconds * r->sampleRate);
  const bool truncated = r->lengthInSamples > maxLen;
  const int ch = std::min(2, int(r->numChannels));
  const int len = int(std::min(r->lengthInSamples, maxLen));
  std::vector<float> L(size_t(len), 0.f), R(ch > 1 ? size_t(len) : size_t(0), 0.f);
  float* dest[2] = {L.data(), ch > 1 ? R.data() : nullptr};
  // read in chunks (some readers prefer it)
  constexpr int kBlock = 1 << 18;
  for (int pos = 0; pos < len; pos += kBlock)
  {
    const int num = std::min(kBlock, len - pos);
    float* d[2] = {dest[0] + pos, dest[1] != nullptr ? dest[1] + pos : nullptr};
    if (!r->read(d, ch, pos, num))
    {
      error = "read error";
      return nullptr;
    }
  }
  auto s = krypt::SampleData::build(std::move(L), std::move(R), ch, r->sampleRate, f.getFullPathName().toStdString(),
                                    f.getFileNameWithoutExtension().toStdString());
  if (s == nullptr) error = "out of memory";
  else s->truncated = truncated;
  return s;
}
