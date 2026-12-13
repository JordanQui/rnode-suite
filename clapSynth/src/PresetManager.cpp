#include "PresetManager.h"

#include "dsp/FactoryPresets.h"

using namespace juce;

PresetManager::PresetManager() { rescan(); }

File PresetManager::userFolder() const
{
#if JUCE_MAC
  return File::getSpecialLocation(File::userHomeDirectory).getChildFile("Library/Audio/Presets/RNODE/ClapSynth");
#else
  return File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("RNODE/ClapSynth/Presets");
#endif
}

String PresetManager::safeFileName(const String& name)
{
  return File::createLegalFileName(name.trim()).substring(0, 64);
}

static std::vector<float> defaults()
{
  const auto& defs = clp::paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = defs[i].def;
  return v;
}

bool PresetManager::read(const File& f, ClapPreset& out)
{
  auto xml = XmlDocument::parse(f);
  if (xml == nullptr || !xml->hasTagName("ClapPreset")) return false;
  const auto& defs = clp::paramDefs();
  out.name = xml->getStringAttribute("name", f.getFileNameWithoutExtension());
  out.factory = false;
  out.file = f;
  out.values = defaults();
  // a preset from before the sines of the hands: it was made without them
  out.values[clp::bodyLevel1] = out.values[clp::bodyLevel2] = 0.f;
  for (auto* p : xml->getChildWithTagNameIterator("Param"))
  {
    const auto id = p->getStringAttribute("id");
    for (size_t i = 0; i < defs.size(); ++i)
      if (id == String(defs[i].id))
      {
        out.values[i] = jlimit(defs[i].min, defs[i].max, float(p->getDoubleAttribute("value", defs[i].def)));
        break;
      }
  }
  if (auto* e = xml->getChildByName("Scl")) out.scl = e->getAllSubText();
  if (auto* e = xml->getChildByName("Kbm")) out.kbm = e->getAllSubText();
  return true;
}

void PresetManager::rescan()
{
  std::vector<ClapPreset> fresh;
  for (const auto& fp : clp::factoryPresets())
  {
    ClapPreset p;
    p.name = fp.name;
    p.factory = true;
    p.values = clp::factoryValues(fp);
    fresh.push_back(std::move(p));
  }
  std::vector<ClapPreset> user;
  if (userFolder().isDirectory())
    for (const auto& entry : RangedDirectoryIterator(userFolder(), false, String("*") + kExtension))
    {
      ClapPreset p;
      if (read(entry.getFile(), p)) user.push_back(std::move(p));
    }
  std::sort(user.begin(), user.end(),
            [](const ClapPreset& a, const ClapPreset& b) { return a.name.compareNatural(b.name) < 0; });
  for (auto& u : user) fresh.push_back(std::move(u));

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

bool PresetManager::copyValues(int index, std::vector<float>& out) const
{
  const SpinLock::ScopedLockType l(lock);
  if (index < 0 || index >= int(list.size())) return false;
  out = list[size_t(index)].values;
  return true;
}

int PresetManager::indexOf(const String& name, bool userOnly) const
{
  const SpinLock::ScopedLockType l(lock);
  for (size_t i = 0; i < list.size(); ++i)
    if ((!userOnly || !list[i].factory) && list[i].name.equalsIgnoreCase(name)) return int(i);
  return -1;
}

bool PresetManager::copyScala(int index, String& scl, String& kbm) const
{
  const SpinLock::ScopedLockType l(lock);
  if (index < 0 || index >= int(list.size())) return false;
  scl = list[size_t(index)].scl;
  kbm = list[size_t(index)].kbm;
  return true;
}

bool PresetManager::write(const File& file, const String& name, const std::vector<float>& values, const String& scl,
                          const String& kbm)
{
  XmlElement xml("ClapPreset");
  xml.setAttribute("name", name.trim());
  xml.setAttribute("version", 1);
  const auto& defs = clp::paramDefs();
  for (size_t i = 0; i < defs.size() && i < values.size(); ++i)
  {
    auto* p = xml.createNewChildElement("Param");
    p->setAttribute("id", String(defs[i].id));
    p->setAttribute("value", double(values[i]));
  }
  if (scl.isNotEmpty()) xml.createNewChildElement("Scl")->addTextElement(scl);
  if (kbm.isNotEmpty()) xml.createNewChildElement("Kbm")->addTextElement(kbm);
  // write to a temporary file first so a failed write never destroys a preset
  TemporaryFile tmp(file);
  if (!xml.writeTo(tmp.getFile())) return false;
  return tmp.overwriteTargetFileWithTemporary();
}

File PresetManager::save(const String& name, const std::vector<float>& values, const String& scl, const String& kbm)
{
  const auto folder = userFolder();
  if (!folder.createDirectory()) return {};
  const auto file = folder.getChildFile(safeFileName(name) + kExtension);
  if (!write(file, name, values, scl, kbm)) return {};
  rescan();
  return file;
}

bool PresetManager::overwrite(int index, const std::vector<float>& values, const String& scl, const String& kbm)
{
  File f;
  String name;
  {
    const SpinLock::ScopedLockType l(lock);
    if (index < 0 || index >= int(list.size()) || list[size_t(index)].factory) return false;
    f = list[size_t(index)].file;
    name = list[size_t(index)].name;
  }
  if (!write(f, name, values, scl, kbm)) return false;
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
