#pragma once

#include "physim/types.hpp"

#include <vector>

namespace physim {

inline constexpr int kMaxPolygonVertices = 128;
inline constexpr int kMaxConvexPartVertices = 8;
inline constexpr float kPolygonCoordLimit = 100000.0f;
inline constexpr float kPolygonMinEdge = 0.005f;
inline constexpr float kPolygonMinArea = 1.0e-4f;

struct PolygonBuild {
  std::vector<Vec2> contour;
  std::vector<std::vector<Vec2>> parts;
  Vec2 centroid{};
  float area = 0.0f;
};

bool buildPolygonCollision(const std::vector<Vec2>& input, bool legacyHull, PolygonBuild& out);
bool recenterPolygon(PolygonBuild& build);
float polygonSignedArea(const std::vector<Vec2>& vertices);
Vec2 polygonAreaCentroid(const std::vector<Vec2>& vertices);

}  // namespace physim
