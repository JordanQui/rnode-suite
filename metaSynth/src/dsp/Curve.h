// Drawn automation curves.
//
// Each fader owns a curve: a list of breakpoints over one cycle (x 0..1,
// value y 0..1) with a tension per segment. The message thread edits the
// points and renders them into a table, the audio thread reads the table like
// a single-cycle wavetable, at the curve's rate (an "oscillator" for
// automation).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <string>
#include <vector>

#include "Params.h"

namespace meta
{

struct CurvePoint
{
  float x = 0.f; // 0..1, sorted; two points may share x (vertical jump)
  float y = 0.f; // 0..1 (bottom .. top of the fader)
  float t = 0.f; // tension of the segment starting here, -1..1 (0 = straight)
};

using CurvePoints = std::vector<CurvePoint>;

constexpr int kCurveTable = 512;
constexpr int kMaxCurvePoints = 512;

// shape of a segment, u 0..1 -> 0..1
float tensionShape(float u, float t);

// value of the curve at x. fromLeft: limit from the left (matters at jumps)
float curveValueAt(const CurvePoints& pts, float x, bool fromLeft = false);

// keeps the points valid: sorted, first at x=0, last at x=1, clamped
void sanitize(CurvePoints& pts);

// renders kCurveTable + 1 values (the last one is the value at x = 1)
void renderTable(const CurvePoints& pts, float* out);

// replaces the curve on [x0, x1] by a straight line y0 -> y1, the rest of
// the curve keeps its shape (jumps are added at the borders if needed)
void paintRange(CurvePoints& pts, float x0, float y0, float x1, float y1);

// removes the points that a straight line would reproduce (pencil strokes)
void simplify(CurvePoints& pts, float tolerance);

void invertCurve(CurvePoints& pts);
void reverseCurve(CurvePoints& pts);

// factory shapes
enum CurveShapeId
{
  kShapeFlat, kShapeRampUp, kShapeRampDown, kShapeTriangle, kShapeSine, kShapeSquare, kShapeSwell,
  kShapeDecay, kShapeStairs, kShapeRandomSteps, kShapeRandomSmooth, kShapePulses, kNumShapes
};
const char* shapeName(int s);
CurvePoints makeShape(int s, unsigned seed = 1);

std::string serialize(const CurvePoints& pts);
CurvePoints parseCurve(const std::string& text); // empty on error

// Tables shared with the audio thread. Writes are relaxed atomic stores: a
// table being replaced while a block reads it mixes old and new values for
// that block only.
struct CurveTables
{
  std::array<std::array<std::atomic<float>, kCurveTable + 1>, kNumFaders> table;

  void store(int fader, const float* values)
  {
    for (int i = 0; i <= kCurveTable; ++i) table[size_t(fader)][size_t(i)].store(values[i], std::memory_order_relaxed);
  }
  // phase 0..1 (1 = last value), linear interpolation
  float read(int fader, float phase) const
  {
    const float p = phase <= 0.f ? 0.f : (phase >= 1.f ? 1.f : phase) * float(kCurveTable);
    const int i = std::min(int(p), kCurveTable - 1);
    const float f = p - float(i);
    const auto& t = table[size_t(fader)];
    const float a = t[size_t(i)].load(std::memory_order_relaxed);
    const float b = t[size_t(i + 1)].load(std::memory_order_relaxed);
    return a + f * (b - a);
  }
};

} // namespace meta
