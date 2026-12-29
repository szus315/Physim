#include "physim/physics_world.hpp"

#include "physics_world_impl.hpp"

#include <box2d/box2d.h>
#include <box2d/math_functions.h>

#include <algorithm>
#include <cmath>

namespace physim {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kRevoluteLimit = 0.99f * kPi;

bool finite(float value) {
  return std::isfinite(value);
}

bool finiteVec(const Vec2& value) {
  return finite(value.x) && finite(value.y);
}

float length2(float x, float y) {
  return std::hypot(x, y);
}

void applyDefaults(JointRecord& record) {
  switch (record.kind) {
    case JointKind::Revolute:
      record.enableLimit = false;
      record.enableMotor = false;
      record.enableSpring = false;
      record.brake = false;
      record.lowerLimit = -0.25f * kPi;
      record.upperLimit = 0.25f * kPi;
      record.motorSpeed = kDefaultRevoluteMotorSpeed;
      record.maxMotorForce = 100.0f;
      record.hertz = 2.0f;
      record.dampingRatio = 0.5f;
      record.target = 0.0f;
      break;
    case JointKind::Weld:
      record.linearHertz = 0.0f;
      record.linearDampingRatio = 1.0f;
      record.angularHertz = 0.0f;
      record.angularDampingRatio = 1.0f;
      break;
    case JointKind::Distance:
      record.enableSpring = true;
      record.enableLimit = false;
      record.enableMotor = false;
      record.restLength = std::max(record.restLength, 0.05f);
      record.lowerLimit = record.restLength * 0.5f;
      record.upperLimit = record.restLength * 1.5f;
      record.motorSpeed = 0.0f;
      record.maxMotorForce = 100.0f;
      record.hertz = 4.0f;
      record.dampingRatio = 0.5f;
      record.lowerSpringForce = -kUnlimitedSpringForce;
      record.upperSpringForce = kUnlimitedSpringForce;
      break;
    case JointKind::Prismatic:
      record.enableLimit = false;
      record.enableMotor = false;
      record.enableSpring = false;
      record.lowerLimit = -1.0f;
      record.upperLimit = 1.0f;
      record.motorSpeed = 0.0f;
      record.maxMotorForce = 100.0f;
      record.hertz = 2.0f;
      record.dampingRatio = 0.5f;
      record.target = 0.0f;
      break;
    case JointKind::Wheel:
      record.enableSpring = true;
      record.enableLimit = false;
      record.enableMotor = false;
      record.brake = false;
      record.lowerLimit = -0.5f;
      record.upperLimit = 0.5f;
      record.motorSpeed = kDefaultRevoluteMotorSpeed;
      record.maxMotorForce = 50.0f;
      record.hertz = 1.0f;
      record.dampingRatio = 0.7f;
      break;
  }
}

bool jointRecordValid(const JointRecord& record) {
  if (record.id == 0 || !jointKindValid(record.kind)) {
    return false;
  }
  if (record.bodyA == record.bodyB) {
    return false;
  }
  if (!finiteVec(record.localAnchorA) || !finiteVec(record.localAnchorB) || !finite(record.localAngleA) || !finite(record.localAngleB)) {
    return false;
  }
  if (!finite(record.restLength) || !finite(record.lowerLimit) || !finite(record.upperLimit) || !finite(record.motorSpeed) ||
      !finite(record.maxMotorForce) || !finite(record.hertz) || !finite(record.dampingRatio) || !finite(record.linearHertz) ||
      !finite(record.linearDampingRatio) || !finite(record.angularHertz) || !finite(record.angularDampingRatio) || !finite(record.target) ||
      !finite(record.lowerSpringForce) || !finite(record.upperSpringForce) || !finite(record.displayWidth)) {
    return false;
  }
  if (record.displayWidth < 0.4f || record.displayWidth > 8.0f || record.lowerSpringForce > record.upperSpringForce) {
    return false;
  }
  if (record.maxMotorForce < 0.0f || record.hertz < 0.0f || record.dampingRatio < 0.0f || record.linearHertz < 0.0f ||
      record.linearDampingRatio < 0.0f || record.angularHertz < 0.0f || record.angularDampingRatio < 0.0f) {
    return false;
  }
  if (record.lowerLimit > record.upperLimit) {
    return false;
  }
  if (record.kind == JointKind::Revolute && (record.lowerLimit < -kRevoluteLimit - 1.0e-4f || record.upperLimit > kRevoluteLimit + 1.0e-4f)) {
    return false;
  }
  if (record.kind == JointKind::Distance && record.restLength < 0.05f) {
    return false;
  }
  if ((record.kind == JointKind::Distance || record.kind == JointKind::Prismatic || record.kind == JointKind::Wheel) &&
      record.lowerLimit > record.upperLimit) {
    return false;
  }
  return true;
}

b2Transform makeFrame(const Vec2& anchor, float angle) {
  b2Transform frame{};
  frame.p = {anchor.x, anchor.y};
  frame.q = b2MakeRot(angle);
  return frame;
}

void fillBase(b2JointDef& def, b2BodyId bodyA, b2BodyId bodyB, const JointRecord& record) {
  def.bodyIdA = bodyA;
  def.bodyIdB = bodyB;
  def.localFrameA = makeFrame(record.localAnchorA, record.localAngleA);
  def.localFrameB = makeFrame(record.localAnchorB, record.localAngleB);
  def.collideConnected = record.collideConnected;
}

void wakePair(b2BodyId bodyA, b2BodyId bodyB) {
  if (b2Body_IsValid(bodyA)) {
    b2Body_SetAwake(bodyA, true);
  }
  if (b2Body_IsValid(bodyB)) {
    b2Body_SetAwake(bodyB, true);
  }
}

}  // namespace

void PhysicsWorld::ensureGround() {
  if (B2_IS_NULL(impl_->worldId)) {
    impl_->groundBodyId = b2_nullBodyId;
    return;
  }
  if (B2_IS_NON_NULL(impl_->groundBodyId) && b2Body_IsValid(impl_->groundBodyId)) {
    return;
  }
  b2BodyDef bodyDef = b2DefaultBodyDef();
  bodyDef.type = b2_staticBody;
  bodyDef.position = {0.0f, 0.0f};
  impl_->groundBodyId = b2CreateBody(impl_->worldId, &bodyDef);
}

void PhysicsWorld::clearJoints() {
  if (impl_) {
    for (b2JointId jointId : impl_->jointHandles) {
      if (b2Joint_IsValid(jointId)) {
        b2DestroyJoint(jointId);
      }
    }
    impl_->jointHandles.clear();
    impl_->jointIndex.clear();
  }
  joints_.clear();
}

void PhysicsWorld::rebuildJointIndex() {
  impl_->jointIndex.clear();
  for (std::size_t i = 0; i < joints_.size(); ++i) {
    impl_->jointIndex[joints_[i].id] = i;
  }
}

void PhysicsWorld::syncNextJointId() {
  std::uint32_t maxId = 0;
  for (const JointRecord& joint : joints_) {
    maxId = std::max(maxId, joint.id);
  }
  nextJointId_ = maxId == 0xffffffffu ? 0 : maxId + 1;
}

std::uint32_t PhysicsWorld::allocateJointId() {
  if (nextJointId_ == 0) {
    return 0;
  }
  const std::uint32_t id = nextJointId_;
  nextJointId_ = id == 0xffffffffu ? 0 : id + 1;
  return id;
}

std::uint32_t PhysicsWorld::nextJointId() const {
  return nextJointId_;
}

const JointRecord* PhysicsWorld::findJoint(std::uint32_t id) const {
  const auto it = impl_->jointIndex.find(id);
  if (it == impl_->jointIndex.end() || it->second >= joints_.size()) {
    return nullptr;
  }
  return &joints_[it->second];
}

void PhysicsWorld::dropJointsForBody(std::uint32_t bodyId) {
  std::vector<std::uint32_t> doomed;
  for (const JointRecord& joint : joints_) {
    if (joint.bodyA == bodyId || joint.bodyB == bodyId) {
      doomed.push_back(joint.id);
    }
  }
  for (std::uint32_t id : doomed) {
    destroyJoint(id);
  }
}

bool PhysicsWorld::destroyJoint(std::uint32_t id) {
  const auto it = impl_->jointIndex.find(id);
  if (it == impl_->jointIndex.end() || it->second >= joints_.size()) {
    return false;
  }
  const std::size_t index = it->second;
  if (index < impl_->jointHandles.size() && b2Joint_IsValid(impl_->jointHandles[index])) {
    b2DestroyJoint(impl_->jointHandles[index]);
  }
  impl_->jointHandles.erase(impl_->jointHandles.begin() + static_cast<std::ptrdiff_t>(index));
  joints_.erase(joints_.begin() + static_cast<std::ptrdiff_t>(index));
  rebuildJointIndex();
  return true;
}

namespace {

b2BodyId resolveBodyHandle(b2BodyId groundBodyId,
                           const std::vector<b2BodyId>& bodies,
                           const std::unordered_map<std::uint32_t, std::size_t>& idToIndex,
                           std::uint32_t id) {
  if (id == 0) {
    return groundBodyId;
  }
  const auto it = idToIndex.find(id);
  if (it == idToIndex.end() || it->second >= bodies.size()) {
    return b2_nullBodyId;
  }
  return bodies[it->second];
}

}  // namespace

bool PhysicsWorld::createNativeJoint(const JointRecord& record) {
  b2JointId jointId = b2_nullJointId;
  if (B2_IS_NULL(impl_->worldId) || !jointRecordValid(record)) {
    return false;
  }
  if (record.bodyA != 0 && impl_->idToIndex.find(record.bodyA) == impl_->idToIndex.end()) {
    return false;
  }
  if (record.bodyB != 0 && impl_->idToIndex.find(record.bodyB) == impl_->idToIndex.end()) {
    return false;
  }
  if (record.bodyA == 0 && record.bodyB == 0) {
    return false;
  }
  if (record.bodyA == 0 || record.bodyB == 0) {
    if (B2_IS_NULL(impl_->groundBodyId) || !b2Body_IsValid(impl_->groundBodyId)) {
      return false;
    }
  }
  const b2BodyId bodyA = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, record.bodyA);
  const b2BodyId bodyB = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, record.bodyB);
  if (B2_IS_NULL(bodyA) || B2_IS_NULL(bodyB) || !b2Body_IsValid(bodyA) || !b2Body_IsValid(bodyB)) {
    return false;
  }

  switch (record.kind) {
    case JointKind::Revolute: {
      b2RevoluteJointDef def = b2DefaultRevoluteJointDef();
      fillBase(def.base, bodyA, bodyB, record);
      def.enableLimit = record.enableLimit;
      def.lowerAngle = record.lowerLimit;
      def.upperAngle = record.upperLimit;
      def.enableMotor = record.brake || record.enableMotor;
      def.motorSpeed = record.brake ? 0.0f : record.motorSpeed;
      def.maxMotorTorque = record.maxMotorForce;
      def.enableSpring = record.enableSpring;
      def.hertz = record.hertz;
      def.dampingRatio = record.dampingRatio;
      def.targetAngle = record.target;
      jointId = b2CreateRevoluteJoint(impl_->worldId, &def);
      break;
    }
    case JointKind::Weld: {
      b2WeldJointDef def = b2DefaultWeldJointDef();
      fillBase(def.base, bodyA, bodyB, record);
      def.linearHertz = record.linearHertz;
      def.linearDampingRatio = record.linearDampingRatio;
      def.angularHertz = record.angularHertz;
      def.angularDampingRatio = record.angularDampingRatio;
      jointId = b2CreateWeldJoint(impl_->worldId, &def);
      break;
    }
    case JointKind::Distance: {
      b2DistanceJointDef def = b2DefaultDistanceJointDef();
      fillBase(def.base, bodyA, bodyB, record);
      def.length = record.restLength;
      def.enableSpring = record.enableSpring;
      def.lowerSpringForce = record.lowerSpringForce;
      def.upperSpringForce = record.upperSpringForce;
      def.hertz = record.hertz;
      def.dampingRatio = record.dampingRatio;
      def.enableLimit = record.enableLimit;
      def.minLength = std::max(0.05f, record.lowerLimit);
      def.maxLength = std::max(def.minLength, record.upperLimit);
      def.enableMotor = record.enableMotor;
      def.motorSpeed = record.motorSpeed;
      def.maxMotorForce = record.maxMotorForce;
      jointId = b2CreateDistanceJoint(impl_->worldId, &def);
      break;
    }
    case JointKind::Prismatic: {
      b2PrismaticJointDef def = b2DefaultPrismaticJointDef();
      fillBase(def.base, bodyA, bodyB, record);
      def.enableSpring = record.enableSpring;
      def.hertz = record.hertz;
      def.dampingRatio = record.dampingRatio;
      def.targetTranslation = record.target;
      def.enableLimit = record.enableLimit;
      def.lowerTranslation = record.lowerLimit;
      def.upperTranslation = record.upperLimit;
      def.enableMotor = record.enableMotor;
      def.motorSpeed = record.motorSpeed;
      def.maxMotorForce = record.maxMotorForce;
      jointId = b2CreatePrismaticJoint(impl_->worldId, &def);
      break;
    }
    case JointKind::Wheel: {
      b2WheelJointDef def = b2DefaultWheelJointDef();
      fillBase(def.base, bodyA, bodyB, record);
      def.enableSpring = record.enableSpring;
      def.hertz = record.hertz;
      def.dampingRatio = record.dampingRatio;
      def.enableLimit = record.enableLimit;
      def.lowerTranslation = record.lowerLimit;
      def.upperTranslation = record.upperLimit;
      def.enableMotor = record.brake || record.enableMotor;
      def.motorSpeed = record.brake ? 0.0f : record.motorSpeed;
      def.maxMotorTorque = record.maxMotorForce;
      jointId = b2CreateWheelJoint(impl_->worldId, &def);
      break;
    }
  }
  if (!b2Joint_IsValid(jointId)) {
    return false;
  }
  impl_->jointHandles.push_back(jointId);
  return true;
}

bool PhysicsWorld::syncNativeJoint(const JointRecord& record) {
  const auto it = impl_->jointIndex.find(record.id);
  if (it == impl_->jointIndex.end() || it->second >= impl_->jointHandles.size()) {
    return false;
  }
  const b2JointId jointId = impl_->jointHandles[it->second];
  if (!b2Joint_IsValid(jointId)) {
    return false;
  }
  b2Joint_SetCollideConnected(jointId, record.collideConnected);
  switch (record.kind) {
    case JointKind::Revolute:
      b2RevoluteJoint_EnableLimit(jointId, record.enableLimit);
      b2RevoluteJoint_SetLimits(jointId, record.lowerLimit, record.upperLimit);
      b2RevoluteJoint_EnableMotor(jointId, record.brake || record.enableMotor);
      b2RevoluteJoint_SetTargetMotorSpeed(jointId, record.brake ? 0.0f : record.motorSpeed);
      b2RevoluteJoint_SetMaxMotorTorque(jointId, record.maxMotorForce);
      b2RevoluteJoint_EnableSpring(jointId, record.enableSpring);
      b2RevoluteJoint_SetSpringHertz(jointId, record.hertz);
      b2RevoluteJoint_SetSpringDampingRatio(jointId, record.dampingRatio);
      b2RevoluteJoint_SetTargetAngle(jointId, record.target);
      break;
    case JointKind::Weld:
      b2WeldJoint_SetLinearHertz(jointId, record.linearHertz);
      b2WeldJoint_SetLinearDampingRatio(jointId, record.linearDampingRatio);
      b2WeldJoint_SetAngularHertz(jointId, record.angularHertz);
      b2WeldJoint_SetAngularDampingRatio(jointId, record.angularDampingRatio);
      break;
    case JointKind::Distance:
      b2DistanceJoint_SetRestLength(jointId, record.restLength);
      b2DistanceJoint_EnableSpring(jointId, record.enableSpring);
      b2DistanceJoint_SetSpringForceRange(jointId, record.lowerSpringForce, record.upperSpringForce);
      b2DistanceJoint_SetSpringHertz(jointId, record.hertz);
      b2DistanceJoint_SetSpringDampingRatio(jointId, record.dampingRatio);
      b2DistanceJoint_EnableLimit(jointId, record.enableLimit);
      b2DistanceJoint_SetLimits(jointId, record.lowerLimit, record.upperLimit);
      b2DistanceJoint_EnableMotor(jointId, record.enableMotor);
      b2DistanceJoint_SetTargetMotorSpeed(jointId, record.motorSpeed);
      b2DistanceJoint_SetMaxMotorForce(jointId, record.maxMotorForce);
      break;
    case JointKind::Prismatic:
      b2PrismaticJoint_EnableSpring(jointId, record.enableSpring);
      b2PrismaticJoint_SetSpringHertz(jointId, record.hertz);
      b2PrismaticJoint_SetSpringDampingRatio(jointId, record.dampingRatio);
      b2PrismaticJoint_SetTargetTranslation(jointId, record.target);
      b2PrismaticJoint_EnableLimit(jointId, record.enableLimit);
      b2PrismaticJoint_SetLimits(jointId, record.lowerLimit, record.upperLimit);
      b2PrismaticJoint_EnableMotor(jointId, record.enableMotor);
      b2PrismaticJoint_SetTargetMotorSpeed(jointId, record.motorSpeed);
      b2PrismaticJoint_SetMaxMotorForce(jointId, record.maxMotorForce);
      break;
    case JointKind::Wheel:
      b2WheelJoint_EnableSpring(jointId, record.enableSpring);
      b2WheelJoint_SetSpringHertz(jointId, record.hertz);
      b2WheelJoint_SetSpringDampingRatio(jointId, record.dampingRatio);
      b2WheelJoint_EnableLimit(jointId, record.enableLimit);
      b2WheelJoint_SetLimits(jointId, record.lowerLimit, record.upperLimit);
      b2WheelJoint_EnableMotor(jointId, record.brake || record.enableMotor);
      b2WheelJoint_SetTargetMotorSpeed(jointId, record.brake ? 0.0f : record.motorSpeed);
      b2WheelJoint_SetMaxMotorTorque(jointId, record.maxMotorForce);
      break;
  }
  return true;
}

float PhysicsWorld::distanceEffectiveMass(const JointRecord& record) const {
  if (record.kind != JointKind::Distance) {
    return 0.0f;
  }
  const b2BodyId bodyA = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, record.bodyA);
  const b2BodyId bodyB = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, record.bodyB);
  if (B2_IS_NULL(bodyA) || B2_IS_NULL(bodyB) || !b2Body_IsValid(bodyA) || !b2Body_IsValid(bodyB)) {
    return 0.0f;
  }
  const b2Vec2 worldA = b2Body_GetWorldPoint(bodyA, {record.localAnchorA.x, record.localAnchorA.y});
  const b2Vec2 worldB = b2Body_GetWorldPoint(bodyB, {record.localAnchorB.x, record.localAnchorB.y});
  const float dx = worldB.x - worldA.x;
  const float dy = worldB.y - worldA.y;
  const float length = std::hypot(dx, dy);
  if (!(length > 1.0e-5f)) {
    return 0.0f;
  }
  const float nx = dx / length;
  const float ny = dy / length;
  float invMass = 0.0f;
  auto addBody = [&](b2BodyId bodyId, b2Vec2 worldAnchor) {
    if (b2Body_GetType(bodyId) != b2_dynamicBody) {
      return true;
    }
    const float mass = b2Body_GetMass(bodyId);
    const float inertia = b2Body_GetRotationalInertia(bodyId);
    if (!(mass > 0.0f) || !std::isfinite(mass) || !(inertia > 0.0f) || !std::isfinite(inertia)) {
      return false;
    }
    const b2Pos center = b2Body_GetWorldCenter(bodyId);
    const float rx = worldAnchor.x - static_cast<float>(center.x);
    const float ry = worldAnchor.y - static_cast<float>(center.y);
    const float cross = rx * ny - ry * nx;
    invMass += 1.0f / mass + (cross * cross) / inertia;
    return true;
  };
  if (!addBody(bodyA, worldA) || !addBody(bodyB, worldB) || !(invMass > 1.0e-8f)) {
    return 0.0f;
  }
  return 1.0f / invMass;
}

bool PhysicsWorld::applyJointPatch(JointRecord& record, const JointPatch& patch, bool& changed) {
  changed = false;
  if (jointPatchEmpty(patch)) {
    return true;
  }
  JointRecord next = record;
  auto takeBool = [](bool has, bool value, bool& dest) {
    if (has) {
      dest = value;
    }
  };
  auto takeFloat = [](bool has, float value, float& dest) -> bool {
    if (!has) {
      return true;
    }
    if (!std::isfinite(value)) {
      return false;
    }
    dest = value;
    return true;
  };

  takeBool(patch.hasCollideConnected, patch.collideConnected, next.collideConnected);
  if (patch.hasColor) {
    next.color = patch.color;
  }
  if (!takeFloat(patch.hasDisplayWidth, patch.displayWidth, next.displayWidth)) {
    return false;
  }

  const bool physicsPatch = patch.hasEnableLimit || patch.hasEnableMotor || patch.hasEnableSpring || patch.hasBrake || patch.hasRestLength ||
                            patch.hasLowerLimit || patch.hasUpperLimit || patch.hasMotorSpeed || patch.hasMaxMotorForce || patch.hasHertz ||
                            patch.hasDampingRatio || patch.hasLinearHertz || patch.hasLinearDampingRatio || patch.hasAngularHertz ||
                            patch.hasAngularDampingRatio || patch.hasTarget || patch.hasLowerSpringForce || patch.hasUpperSpringForce ||
                            patch.hasStiffnessNm;

  if (physicsPatch) {
    switch (record.kind) {
      case JointKind::Revolute:
      case JointKind::Wheel:
      case JointKind::Prismatic:
        takeBool(patch.hasEnableLimit, patch.enableLimit, next.enableLimit);
        takeBool(patch.hasEnableMotor, patch.enableMotor, next.enableMotor);
        takeBool(patch.hasEnableSpring, patch.enableSpring, next.enableSpring);
        if (record.kind != JointKind::Prismatic) {
          takeBool(patch.hasBrake, patch.brake, next.brake);
        } else if (patch.hasBrake) {
          return false;
        }
        if (!takeFloat(patch.hasLowerLimit, patch.lowerLimit, next.lowerLimit) || !takeFloat(patch.hasUpperLimit, patch.upperLimit, next.upperLimit) ||
            !takeFloat(patch.hasMotorSpeed, patch.motorSpeed, next.motorSpeed) || !takeFloat(patch.hasMaxMotorForce, patch.maxMotorForce, next.maxMotorForce) ||
            !takeFloat(patch.hasHertz, patch.hertz, next.hertz) || !takeFloat(patch.hasDampingRatio, patch.dampingRatio, next.dampingRatio) ||
            !takeFloat(patch.hasTarget, patch.target, next.target)) {
          return false;
        }
        if (patch.hasRestLength || patch.hasLinearHertz || patch.hasLinearDampingRatio || patch.hasAngularHertz || patch.hasAngularDampingRatio ||
            patch.hasLowerSpringForce || patch.hasUpperSpringForce || patch.hasStiffnessNm) {
          return false;
        }
        break;
      case JointKind::Weld:
        if (patch.hasEnableLimit || patch.hasEnableMotor || patch.hasEnableSpring || patch.hasBrake || patch.hasRestLength || patch.hasLowerLimit ||
            patch.hasUpperLimit || patch.hasMotorSpeed || patch.hasMaxMotorForce || patch.hasHertz || patch.hasDampingRatio || patch.hasTarget ||
            patch.hasLowerSpringForce || patch.hasUpperSpringForce || patch.hasStiffnessNm) {
          return false;
        }
        if (!takeFloat(patch.hasLinearHertz, patch.linearHertz, next.linearHertz) ||
            !takeFloat(patch.hasLinearDampingRatio, patch.linearDampingRatio, next.linearDampingRatio) ||
            !takeFloat(patch.hasAngularHertz, patch.angularHertz, next.angularHertz) ||
            !takeFloat(patch.hasAngularDampingRatio, patch.angularDampingRatio, next.angularDampingRatio)) {
          return false;
        }
        break;
      case JointKind::Distance:
        takeBool(patch.hasEnableLimit, patch.enableLimit, next.enableLimit);
        takeBool(patch.hasEnableMotor, patch.enableMotor, next.enableMotor);
        takeBool(patch.hasEnableSpring, patch.enableSpring, next.enableSpring);
        if (patch.hasBrake || patch.hasLinearHertz || patch.hasLinearDampingRatio || patch.hasAngularHertz || patch.hasAngularDampingRatio ||
            patch.hasTarget) {
          return false;
        }
        if (!takeFloat(patch.hasRestLength, patch.restLength, next.restLength) || !takeFloat(patch.hasLowerLimit, patch.lowerLimit, next.lowerLimit) ||
            !takeFloat(patch.hasUpperLimit, patch.upperLimit, next.upperLimit) || !takeFloat(patch.hasMotorSpeed, patch.motorSpeed, next.motorSpeed) ||
            !takeFloat(patch.hasMaxMotorForce, patch.maxMotorForce, next.maxMotorForce) || !takeFloat(patch.hasHertz, patch.hertz, next.hertz) ||
            !takeFloat(patch.hasDampingRatio, patch.dampingRatio, next.dampingRatio) ||
            !takeFloat(patch.hasLowerSpringForce, patch.lowerSpringForce, next.lowerSpringForce) ||
            !takeFloat(patch.hasUpperSpringForce, patch.upperSpringForce, next.upperSpringForce)) {
          return false;
        }
        if (patch.hasRestLength) {
          next.restLength = std::max(0.05f, next.restLength);
        }
        if (patch.hasLowerLimit || patch.hasUpperLimit) {
          next.lowerLimit = std::max(0.05f, next.lowerLimit);
          next.upperLimit = std::max(next.lowerLimit, next.upperLimit);
        }
        if (patch.hasStiffnessNm) {
          if (!std::isfinite(patch.stiffnessNm) || patch.stiffnessNm < 0.0f) {
            return false;
          }
          const float meff = distanceEffectiveMass(record);
          if (!(meff > 0.0f)) {
            return false;
          }
          next.hertz = std::sqrt(patch.stiffnessNm / meff) / (2.0f * kPi);
        }
        break;
    }
  }

  if (!jointRecordValid(next)) {
    return false;
  }
  const bool same =
      next.collideConnected == record.collideConnected && next.enableLimit == record.enableLimit && next.enableMotor == record.enableMotor &&
      next.enableSpring == record.enableSpring && next.brake == record.brake && next.restLength == record.restLength &&
      next.lowerLimit == record.lowerLimit && next.upperLimit == record.upperLimit && next.motorSpeed == record.motorSpeed &&
      next.maxMotorForce == record.maxMotorForce && next.hertz == record.hertz && next.dampingRatio == record.dampingRatio &&
      next.linearHertz == record.linearHertz && next.linearDampingRatio == record.linearDampingRatio && next.angularHertz == record.angularHertz &&
      next.angularDampingRatio == record.angularDampingRatio && next.target == record.target && next.lowerSpringForce == record.lowerSpringForce &&
      next.upperSpringForce == record.upperSpringForce && next.color.r == record.color.r && next.color.g == record.color.g &&
      next.color.b == record.color.b && next.displayWidth == record.displayWidth;
  if (same) {
    return true;
  }
  if (!syncNativeJoint(next)) {
    return false;
  }
  record = next;
  changed = true;
  return true;
}

std::uint32_t PhysicsWorld::restoreJoint(const JointRecord& incoming) {
  JointRecord record = incoming;
  if (record.id == 0) {
    record.id = allocateJointId();
  } else if (findJoint(record.id) != nullptr) {
    return 0;
  } else if (nextJointId_ != 0 && record.id >= nextJointId_) {
    nextJointId_ = record.id == 0xffffffffu ? 0 : record.id + 1;
  }
  if (record.id == 0) {
    return 0;
  }
  ensureGround();
  if (!createNativeJoint(record)) {
    return 0;
  }
  joints_.push_back(record);
  impl_->jointIndex[record.id] = joints_.size() - 1;
  return record.id;
}

std::uint32_t PhysicsWorld::createJoint(const JointCreateDesc& desc) {
  if (!jointKindValid(desc.kind) || desc.bodyA == desc.bodyB || (desc.bodyA == 0 && desc.bodyB == 0)) {
    return 0;
  }
  if (!finite(desc.anchorAx) || !finite(desc.anchorAy) || !finite(desc.anchorBx) || !finite(desc.anchorBy) || !finite(desc.axisX) ||
      !finite(desc.axisY)) {
    return 0;
  }
  if (desc.bodyA != 0 && impl_->idToIndex.find(desc.bodyA) == impl_->idToIndex.end()) {
    return 0;
  }
  if (desc.bodyB != 0 && impl_->idToIndex.find(desc.bodyB) == impl_->idToIndex.end()) {
    return 0;
  }
  ensureGround();
  const b2BodyId bodyA = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, desc.bodyA);
  const b2BodyId bodyB = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, desc.bodyB);
  if (B2_IS_NULL(bodyA) || B2_IS_NULL(bodyB) || !b2Body_IsValid(bodyA) || !b2Body_IsValid(bodyB)) {
    return 0;
  }

  JointRecord record;
  record.kind = desc.kind;
  record.bodyA = desc.bodyA;
  record.bodyB = desc.bodyB;
  record.collideConnected = desc.collideConnected;
  const b2Vec2 localA = b2Body_GetLocalPoint(bodyA, {desc.anchorAx, desc.anchorAy});
  const b2Vec2 localB = b2Body_GetLocalPoint(bodyB, {desc.anchorBx, desc.anchorBy});
  record.localAnchorA = {localA.x, localA.y};
  record.localAnchorB = {localB.x, localB.y};
  const float angleA = b2Rot_GetAngle(b2Body_GetRotation(bodyA));
  const float angleB = b2Rot_GetAngle(b2Body_GetRotation(bodyB));
  float axisX = desc.axisX;
  float axisY = desc.axisY;
  if (length2(axisX, axisY) < 1.0e-5f) {
    axisX = 1.0f;
    axisY = 0.0f;
  } else {
    const float inv = 1.0f / length2(axisX, axisY);
    axisX *= inv;
    axisY *= inv;
  }
  const float axisAngle = std::atan2(axisY, axisX);
  if (desc.kind == JointKind::Prismatic || desc.kind == JointKind::Wheel) {
    record.localAngleA = axisAngle - angleA;
    record.localAngleB = axisAngle - angleB;
  } else if (desc.kind == JointKind::Weld) {
    record.localAngleA = 0.0f;
    record.localAngleB = angleA - angleB;
  } else {
    record.localAngleA = 0.0f;
    record.localAngleB = 0.0f;
  }
  record.restLength = std::max(0.05f, length2(desc.anchorBx - desc.anchorAx, desc.anchorBy - desc.anchorAy));
  applyDefaults(record);
  record.color = {kDefaultJointColorR, kDefaultJointColorG, kDefaultJointColorB};
  record.displayWidth = kDefaultJointDisplayWidth;
  if (desc.kind == JointKind::Distance) {
    record.lowerLimit = record.restLength * 0.5f;
    record.upperLimit = record.restLength * 1.5f;
  }
  return restoreJoint(record);
}

bool PhysicsWorld::setJointProperties(std::uint32_t id, const JointPatch& patch, bool& changed) {
  changed = false;
  const auto it = impl_->jointIndex.find(id);
  if (it == impl_->jointIndex.end() || it->second >= joints_.size() || it->second >= impl_->jointHandles.size()) {
    return false;
  }
  JointRecord& record = joints_[it->second];
  const JointRecord before = record;
  if (!applyJointPatch(record, patch, changed)) {
    record = before;
    changed = false;
    return false;
  }
  const bool visualOnly = !patch.hasCollideConnected && !patch.hasEnableLimit && !patch.hasEnableMotor && !patch.hasEnableSpring && !patch.hasBrake &&
                          !patch.hasRestLength && !patch.hasLowerLimit && !patch.hasUpperLimit && !patch.hasMotorSpeed && !patch.hasMaxMotorForce &&
                          !patch.hasHertz && !patch.hasDampingRatio && !patch.hasLinearHertz && !patch.hasLinearDampingRatio && !patch.hasAngularHertz &&
                          !patch.hasAngularDampingRatio && !patch.hasTarget && !patch.hasLowerSpringForce && !patch.hasUpperSpringForce &&
                          !patch.hasStiffnessNm;
  if (changed && !visualOnly) {
    const b2BodyId bodyA = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, record.bodyA);
    const b2BodyId bodyB = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, record.bodyB);
    wakePair(bodyA, bodyB);
  }
  return true;
}

}  // namespace physim
