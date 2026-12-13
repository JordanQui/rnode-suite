// serge_smoke: the plug-in processor and editor without a host.
//   serge_smoke [snapshot.png [page]]
// Checks: the factory bank is built in (120 presets), every preset renders a hit
// at the three qualities (finite, not silent, under full scale) and falls silent
// after the key, MIDI inside a block, the on-screen keyboard, live patching from
// another thread while audio runs, state and user presets with their cables, no
// allocation in processBlock, the mouse path of the panel, several instances.
#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <new>
#include <thread>

using namespace juce;

// ---- allocation counter of the thread that plays the audio callback
static thread_local bool watch = false;
static std::atomic<int> allocations{0};
void* operator new(std::size_t n)
{
  if (watch) ++allocations;
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept { if (watch) ++allocations; std::free(p); }
void operator delete(void* p, std::size_t) noexcept { if (watch) ++allocations; std::free(p); }

static int fail(const String& what, int code)
{
  std::cerr << "FAIL: " << what << "\n";
  return code;
}
static void setValue(SergeProcessor& p, const char* id, float v)
{
  auto* q = p.state.getParameter(id);
  q->setValueNotifyingHost(q->convertTo0to1(v));
}
static void find(Component& c, const std::function<void(Component&)>& f)
{
  f(c);
  for (auto* ch : c.getChildren()) find(*ch, f);
}

int main(int argc, char** argv)
{
  ScopedJuceInitialiser_GUI gui;
  SergeProcessor p;
  constexpr int kBank = 120;
  if (p.presets.size() < kBank) return fail("factory bank missing: " + String(p.presets.size()), 1);
  AudioBuffer<float> buffer(2, 512);
  struct Stat { double e = 0; float peak = 0; bool finite = true; };
  auto run = [&](SergeProcessor& q, int blocks, MidiBuffer midi) {
    Stat s;
    for (int b = 0; b < blocks; ++b)
    {
      buffer.clear();
      watch = true;
      q.processBlock(buffer, midi);
      watch = false;
      midi.clear();
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
        {
          const float v = buffer.getSample(c, i);
          s.finite = s.finite && std::isfinite(v);
          s.e += double(v) * v;
          s.peak = std::max(s.peak, std::abs(v));
        }
    }
    return s;
  };
  p.setPlayConfigDetails(0, 2, 48000.0, 512);

  // ---- bank at the three qualities
  for (int q = 0; q < 3; ++q)
  {
    setValue(p, "quality", float(q));
    p.prepareToPlay(48000.0, 512);
    float loud = 0, tail = 0;
    for (int i = 0; i < kBank; ++i)
    {
      p.loadPreset(i);
      if (p.isPresetModified()) return fail(p.presets.nameOf(i) + " modified right after loading", 2);
      if (int(p.state.getRawParameterValue("quality")->load()) != q) return fail("a preset changed the quality", 3);
      run(p, 4, {});
      MidiBuffer m;
      m.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 100);
      MidiBuffer off;
      off.addEvent(MidiMessage::noteOff(1, 48), 37);
      const auto a = run(p, 40, m);
      run(p, 560, off);
      const auto z = run(p, 20, {});
      if (!a.finite || !z.finite) return fail(p.presets.nameOf(i) + " not finite", 4);
      if (a.peak < 0.03f) return fail(p.presets.nameOf(i) + " silent: " + String(a.peak), 5);
      if (a.peak > 0.99f) return fail(p.presets.nameOf(i) + " at full scale", 6);
      if (z.peak > 2e-3f) return fail(p.presets.nameOf(i) + " does not stop: " + String(z.peak), 7);
      if (std::getenv("SERGE_TRACE")) std::cout << p.presets.nameOf(i) << " peak " << a.peak << "\n";
      loud = std::max(loud, a.peak);
      tail = std::max(tail, z.peak);
    }
    std::cout << "quality " << q << ": " << kBank << " presets, latency " << p.getLatencySamples() << ", loudest peak " << loud << ", worst residue 6 s after the key " << tail << "\n";
  }
  // ---- phrases: ten notes, eight per second, must not fade
  setValue(p, "quality", 0.f);
  {
    double worst = 0;
    for (int i = 0; i < kBank; ++i)
    {
      p.loadPreset(i);
      run(p, 8, {});
      double level[10];
      for (int n = 0; n < 10; ++n)
      {
        MidiBuffer on, off;
        on.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 0);
        off.addEvent(MidiMessage::noteOff(1, 48), 0);
        const auto a = run(p, 6, on), b = run(p, 6, off);
        level[n] = 10.0 * std::log10(a.e + b.e + 1e-12);
      }
      const double fade = (level[7] + level[8] + level[9] - level[0] - level[1] - level[2]) / 3.0;
      worst = std::min(worst, fade);
      if (fade < -5.0) return fail(p.presets.nameOf(i) + " fades by " + String(fade) + " dB in a phrase", 30);
    }
    std::cout << "phrases: end against start " << worst << " dB at worst\n";
  }

  // ---- other instruments: every component drawn again inside its tolerance
  setValue(p, "quality", 0.f);
  for (int unit : {0, 7, 1234, 9999})
  {
    setValue(p, "unit", float(unit));
    p.prepareToPlay(48000.0, 512);
    float lo = 9, hi = 0;
    for (int i = 0; i < kBank; ++i)
    {
      p.loadPreset(i);
      if (int(p.state.getRawParameterValue("unit")->load()) != unit) return fail("a preset changed the unit", 27);
      run(p, 4, {});
      MidiBuffer m;
      m.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 100);
      const auto a = run(p, 40, m);
      if (!a.finite) return fail(p.presets.nameOf(i) + " not finite on unit " + String(unit), 28);
      if (a.peak < 0.03f) return fail(p.presets.nameOf(i) + " silent on unit " + String(unit), 29);
      lo = std::min(lo, a.peak);
      hi = std::max(hi, a.peak);
    }
    std::cout << "unit " << unit << ": peaks " << lo << " .. " << hi << "\n";
  }
  setValue(p, "unit", 1.f);
  setValue(p, "quality", 1.f);
  if (allocations.load() != 0) return fail("processBlock allocated " + String(allocations.load()) + " times", 8);
  std::cout << "no allocation in processBlock\n";

  // ---- on-screen keyboard, controllers
  p.loadPreset(8);
  p.prepareToPlay(48000.0, 512);
  p.keyboard.noteOn(1, 60, 0.8f);
  if (run(p, 20, {}).peak < 1e-2f) return fail("on-screen keyboard silent", 9);
  p.keyboard.noteOff(1, 60, 0.f);
  {
    // breath and foot reach their jacks
    for (auto [cc, jack] : {std::pair(2, "key.BREATH"), std::pair(4, "key.FOOT"), std::pair(1, "key.WHEEL")})
    {
      serge::Patch patch;
      patch.add(serge::findJack(true, jack), serge::findJack(false, "vca1.VC"));
      patch.add(serge::findJack(true, "ntoA.SINE"), serge::findJack(false, "vca1.IN"));
      patch.add(serge::findJack(true, "vca1.OUT"), serge::findJack(false, "out.BOTH"));
      p.loadProgram(PresetManager::defaults());
      p.setPatch(patch);
      MidiBuffer lo, hi;
      lo.addEvent(MidiMessage::controllerEvent(1, cc, 0), 0);
      hi.addEvent(MidiMessage::controllerEvent(1, cc, 127), 0);
      run(p, 20, lo);
      const auto a = run(p, 10, {});
      run(p, 20, hi);
      const auto b = run(p, 10, {});
      run(p, 5, lo);
      if (!(b.peak > 100.f * a.peak + 1e-3f)) return fail(String("controller ") + String(cc) + " does nothing: " + String(a.peak) + " / " + String(b.peak), 10);
    }
  }

  // ---- patching while the audio runs
  {
    std::atomic<bool> stop{false};
    std::thread ui([&] {
      Random r(5);
      while (!stop)
      {
        auto patch = p.getPatch();
        if (patch.n > 30) patch.remove(r.nextInt(patch.n));
        else patch.add(r.nextInt(serge::numOut()), r.nextInt(serge::numIn()), r.nextFloat() * 2.f - 1.f);
        patch.add(serge::findJack(true, "ntoA.SINE"), serge::findJack(false, "out.BOTH"));
        p.setPatch(patch);
        std::this_thread::sleep_for(std::chrono::microseconds(300));
      }
    });
    const auto s = run(p, 2000, {});
    stop = true;
    ui.join();
    if (!s.finite || s.peak > 1.f) return fail("live patching", 11);
    if (allocations.load() != 0) return fail("live patching allocated on the audio thread", 12);
    std::cout << "live patching from another thread: finite, peak " << s.peak << "\n";
  }

  // ---- state and user presets, with the cables
  {
    p.loadPreset(40);
    setValue(p, "vcfAQ", 3.456f);
    setValue(p, "unit", 77.f);
    auto patch = p.getPatch();
    patch.c[0].amount = -0.3125f;
    patch.add(serge::findJack(true, "dsg1.+/-"), serge::findJack(false, "com1.+ IN"), 0.5f);
    patch.add(serge::findJack(true, "ssg.CYCLE2"), serge::findJack(false, "rnd.SAMPLE"), -1.f);
    p.setPatch(patch);
    if (!p.isPresetModified()) return fail("cable change not seen", 13);
    MemoryBlock st;
    p.getStateInformation(st);
    SergeProcessor q;
    q.setStateInformation(st.getData(), int(st.getSize()));
    if (!(q.getPatch() == patch)) return fail("cables lost in the state", 14);
    for (const auto& d : serge::paramList())
      if (std::abs(q.state.getRawParameterValue(d.id)->load() - p.state.getRawParameterValue(d.id)->load()) > 1e-5f) return fail("state lost " + String(d.id), 15);
    if (q.getCurrentProgram() != 40) return fail("program lost", 16);
    const File f = File::createTempFile(PresetManager::kExtension);
    if (!PresetManager::write(f, "Test", p.currentProgramData())) return fail("preset not written", 17);
    SergePreset pr;
    if (!PresetManager::parse(f.loadFileAsString(), pr) || !(pr.program.patch == patch)) return fail("cables lost in the preset", 18);
    f.deleteFile();
    // the same state plays the same samples, on every preset. Both instances are new:
    // one that has played keeps its last note and controllers, which are not state
    float diff = 0;
    for (int n = 0; n < kBank; ++n)
    {
      SergeProcessor x, y;
      x.loadPreset(n);
      x.getStateInformation(st);
      y.setStateInformation(st.getData(), int(st.getSize()));
      for (auto* t : {&x, &y})
      {
        t->setPlayConfigDetails(0, 2, 48000.0, 512);
        t->prepareToPlay(48000.0, 512);
      }
      MidiBuffer m;
      m.addEvent(MidiMessage::noteOn(1, 50, 0.7f), 10);
      auto m2 = m;
      AudioBuffer<float> a(2, 512), b(2, 512);
      for (int k = 0; k < 60; ++k)
      {
        a.clear(); b.clear();
        x.processBlock(a, m); y.processBlock(b, m2);
        m.clear(); m2.clear();
        for (int c = 0; c < 2; ++c)
          for (int i = 0; i < 512; ++i) diff = std::max(diff, std::abs(a.getSample(c, i) - b.getSample(c, i)));
      }
      if (diff > 1e-6f) return fail("restored " + p.presets.nameOf(n) + " sounds different", 19);
    }
    std::cout << "state and preset keep " << patch.n << " cables; " << kBank << " restored presets differ by " << diff << " at most\n";
    p.loadProgram(PresetManager::defaults());
    if (p.getPatch().n != 0) return fail("INIT kept cables", 20);
  }

  // ---- eight instances
  {
    std::vector<std::unique_ptr<SergeProcessor>> v;
    for (int i = 0; i < 8; ++i)
    {
      v.push_back(std::make_unique<SergeProcessor>());
      v.back()->setPlayConfigDetails(0, 2, 96000.0, 512);
      v.back()->loadPreset(i * 6);
      setValue(*v.back(), "unit", float(i + 1));
      v.back()->prepareToPlay(96000.0, 512);
    }
    const auto t0 = std::chrono::steady_clock::now();
    MidiBuffer m;
    m.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 0);
    bool ok = true;
    for (auto& q : v) ok = run(*q, 375, m).finite && ok;      // 2 s each
    const double load = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 2.0;
    if (!ok) return fail("instances", 21);
    std::cout << "8 instances at 96 kHz, Studio: " << String(load * 100.0, 1) << " % of one core\n";
  }

  // ---- editor
  p.loadPreset(0);
  std::unique_ptr<AudioProcessorEditor> ed(p.createEditor());
  MessageManager::getInstance()->runDispatchLoopUntil(120);
  {
    // a patch cord drawn with the mouse: LEFT input to the DTG output
    RackView* rack = nullptr;
    find(*ed, [&](Component& c) { if (auto* r = dynamic_cast<RackView*>(&c)) rack = r; });
    if (rack == nullptr) return fail("no panel", 22);
    const int src = serge::findJack(true, "dtg1.OUT"), dst = serge::findJack(false, "out.LEFT");
    const auto a = rack->jackPos({true, src}), b = rack->jackPos({false, dst});
    auto* cords = rack->getComponentAt(a.toInt());
    if (cords == rack || cords == nullptr) return fail("jack does not take the mouse", 23);
    auto ev = [&](Point<float> at, Point<float> down) {
      return MouseEvent(Desktop::getInstance().getMainMouseSource(), at, ModifierKeys::leftButtonModifier, 0.f, 0.f, 0.f, 0.f, 0.f, cords, cords, Time::getCurrentTime(), down, Time::getCurrentTime(), 1, true);
    };
    const int before = p.getPatch().n;
    cords->mouseDown(ev(a, a));
    cords->mouseDrag(ev(b, a));
    cords->mouseUp(ev(b, a));
    cords->mouseExit(ev(b, a));
    if (p.getPatch().n != before + 1 || p.getPatch().find(src, dst) < 0) return fail("cord not patched with the mouse", 24);
    auto q = p.getPatch();
    q.remove(q.find(src, dst));
    p.setPatch(q);
    // no two jacks overlap, all inside the panel
    std::vector<Point<float>> pos;
    for (int i = 0; i < serge::numIn(); ++i) pos.push_back(rack->jackPos({false, i}));
    for (int i = 0; i < serge::numOut(); ++i) pos.push_back(rack->jackPos({true, i}));
    float near = 1e9f;
    for (size_t i = 0; i < pos.size(); ++i)
    {
      if (!rack->getLocalBounds().toFloat().reduced(6.f).contains(pos[i])) return fail("jack outside the panel", 25);
      for (size_t k = 0; k < i; ++k) near = std::min(near, pos[i].getDistanceFrom(pos[k]));
    }
    if (near < 24.f) return fail("jacks too close: " + String(near), 26);
    std::cout << "cord patched with the mouse, " << pos.size() << " jacks, closest pair " << near << " px\n";
  }
  if (argc > 1)
  {
    if (argc > 3) p.loadPreset(std::atoi(argv[3]));
    if (argc > 2)
      find(*ed, [&](Component& c) { if (c.getComponentID() == "tab" + String(argv[2])) dynamic_cast<Button&>(c).triggerClick(); });
    MidiBuffer m;
    m.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 0);
    run(p, 6, m);
    MessageManager::getInstance()->runDispatchLoopUntil(300);
    const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.f);
    FileOutputStream out{File::getCurrentWorkingDirectory().getChildFile(argv[1])};
    out.setPosition(0);
    out.truncate();
    PNGImageFormat().writeImageToStream(img, out);
    std::cout << "editor snapshot " << argv[1] << "\n";
  }
  std::cout << "smoke: all passed\n";
  return 0;
}
