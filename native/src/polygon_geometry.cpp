#include "physim/polygon_geometry.hpp"

#include <box2d/collision.h>
#include <box2d/math_functions.h>

#include <algorithm>
#include <cmath>

namespace physim {
namespace {

constexpr double kEps = 1.0e-9;
constexpr double kGeomEps = 1.0e-6;

struct DVec2 {
  double x = 0.0;
  double y = 0.0;
};

DVec2 toLocal(Vec2 point, DVec2 origin) {
  return {static_cast<double>(point.x) - origin.x, static_cast<double>(point.y) - origin.y};
}

Vec2 toWorld(DVec2 point, DVec2 origin) {
  return {static_cast<float>(point.x + origin.x), static_cast<float>(point.y + origin.y)};
}

DVec2 chooseOrigin(const std::vector<Vec2>& vertices) {
  if (vertices.empty()) {
    return {};
  }
  return {static_cast<double>(vertices.front().x), static_cast<double>(vertices.front().y)};
}

std::vector<DVec2> toLocalContour(const std::vector<Vec2>& vertices, DVec2 origin) {
  std::vector<DVec2> local;
  local.reserve(vertices.size());
  for (const Vec2& point : vertices) {
    local.push_back(toLocal(point, origin));
  }
  return local;
}

std::vector<Vec2> toWorldContour(const std::vector<DVec2>& vertices, DVec2 origin) {
  std::vector<Vec2> world;
  world.reserve(vertices.size());
  for (const DVec2& point : vertices) {
    world.push_back(toWorld(point, origin));
  }
  return world;
}

double cross(DVec2 a, DVec2 b, DVec2 c) {
  return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

double distSq(DVec2 a, DVec2 b) {
  const double dx = a.x - b.x;
  const double dy = a.y - b.y;
  return dx * dx + dy * dy;
}

bool finitePoint(Vec2 p) {
  return std::isfinite(p.x) && std::isfinite(p.y) && std::fabs(p.x) <= kPolygonCoordLimit && std::fabs(p.y) <= kPolygonCoordLimit;
}

bool nearlySame(DVec2 a, DVec2 b) {
  return distSq(a, b) <= kGeomEps * kGeomEps;
}

int orientation(DVec2 a, DVec2 b, DVec2 c) {
  const double value = cross(a, b, c);
  if (value > kGeomEps) {
    return 1;
  }
  if (value < -kGeomEps) {
    return -1;
  }
  return 0;
}

bool onSegment(DVec2 a, DVec2 b, DVec2 p) {
  return p.x >= std::min(a.x, b.x) - kGeomEps && p.x <= std::max(a.x, b.x) + kGeomEps && p.y >= std::min(a.y, b.y) - kGeomEps &&
         p.y <= std::max(a.y, b.y) + kGeomEps;
}

bool segmentsIntersect(DVec2 a, DVec2 b, DVec2 c, DVec2 d) {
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

bool selfIntersects(const std::vector<DVec2>& vertices) {
  const int n = static_cast<int>(vertices.size());
  for (int i = 0; i < n; ++i) {
    const DVec2 a = vertices[static_cast<std::size_t>(i)];
    const DVec2 b = vertices[static_cast<std::size_t>((i + 1) % n)];
    for (int j = i + 1; j < n; ++j) {
      if (j == i || (j + 1) % n == i || (i + 1) % n == j) {
        continue;
      }
      const DVec2 c = vertices[static_cast<std::size_t>(j)];
      const DVec2 d = vertices[static_cast<std::size_t>((j + 1) % n)];
      if (segmentsIntersect(a, b, c, d)) {
        return true;
      }
    }
  }
  return false;
}

bool edgesValid(const std::vector<DVec2>& vertices) {
  const int n = static_cast<int>(vertices.size());
  if (n < 3) {
    return false;
  }
  const double minEdge = static_cast<double>(kPolygonMinEdge);
  for (int i = 0; i < n; ++i) {
    if (distSq(vertices[static_cast<std::size_t>(i)], vertices[static_cast<std::size_t>((i + 1) % n)]) < minEdge * minEdge) {
      return false;
    }
  }
  return true;
}

void removeRedundant(std::vector<DVec2>& vertices) {
  if (vertices.size() >= 2 && nearlySame(vertices.front(), vertices.back())) {
    vertices.pop_back();
  }
  std::vector<DVec2> unique;
  unique.reserve(vertices.size());
  for (const DVec2& point : vertices) {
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
    std::vector<DVec2> next;
    next.reserve(vertices.size());
    const int n = static_cast<int>(vertices.size());
    for (int i = 0; i < n; ++i) {
      const DVec2 prev = vertices[static_cast<std::size_t>((i + n - 1) % n)];
      const DVec2 curr = vertices[static_cast<std::size_t>(i)];
      const DVec2 succ = vertices[static_cast<std::size_t>((i + 1) % n)];
      const double area = std::fabs(cross(prev, curr, succ));
      const double span = std::sqrt(distSq(prev, succ));
      if (area <= kGeomEps * std::max(1.0, span) && distSq(prev, succ) >= static_cast<double>(kPolygonMinEdge) * kPolygonMinEdge) {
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

bool isConvexCcw(const std::vector<DVec2>& vertices) {
  const int n = static_cast<int>(vertices.size());
  if (n < 3) {
    return false;
  }
  for (int i = 0; i < n; ++i) {
    const DVec2 a = vertices[static_cast<std::size_t>(i)];
    const DVec2 b = vertices[static_cast<std::size_t>((i + 1) % n)];
    const DVec2 c = vertices[static_cast<std::size_t>((i + 2) % n)];
    if (cross(a, b, c) <= kGeomEps) {
      return false;
    }
  }
  return true;
}

bool pointInTriangle(DVec2 p, DVec2 a, DVec2 b, DVec2 c) {
  const double c1 = cross(a, b, p);
  const double c2 = cross(b, c, p);
  const double c3 = cross(c, a, p);
  const bool hasNeg = c1 < -kGeomEps || c2 < -kGeomEps || c3 < -kGeomEps;
  const bool hasPos = c1 > kGeomEps || c2 > kGeomEps || c3 > kGeomEps;
  return !(hasNeg && hasPos);
}

bool pointInPolygon(const std::vector<DVec2>& vertices, DVec2 p) {
  bool inside = false;
  const int n = static_cast<int>(vertices.size());
  for (int i = 0, j = n - 1; i < n; j = i, i += 1) {
    const DVec2 a = vertices[static_cast<std::size_t>(i)];
    const DVec2 b = vertices[static_cast<std::size_t>(j)];
    const bool crosses = (a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x;
    if (crosses) {
      inside = !inside;
    }
  }
  return inside;
}

double signedAreaLocal(const std::vector<DVec2>& vertices) {
  if (vertices.size() < 3) {
    return 0.0;
  }
  double sum = 0.0;
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    const DVec2& a = vertices[i];
    const DVec2& b = vertices[(i + 1) % vertices.size()];
    sum += a.x * b.y - b.x * a.y;
  }
  return 0.5 * sum;
}

DVec2 areaCentroidLocal(const std::vector<DVec2>& vertices) {
  const double area = signedAreaLocal(vertices);
  if (std::fabs(area) <= kEps) {
    return {};
  }
  double cx = 0.0;
  double cy = 0.0;
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    const DVec2& a = vertices[i];
    const DVec2& b = vertices[(i + 1) % vertices.size()];
    const double crossValue = a.x * b.y - b.x * a.y;
    cx += (a.x + b.x) * crossValue;
    cy += (a.y + b.y) * crossValue;
  }
  const double inv = 1.0 / (6.0 * area);
  return {cx * inv, cy * inv};
}

bool makeHullPart(const std::vector<DVec2>& input, std::vector<DVec2>& part) {
  if (input.size() < 3 || input.size() > static_cast<std::size_t>(kMaxConvexPartVertices)) {
    return false;
  }
  b2Vec2 points[kMaxConvexPartVertices];
  for (std::size_t i = 0; i < input.size(); ++i) {
    points[i] = {static_cast<float>(input[i].x), static_cast<float>(input[i].y)};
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
    part.push_back({static_cast<double>(poly.vertices[i].x), static_cast<double>(poly.vertices[i].y)});
  }
  return std::fabs(signedAreaLocal(part)) >= static_cast<double>(kPolygonMinArea);
}

bool triangulate(const std::vector<DVec2>& contour, std::vector<std::vector<DVec2>>& triangles) {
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
      const DVec2 a = contour[static_cast<std::size_t>(i0)];
      const DVec2 b = contour[static_cast<std::size_t>(i1)];
      const DVec2 c = contour[static_cast<std::size_t>(i2)];
      if (cross(a, b, c) <= kGeomEps) {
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

bool sharedEdge(const std::vector<DVec2>& a, const std::vector<DVec2>& b, int& ia, int& ib) {
  for (int i = 0; i < static_cast<int>(a.size()); ++i) {
    const DVec2 a0 = a[static_cast<std::size_t>(i)];
    const DVec2 a1 = a[static_cast<std::size_t>((i + 1) % a.size())];
    for (int j = 0; j < static_cast<int>(b.size()); ++j) {
      const DVec2 b0 = b[static_cast<std::size_t>(j)];
      const DVec2 b1 = b[static_cast<std::size_t>((j + 1) % b.size())];
      if (nearlySame(a0, b1) && nearlySame(a1, b0)) {
        ia = i;
        ib = j;
        return true;
      }
    }
  }
  return false;
}

bool mergeParts(const std::vector<DVec2>& a, const std::vector<DVec2>& b, std::vector<DVec2>& merged) {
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

void mergeConvex(std::vector<std::vector<DVec2>>& parts) {
  bool merged = true;
  while (merged) {
    merged = false;
    for (std::size_t i = 0; i < parts.size() && !merged; ++i) {
      for (std::size_t j = i + 1; j < parts.size(); ++j) {
        std::vector<DVec2> combined;
        if (!mergeParts(parts[i], parts[j], combined)) {
          continue;
        }
        std::vector<DVec2> hull;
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
  const DVec2 origin = chooseOrigin(input);
  b2Vec2 points[8];
  for (std::size_t i = 0; i < input.size(); ++i) {
    if (!finitePoint(input[i])) {
      return false;
    }
    const DVec2 local = toLocal(input[i], origin);
    points[i] = {static_cast<float>(local.x), static_cast<float>(local.y)};
  }
  const b2Hull hull = b2ComputeHull(points, static_cast<int>(input.size()));
  if (hull.count < 3 || !b2ValidateHull(&hull)) {
    return false;
  }
  contour.clear();
  for (int i = 0; i < hull.count; ++i) {
    contour.push_back(toWorld({static_cast<double>(hull.points[i].x), static_cast<double>(hull.points[i].y)}, origin));
  }
  return true;
}

}  // namespace

float polygonSignedArea(const std::vector<Vec2>& vertices) {
  if (vertices.size() < 3) {
    return 0.0f;
  }
  const DVec2 origin = chooseOrigin(vertices);
  return static_cast<float>(signedAreaLocal(toLocalContour(vertices, origin)));
}

Vec2 polygonAreaCentroid(const std::vector<Vec2>& vertices) {
  if (vertices.size() < 3) {
    return {};
  }
  const DVec2 origin = chooseOrigin(vertices);
  const std::vector<DVec2> local = toLocalContour(vertices, origin);
  const double area = signedAreaLocal(local);
  if (std::fabs(area) <= kEps) {
    return {};
  }
  return toWorld(areaCentroidLocal(local), origin);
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
  }

  const DVec2 origin = chooseOrigin(contour);
  std::vector<DVec2> local = toLocalContour(contour, origin);
  if (!legacyHull) {
    removeRedundant(local);
    contour = toWorldContour(local, origin);
  }
  if (local.size() < 3 || local.size() > static_cast<std::size_t>(kMaxPolygonVertices) || !edgesValid(local) || selfIntersects(local)) {
    return false;
  }
  const double signedArea = signedAreaLocal(local);
  if (std::fabs(signedArea) < static_cast<double>(kPolygonMinArea)) {
    return false;
  }
  std::vector<DVec2> wound = local;
  if (signedArea < 0.0) {
    std::reverse(wound.begin(), wound.end());
  }

  std::vector<std::vector<DVec2>> parts;
  if (isConvexCcw(wound) && wound.size() <= static_cast<std::size_t>(kMaxConvexPartVertices)) {
    std::vector<DVec2> part;
    if (!makeHullPart(wound, part)) {
      return false;
    }
    parts.push_back(std::move(part));
  } else {
    std::vector<std::vector<DVec2>> triangles;
    if (!triangulate(wound, triangles)) {
      return false;
    }
    for (const std::vector<DVec2>& triangle : triangles) {
      std::vector<DVec2> part;
      if (!makeHullPart(triangle, part)) {
        return false;
      }
      parts.push_back(std::move(part));
    }
    mergeConvex(parts);
  }

  double partsArea = 0.0;
  for (const std::vector<DVec2>& part : parts) {
    if (part.size() < 3 || part.size() > static_cast<std::size_t>(kMaxConvexPartVertices) || !isConvexCcw(part)) {
      return false;
    }
    const DVec2 center = areaCentroidLocal(part);
    if (!pointInPolygon(wound, center)) {
      return false;
    }
    partsArea += std::fabs(signedAreaLocal(part));
  }
  const double area = std::fabs(signedArea);
  if (parts.empty() || std::fabs(partsArea - area) > std::max(1.0e-4, 0.002 * area)) {
    return false;
  }

  out.contour = std::move(contour);
  out.parts.reserve(parts.size());
  for (const std::vector<DVec2>& part : parts) {
    out.parts.push_back(toWorldContour(part, origin));
  }
  out.area = static_cast<float>(area);
  out.centroid = toWorld(areaCentroidLocal(local), origin);
  return std::isfinite(out.centroid.x) && std::isfinite(out.centroid.y);
}

bool recenterPolygon(PolygonBuild& build) {
  if (build.contour.size() < 3) {
    return false;
  }
  const Vec2 centroid = build.centroid;
  const DVec2 origin{static_cast<double>(centroid.x), static_cast<double>(centroid.y)};
  for (Vec2& vertex : build.contour) {
    const DVec2 local = toLocal(vertex, origin);
    vertex.x = static_cast<float>(local.x);
    vertex.y = static_cast<float>(local.y);
  }
  for (std::vector<Vec2>& part : build.parts) {
    for (Vec2& vertex : part) {
      const DVec2 local = toLocal(vertex, origin);
      vertex.x = static_cast<float>(local.x);
      vertex.y = static_cast<float>(local.y);
    }
  }
  build.centroid = {};
  return true;
}

}  // namespace physim
