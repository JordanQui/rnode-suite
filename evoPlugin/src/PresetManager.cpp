#include "PresetManager.h"

using namespace juce;

PresetManager::PresetManager() { rescan(); }

File PresetManager::userFolder() const
{
#if JUCE_MAC
  return File::getSpecialLocation(File::userHomeDirectory).getChildFile("Library/Audio/Presets/evoPlugin/EvoPlugin");
#else
  return File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("EvoPlugin/Presets");
#endif
}

String PresetManager::safeFileName(const String& name)
{
  return File::createLegalFileName(name.trim()).substring(0, 64);
}

namespace
{
// Preset format 1 used the Evolver's order of modulation destinations and
// sources; format 2 groups them like the menus. Old files are converted when
// they are read (the files themselves are not modified).
int destFromV1(int d)
{
  using namespace evo;
  static const int map[] = {
    dOff, dO1Freq, dO2Freq, dO3Freq, dO4Freq, dOAllFreq, dO1Lvl, dO2Lvl, dO3Lvl, dO4Lvl, dOAllLvl, dNoiseLvl,
    dO1PW, dO2PW, dOAllPW, dFM43, dFM34, dRM43, dRM34, dFilter, dSplit, dRes, dHpf, dVca, dPan, dFbFreq, dFbAmt,
    dDt1, dDt2, dDt3, dDtAll, dDa1, dDa2, dDa3, dDaAll, dDFb1, dDFb2, dL1f, dL2f, dL3f, dL4f, dLAllf,
    dL1a, dL2a, dL3a, dL4a, dLAlla, dE1Amt, dE2Amt, dE3Amt, dEAllAmt, dE1a, dE2a, dE3a, dEAlla,
    dE1d, dE2d, dE3d, dEAlld, dE1r, dE2r, dE3r, dEAllr, dF1Freq, dF2Freq, dF1Res, dF2Res, dDist, dClockMul,
    dM1Amt, dM2Amt, dM3Amt, dM4Amt, dO1Pan, dO2Pan, dO3Pan, dO4Pan};
  return d >= 0 && d < int(std::size(map)) ? map[d] : dOff;
}

int sourceFromV1(int s)
{
  using namespace evo;
  static const int map[] = {sNone, sSeq1, sSeq2, sSeq3, sSeq4, sLfo1, sLfo2, sLfo3, sLfo4, sFiltEnv, sAmpEnv,
                            sEnv3, sExtPeak, sExtEnv, sPitchBend, sModWheel, sPressure, sBreath, sFoot,
                            sVelocity, sNoteNum, sExpression, sNoise, sOsc3, sOsc4, sTimbre};
  const int v = s >= 0 && s < int(std::size(map)) ? map[s] : sNone;
  return v <= kSrcMax ? v : sNone; // sequencer / external: not available
}
} // namespace

bool PresetManager::read(const File& f, EvoPreset& out)
{
  auto xml = XmlDocument::parse(f);
  if (xml == nullptr || !xml->hasTagName("EvoPreset")) return false;
  const auto& defs = evo::paramDefs();
  out.name = xml->getStringAttribute("name", f.getFileNameWithoutExtension());
  const int formatVersion = xml->getIntAttribute("version", 1);
  out.factory = false;
  out.file = f;
  out.values.resize(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) out.values[i] = defs[i].def;
  for (auto* p : xml->getChildWithTagNameIterator("Param"))
  {
    const auto id = p->getStringAttribute("id");
    for (size_t i = 0; i < defs.size(); ++i)
      if (id == String(defs[i].id))
      {
        int v = p->getIntAttribute("value", defs[i].def);
        if (formatVersion < 2 && defs[i].labels == evo::kDest) v = destFromV1(v);
        if (formatVersion < 2 && defs[i].labels == evo::kSrc) v = sourceFromV1(v);
        out.values[i] = jlimit(defs[i].min, defs[i].max, v);
        break;
      }
  }
  if (auto* e = xml->getChildByName("Scl")) out.scl = e->getAllSubText();
  if (auto* e = xml->getChildByName("Kbm")) out.kbm = e->getAllSubText();
  return true;
}

void PresetManager::rescan()
{
  std::vector<EvoPreset> fresh;
  std::vector<EvoPreset> user;
  for (const auto& entry : RangedDirectoryIterator(userFolder(), false, String("*") + kExtension))
  {
    EvoPreset p;
    if (read(entry.getFile(), p)) user.push_back(std::move(p));
  }
  std::sort(user.begin(), user.end(),
            [](const EvoPreset& a, const EvoPreset& b) { return a.name.compareNatural(b.name) < 0; });
  fresh = std::move(user);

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

bool PresetManager::copyValues(int index, std::vector<int>& out) const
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

bool PresetManager::write(const File& file, const String& name, const std::vector<int>& values, const String& scl,
                          const String& kbm)
{
  XmlElement xml("EvoPreset");
  xml.setAttribute("name", name.trim());
  xml.setAttribute("version", 2);
  const auto& defs = evo::paramDefs();
  for (size_t i = 0; i < defs.size() && i < values.size(); ++i)
  {
    if (defs[i].id.rfind("seq", 0) == 0) continue; // sequencer steps are not used
    auto* p = xml.createNewChildElement("Param");
    p->setAttribute("id", String(defs[i].id));
    p->setAttribute("value", values[i]);
  }
  if (scl.isNotEmpty()) xml.createNewChildElement("Scl")->addTextElement(scl);
  if (kbm.isNotEmpty()) xml.createNewChildElement("Kbm")->addTextElement(kbm);
  // write to a temporary file first so a failed write never destroys a preset
  TemporaryFile tmp(file);
  if (!xml.writeTo(tmp.getFile())) return false;
  return tmp.overwriteTargetFileWithTemporary();
}

File PresetManager::save(const String& name, const std::vector<int>& values, const String& scl, const String& kbm)
{
  const auto folder = userFolder();
  if (!folder.createDirectory()) return {};
  const auto file = folder.getChildFile(safeFileName(name) + kExtension);
  if (!write(file, name, values, scl, kbm)) return {};
  rescan();
  return file;
}

bool PresetManager::overwrite(int index, const std::vector<int>& values, const String& scl, const String& kbm)
{
  File f;
  String name;
  {
    const SpinLock::ScopedLockType l(lock);
    if (index < 0 || index >= int(list.size())) return false;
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
