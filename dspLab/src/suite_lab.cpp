// Renders and measures a VST3 of the suite through JUCE's hosting layer.
//
//   suite_lab info   <x.vst3>
//   suite_lab render <x.vst3> <outdir> [options]
//   suite_lab timing <x.vst3> [--note N] [--programs P]
//   suite_lab pads <x.vst3> [--note N]     every program: a note on and its note off at the same instant
//                                          (trigger pads) against a held note
//        start of the sound relative to the note-on, for 24 positions of the
//        note inside the host block: constant part = latency, spread = jitter
//
// options (render)
//   --sr 44100,48000,96000,192000   sample rates            (48000)
//   --programs 0,4,8 | all          programs                (0)
//   --pattern note|high|hits|sweep|multi                    (note)
//        note  one C3 held 1 s            high  one C7 held 1 s
//        hits  six C3 at 250 ms, rising velocity
//        multi four-note chord held 1 s   idle  no note at all
//   --note N        overrides the note of the pattern
//   --seconds S     length                                   (2)
//   --block N       host block                               (128)
//   --set "Name=normalised value"   host parameter, repeatable
//   --input sine:F:AMP | burst | none     signal for the effects
//   --offline       non-realtime render
//   --wait MS       time for background loaders before the render (0)
//   --nowav         measures only
//
// Writes one interleaved stereo float32 file per render (<name>.f32) and one
// JSON object per line on stdout:  CPU from the thread clock (average, 99th
// percentile and worst block, in % of the real-time budget), retired
// instructions per output sample (stable on a loaded machine), allocations made
// on the audio thread, non-finite samples, CPU of the silent tail.
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <libproc.h>
#include <map>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <vector>

// libmalloc calls this hook on every allocation when it is set
extern "C" void (*malloc_logger)(uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t);

namespace
{
pthread_t gAudioThread;
std::atomic<bool> gWatch{false};
std::atomic<long> gAllocs{0}, gFrees{0};
void onMalloc(uint32_t type, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t)
{
  if (!gWatch.load(std::memory_order_relaxed) || !pthread_equal(pthread_self(), gAudioThread)) return;
  if (type & 2) gAllocs.fetch_add(1, std::memory_order_relaxed);
  else if (type & 4) gFrees.fetch_add(1, std::memory_order_relaxed);
}

double threadSeconds()
{
  timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return double(t.tv_sec) + 1e-9 * double(t.tv_nsec);
}
uint64_t instructions()
{
  rusage_info_v4 r{};
  proc_pid_rusage(getpid(), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&r));
  return r.ri_instructions;
}

struct Event { double t; juce::MidiMessage m; };

struct Options
{
  std::vector<double> rates{48000};
  std::vector<int> programs{0};
  bool allPrograms = false, offline = false, wav = true;
  juce::String pattern = "note", input = "none";
  int note = -1, block = 128;
  double seconds = 2;
  int waitMs = 0; // real time given to background loaders (samples) before the render
  std::vector<std::pair<juce::String, float>> sets;
};

std::vector<Event> makePattern(const Options& o)
{
  std::vector<Event> e;
  auto on = [&](double t, int n, float v) { e.push_back({t, juce::MidiMessage::noteOn(1, n, v)}); };
  auto off = [&](double t, int n) { e.push_back({t, juce::MidiMessage::noteOff(1, n)}); };
  if (o.pattern == "idle") return e;
  if (o.pattern == "hits")
  {
    const int n = o.note >= 0 ? o.note : 60;
    for (int i = 0; i < 6; ++i) { on(i * 0.25, n, 0.25f + 0.15f * float(i)); off(i * 0.25 + 0.1, n); }
  }
  else if (o.pattern == "multi")
  {
    const int r = o.note >= 0 ? o.note : 48;
    for (int d : {0, 7, 12, 16}) { on(0, r + d, 0.8f); off(1, r + d); }
  }
  else
  {
    const int n = o.note >= 0 ? o.note : (o.pattern == "high" ? 96 : 60);
    on(0, n, 0.8f);
    off(1, n);
  }
  std::stable_sort(e.begin(), e.end(), [](auto& a, auto& b) { return a.t < b.t; });
  return e;
}

std::unique_ptr<juce::AudioPluginInstance> load(const juce::String& path, double sr, int block)
{
  juce::VST3PluginFormat fmt;
  juce::OwnedArray<juce::PluginDescription> found;
  fmt.findAllTypesForFile(found, path);
  if (found.isEmpty()) { std::fprintf(stderr, "no plug-in in %s\n", path.toRawUTF8()); return {}; }
  juce::String err;
  auto p = fmt.createInstanceFromDescription(*found[0], sr, block, err);
  if (!p) std::fprintf(stderr, "%s\n", err.toRawUTF8());
  return p;
}

juce::String json(const juce::String& s) { return juce::JSON::toString(juce::var(s)); }

int render(const juce::String& path, const juce::File& out, Options o)
{
  if (o.wav) out.createDirectory();
  const auto plug = juce::File(path).getFileNameWithoutExtension();
  if (o.allPrograms)
  {
    auto p = load(path, 48000, o.block);
    if (!p) return 1;
    o.programs.clear();
    for (int i = 0; i < p->getNumPrograms(); ++i)
      if (p->getProgramName(i).isNotEmpty()) o.programs.push_back(i);
  }
  for (double sr : o.rates)
    for (int prog : o.programs)
    {
      auto p = load(path, sr, o.block);
      if (!p) return 1;
      p->setNonRealtime(o.offline);
      p->prepareToPlay(sr, o.block);
      const int chans = juce::jmax(p->getTotalNumInputChannels(), p->getTotalNumOutputChannels(), 2);
      juce::AudioBuffer<float> buf(chans, o.block);
      juce::MidiBuffer none;
      auto settle = [&](int blocks, bool dispatch = false) {
        for (int b = 0; b < blocks; ++b)
        {
          buf.clear();
          none.clear();
          p->processBlock(buf, none);
          if (dispatch && b % 8 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        }
      };
      settle(16, true);
      if (prog < p->getNumPrograms() && p->getNumPrograms() > 1) p->setCurrentProgram(prog);
      settle(48, true);
      for (auto& [name, v] : o.sets)
      {
        bool ok = false;
        for (auto* q : p->getParameters())
          if (q->getName(128) == name) { q->setValueNotifyingHost(v); ok = true; }
        if (!ok) std::fprintf(stderr, "no parameter \"%s\"\n", name.toRawUTF8());
      }
      // no audio meanwhile: the render stays the same from one run to the next
      if (o.waitMs > 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(o.waitMs);
      settle(int(0.4 * sr / o.block));

      const auto events = makePattern(o);
      const int total = int(o.seconds * sr);
      std::vector<float> pcm(size_t(total) * 2);
      std::vector<double> cost;
      cost.reserve(size_t(total / o.block + 1));
      double phase = 0;
      juce::Random rnd(1);
      size_t next = 0;
      gAudioThread = pthread_self();
      gAllocs = gFrees = 0;
      long bad = 0;
      double peak = 0;
      const uint64_t i0 = instructions();
      for (int pos = 0; pos < total; pos += o.block)
      {
        const int n = juce::jmin(o.block, total - pos);
        buf.setSize(chans, n, false, false, true);
        buf.clear();
        if (o.input != "none")
          for (int i = 0; i < n; ++i)
          {
            const double t = double(pos + i) / sr;
            double x = 0;
            if (o.input.startsWith("sine"))
            {
              auto a = juce::StringArray::fromTokens(o.input, ":", "");
              phase += a[1].getDoubleValue() / sr;
              phase -= std::floor(phase);
              x = a[2].getDoubleValue() * std::sin(2 * M_PI * phase);
            }
            else // burst: decaying kick-like tone + click every 500 ms
            {
              const double u = std::fmod(t, 0.5);
              x = 0.8 * std::exp(-u * 12) * std::sin(2 * M_PI * (55 * u + 4 * (1 - std::exp(-u * 40))))
                + 0.2 * std::exp(-u * 300) * (rnd.nextDouble() * 2 - 1);
            }
            for (int c = 0; c < juce::jmin(2, p->getTotalNumInputChannels()); ++c) buf.setSample(c, i, float(x));
          }
        juce::MidiBuffer m;
        m.ensureSize(512);
        while (next < events.size() && events[next].t * sr < pos + n)
        {
          m.addEvent(events[next].m, juce::jmax(0, int(events[next].t * sr) - pos));
          ++next;
        }
        gWatch = true;
        const double t0 = threadSeconds();
        p->processBlock(buf, m);
        cost.push_back((threadSeconds() - t0) / (n / sr));
        gWatch = false;
        for (int i = 0; i < n; ++i)
          for (int c = 0; c < 2; ++c)
          {
            const float v = buf.getSample(juce::jmin(c, p->getTotalNumOutputChannels() - 1), i);
            if (!std::isfinite(v)) ++bad;
            peak = juce::jmax(peak, double(std::abs(v)));
            pcm[size_t(pos + i) * 2 + size_t(c)] = v;
          }
      }
      const uint64_t i1 = instructions();
      // 4 s of silence after the note, then the cost of an idle instance
      settle(int(4 * sr / o.block));
      double idle = threadSeconds();
      const int idleBlocks = int(0.5 * sr / o.block);
      for (int b = 0; b < idleBlocks; ++b) { buf.setSize(chans, o.block, false, false, true); buf.clear(); none.clear(); p->processBlock(buf, none); }
      idle = (threadSeconds() - idle) / (idleBlocks * o.block / sr);

      double sum = 0;
      for (double c : cost) sum += c;
      auto sorted = cost;
      std::sort(sorted.begin(), sorted.end());
      const auto tag = plug.replaceCharacters(" -", "__") + "_p" + juce::String(prog) + "_" + o.pattern
                     + (o.note >= 0 ? juce::String(o.note) : juce::String()) + "_" + juce::String(int(sr));
      if (o.wav)
      {
        auto f = out.getChildFile(tag + ".f32");
        f.replaceWithData(pcm.data(), pcm.size() * sizeof(float));
      }
      std::printf("{\"plugin\":%s,\"program\":%d,\"name\":%s,\"pattern\":%s,\"sr\":%d,\"file\":%s,\"latency\":%d,"
                  "\"cpuAvg\":%.3f,\"cpuP99\":%.3f,\"cpuWorst\":%.3f,\"cpuIdle\":%.3f,\"instr\":%.0f,"
                  "\"allocs\":%ld,\"frees\":%ld,\"bad\":%ld,\"peak\":%.5f}\n",
                  json(plug).toRawUTF8(), prog, json(p->getProgramName(prog)).toRawUTF8(), json(o.pattern).toRawUTF8(),
                  int(sr), json(tag).toRawUTF8(), p->getLatencySamples(), 100 * sum / double(cost.size()),
                  100 * sorted[size_t(double(sorted.size() - 1) * 0.99)], 100 * sorted.back(), 100 * idle,
                  double(i1 - i0) / total, gAllocs.load(), gFrees.load(), bad, peak);
      std::fflush(stdout);
      p->releaseResources();
    }
  return 0;
}
int timing(const juce::String& path, const Options& o)
{
  const double sr = 48000;
  const int note = o.note >= 0 ? o.note : 48;
  std::vector<int> at;
  auto p = load(path, sr, o.block);
  if (!p) return 1;
  p->prepareToPlay(sr, o.block);
  juce::AudioBuffer<float> buf(juce::jmax(p->getTotalNumInputChannels(), p->getTotalNumOutputChannels(), 2), o.block);
  juce::MidiBuffer m;
  auto run = [&](int blocks, bool dispatch) {
    for (int b = 0; b < blocks; ++b)
    {
      buf.clear();
      m.clear();
      p->processBlock(buf, m);
      if (dispatch && b % 8 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    }
  };
  run(16, true);
  if (o.programs[0] > 0) p->setCurrentProgram(o.programs[0]);
  run(200, true);
  for (int k = 0; k < 24; ++k)
  {
    const int offset = (k * 37) % o.block;
    std::vector<float> x;
    float noise = 0;
    for (int b = 0; b < int(0.06 * sr / o.block); ++b)
    {
      buf.clear();
      m.clear();
      if (b == 0) m.addEvent(juce::MidiMessage::noteOn(1, note, 0.9f), offset);
      p->processBlock(buf, m);
      for (int i = 0; i < o.block; ++i)
      {
        const float v = std::abs(buf.getSample(0, i)) + std::abs(buf.getSample(juce::jmin(1, buf.getNumChannels() - 1), i));
        if (b == 0 && i < offset) noise = juce::jmax(noise, v);
        x.push_back(v);
      }
    }
    const float peak = *std::max_element(x.begin(), x.end());
    const float thr = juce::jmax(0.02f * peak, 2 * noise);
    int i = offset;
    while (i < int(x.size()) && x[size_t(i)] < thr) ++i;
    at.push_back(i - offset);
    m.clear();
    m.addEvent(juce::MidiMessage::noteOff(1, note), 0);
    buf.clear();
    p->processBlock(buf, m);
    m.clear();
    m.addEvent(juce::MidiMessage::allSoundOff(1), 0);
    buf.clear();
    p->processBlock(buf, m);
    run(int(3 * sr / o.block), false);
  }
  auto s = at;
  std::sort(s.begin(), s.end());
  std::printf("%-22s start of the sound: median %3d samples, %3d .. %3d (spread %.2f ms)  reported latency %d\n",
              juce::File(path).getFileNameWithoutExtension().toRawUTF8(), s[s.size() / 2], s.front(), s.back(),
              1000.0 * (s.back() - s.front()) / sr, p->getLatencySamples());
  return 0;
}

int pads(const juce::String& path, const Options& o)
{
  const double sr = 48000;
  const int note = o.note >= 0 ? o.note : 48;
  auto p = load(path, sr, o.block);
  if (!p) return 1;
  p->prepareToPlay(sr, o.block);
  juce::AudioBuffer<float> buf(juce::jmax(p->getTotalNumInputChannels(), p->getTotalNumOutputChannels(), 2), o.block);
  auto run = [&](double seconds, juce::MidiBuffer m, bool dispatch) {
    float peak = 0;
    for (int b = 0; b < juce::jmax(1, int(seconds * sr / o.block)); ++b)
    {
      buf.clear();
      p->processBlock(buf, m);
      m.clear();
      peak = juce::jmax(peak, buf.getMagnitude(0, o.block));
      if (dispatch && b % 8 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(2);
    }
    return peak;
  };
  const auto on = juce::MidiMessage::noteOn(1, note, 0.9f), off = juce::MidiMessage::noteOff(1, note);
  int silent = 0, sounding = 0;
  for (int k = 0; k < juce::jmin(128, p->getNumPrograms()); ++k)
  {
    p->setCurrentProgram(k);
    run(0.2, {}, true);
    const float rest = run(0.3, {}, false);
    juce::MidiBuffer held, end, pad;
    held.addEvent(on, 17);
    end.addEvent(off, 0);
    end.addEvent(juce::MidiMessage::allSoundOff(1), 1);
    pad.addEvent(on, 17);
    pad.addEvent(off, 17);
    const float a = run(0.5, held, false);
    run(2.5, end, false);
    const float b = run(0.5, pad, false);
    run(2.5, end, false);
    if (a < 3e-3f || a < 3 * rest) continue;
    ++sounding;
    if (b < 0.01f * a)
    {
      ++silent;
      std::printf("   %3d %-24s held %.3f  pad %.4f\n", k, p->getProgramName(k).toRawUTF8(), a, b);
    }
  }
  std::printf("%-22s %d of %d programs silent on a zero length note\n", juce::File(path).getFileNameWithoutExtension().toRawUTF8(), silent, sounding);
  return 0;
}
} // namespace

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  malloc_logger = onMalloc;
  juce::StringArray a(argv + 1, argc - 1);
  if (a.size() >= 2 && a[0] == "info")
  {
    auto p = load(a[1], 48000, 128);
    if (!p) return 1;
    p->prepareToPlay(48000, 128);
    std::printf("%s  in %d out %d  latency %d  programs %d\n", p->getName().toRawUTF8(), p->getTotalNumInputChannels(),
                p->getTotalNumOutputChannels(), p->getLatencySamples(), p->getNumPrograms());
    for (int i = 0; i < p->getNumPrograms(); ++i)
      std::printf("  program %3d  %s\n", i, p->getProgramName(i).toRawUTF8());
    for (auto* q : p->getParameters())
      std::printf("  param  %s = %s (%.4f)\n", q->getName(128).toRawUTF8(), q->getCurrentValueAsText().toRawUTF8(), q->getValue());
    return 0;
  }
  const bool isTiming = a.size() >= 2 && a[0] == "timing", isPads = a.size() >= 2 && a[0] == "pads";
  if (!isTiming && !isPads && (a.size() < 3 || a[0] != "render")) { std::fprintf(stderr, "see the header of suite_lab.cpp\n"); return 1; }
  Options o;
  for (int i = isTiming || isPads ? 2 : 3; i < a.size(); ++i)
  {
    const auto k = a[i];
    auto v = [&] { return a[++i]; };
    if (k == "--sr") { o.rates.clear(); for (auto& s : juce::StringArray::fromTokens(v(), ",", "")) o.rates.push_back(s.getDoubleValue()); }
    else if (k == "--programs") { const auto s = v(); if (s == "all") o.allPrograms = true; else { o.programs.clear(); for (auto& t : juce::StringArray::fromTokens(s, ",", "")) o.programs.push_back(t.getIntValue()); } }
    else if (k == "--pattern") o.pattern = v();
    else if (k == "--note") o.note = v().getIntValue();
    else if (k == "--seconds") o.seconds = v().getDoubleValue();
    else if (k == "--block") o.block = v().getIntValue();
    else if (k == "--input") o.input = v();
    else if (k == "--offline") o.offline = true;
    else if (k == "--wait") o.waitMs = v().getIntValue();
    else if (k == "--nowav") o.wav = false;
    else if (k == "--set") { const auto s = v(); o.sets.push_back({s.upToLastOccurrenceOf("=", false, false), s.fromLastOccurrenceOf("=", false, false).getFloatValue()}); }
    else { std::fprintf(stderr, "unknown option %s\n", k.toRawUTF8()); return 1; }
  }
  if (isTiming) return timing(a[1], o);
  if (isPads) return pads(a[1], o);
  return render(a[1], juce::File::getCurrentWorkingDirectory().getChildFile(a[2]), o);
}
