// Sample database: the audio files of a folder (and its sub folders), listed
// on a background thread (names, then durations / formats from the headers),
// with small waveform thumbnails computed on demand for the rows shown.
// Also loads a file into a krypt::SampleData (any thread but the audio one).
#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include "dsp/SampleData.h"

class SampleLibrary : private juce::Thread
{
public:
  static constexpr int kThumb = 48;
  static constexpr double kMaxSeconds = 64.0; // longer files: the beginning is loaded

  struct Entry
  {
    juce::File file;
    juce::String name;    // file name without extension
    juce::String folder;  // sub folder (relative), empty at the root
    double seconds = 0.0;
    double rate = 0.0;
    int channels = 0;
    bool scanned = false; // header read
    bool ok = false;      // readable audio with samples
    bool thumbReady = false, thumbRequested = false;
    std::array<float, kThumb> thumb{};
  };

  SampleLibrary();
  ~SampleLibrary() override;

  void setFolder(const juce::File& folder); // starts a rescan
  juce::File folder() const;
  void rescan();
  bool isScanning() const { return scanning.load() || rescanRequested.load(); }

  int size() const;
  bool entry(int index, Entry& out) const;
  int indexOf(const juce::File& f) const;
  int version() const { return listVersion.load(); } // changes with the list, headers, thumbnails
  void requestThumb(int index);

  static juce::String wildcard();
  static bool isAudioFile(const juce::File& f);
  // reads a whole file (stereo at most). Returns nullptr with an error text.
  static std::unique_ptr<krypt::SampleData> load(const juce::File& f, juce::String& error);

private:
  void run() override;
  void scanFolder();
  void computeThumb(int index);

  mutable juce::CriticalSection lock;
  std::vector<Entry> list;
  juce::File dir;
  std::vector<int> thumbQueue;
  std::atomic<int> listVersion{0};
  std::atomic<bool> rescanRequested{false}, scanning{false};
  juce::AudioFormatManager formats; // background thread only
};
