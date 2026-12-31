#pragma once

#include "physim/types.hpp"

#include <box2d/box2d.h>

namespace physim {

inline void fillCollisionFilter(b2ShapeDef& shapeDef, std::uint16_t layers) {
  shapeDef.filter.categoryBits = layers;
  shapeDef.filter.maskBits = layers;
  shapeDef.filter.groupIndex = 0;
}

inline bool applyBodyCollisionFilter(b2BodyId bodyId, std::uint16_t layers, bool& changed) {
  changed = false;
  b2ShapeId shapeId = b2_nullShapeId;
  if (b2Body_GetShapes(bodyId, &shapeId, 1) <= 0) {
    return false;
  }
  const b2Filter current = b2Shape_GetFilter(shapeId);
  if (current.categoryBits == layers && current.maskBits == layers && current.groupIndex == 0) {
    return true;
  }
  b2Filter filter = current;
  filter.categoryBits = layers;
  filter.maskBits = layers;
  filter.groupIndex = 0;
  b2Shape_SetFilter(shapeId, filter);
  changed = true;
  return true;
}

}  // namespace physim
