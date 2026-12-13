// Loads the tapes on background threads and shares them between the instances
// of the plug-in (one copy of a tape in memory, 18 MB).
//  - built-in tapes: tapes/*.ogg, in the Resources folder of the bundle;
//  - user tapes: a folder of audio files. Files named after their note
//    ("Flute_A#3.wav", "choir 60.aif") go to their key, the missing keys take
//    the nearest recording at another speed. C4 = 60. A folder whose files
//    carry no note is laid on the keys in alphabetical order, as a frame of
//    effects; a single file is played from C4.
#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>

#include <juce_audio_formats/juce_audio_formats.h>

#include "dsp/Tape.h"

class TapeLibrary
{
public:
  using Tape = std::shared_ptr<const mlt::TapeData>;

  TapeLibrary();

  // message or loader thread: from memory, else read from disk (blocking)
  Tape builtIn(int index, juce::String& error);
  Tape user(const juce::File& folder, juce::String& error);

  static juce::File tapeFolder(); // where the .ogg files are
  static bool noteInName(const juce::String& fileName, int& midi);

private:
  std::unique_ptr<mlt::TapeData> decode(const juce::File&, int index, juce::String& error);
  std::unique_ptr<mlt::TapeData> readUser(const juce::File&, juce::String& error);
  bool readMono(const juce::File&, juce::AudioBuffer<float>& out, double& rate);

  juce::CriticalSection lock;
  std::map<juce::String, std::weak_ptr<const mlt::TapeData>> cache;
  std::map<juce::String, std::shared_ptr<juce::CriticalSection>> busy; // one reader per tape
  juce::AudioFormatManager formats;
};

// The three tracks of one instance
class TapeLoader : private juce::Thread
{
public:
  TapeLoader() : Thread("Melowtronc tapes") { startThread(); }
  ~TapeLoader() override { stopThread(20000); }

  // any thread but the audio one: which tape on which track
  void request(const std::array<int, 3>& tapes, const std::array<juce::String, 3>& folders);
  bool isLoading() const { return wanted.load() != done.load(); }
  bool waitUntilReady(int ms) const;

  // audio thread: true when a new set is ready (never blocks)
  bool fetch(std::array<const mlt::TapeData*, 3>& out, int& version);
  // message thread: lets go of the sets the engine no longer plays
  void release(const std::function<int()>& versionInUse);

  juce::String errorOf(int track) const;
  int version() const { return done.load(); }
  // tape of a track, for the display (message thread)
  std::shared_ptr<const mlt::TapeData> current(int track) const;

private:
  void run() override;
  struct Set
  {
    std::array<TapeLibrary::Tape, 3> tape;
    int version = 0;
  };

  juce::SharedResourcePointer<TapeLibrary> library;
  mutable juce::CriticalSection lock;
  std::array<int, 3> tapes{{-1, -1, -1}};
  std::array<juce::String, 3> folders, errors;
  std::vector<std::shared_ptr<Set>> sets; // newest last
  mutable juce::SpinLock setLock;
  Set* ready = nullptr;
  int fetched = 0; // audio thread, under setLock
  std::atomic<int> wanted{0}, done{0};
};
