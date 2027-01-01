#pragma once

#include "physim/physics_world.hpp"

#include <box2d/box2d.h>

#include <unordered_map>
#include <vector>

namespace physim {

struct PhysicsWorld::Impl {
  b2WorldId worldId = b2_nullWorldId;
  std::vector<b2BodyId> bodies;
  std::unordered_map<std::uint32_t, std::size_t> idToIndex;
  std::unordered_map<std::uint32_t, std::size_t> figureToIndex;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> bodyFigureIds;
  std::vector<std::vector<b2ShapeId>> figureShapes;
  b2BodyId walls[4] = {b2_nullBodyId, b2_nullBodyId, b2_nullBodyId, b2_nullBodyId};
  b2BodyId mouseBodyId = b2_nullBodyId;
  b2JointId mouseJointId = b2_nullJointId;
  b2BodyId grabbedBodyId = b2_nullBodyId;
  b2Vec2 localGrab{0.0f, 0.0f};
  float mouseCursorX = 0.0f;
  float mouseCursorY = 0.0f;
  b2BodyId groundBodyId = b2_nullBodyId;
  std::vector<b2JointId> jointHandles;
  std::unordered_map<std::uint32_t, std::size_t> jointIndex;
  struct AngleTrack {
    double continuous = 0.0;
    float wrapped = 0.0f;
    bool ready = false;
  };
  std::unordered_map<std::uint32_t, AngleTrack> angleTracks;
};

}  // namespace physim
