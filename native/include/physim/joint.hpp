#pragma once

#include "physim/types.hpp"

#include <cstdint>

namespace physim {

enum class JointKind : std::uint8_t {
  Revolute = 0,
  Weld = 1,
  Distance = 2,
  Prismatic = 3,
  Wheel = 4,
};

struct JointRecord {
  std::uint32_t id = 0;
  JointKind kind = JointKind::Revolute;
  std::uint32_t bodyA = 0;
  std::uint32_t bodyB = 0;
  bool collideConnected = false;
  Vec2 localAnchorA{};
  Vec2 localAnchorB{};
  float localAngleA = 0.0f;
  float localAngleB = 0.0f;
  bool enableLimit = false;
  bool enableMotor = false;
  bool enableSpring = false;
  float restLength = 1.0f;
  float lowerLimit = 0.0f;
  float upperLimit = 0.0f;
  float motorSpeed = 0.0f;
  float maxMotorForce = 0.0f;
  float hertz = 0.0f;
  float dampingRatio = 0.0f;
  float linearHertz = 0.0f;
  float linearDampingRatio = 0.0f;
  float angularHertz = 0.0f;
  float angularDampingRatio = 0.0f;
  float target = 0.0f;
};

struct JointCreateDesc {
  JointKind kind = JointKind::Revolute;
  std::uint32_t bodyA = 0;
  std::uint32_t bodyB = 0;
  float anchorAx = 0.0f;
  float anchorAy = 0.0f;
  float anchorBx = 0.0f;
  float anchorBy = 0.0f;
  float axisX = 1.0f;
  float axisY = 0.0f;
  bool collideConnected = false;
};

struct JointPatch {
  bool hasCollideConnected = false;
  bool hasEnableLimit = false;
  bool hasEnableMotor = false;
  bool hasEnableSpring = false;
  bool hasRestLength = false;
  bool hasLowerLimit = false;
  bool hasUpperLimit = false;
  bool hasMotorSpeed = false;
  bool hasMaxMotorForce = false;
  bool hasHertz = false;
  bool hasDampingRatio = false;
  bool hasLinearHertz = false;
  bool hasLinearDampingRatio = false;
  bool hasAngularHertz = false;
  bool hasAngularDampingRatio = false;
  bool hasTarget = false;
  bool collideConnected = false;
  bool enableLimit = false;
  bool enableMotor = false;
  bool enableSpring = false;
  float restLength = 1.0f;
  float lowerLimit = 0.0f;
  float upperLimit = 0.0f;
  float motorSpeed = 0.0f;
  float maxMotorForce = 0.0f;
  float hertz = 0.0f;
  float dampingRatio = 0.0f;
  float linearHertz = 0.0f;
  float linearDampingRatio = 0.0f;
  float angularHertz = 0.0f;
  float angularDampingRatio = 0.0f;
  float target = 0.0f;
};

struct JointPropertyUpdate {
  std::uint32_t id = 0;
  JointRecord joint{};
};

inline bool jointKindValid(JointKind kind) {
  return kind == JointKind::Revolute || kind == JointKind::Weld || kind == JointKind::Distance || kind == JointKind::Prismatic ||
         kind == JointKind::Wheel;
}

}  // namespace physim
