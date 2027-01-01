#pragma once

#include "physim/types.hpp"

#include <box2d/box2d.h>

#include <vector>

namespace physim {

inline void fillCollisionFilter(b2ShapeDef& shapeDef, std::uint16_t layers) {
  shapeDef.filter.categoryBits = layers;
  shapeDef.filter.maskBits = layers;
  shapeDef.filter.groupIndex = 0;
}

inline bool applyBodyCollisionFilter(b2BodyId bodyId, std::uint16_t layers, bool& changed) {
  changed = false;
  const int count = b2Body_GetShapeCount(bodyId);
  if (count <= 0) {
    return false;
  }
  std::vector<b2ShapeId> shapes(static_cast<std::size_t>(count));
  if (b2Body_GetShapes(bodyId, shapes.data(), count) <= 0) {
    return false;
  }
  for (const b2ShapeId shapeId : shapes) {
    const b2Filter current = b2Shape_GetFilter(shapeId);
    if (current.categoryBits == layers && current.maskBits == layers && current.groupIndex == 0) {
      continue;
    }
    b2Filter filter = current;
    filter.categoryBits = layers;
    filter.maskBits = layers;
    filter.groupIndex = 0;
    b2Shape_SetFilter(shapeId, filter);
    changed = true;
  }
  return true;
}

}  // namespace physim
