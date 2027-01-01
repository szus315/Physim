#include "physim/polygon_geometry.hpp"

#include <box2d/collision.h>
#include <box2d/math_functions.h>

#include <algorithm>
#include <cmath>

namespace physim {
namespace {

constexpr float kEps = 1.0e-6f;

float cross(Vec2 a, Vec2 b, Vec2 c) {
  return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

float distSq(Vec2 a, Vec2 b) {
  const float dx = a.x - b.x;
  const float dy = a.y - b.y;
  return dx * dx + dy * dy;
}

bool finitePoint(Vec2 p) {
  return std::isfinite(p.x) && std::isfinite(p.y) && std::fabs(p.x) <= kPolygonCoordLimit && std::fabs(p.y) <= kPolygonCoordLimit;
}

bool nearlySame(Vec2 a, Vec2 b) {
  return distSq(a, b) <= kEps * kEps;
}

int orientation(Vec2 a, Vec2 b, Vec2 c) {
  const float value = cross(a, b, c);
  if (value > kEps) {
    return 1;
  }
  if (value < -kEps) {
    return -1;
  }
  return 0;
}

bool onSegment(Vec2 a, Vec2 b, Vec2 p) {
  return p.x >= std::min(a.x, b.x) - kEps && p.x <= std::max(a.x, b.x) + kEps && p.y >= std::min(a.y, b.y) - kEps &&
         p.y <= std::max(a.y, b.y) + kEps;
}

bool segmentsIntersect(Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
  const int o1 = orientation(a, b, c);
  const int o2 = orientation(a, b, d);
  const int o3 = orientation(c, d, a);
  const int o4 = orientation(c, d, b);
  if (o1 != o2 && o3 != o4) {
    return true;
  }
  if (o1 == 0 && onSegment(a, b, c)) {
    return true;
  }
  if (o2 == 0 && onSegment(a, b, d)) {
    return true;
  }
  if (o3 == 0 && onSegment(c, d, a)) {
    return true;
  }
  if (o4 == 0 && onSegment(c, d, b)) {
    return true;
  }
  return false;
}

bool selfIntersects(const std::vector<Vec2>& vertices) {
  const int n = static_cast<int>(vertices.size());
  for (int i = 0; i < n; ++i) {
    const Vec2 a = vertices[static_cast<std::size_t>(i)];
    const Vec2 b = vertices[static_cast<std::size_t>((i + 1) % n)];
    for (int j = i + 1; j < n; ++j) {
      if (j == i || (j + 1) % n == i || (i + 1) % n == j) {
        continue;
      }
      const Vec2 c = vertices[static_cast<std::size_t>(j)];
      const Vec2 d = vertices[static_cast<std::size_t>((j + 1) % n)];
      if (segmentsIntersect(a, b, c, d)) {
        return true;
      }
    }
  }
  return false;
}

bool edgesValid(const std::vector<Vec2>& vertices) {
  const int n = static_cast<int>(vertices.size());
  if (n < 3) {
    return false;
  }
  for (int i = 0; i < n; ++i) {
    if (distSq(vertices[static_cast<std::size_t>(i)], vertices[static_cast<std::size_t>((i + 1) % n)]) <
        kPolygonMinEdge * kPolygonMinEdge) {
      return false;
    }
  }
  return true;
}

void removeRedundant(std::vector<Vec2>& vertices) {
  if (vertices.size() >= 2 && nearlySame(vertices.front(), vertices.back())) {
    vertices.pop_back();
  }
  std::vector<Vec2> unique;
  unique.reserve(vertices.size());
  for (const Vec2& point : vertices) {
    if (!unique.empty() && nearlySame(unique.back(), point)) {
      continue;
    }
    unique.push_back(point);
  }
  if (unique.size() >= 2 && nearlySame(unique.front(), unique.back())) {
    unique.pop_back();
  }
  vertices.swap(unique);

  bool changed = true;
  while (changed && vertices.size() >= 3) {
    changed = false;
    std::vector<Vec2> next;
    next.reserve(vertices.size());
    const int n = static_cast<int>(vertices.size());
    for (int i = 0; i < n; ++i) {
      const Vec2 prev = vertices[static_cast<std::size_t>((i + n - 1) % n)];
      const Vec2 curr = vertices[static_cast<std::size_t>(i)];
      const Vec2 succ = vertices[static_cast<std::size_t>((i + 1) % n)];
      const float area = std::fabs(cross(prev, curr, succ));
      const float span = std::sqrt(distSq(prev, succ));
      if (area <= kEps * std::max(1.0f, span) && distSq(prev, succ) >= kPolygonMinEdge * kPolygonMinEdge) {
        changed = true;
        continue;
      }
      next.push_back(curr);
    }
    if (next.size() < 3) {
      break;
    }
    vertices.swap(next);
  }
}

bool isConvexCcw(const std::vector<Vec2>& vertices) {
  const int n = static_cast<int>(vertices.size());
  if (n < 3) {
    return false;
  }
  for (int i = 0; i < n; ++i) {
    const Vec2 a = vertices[static_cast<std::size_t>(i)];
    const Vec2 b = vertices[static_cast<std::size_t>((i + 1) % n)];
    const Vec2 c = vertices[static_cast<std::size_t>((i + 2) % n)];
    if (cross(a, b, c) <= kEps) {
      return false;
    }
  }
  return true;
}

bool pointInTriangle(Vec2 p, Vec2 a, Vec2 b, Vec2 c) {
  const float c1 = cross(a, b, p);
  const float c2 = cross(b, c, p);
  const float c3 = cross(c, a, p);
  const bool hasNeg = c1 < -kEps || c2 < -kEps || c3 < -kEps;
  const bool hasPos = c1 > kEps || c2 > kEps || c3 > kEps;
  return !(hasNeg && hasPos);
}

bool pointInPolygon(const std::vector<Vec2>& vertices, Vec2 p) {
  bool inside = false;
  const int n = static_cast<int>(vertices.size());
  for (int i = 0, j = n - 1; i < n; j = i, i += 1) {
    const Vec2 a = vertices[static_cast<std::size_t>(i)];
    const Vec2 b = vertices[static_cast<std::size_t>(j)];
    const bool crosses = (a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y + 0.0f) + a.x;
    if (crosses) {
      inside = !inside;
    }
  }
  return inside;
}

bool makeHullPart(const std::vector<Vec2>& input, std::vector<Vec2>& part) {
  if (input.size() < 3 || input.size() > static_cast<std::size_t>(kMaxConvexPartVertices)) {
    return false;
  }
  b2Vec2 points[kMaxConvexPartVertices];
  for (std::size_t i = 0; i < input.size(); ++i) {
    points[i] = {input[i].x, input[i].y};
  }
  const b2Hull hull = b2ComputeHull(points, static_cast<int>(input.size()));
  if (hull.count < 3 || hull.count != static_cast<int>(input.size()) || !b2ValidateHull(&hull)) {
    return false;
  }
  const b2Polygon poly = b2MakePolygon(&hull, 0.0f);
  if (poly.count < 3) {
    return false;
  }
  part.clear();
  part.reserve(static_cast<std::size_t>(poly.count));
  for (int i = 0; i < poly.count; ++i) {
    part.push_back({poly.vertices[i].x, poly.vertices[i].y});
  }
  return std::fabs(polygonSignedArea(part)) >= kPolygonMinArea;
}

bool triangulate(const std::vector<Vec2>& contour, std::vector<std::vector<Vec2>>& triangles) {
  std::vector<int> index(contour.size());
  for (std::size_t i = 0; i < contour.size(); ++i) {
    index[i] = static_cast<int>(i);
  }
  triangles.clear();
  int guard = 0;
  while (index.size() > 3 && guard < 4096) {
    guard += 1;
    bool clipped = false;
    const int n = static_cast<int>(index.size());
    for (int i = 0; i < n; ++i) {
      const int i0 = index[static_cast<std::size_t>((i + n - 1) % n)];
      const int i1 = index[static_cast<std::size_t>(i)];
      const int i2 = index[static_cast<std::size_t>((i + 1) % n)];
      const Vec2 a = contour[static_cast<std::size_t>(i0)];
      const Vec2 b = contour[static_cast<std::size_t>(i1)];
      const Vec2 c = contour[static_cast<std::size_t>(i2)];
      if (cross(a, b, c) <= kEps) {
        continue;
      }
      bool blocked = false;
      for (int other : index) {
        if (other == i0 || other == i1 || other == i2) {
          continue;
        }
        if (pointInTriangle(contour[static_cast<std::size_t>(other)], a, b, c)) {
          blocked = true;
          break;
        }
      }
      if (blocked) {
        continue;
      }
      triangles.push_back({a, b, c});
      index.erase(index.begin() + i);
      clipped = true;
      break;
    }
    if (!clipped) {
      return false;
    }
  }
  if (index.size() != 3) {
    return false;
  }
  triangles.push_back({contour[static_cast<std::size_t>(index[0])], contour[static_cast<std::size_t>(index[1])],
                       contour[static_cast<std::size_t>(index[2])]});
  return true;
}

bool sharedEdge(const std::vector<Vec2>& a, const std::vector<Vec2>& b, int& ia, int& ib) {
  for (int i = 0; i < static_cast<int>(a.size()); ++i) {
    const Vec2 a0 = a[static_cast<std::size_t>(i)];
    const Vec2 a1 = a[static_cast<std::size_t>((i + 1) % a.size())];
    for (int j = 0; j < static_cast<int>(b.size()); ++j) {
      const Vec2 b0 = b[static_cast<std::size_t>(j)];
      const Vec2 b1 = b[static_cast<std::size_t>((j + 1) % b.size())];
      if (nearlySame(a0, b1) && nearlySame(a1, b0)) {
        ia = i;
        ib = j;
        return true;
      }
    }
  }
  return false;
}

bool mergeParts(const std::vector<Vec2>& a, const std::vector<Vec2>& b, std::vector<Vec2>& merged) {
  int ia = -1;
  int ib = -1;
  if (!sharedEdge(a, b, ia, ib)) {
    return false;
  }
  merged.clear();
  const int na = static_cast<int>(a.size());
  const int nb = static_cast<int>(b.size());
  for (int k = 0; k < na; ++k) {
    merged.push_back(a[static_cast<std::size_t>((ia + 1 + k) % na)]);
  }
  for (int k = 1; k < nb - 1; ++k) {
    merged.push_back(b[static_cast<std::size_t>((ib + 1 + k) % nb)]);
  }
  removeRedundant(merged);
  return merged.size() >= 3 && merged.size() <= static_cast<std::size_t>(kMaxConvexPartVertices) && isConvexCcw(merged) &&
         !selfIntersects(merged);
}

void mergeConvex(std::vector<std::vector<Vec2>>& parts) {
  bool merged = true;
  while (merged) {
    merged = false;
    for (std::size_t i = 0; i < parts.size() && !merged; ++i) {
      for (std::size_t j = i + 1; j < parts.size(); ++j) {
        std::vector<Vec2> combined;
        if (!mergeParts(parts[i], parts[j], combined)) {
          continue;
        }
        std::vector<Vec2> hull;
        if (!makeHullPart(combined, hull)) {
          continue;
        }
        parts[i] = std::move(hull);
        parts.erase(parts.begin() + static_cast<std::ptrdiff_t>(j));
        merged = true;
        break;
      }
    }
  }
}

bool legacyHullContour(const std::vector<Vec2>& input, std::vector<Vec2>& contour) {
  if (input.size() < 3 || input.size() > 8) {
    return false;
  }
  b2Vec2 points[8];
  for (std::size_t i = 0; i < input.size(); ++i) {
    if (!finitePoint(input[i])) {
      return false;
    }
    points[i] = {input[i].x, input[i].y};
  }
  const b2Hull hull = b2ComputeHull(points, static_cast<int>(input.size()));
  if (hull.count < 3 || !b2ValidateHull(&hull)) {
    return false;
  }
  contour.clear();
  for (int i = 0; i < hull.count; ++i) {
    contour.push_back({hull.points[i].x, hull.points[i].y});
  }
  return true;
}

}  // namespace

float polygonSignedArea(const std::vector<Vec2>& vertices) {
  if (vertices.size() < 3) {
    return 0.0f;
  }
  float sum = 0.0f;
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    const Vec2& a = vertices[i];
    const Vec2& b = vertices[(i + 1) % vertices.size()];
    sum += a.x * b.y - b.x * a.y;
  }
  return 0.5f * sum;
}

Vec2 polygonAreaCentroid(const std::vector<Vec2>& vertices) {
  const float area = polygonSignedArea(vertices);
  if (std::fabs(area) <= kEps) {
    return {};
  }
  float cx = 0.0f;
  float cy = 0.0f;
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    const Vec2& a = vertices[i];
    const Vec2& b = vertices[(i + 1) % vertices.size()];
    const float crossValue = a.x * b.y - b.x * a.y;
    cx += (a.x + b.x) * crossValue;
    cy += (a.y + b.y) * crossValue;
  }
  const float inv = 1.0f / (6.0f * area);
  return {cx * inv, cy * inv};
}

bool buildPolygonCollision(const std::vector<Vec2>& input, bool legacyHull, PolygonBuild& out) {
  out = {};
  if (input.size() < 3 || input.size() > static_cast<std::size_t>(kMaxPolygonVertices)) {
    return false;
  }
  for (const Vec2& point : input) {
    if (!finitePoint(point)) {
      return false;
    }
  }

  std::vector<Vec2> contour = input;
  if (legacyHull) {
    if (!legacyHullContour(input, contour)) {
      return false;
    }
  } else {
    removeRedundant(contour);
  }
  if (contour.size() < 3 || contour.size() > static_cast<std::size_t>(kMaxPolygonVertices) || !edgesValid(contour) ||
      selfIntersects(contour)) {
    return false;
  }
  const float signedArea = polygonSignedArea(contour);
  if (std::fabs(signedArea) < kPolygonMinArea) {
    return false;
  }
  std::vector<Vec2> wound = contour;
  if (signedArea < 0.0f) {
    std::reverse(wound.begin(), wound.end());
  }

  std::vector<std::vector<Vec2>> parts;
  if (isConvexCcw(wound) && wound.size() <= static_cast<std::size_t>(kMaxConvexPartVertices)) {
    std::vector<Vec2> part;
    if (!makeHullPart(wound, part)) {
      return false;
    }
    parts.push_back(std::move(part));
  } else {
    std::vector<std::vector<Vec2>> triangles;
    if (!triangulate(wound, triangles)) {
      return false;
    }
    for (const std::vector<Vec2>& triangle : triangles) {
      std::vector<Vec2> part;
      if (!makeHullPart(triangle, part)) {
        return false;
      }
      parts.push_back(std::move(part));
    }
    mergeConvex(parts);
  }

  float partsArea = 0.0f;
  for (const std::vector<Vec2>& part : parts) {
    if (part.size() < 3 || part.size() > static_cast<std::size_t>(kMaxConvexPartVertices) || !isConvexCcw(part)) {
      return false;
    }
    const Vec2 center = polygonAreaCentroid(part);
    if (!pointInPolygon(wound, center)) {
      return false;
    }
    partsArea += std::fabs(polygonSignedArea(part));
  }
  const float area = std::fabs(signedArea);
  if (parts.empty() || std::fabs(partsArea - area) > std::max(1.0e-4f, 0.002f * area)) {
    return false;
  }

  out.contour = std::move(contour);
  out.parts = std::move(parts);
  out.area = area;
  out.centroid = polygonAreaCentroid(out.contour);
  return std::isfinite(out.centroid.x) && std::isfinite(out.centroid.y);
}

bool recenterPolygon(PolygonBuild& build) {
  if (build.contour.size() < 3) {
    return false;
  }
  const Vec2 centroid = build.centroid;
  for (Vec2& vertex : build.contour) {
    vertex.x -= centroid.x;
    vertex.y -= centroid.y;
  }
  for (std::vector<Vec2>& part : build.parts) {
    for (Vec2& vertex : part) {
      vertex.x -= centroid.x;
      vertex.y -= centroid.y;
    }
  }
  build.centroid = {};
  return true;
}

}  // namespace physim
