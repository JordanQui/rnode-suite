#include "Curve.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <sstream>

namespace meta
{

// exact comparison of point positions (two points on the same x = a jump)
static inline bool same(float a, float b) { return !(a < b) && !(a > b); }

float tensionShape(float u, float t)
{
  u = std::clamp(u, 0.f, 1.f);
  if (std::abs(t) < 1e-3f) return u;
  const float k = std::clamp(t, -1.f, 1.f) * 7.f;
  return std::expm1(k * u) / std::expm1(k);
}

static float segValue(const CurvePoint& a, const CurvePoint& b, float x)
{
  const float w = b.x - a.x;
  if (w <= 1e-7f) return b.y;
  return a.y + (b.y - a.y) * tensionShape((x - a.x) / w, a.t);
}

float curveValueAt(const CurvePoints& pts, float x, bool fromLeft)
{
  if (pts.empty()) return 0.5f;
  if (pts.size() == 1) return pts[0].y;
  const int n = int(pts.size());
  if (fromLeft)
  {
    // first point at or after x
    int j = 0;
    while (j < n && pts[size_t(j)].x < x) ++j;
    if (j == 0) return pts[0].y;
    if (j == n) return pts.back().y;
    if (same(pts[size_t(j)].x, x)) return pts[size_t(j)].y;
    return segValue(pts[size_t(j - 1)], pts[size_t(j)], x);
  }
  // last point at or before x
  int i = n - 1;
  while (i >= 0 && pts[size_t(i)].x > x) --i;
  if (i < 0) return pts[0].y;
  if (i == n - 1 || same(pts[size_t(i)].x, x)) return pts[size_t(i)].y;
  return segValue(pts[size_t(i)], pts[size_t(i + 1)], x);
}

void sanitize(CurvePoints& pts)
{
  for (auto& p : pts)
  {
    p.x = std::clamp(std::isfinite(p.x) ? p.x : 0.f, 0.f, 1.f);
    p.y = std::clamp(std::isfinite(p.y) ? p.y : 0.5f, 0.f, 1.f);
    p.t = std::clamp(std::isfinite(p.t) ? p.t : 0.f, -1.f, 1.f);
  }
  std::stable_sort(pts.begin(), pts.end(), [](const CurvePoint& a, const CurvePoint& b) { return a.x < b.x; });
  if (pts.empty())
  {
    pts = {{0.f, 0.5f, 0.f}, {1.f, 0.5f, 0.f}};
    return;
  }
  if (pts.front().x > 0.f) pts.insert(pts.begin(), {0.f, pts.front().y, 0.f});
  if (pts.back().x < 1.f) pts.push_back({1.f, pts.back().y, 0.f});
  if (pts.size() == 1) pts.push_back({1.f, pts[0].y, 0.f});
  // at most two points on the same x (a jump); drop the middle ones
  CurvePoints out;
  out.reserve(pts.size());
  for (size_t i = 0; i < pts.size(); ++i)
  {
    const bool sameAsPrev = i > 0 && same(pts[i].x, pts[i - 1].x);
    const bool sameAsNext = i + 1 < pts.size() && same(pts[i].x, pts[i + 1].x);
    if (sameAsPrev && sameAsNext) continue;
    out.push_back(pts[i]);
  }
  // first / last x may only hold one point
  while (out.size() > 2 && same(out[1].x, 0.f)) out.erase(out.begin());
  while (out.size() > 2 && same(out[out.size() - 2].x, 1.f)) out.erase(out.end() - 2);
  if (out.size() > size_t(kMaxCurvePoints))
  {
    out.erase(out.begin() + (kMaxCurvePoints - 1), out.end() - 1);
  }
  out.front().x = 0.f;
  out.back().x = 1.f;
  pts.swap(out);
}

void renderTable(const CurvePoints& pts, float* out)
{
  for (int k = 0; k < kCurveTable; ++k) out[k] = curveValueAt(pts, float(k) / float(kCurveTable), false);
  out[kCurveTable] = pts.empty() ? 0.5f : pts.back().y;
}

void paintRange(CurvePoints& pts, float x0, float y0, float x1, float y1)
{
  if (x1 < x0)
  {
    std::swap(x0, x1);
    std::swap(y0, y1);
  }
  x0 = std::clamp(x0, 0.f, 1.f);
  x1 = std::clamp(x1, 0.f, 1.f);
  y0 = std::clamp(y0, 0.f, 1.f);
  y1 = std::clamp(y1, 0.f, 1.f);
  const float yl = curveValueAt(pts, x0, true);
  const float yr = curveValueAt(pts, x1, false);
  // tension of the original segment that continues after x1
  float tr = 0.f;
  for (size_t i = 0; i + 1 < pts.size(); ++i)
    if (pts[i].x <= x1 && pts[i + 1].x > x1) tr = pts[i].t;

  CurvePoints mid;
  if (x0 > 0.f && std::abs(yl - y0) > 1e-4f) mid.push_back({x0, yl, 0.f});
  mid.push_back({x0, y0, 0.f});
  if (x1 - x0 > 1e-6f) mid.push_back({x1, y1, 0.f});
  if (x1 < 1.f && std::abs(yr - mid.back().y) > 1e-4f) mid.push_back({x1, yr, tr});
  else mid.back().t = tr;

  CurvePoints out;
  out.reserve(pts.size() + mid.size());
  size_t i = 0;
  while (i < pts.size() && pts[i].x < x0) out.push_back(pts[i++]);
  out.insert(out.end(), mid.begin(), mid.end());
  while (i < pts.size() && pts[i].x <= x1) ++i;
  while (i < pts.size()) out.push_back(pts[i++]);
  pts.swap(out);
  sanitize(pts);
}

void simplify(CurvePoints& pts, float tol)
{
  const size_t n = pts.size();
  if (n < 3) return;
  std::vector<bool> keep(n, false);
  keep[0] = keep[n - 1] = true;
  for (size_t i = 1; i + 1 < n; ++i)
  {
    const bool curved = std::abs(pts[i].t) > 1e-3f || std::abs(pts[i - 1].t) > 1e-3f;
    const bool jump = same(pts[i].x, pts[i - 1].x) || same(pts[i].x, pts[i + 1].x);
    if (curved || jump) keep[i] = true;
  }
  // Ramer-Douglas-Peucker on the straight runs, vertical error
  std::function<void(size_t, size_t)> rdp = [&](size_t a, size_t b) {
    if (b <= a + 1) return;
    float worst = -1.f;
    size_t at = a;
    for (size_t k = a + 1; k < b; ++k)
    {
      const float w = pts[b].x - pts[a].x;
      const float u = w > 1e-7f ? (pts[k].x - pts[a].x) / w : 0.f;
      const float e = std::abs(pts[a].y + (pts[b].y - pts[a].y) * u - pts[k].y);
      if (e > worst)
      {
        worst = e;
        at = k;
      }
    }
    if (worst > tol)
    {
      keep[at] = true;
      rdp(a, at);
      rdp(at, b);
    }
  };
  size_t a = 0;
  for (size_t k = 1; k < n; ++k)
    if (keep[k])
    {
      rdp(a, k);
      a = k;
    }
  CurvePoints out;
  for (size_t k = 0; k < n; ++k)
    if (keep[k]) out.push_back(pts[k]);
  pts.swap(out);
  sanitize(pts);
}

void invertCurve(CurvePoints& pts)
{
  for (auto& p : pts) p.y = 1.f - p.y;
}

void reverseCurve(CurvePoints& pts)
{
  CurvePoints out;
  const int n = int(pts.size());
  for (int i = n - 1; i >= 0; --i)
  {
    CurvePoint p = pts[size_t(i)];
    p.x = 1.f - p.x;
    p.t = i > 0 ? -pts[size_t(i - 1)].t : 0.f;
    out.push_back(p);
  }
  pts.swap(out);
  sanitize(pts);
}

const char* shapeName(int s)
{
  static const char* names[kNumShapes] = {"Flat",  "Ramp Up", "Ramp Down", "Triangle",     "Sine",          "Square",
                                          "Swell", "Decay",   "Stairs",    "Random Steps", "Random Smooth", "Pulses"};
  return names[std::clamp(s, 0, kNumShapes - 1)];
}

CurvePoints makeShape(int s, unsigned seed)
{
  unsigned r = seed * 2654435761u + 12345u;
  auto rnd = [&r] {
    r = r * 1664525u + 1013904223u;
    return float(r >> 8) / 16777216.f;
  };
  CurvePoints p;
  switch (s)
  {
    default:
    case kShapeFlat: p = {{0, 0.5f, 0}, {1, 0.5f, 0}}; break;
    case kShapeRampUp: p = {{0, 0, 0}, {1, 1, 0}}; break;
    case kShapeRampDown: p = {{0, 1, 0}, {1, 0, 0}}; break;
    case kShapeTriangle: p = {{0, 0, 0}, {0.5f, 1, 0}, {1, 0, 0}}; break;
    case kShapeSine:
      for (int k = 0; k <= 32; ++k)
        p.push_back({float(k) / 32.f, 0.5f + 0.5f * std::sin(6.28318531f * float(k) / 32.f), 0});
      break;
    case kShapeSquare: p = {{0, 1, 0}, {0.5f, 1, 0}, {0.5f, 0, 0}, {1, 0, 0}}; break;
    case kShapeSwell: p = {{0, 0, 0.7f}, {1, 1, 0}}; break;
    case kShapeDecay: p = {{0, 1, -0.7f}, {1, 0, 0}}; break;
    case kShapeStairs:
      for (int k = 0; k < 4; ++k)
      {
        const float y = float(k) / 3.f;
        p.push_back({float(k) / 4.f, y, 0});
        p.push_back({float(k + 1) / 4.f, y, 0});
      }
      break;
    case kShapeRandomSteps:
      for (int k = 0; k < 16; ++k)
      {
        const float y = rnd();
        p.push_back({float(k) / 16.f, y, 0});
        p.push_back({float(k + 1) / 16.f, y, 0});
      }
      break;
    case kShapeRandomSmooth:
    {
      const float first = rnd();
      p.push_back({0, first, 0});
      for (int k = 1; k < 8; ++k) p.push_back({float(k) / 8.f, rnd(), 0});
      p.push_back({1, first, 0});
      break;
    }
    case kShapePulses:
      for (int k = 0; k < 8; ++k)
      {
        p.push_back({float(k) / 8.f, 1, -0.6f});
        p.push_back({float(k + 1) / 8.f, 0, 0});
      }
      break;
  }
  sanitize(p);
  return p;
}

std::string serialize(const CurvePoints& pts)
{
  std::string s;
  char b[64];
  for (const auto& p : pts)
  {
    std::snprintf(b, sizeof b, "%.5g,%.5g,%.4g;", double(p.x), double(p.y), double(p.t));
    s += b;
  }
  return s;
}

CurvePoints parseCurve(const std::string& text)
{
  CurvePoints pts;
  std::stringstream ss(text);
  std::string item;
  while (std::getline(ss, item, ';'))
  {
    if (item.empty()) continue;
    CurvePoint p;
    if (std::sscanf(item.c_str(), "%f,%f,%f", &p.x, &p.y, &p.t) < 2) return {};
    pts.push_back(p);
    if (pts.size() > size_t(kMaxCurvePoints)) break;
  }
  if (pts.size() < 2) return {};
  sanitize(pts);
  return pts;
}

} // namespace meta
