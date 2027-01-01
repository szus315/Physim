#pragma once

#include "physim/joint.hpp"
#include "physim/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace physim {

enum class EditorOpKind : std::uint8_t {
  Destroy = 0,
  Clone = 1,
  Transform = 2,
  Velocity = 3,
  Kind = 4,
  Convert = 5,
  Flip = 6,
  CreateJoints = 7,
  Material = 8,
  Appearance = 9,
  Joints = 10,
  Circle = 11,
  CollisionLayers = 12,
  Merge = 13,
  Split = 14,
  Sensor = 15,
  Lifetime = 16,
  RestartLifetime = 17,
  CreateEmitter = 18,
  DestroyEmitter = 19,
  EmitterTransform = 20,
  EmitterProps = 21,
  EmitterTemplate = 22,
  FireEmitter = 23,
};

struct BodyTransformEdit {
  std::uint32_t id = 0;
  float x = 0.0f;
  float y = 0.0f;
  float angle = 0.0f;
};

struct BodyVelocityEdit {
  std::uint32_t id = 0;
  bool hasVx = false;
  bool hasVy = false;
  bool hasOmega = false;
  bool hasSpeed = false;
  bool hasHeading = false;
  float vx = 0.0f;
  float vy = 0.0f;
  float omega = 0.0f;
  float speed = 0.0f;
  float heading = 0.0f;
};

struct EditorOp {
  EditorOpKind kind = EditorOpKind::Destroy;
  std::vector<std::uint32_t> bodyIds;
  std::vector<std::uint32_t> figureIds;
  std::uint32_t primaryId = 0;
  std::vector<std::uint32_t> jointIds;
  std::vector<BodyTransformEdit> transforms;
  std::vector<BodyVelocityEdit> velocities;
  std::vector<JointCreateDesc> joints;
  std::vector<std::uint32_t> jointPatchIds;
  JointPatch jointPatch{};
  MaterialPatch material{};
  AppearancePatch appearance{};
  CirclePatch circle{};
  CollisionPatch collision{};
  SensorPatch sensor{};
  std::vector<std::uint32_t> emitterIds;
  bool lifetimeEnabled = false;
  float lifetimeDuration = 0.0f;
  bool lifetimeRestart = false;
  EmitterRecord emitter{};
  std::uint32_t templateBodyId = 0;
  BodyKind bodyKind = BodyKind::Dynamic;
  ShapeKind shape = ShapeKind::Circle;
  float dx = 0.4f;
  float dy = 0.4f;
  bool horizontal = true;
};

struct EditorOpResult {
  bool ok = false;
  bool changed = false;
  std::vector<std::uint32_t> createdIds;
  std::string error;
  bool removedInternalWelds = false;
};

}  // namespace physim
