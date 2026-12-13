#include "PresetManager.h"

#include "BinaryData.h"

#include <map>

using namespace juce;

PresetManager::PresetManager() { rescan(); }

File PresetManager::userFolder() const
{
#if JUCE_MAC
  return File::getSpecialLocation(File::userHomeDirectory).getChildFile("Library/Audio/Presets/RNODE/Serge");
#else
  return File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("RNODE/Serge/Presets");
#endif
}

String PresetManager::safeFileName(const String& name) { return File::createLegalFileName(name.trim()).substring(0, 64); }

Program PresetManager::defaults()
{
  Program p;
  for (const auto& d : serge::paramList()) p.values.push_back(d.def);
  return p;
}

bool PresetManager::parse(const String& text, SergePreset& out)
{
  auto xml = XmlDocument::parse(text);
  if (xml == nullptr || !xml->hasTagName("SergePreset")) return false;
  const auto& defs = serge::paramList();
  static const std::map<String, size_t> index = [] {
    std::map<String, size_t> m;
    const auto& d = serge::paramList();
    for (size_t i = 0; i < d.size(); ++i) m[String(d[i].id)] = i;
    return m;
  }();
  out.name = xml->getStringAttribute("name", out.name);
  out.program = defaults();
  for (auto* p : xml->getChildWithTagNameIterator("Param"))
    if (const auto it = index.find(p->getStringAttribute("id")); it != index.end())
    {
      const auto& d = defs[it->second];
      out.program.values[it->second] = jlimit(d.lo, d.hi, float(p->getDoubleAttribute("value", d.def)));
    }
  for (auto* c : xml->getChildWithTagNameIterator("Cable"))
    out.program.patch.add(serge::findJack(true, c->getStringAttribute("from").toStdString()),
                          serge::findJack(false, c->getStringAttribute("to").toStdString()),
                          jlimit(-1.f, 1.f, float(c->getDoubleAttribute("amount", 1.0))));
  return true;
}

void PresetManager::rescan()
{
  std::vector<SergePreset> fresh;
  // factory: BinaryData resources named like "001 Name.sergepreset"
  std::vector<std::pair<String, String>> factory;   // original file name, xml
  for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
  {
    const String file = BinaryData::getNamedResourceOriginalFilename(BinaryData::namedResourceList[i]);
    if (!file.endsWith(kExtension)) continue;
    int bytes = 0;
    if (const char* data = BinaryData::getNamedResource(BinaryData::namedResourceList[i], bytes))
      factory.emplace_back(file, String::fromUTF8(data, bytes));
  }
  std::sort(factory.begin(), factory.end(), [](const auto& a, const auto& b) { return a.first.compareNatural(b.first) < 0; });
  for (const auto& [file, text] : factory)
  {
    SergePreset p;
    p.name = file.upToLastOccurrenceOf(".", false, false).fromFirstOccurrenceOf(" ", false, false);
    if (parse(text, p))
    {
      // bank numbers are the list position: "001 Name" -> "Name"
      if (p.name.initialSectionContainingOnly("0123456789").isNotEmpty())
        p.name = p.name.fromFirstOccurrenceOf(" ", false, false);
      p.factory = true;
      fresh.push_back(std::move(p));
    }
  }
  std::vector<SergePreset> user;
  if (userFolder().isDirectory())
    for (const auto& entry : RangedDirectoryIterator(userFolder(), false, String("*") + kExtension))
    {
      SergePreset p;
      p.name = entry.getFile().getFileNameWithoutExtension();
      if (parse(entry.getFile().loadFileAsString(), p))
      {
        p.file = entry.getFile();
        user.push_back(std::move(p));
      }
    }
  std::sort(user.begin(), user.end(), [](const SergePreset& a, const SergePreset& b) { return a.name.compareNatural(b.name) < 0; });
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

bool PresetManager::copyProgram(int index, Program& out) const
{
  const SpinLock::ScopedLockType l(lock);
  if (index < 0 || index >= int(list.size())) return false;
  out = list[size_t(index)].program;
  return true;
}

int PresetManager::indexOf(const String& name, bool userOnly) const
{
  const SpinLock::ScopedLockType l(lock);
  for (size_t i = 0; i < list.size(); ++i)
    if ((!userOnly || !list[i].factory) && list[i].name.equalsIgnoreCase(name)) return int(i);
  return -1;
}

bool PresetManager::write(const File& file, const String& name, const Program& program)
{
  XmlElement xml("SergePreset");
  xml.setAttribute("name", name.trim());
  xml.setAttribute("version", 1);
  const auto& defs = serge::paramList();
  for (size_t i = 0; i < defs.size() && i < program.values.size(); ++i)
  {
    if (defs[i].instrument) continue;
    auto* p = xml.createNewChildElement("Param");
    p->setAttribute("id", String(defs[i].id));
    p->setAttribute("value", double(program.values[i]));
  }
  for (int i = 0; i < program.patch.n; ++i)
  {
    const auto& k = program.patch.c[size_t(i)];
    auto* e = xml.createNewChildElement("Cable");
    e->setAttribute("from", String(serge::jackId(true, k.src)));
    e->setAttribute("to", String(serge::jackId(false, k.dst)));
    e->setAttribute("amount", double(k.amount));
  }
  // temporary file first: a failed write never destroys a preset
  TemporaryFile tmp(file);
  if (!xml.writeTo(tmp.getFile())) return false;
  return tmp.overwriteTargetFileWithTemporary();
}

File PresetManager::save(const String& name, const Program& program)
{
  const auto folder = userFolder();
  if (!folder.createDirectory()) return {};
  const auto file = folder.getChildFile(safeFileName(name) + kExtension);
  if (!write(file, name, program)) return {};
  rescan();
  return file;
}

bool PresetManager::overwrite(int index, const Program& program)
{
  File f;
  String name;
  {
    const SpinLock::ScopedLockType l(lock);
    if (index < 0 || index >= int(list.size()) || list[size_t(index)].factory) return false;
    f = list[size_t(index)].file;
    name = list[size_t(index)].name;
  }
  if (!write(f, name, program)) return false;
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
