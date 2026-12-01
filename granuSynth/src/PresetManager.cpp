#include "PresetManager.h"

#include <map>

#include "dsp/Presets.h"

using namespace juce;

PresetManager::PresetManager() { rescan(); }

File PresetManager::userFolder() const
{
  // tests point the preset folder elsewhere
  if (const auto env = SystemStats::getEnvironmentVariable("GRANUSYNTH_PRESET_DIR", {}); env.isNotEmpty())
    return File(env);
#if JUCE_MAC
  return File::getSpecialLocation(File::userHomeDirectory).getChildFile("Library/Audio/Presets/RNODE/GranuSynth");
#else
  return File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("RNODE/GranuSynth/Presets");
#endif
}

String PresetManager::safeFileName(const String& name) { return File::createLegalFileName(name.trim()).substring(0, 64); }

static void setDefaults(GranuPreset& p)
{
  const auto& defs = granu::paramDefs();
  p.values.resize(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) p.values[i] = defs[i].def;
}

bool PresetManager::read(const File& f, GranuPreset& out)
{
  auto xml = XmlDocument::parse(f);
  if (xml == nullptr || !xml->hasTagName("GranuPreset")) return false;
  const auto& defs = granu::paramDefs();
  out.name = xml->getStringAttribute("name", f.getFileNameWithoutExtension());
  out.factory = false;
  out.file = f;
  setDefaults(out);
  // unknown parameters are ignored, missing ones keep their defaults
  std::map<String, int> ids;
  for (size_t i = 0; i < defs.size(); ++i) ids[String(defs[i].id)] = int(i);
  for (auto* p : xml->getChildWithTagNameIterator("Param"))
    if (auto it = ids.find(p->getStringAttribute("id")); it != ids.end())
    {
      const auto& d = defs[size_t(it->second)];
      out.values[size_t(it->second)] = jlimit(d.min, d.max, float(p->getDoubleAttribute("value", d.def)));
    }
  out.sample = xml->getStringAttribute("sample");
  if (auto* e = xml->getChildByName("Scl")) out.scl = e->getAllSubText();
  if (auto* e = xml->getChildByName("Kbm")) out.kbm = e->getAllSubText();
  return true;
}

void PresetManager::rescan()
{
  std::vector<GranuPreset> fresh;
  for (const auto& fp : granu::factoryPresets())
  {
    GranuPreset p;
    p.name = fp.name;
    p.factory = true;
    setDefaults(p);
    for (auto& [id, v] : fp.values) p.values[size_t(id)] = v;
    fresh.push_back(std::move(p));
  }
  std::vector<GranuPreset> user;
  if (userFolder().isDirectory())
    for (const auto& entry : RangedDirectoryIterator(userFolder(), false, String("*") + kExtension))
    {
      GranuPreset p;
      if (read(entry.getFile(), p)) user.push_back(std::move(p));
    }
  std::sort(user.begin(), user.end(),
            [](const GranuPreset& a, const GranuPreset& b) { return a.name.compareNatural(b.name) < 0; });
  for (auto& p : user) fresh.push_back(std::move(p));
  {
    const SpinLock::ScopedLockType l(lock);
    list.swap(fresh);
  }
  ++listVersion;
}

int PresetManager::size() const
{
  const SpinLock::ScopedLockType l(lock);
  return int(list.size());
}

String PresetManager::nameOf(int index) const
{
  const SpinLock::ScopedLockType l(lock);
  return index >= 0 && index < int(list.size()) ? list[size_t(index)].name : String();
}

bool PresetManager::isFactory(int index) const
{
  const SpinLock::ScopedLockType l(lock);
  return index >= 0 && index < int(list.size()) && list[size_t(index)].factory;
}

bool PresetManager::copy(int index, GranuPreset& out) const
{
  const SpinLock::ScopedLockType l(lock);
  if (index < 0 || index >= int(list.size())) return false;
  out = list[size_t(index)];
  return true;
}

int PresetManager::indexOf(const String& name, bool userOnly) const
{
  const SpinLock::ScopedLockType l(lock);
  for (size_t i = 0; i < list.size(); ++i)
    if ((!userOnly || !list[i].factory) && list[i].name.equalsIgnoreCase(name.trim())) return int(i);
  return -1;
}

bool PresetManager::write(const File& file, const String& name, const std::vector<float>& values, const String& sample,
                          const String& scl, const String& kbm)
{
  XmlElement xml("GranuPreset");
  xml.setAttribute("name", name.trim());
  xml.setAttribute("version", 1);
  if (sample.isNotEmpty()) xml.setAttribute("sample", sample);
  const auto& defs = granu::paramDefs();
  for (size_t i = 0; i < defs.size() && i < values.size(); ++i)
  {
    auto* p = xml.createNewChildElement("Param");
    p->setAttribute("id", String(defs[i].id));
    p->setAttribute("value", String(values[i], 4));
  }
  if (scl.isNotEmpty()) xml.createNewChildElement("Scl")->addTextElement(scl);
  if (kbm.isNotEmpty()) xml.createNewChildElement("Kbm")->addTextElement(kbm);
  // temporary file first: a failed write never destroys a preset
  TemporaryFile tmp(file);
  if (!xml.writeTo(tmp.getFile())) return false;
  return tmp.overwriteTargetFileWithTemporary();
}

File PresetManager::save(const String& name, const std::vector<float>& values, const String& sample, const String& scl,
                         const String& kbm)
{
  const auto folder = userFolder();
  if (!folder.createDirectory()) return {};
  const auto file = folder.getChildFile(safeFileName(name) + kExtension);
  if (!write(file, name, values, sample, scl, kbm)) return {};
  rescan();
  return file;
}

bool PresetManager::overwrite(int index, const std::vector<float>& values, const String& sample, const String& scl,
                              const String& kbm)
{
  File f;
  String name;
  {
    const SpinLock::ScopedLockType l(lock);
    if (index < 0 || index >= int(list.size()) || list[size_t(index)].factory) return false;
    f = list[size_t(index)].file;
    name = list[size_t(index)].name;
  }
  if (!write(f, name, values, sample, scl, kbm)) return false;
  rescan();
  return true;
}

bool PresetManager::remove(int index)
{
  File f;
  {
    const SpinLock::ScopedLockType l(lock);
    if (index < 0 || index >= int(list.size()) || list[size_t(index)].factory) return false;
    f = list[size_t(index)].file;
  }
  const bool ok = f.moveToTrash();
  rescan();
  return ok;
}
