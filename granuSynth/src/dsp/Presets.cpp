#include "Presets.h"

#include "Params.h"

namespace granu
{

const std::vector<FactoryPreset>& factoryPresets()
{
  static const std::vector<FactoryPreset> list = [] {
    std::vector<FactoryPreset> l;
    auto m = [](int s, int d) { return modParam(s, d); };
    l.push_back({"Init", {}});
    l.push_back({"Cloud Pad",
                 {{spray, 45}, {grainSize, 72}, {grainRate, 60}, {panSpray, 85}, {pitchSpray, 14}, {ampA, 62},
                  {ampR, 80}, {cutoff, 74}, {revMix, 45}, {revSize, 75}, {lfo1Rate, 18},
                  {m(kSrcLfo1, kDstPosition), 6}}});
    l.push_back({"Scan Drift",
                 {{scan, 30}, {spray, 22}, {grainSize, 52}, {grainRate, 62}, {scanSync, kScanKey}, {revMix, 30},
                  {dlyMix, 15}, {ampR, 74}}});
    l.push_back({"Grain Rain",
                 {{grainSize, 16}, {grainRate, 86}, {spray, 62}, {panSpray, 100}, {pitchSpray, 30}, {winTilt, -70},
                  {winCurve, -30}, {ampA, 20}, {revMix, 35}, {cutoff, 86}}});
    l.push_back({"Reverse Swell",
                 {{direction, 0}, {winTilt, 70}, {grainSize, 66}, {grainRate, 58}, {spray, 30}, {ampA, 72},
                  {ampR, 78}, {revMix, 40}}});
    l.push_back({"Glass Freeze",
                 {{engine, kEngineSpectral}, {fftSize, 3}, {freeze, 86}, {phaseSmear, 30}, {spray, 20}, {ampA, 55},
                  {ampR, 82}, {revMix, 42}, {m(kSrcPressure, kDstFreeze), 12}}});
    l.push_back({"Whistle",
                 {{engine, kEngineSpectral}, {threshold, 74}, {ampSmear, -45}, {fftSize, 2}, {ampA, 40},
                  {revMix, 35}, {m(kSrcModWheel, kDstThreshold), 25}}});
    l.push_back({"Metal Fold",
                 {{engine, kEngineSpectral}, {fold, 22}, {specBend, 35}, {fftSize, 2}, {cutoff, 88}, {reso, 25},
                  {m(kSrcTimbre, kDstFold), 30}, {m(kSrcTimbre, kDstSpray), 0}}});
    l.push_back({"Formant Keys",
                 {{engine, kEngineSpectral}, {formantLock, 1}, {fftSize, 2}, {spray, 10}, {ampA, 25}, {ampR, 60}}});
    l.push_back({"MPE Scanner",
                 {{playMode, kPlayMpe}, {spray, 15}, {grainSize, 50}, {grainRate, 66},
                  {m(kSrcTimbre, kDstPosition), 60}, {m(kSrcTimbre, kDstSpray), 0}, {m(kSrcPressure, kDstRate), 20},
                  {m(kSrcPressure, kDstCutoff), 30}, {m(kSrcBend, kDstScan), 0}}});
    l.push_back({"Grid Stutter",
                 {{grainSync, 1}, {grainDiv, 10}, {grainSize, 38}, {spray, 18}, {direction, 70}, {pitchSpray, 6},
                  {winTilt, -45}, {winCurve, 25}, {ampA, 15}, {dlyMix, 20}, {dlyTime, 55},
                  {m(kSrcModWheel, kDstPosition), 0}, {m(kSrcModWheel, kDstRate), 20}}});
    l.push_back({"Tempo Scan",
                 {{scanTempo, 1}, {scanDiv, 8}, {scanSync, kScanFree}, {position, 0}, {spray, 12},
                  {grainSync, 1}, {grainDiv, 7}, {grainSize, 52}, {lfo1Sync, 1}, {lfo1Div, 12}, {lfo1Shape, kLfoSH},
                  {lfo2Sync, 1}, {lfo2Div, 2}, {lfo2Shape, kLfoTri}, {m(kSrcLfo1, kDstPanSpray), 40},
                  {m(kSrcLfo2, kDstCutoff), 18}, {m(kSrcModWheel, kDstPosition), 0}, {m(kSrcModWheel, kDstScan), 30},
                  {revMix, 30}}});
    return l;
  }();
  return list;
}

} // namespace granu
