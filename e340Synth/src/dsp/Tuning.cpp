#include "Tuning.h"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "Tunings.h"

namespace e340
{

static const char* const kNames[kNumTunings] = {
  "12-TET", "Just 5-limit", "Just 7-limit", "Pythagorean", "Meantone 1/4", "Werckmeister III", "Kirnberger III",
  "Vallotti", "Harmonic 12", "Maqam Rast", "Slendro (5)", "Pelog (7)", "24-EDO", "19-EDO", "31-EDO",
  "Bohlen-Pierce", "Scala File", "MTS-ESP"};

const char* tuningName(int s) { return kNames[s < 0 || s >= kNumTunings ? 0 : s]; }

// Scala text for the built-in scales (degrees above 1/1, last = period)
static std::string builtInScl(int s)
{
  auto scl = [](const char* name, std::initializer_list<const char*> tones) {
    std::ostringstream o;
    o << "! built-in\n" << name << "\n" << tones.size() << "\n!\n";
    for (auto* t : tones) o << t << "\n";
    return o.str();
  };
  switch (s)
  {
    case kTunJust5:
      return scl("5-limit just intonation", {"16/15", "9/8", "6/5", "5/4", "4/3", "45/32", "3/2", "8/5", "5/3", "9/5",
                                             "15/8", "2/1"});
    case kTunJust7:
      return scl("7-limit just intonation", {"15/14", "8/7", "6/5", "5/4", "4/3", "7/5", "3/2", "8/5", "5/3", "7/4",
                                             "15/8", "2/1"});
    case kTunPythagorean:
      return scl("Pythagorean", {"256/243", "9/8", "32/27", "81/64", "4/3", "729/512", "3/2", "128/81", "27/16",
                                 "16/9", "243/128", "2/1"});
    case kTunMeantone:
      return scl("Quarter-comma meantone", {"76.049", "193.157", "310.265", "386.314", "503.422", "579.471",
                                            "696.578", "772.627", "889.735", "1006.843", "1082.892", "2/1"});
    case kTunWerckmeister:
      return scl("Werckmeister III", {"90.225", "192.180", "294.135", "390.225", "498.045", "588.270", "696.090",
                                      "792.180", "888.270", "996.090", "1092.180", "2/1"});
    case kTunKirnberger:
      return scl("Kirnberger III", {"90.225", "193.157", "294.135", "386.314", "498.045", "590.224", "696.578",
                                    "792.180", "889.735", "996.090", "1088.269", "2/1"});
    case kTunVallotti:
      return scl("Vallotti", {"94.135", "196.090", "298.045", "392.180", "501.955", "592.180", "698.045", "796.090",
                              "894.135", "1000.000", "1090.225", "2/1"});
    case kTunHarmonic:
      return scl("Harmonic series 16-30", {"17/16", "9/8", "19/16", "5/4", "21/16", "11/8", "3/2", "13/8", "27/16",
                                           "7/4", "15/8", "2/1"});
    case kTunRast:
      // E and B a quarter tone flat (neutral third and seventh)
      return scl("Maqam Rast (12 keys)", {"100.0", "200.0", "300.0", "350.0", "500.0", "600.0", "700.0", "800.0",
                                          "900.0", "1000.0", "1050.0", "2/1"});
    case kTunSlendro:
      return scl("Slendro (Javanese, approx.)", {"231.0", "474.0", "717.0", "955.0", "2/1"});
    case kTunPelog:
      return scl("Pelog (Javanese, approx.)", {"120.0", "258.0", "539.0", "675.0", "785.0", "943.0", "2/1"});
    default:
      return {};
  }
}

TuningResult buildTuning(int system, int root, const std::string& sclText, const std::string& kbmText, TuningTable& out)
{
  TuningResult r;
  for (int n = 0; n < 128; ++n) out[size_t(n)] = double(n);
  r.name = tuningName(system);
  if (system == kTun12Tet || system == kTunMtsEsp) return r;

  root = std::clamp(root, 0, 11);
  const int rootNote = 60 + root;
  const double rootFreq = 440.0 * std::pow(2.0, (rootNote - 69) / 12.0);

  try
  {
    Tunings::Scale scale;
    switch (system)
    {
      case kTun24Edo: scale = Tunings::evenDivisionOfSpanByM(2, 24); break;
      case kTun19Edo: scale = Tunings::evenDivisionOfSpanByM(2, 19); break;
      case kTun31Edo: scale = Tunings::evenDivisionOfSpanByM(2, 31); break;
      case kTunBohlenPierce: scale = Tunings::evenDivisionOfSpanByM(3, 13); break;
      case kTunScala:
        if (sclText.empty())
        {
          r.ok = false;
          r.error = "no .scl loaded";
          return r;
        }
        scale = Tunings::parseSCLData(sclText);
        break;
      default: scale = Tunings::parseSCLData(builtInScl(system)); break;
    }

    Tunings::KeyboardMapping kbm = (system == kTunScala && !kbmText.empty())
                                       ? Tunings::parseKBMData(kbmText)
                                       : Tunings::startScaleOnAndTuneNoteTo(rootNote, rootNote, rootFreq);
    Tunings::Tuning t(scale, kbm);
    for (int n = 0; n < 128; ++n)
    {
      const double f = t.frequencyForMidiNote(n);
      out[size_t(n)] = f > 0.0 ? 69.0 + 12.0 * std::log2(f / 440.0) : double(n);
    }
    // tuning-library names in-memory scales "Scale from patch": show the
    // SCL description line instead
    r.name = (scale.name.empty() || scale.name == "Scale from patch")
                 ? (scale.description.empty() ? std::string(tuningName(system)) : scale.description)
                 : scale.name;
    r.description = r.name == scale.description ? std::string(tuningName(system)) : scale.description;
    r.degrees = scale.count;
    for (int k = 0; k < 12; ++k)
      r.centsFromEt[size_t(k)] = float((out[size_t(rootNote + k)] - double(rootNote + k)) * 100.0);
  }
  catch (const std::exception& e)
  {
    for (int n = 0; n < 128; ++n) out[size_t(n)] = double(n);
    r.ok = false;
    r.error = e.what();
  }
  return r;
}

} // namespace e340
