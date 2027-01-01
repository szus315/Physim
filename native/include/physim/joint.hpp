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
  Coupling = 5,
  Belt = 6,
};

inline constexpr float kDefaultRevoluteMotorSpeed = 3.14159265358979323846f;  // 30 rpm
inline constexpr float kUnlimitedSpringForce = 1.0e30f;
inline constexpr std::uint8_t kDefaultJointColorR = 215;
inline constexpr std::uint8_t kDefaultJointColorG = 231;
inline constexpr std::uint8_t kDefaultJointColorB = 247;
inline constexpr float kDefaultJointDisplayWidth = 1.6f;
inline constexpr float kDefaultTransmissionLimit = 100.0f;

struct JointRecord {
  std::uint32_t id = 0;
  JointKind kind = JointKind::Revolute;
  std::uint32_t bodyA = 0;
  std::uint32_t bodyB = 0;
  std::uint32_t figureA = 0;
  std::uint32_t figureB = 0;
  bool collideConnected = false;
  Vec2 localAnchorA{};
  Vec2 localAnchorB{};
  float localAngleA = 0.0f;
  float localAngleB = 0.0f;
  bool enableLimit = false;
  bool enableMotor = false;
  bool enableSpring = false;
  bool brake = false;
  bool rigidSync = false;
  bool phaseStored = false;
  double phaseA = 0.0;
  double phaseB = 0.0;
  double phaseTarget = 0.0;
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
  float lowerSpringForce = -kUnlimitedSpringForce;
  float upperSpringForce = kUnlimitedSpringForce;
  ColorRgb color{kDefaultJointColorR, kDefaultJointColorG, kDefaultJointColorB};
  float displayWidth = kDefaultJointDisplayWidth;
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
  std::uint32_t figureA = 0;
  std::uint32_t figureB = 0;
};

struct JointPatch {
  bool hasCollideConnected = false;
  bool hasEnableLimit = false;
  bool hasEnableMotor = false;
  bool hasEnableSpring = false;
  bool hasBrake = false;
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
  bool hasLowerSpringForce = false;
  bool hasUpperSpringForce = false;
  bool hasStiffnessNm = false;
  bool hasColor = false;
  bool hasDisplayWidth = false;
  bool hasRigidSync = false;
  bool collideConnected = false;
  bool enableLimit = false;
  bool enableMotor = false;
  bool enableSpring = false;
  bool brake = false;
  bool rigidSync = false;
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
  float lowerSpringForce = -kUnlimitedSpringForce;
  float upperSpringForce = kUnlimitedSpringForce;
  float stiffnessNm = 0.0f;
  ColorRgb color{kDefaultJointColorR, kDefaultJointColorG, kDefaultJointColorB};
  float displayWidth = kDefaultJointDisplayWidth;
};

struct JointPropertyUpdate {
  std::uint32_t id = 0;
  JointRecord joint{};
};

inline bool jointKindValid(JointKind kind) {
  return kind == JointKind::Revolute || kind == JointKind::Weld || kind == JointKind::Distance || kind == JointKind::Prismatic ||
         kind == JointKind::Wheel || kind == JointKind::Coupling || kind == JointKind::Belt;
}

inline bool jointIsTransmission(JointKind kind) {
  return kind == JointKind::Coupling || kind == JointKind::Belt;
}

inline bool jointPatchEmpty(const JointPatch& patch) {
  return !patch.hasCollideConnected && !patch.hasEnableLimit && !patch.hasEnableMotor && !patch.hasEnableSpring && !patch.hasBrake &&
         !patch.hasRestLength && !patch.hasLowerLimit && !patch.hasUpperLimit && !patch.hasMotorSpeed && !patch.hasMaxMotorForce &&
         !patch.hasHertz && !patch.hasDampingRatio && !patch.hasLinearHertz && !patch.hasLinearDampingRatio && !patch.hasAngularHertz &&
         !patch.hasAngularDampingRatio && !patch.hasTarget && !patch.hasLowerSpringForce && !patch.hasUpperSpringForce &&
         !patch.hasStiffnessNm && !patch.hasColor && !patch.hasDisplayWidth && !patch.hasRigidSync;
}

}  // namespace physim
