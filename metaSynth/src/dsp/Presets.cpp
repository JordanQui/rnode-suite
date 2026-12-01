#include "Presets.h"

namespace meta
{

CurvePoints defaultCurve(int) { return makeShape(kShapeSine); }

namespace
{
struct Builder
{
  FactoryPreset pr;
  explicit Builder(const char* name) { pr.name = name; }
  Builder& set(int id, float v)
  {
    pr.values.emplace_back(id, v);
    return *this;
  }
  // draws a curve on a fader and switches it on
  Builder& curve(int f, CurvePoints pts, int mode, int trig, float rate, float depth = 100.f)
  {
    pr.curves.emplace_back(f, std::move(pts));
    set(curveParam(f, kCurveMode), float(mode));
    set(curveParam(f, kCurveTrig), float(trig));
    set(curveParam(f, kCurveRate), rate);
    set(curveParam(f, kCurveDepth), depth);
    return *this;
  }
};

// equal width steps
CurvePoints steps(std::initializer_list<float> ys)
{
  CurvePoints p;
  const float n = float(ys.size());
  int k = 0;
  for (float y : ys)
  {
    p.push_back({float(k) / n, y, 0});
    p.push_back({float(k + 1) / n, y, 0});
    ++k;
  }
  sanitize(p);
  return p;
}

CurvePoints line(std::initializer_list<CurvePoint> pts)
{
  CurvePoints p(pts);
  sanitize(p);
  return p;
}

// sync rate index -> rate value
constexpr float sync(int i) { return kRateFreeMax + float(i) + 0.5f; }
enum { k64Bars, k32Bars, k16Bars, k8Bars, k4Bars, k2Bars, k1Bar, kHalf, kQuarter, kEighth, kSixteenth };
} // namespace

const std::vector<FactoryPreset>& factoryPresets()
{
  static const std::vector<FactoryPreset> list = [] {
    std::vector<FactoryPreset> v;
    v.push_back(Builder("Init").pr);

    v.push_back(Builder("Slow Tides")
                    .set(aS2Lvl, 35).set(aS3Lvl, 18).set(aFm, 20).set(aCutoff, 62).set(aRes, 30)
                    .set(bTriLvl, 40).set(bPlsLvl, 35).set(bCutoff, 48).set(bRes, 45)
                    .set(revMix, 45).set(revSize, 72).set(dlyMix, 18)
                    .curve(aFm, makeShape(kShapeSine), kModeRelative, kTrigFree, 40.f, 70.f)
                    .curve(aCutoff, makeShape(kShapeRandomSmooth, 7), kModeAbsolute, kTrigFree, 30.f, 60.f)
                    .curve(bPlsWidth, makeShape(kShapeTriangle), kModeAbsolute, kTrigFree, 48.f, 90.f)
                    .curve(abMix, makeShape(kShapeSine), kModeAbsolute, kTrigFree, 35.f, 100.f)
                    .pr);

    v.push_back(Builder("Glass Choir")
                    .set(aS1Lvl, 55).set(aS2Lvl, 30).set(aS3Lvl, 22).set(aNoise, 25).set(aCutoff, 74)
                    .set(bS1Lvl, 0).set(bTriLvl, 30).set(bPlsLvl, 0).set(bNoise, 35).set(bFltType, kBp)
                    .set(bCutoff, 66).set(bRes, 55)
                    .set(resoMix, 60).set(resoDecay, 78).set(resoDamp, 25).set(revMix, 50).set(revSize, 80)
                    // chord progression drawn as steps: Major, Minor, Sus4, Maj7
                    .curve(resoChord, steps({3 / 15.f, 4 / 15.f, 5 / 15.f, 6 / 15.f}), kModeAbsolute, kTrigFree,
                           sync(k16Bars))
                    .curve(bCutoff, makeShape(kShapeSine), kModeRelative, kTrigFree, 45.f, 50.f)
                    .curve(aNoise, makeShape(kShapePulses), kModeRelative, kTrigFree, sync(k4Bars), 40.f)
                    .pr);

    v.push_back(Builder("Ring Machine")
                    .set(aS1Lvl, 60).set(aS2Lvl, 0).set(aDrive, 30).set(aCutoff, 80)
                    .set(bS1Lvl, 70).set(bS1Pitch, 7).set(bTriLvl, 0).set(bPlsLvl, 0).set(bCutoff, 85)
                    .set(ringMod, 55).set(dlyMix, 30).set(dlyFb, 55).set(revMix, 30)
                    .curve(bS1Pitch, makeShape(kShapeStairs), kModeAbsolute, kTrigFree, sync(k2Bars), 30.f)
                    .curve(ringMod, makeShape(kShapeTriangle), kModeAbsolute, kTrigFree, 38.f, 80.f)
                    .curve(aDrive, makeShape(kShapeSwell), kModeAbsolute, kTrigFree, sync(k8Bars), 70.f)
                    .pr);

    v.push_back(Builder("Pulse Field")
                    .set(aS1Lvl, 0).set(aS2Lvl, 0).set(aPlsLvl, 70).set(aPlsWidth, 35).set(aCutoff, 55)
                    .set(aRes, 55).set(bTriLvl, 50).set(bPlsLvl, 0).set(bS3Lvl, 20)
                    .set(dlyMix, 35).set(dlyFb, 45).set(dlyTime, 58).set(revMix, 30)
                    .curve(aLevel, makeShape(kShapePulses), kModeAbsolute, kTrigFree, sync(k1Bar), 85.f)
                    .curve(aCutoff, line({{0, 0.9f, -0.6f}, {0.25f, 0.35f, 0}, {0.25f, 0.8f, -0.6f}, {0.5f, 0.3f, 0},
                                          {0.5f, 0.95f, -0.6f}, {1, 0.3f, 0}}),
                           kModeAbsolute, kTrigFree, sync(k1Bar), 80.f)
                    .curve(bPan, makeShape(kShapeSine), kModeRelative, kTrigFree, sync(k2Bars), 90.f)
                    .pr);

    v.push_back(Builder("Dark Matter")
                    .set(droneNote, 31).set(aS1Lvl, 75).set(aS2Pitch, -12).set(aS2Lvl, 40).set(aS3Lvl, 0)
                    .set(aS2Key, 0) // sine 2 stays on the drone note under the played notes
                    .set(aCutoff, 45).set(aRes, 70).set(aDrive, 25)
                    .set(bS1Lvl, 0).set(bTriLvl, 0).set(bPlsLvl, 0).set(bNoise, 60).set(bFltType, kHp)
                    .set(bCutoff, 78).set(bRes, 40).set(bLevel, 45)
                    .set(revMix, 55).set(revSize, 88).set(revDamp, 60)
                    .curve(aCutoff, line({{0, 0.2f, 0.5f}, {0.6f, 0.75f, -0.5f}, {1, 0.2f, 0}}), kModeAbsolute,
                           kTrigFree, 22.f, 70.f)
                    .curve(bLevel, makeShape(kShapeRandomSmooth, 3), kModeAbsolute, kTrigFree, 28.f, 80.f)
                    .curve(aRes, makeShape(kShapeSine), kModeRelative, kTrigFree, 18.f, 40.f)
                    .pr);

    v.push_back(Builder("Poly Bloom")
                    .set(playMode, kPlayPoly).set(ampAttack, 30).set(ampRelease, 55).set(velSens, 50)
                    .set(aS1Lvl, 65).set(aS2Lvl, 30).set(aFm, 35).set(aCutoff, 50).set(aRes, 30)
                    .set(bTriLvl, 35).set(bPlsLvl, 20).set(revMix, 35).set(dlyMix, 15)
                    // one-shot curves = drawn envelopes started by each note
                    .curve(aCutoff, makeShape(kShapeDecay), kModeAbsolute, kTrigOneShot, 62.f, 80.f)
                    .curve(aFm, line({{0, 1, -0.5f}, {0.3f, 0.2f, 0}, {1, 0.1f, 0}}), kModeAbsolute, kTrigOneShot,
                           58.f, 70.f)
                    .curve(bPlsWidth, makeShape(kShapeSine), kModeRelative, kTrigRetrig, 70.f, 60.f)
                    .pr);
    return v;
  }();
  return list;
}

} // namespace meta
