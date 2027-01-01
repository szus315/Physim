#include "physim/physics_world.hpp"

#include "physics_world_impl.hpp"

#include <box2d/box2d.h>
#include <box2d/math_functions.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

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
    case JointKind::Coupling:
    case JointKind::Belt:
      record.enableMotor = true;
      record.maxMotorForce = kDefaultTransmissionLimit;
      record.motorSpeed = 0.0f;
      record.collideConnected = true;
      record.rigidSync = false;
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
  if (jointIsTransmission(record.kind) && (record.bodyA == 0 || record.bodyB == 0)) {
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

float PhysicsWorld::jointMotorTorque(std::uint32_t id) const {
  const auto it = impl_->jointIndex.find(id);
  if (it == impl_->jointIndex.end() || it->second >= joints_.size() || it->second >= impl_->jointHandles.size()) {
    return 0.0f;
  }
  const JointRecord& record = joints_[it->second];
  const b2JointId jointId = impl_->jointHandles[it->second];
  if (!b2Joint_IsValid(jointId)) {
    return 0.0f;
  }
  if (record.kind == JointKind::Revolute) {
    return b2RevoluteJoint_GetCurrentMotorTorque(jointId);
  }
  if (record.kind == JointKind::Wheel) {
    return b2WheelJoint_GetCurrentMotorTorque(jointId);
  }
  return 0.0f;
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
  dropUnusedAngleTracks();
  pruneScriptBindings();
  return true;
}

void PhysicsWorld::destroyJoints(const std::vector<std::uint32_t>& jointIds) {
  if (jointIds.empty()) {
    return;
  }
  std::unordered_set<std::uint32_t> doomed(jointIds.begin(), jointIds.end());
  std::vector<JointRecord> keptJoints;
  std::vector<b2JointId> keptHandles;
  keptJoints.reserve(joints_.size());
  keptHandles.reserve(impl_->jointHandles.size());
  for (std::size_t i = 0; i < joints_.size(); ++i) {
    if (doomed.find(joints_[i].id) != doomed.end()) {
      if (i < impl_->jointHandles.size() && b2Joint_IsValid(impl_->jointHandles[i])) {
        b2DestroyJoint(impl_->jointHandles[i]);
      }
      continue;
    }
    keptJoints.push_back(joints_[i]);
    if (i < impl_->jointHandles.size()) {
      keptHandles.push_back(impl_->jointHandles[i]);
    }
  }
  joints_.swap(keptJoints);
  impl_->jointHandles.swap(keptHandles);
  rebuildJointIndex();
  dropUnusedAngleTracks();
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
    case JointKind::Coupling: {
      if (!transmissionBodiesValid(record)) {
        return false;
      }
      if (record.rigidSync) {
        impl_->jointHandles.push_back(b2_nullJointId);
        return true;
      }
      b2MotorJointDef def = b2DefaultMotorJointDef();
      fillBase(def.base, bodyA, bodyB, record);
      def.linearVelocity = {0.0f, 0.0f};
      def.maxVelocityForce = 0.0f;
      def.angularVelocity = 0.0f;
      def.maxVelocityTorque = record.enableMotor ? record.maxMotorForce : 0.0f;
      def.linearHertz = 0.0f;
      def.linearDampingRatio = 0.0f;
      def.maxSpringForce = 0.0f;
      def.angularHertz = 0.0f;
      def.angularDampingRatio = 0.0f;
      def.maxSpringTorque = 0.0f;
      jointId = b2CreateMotorJoint(impl_->worldId, &def);
      break;
    }
    case JointKind::Belt:
      if (!transmissionBodiesValid(record)) {
        return false;
      }
      impl_->jointHandles.push_back(b2_nullJointId);
      return true;
  }
  if (!b2Joint_IsValid(jointId)) {
    return false;
  }
  impl_->jointHandles.push_back(jointId);
  return true;
}

bool PhysicsWorld::rebuildJointHandle(std::size_t index) {
  if (index >= joints_.size() || index >= impl_->jointHandles.size()) {
    return false;
  }
  if (b2Joint_IsValid(impl_->jointHandles[index])) {
    b2DestroyJoint(impl_->jointHandles[index]);
  }
  impl_->jointHandles[index] = b2_nullJointId;
  const std::size_t before = impl_->jointHandles.size();
  if (!createNativeJoint(joints_[index]) || impl_->jointHandles.size() != before + 1) {
    return false;
  }
  impl_->jointHandles[index] = impl_->jointHandles.back();
  impl_->jointHandles.pop_back();
  return joints_[index].kind == JointKind::Belt || joints_[index].rigidSync || b2Joint_IsValid(impl_->jointHandles[index]);
}

bool PhysicsWorld::syncNativeJoint(const JointRecord& record) {
  const auto it = impl_->jointIndex.find(record.id);
  if (it == impl_->jointIndex.end() || it->second >= impl_->jointHandles.size()) {
    return false;
  }
  const b2JointId jointId = impl_->jointHandles[it->second];
  if (record.kind == JointKind::Belt || (record.kind == JointKind::Coupling && record.rigidSync)) {
    return true;
  }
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
    case JointKind::Coupling:
      b2MotorJoint_SetLinearVelocity(jointId, {0.0f, 0.0f});
      b2MotorJoint_SetMaxVelocityForce(jointId, 0.0f);
      b2MotorJoint_SetAngularVelocity(jointId, 0.0f);
      b2MotorJoint_SetMaxVelocityTorque(jointId, record.enableMotor ? record.maxMotorForce : 0.0f);
      b2MotorJoint_SetLinearHertz(jointId, 0.0f);
      b2MotorJoint_SetLinearDampingRatio(jointId, 0.0f);
      b2MotorJoint_SetMaxSpringForce(jointId, 0.0f);
      b2MotorJoint_SetAngularHertz(jointId, 0.0f);
      b2MotorJoint_SetAngularDampingRatio(jointId, 0.0f);
      b2MotorJoint_SetMaxSpringTorque(jointId, 0.0f);
      break;
    case JointKind::Belt:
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
                            patch.hasStiffnessNm || patch.hasRigidSync;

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
      case JointKind::Coupling:
      case JointKind::Belt:
        takeBool(patch.hasEnableMotor, patch.enableMotor, next.enableMotor);
        takeBool(patch.hasRigidSync, patch.rigidSync, next.rigidSync);
        if (patch.hasEnableLimit || patch.hasEnableSpring || patch.hasBrake || patch.hasRestLength || patch.hasLowerLimit ||
            patch.hasUpperLimit || patch.hasMotorSpeed || patch.hasHertz || patch.hasDampingRatio || patch.hasLinearHertz ||
            patch.hasLinearDampingRatio || patch.hasAngularHertz || patch.hasAngularDampingRatio || patch.hasTarget ||
            patch.hasLowerSpringForce || patch.hasUpperSpringForce || patch.hasStiffnessNm) {
          return false;
        }
        if (!takeFloat(patch.hasMaxMotorForce, patch.maxMotorForce, next.maxMotorForce)) {
          return false;
        }
        if (next.rigidSync && !rigidTransmissionCompatible(next)) {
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
      next.color.b == record.color.b && next.displayWidth == record.displayWidth && next.rigidSync == record.rigidSync;
  if (same) {
    return true;
  }
  const bool modeChanged = next.rigidSync != record.rigidSync;
  if (modeChanged) {
    record.rigidSync = next.rigidSync;
    if (!rebuildJointHandle(impl_->jointIndex[record.id])) {
      record.rigidSync = !next.rigidSync;
      return false;
    }
  } else if (!syncNativeJoint(next)) {
    return false;
  }
  record = next;
  if (record.rigidSync && modeChanged) {
    recaptureJointPhase(record);
  }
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
  record.figureA = resolveJointFigure(record.bodyA, record.figureA, record.kind);
  record.figureB = resolveJointFigure(record.bodyB, record.figureB, record.kind);
  if ((record.bodyA != 0 && record.figureA == 0) || (record.bodyB != 0 && record.figureB == 0)) {
    return 0;
  }
  ensureGround();
  if (jointIsTransmission(record.kind) && (!transmissionBodiesValid(record) || hasTransmissionPair(record.kind, record.bodyA, record.bodyB))) {
    return 0;
  }
  if (record.rigidSync && !rigidTransmissionCompatible(record)) {
    return 0;
  }
  if (!createNativeJoint(record)) {
    return 0;
  }
  joints_.push_back(record);
  impl_->jointIndex[record.id] = joints_.size() - 1;
  if (jointIsTransmission(record.kind)) {
    JointRecord& stored = joints_.back();
    if (stored.phaseStored) {
      auto seed = [&](std::uint32_t bodyId, double phase) {
        Impl::AngleTrack& track = impl_->angleTracks[bodyId];
        if (track.ready) {
          return;
        }
        track.continuous = phase;
        const auto bodyIt = impl_->idToIndex.find(bodyId);
        if (bodyIt != impl_->idToIndex.end() && bodyIt->second < impl_->bodies.size() && b2Body_IsValid(impl_->bodies[bodyIt->second])) {
          track.wrapped = b2Rot_GetAngle(b2Body_GetRotation(impl_->bodies[bodyIt->second]));
          track.ready = true;
        }
      };
      seed(stored.bodyA, stored.phaseA);
      seed(stored.bodyB, stored.phaseB);
    } else {
      recaptureJointPhase(stored);
    }
  }
  noteEntityCreated(scriptOwnerKindFromJoint(record.kind), record.id);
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
  if (jointIsTransmission(desc.kind)) {
    if (desc.bodyA == 0 || desc.bodyB == 0 || hasTransmissionPair(desc.kind, desc.bodyA, desc.bodyB)) {
      return 0;
    }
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
  record.figureA = desc.figureA;
  record.figureB = desc.figureB;
  record.collideConnected = jointIsTransmission(desc.kind) ? true : desc.collideConnected;
  float anchorAx = desc.anchorAx;
  float anchorAy = desc.anchorAy;
  float anchorBx = desc.anchorBx;
  float anchorBy = desc.anchorBy;
  if (jointIsTransmission(desc.kind)) {
    const Vec2 centerA = bodyGeometricCenter(desc.bodyA);
    const Vec2 centerB = bodyGeometricCenter(desc.bodyB);
    anchorAx = centerA.x;
    anchorAy = centerA.y;
    anchorBx = centerB.x;
    anchorBy = centerB.y;
  }
  const b2Vec2 localA = b2Body_GetLocalPoint(bodyA, {anchorAx, anchorAy});
  const b2Vec2 localB = b2Body_GetLocalPoint(bodyB, {anchorBx, anchorBy});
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
  record.restLength = std::max(0.05f, length2(anchorBx - anchorAx, anchorBy - anchorAy));
  applyDefaults(record);
  record.color = {kDefaultJointColorR, kDefaultJointColorG, kDefaultJointColorB};
  record.displayWidth = kDefaultJointDisplayWidth;
  if (desc.kind == JointKind::Distance) {
    record.lowerLimit = record.restLength * 0.5f;
    record.upperLimit = record.restLength * 1.5f;
  }
  if (jointIsTransmission(desc.kind) && !transmissionBodiesValid(record)) {
    return 0;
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
                          !patch.hasStiffnessNm && !patch.hasRigidSync;
  if (changed && !visualOnly) {
    const b2BodyId bodyA = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, record.bodyA);
    const b2BodyId bodyB = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, record.bodyB);
    wakePair(bodyA, bodyB);
  }
  return true;
}

bool PhysicsWorld::setJointWorldAnchor(std::uint32_t id, bool first, float worldX, float worldY, bool& changed) {
  changed = false;
  if (!std::isfinite(worldX) || !std::isfinite(worldY)) {
    return false;
  }
  const auto it = impl_->jointIndex.find(id);
  if (it == impl_->jointIndex.end() || it->second >= joints_.size() || it->second >= impl_->jointHandles.size()) {
    return false;
  }
  JointRecord& record = joints_[it->second];
  if (record.kind != JointKind::Distance) {
    return false;
  }
  const b2BodyId handle = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, first ? record.bodyA : record.bodyB);
  if (B2_IS_NULL(handle) || !b2Body_IsValid(handle)) {
    return false;
  }
  const b2Vec2 local = b2Body_GetLocalPoint(handle, {worldX, worldY});
  Vec2& anchor = first ? record.localAnchorA : record.localAnchorB;
  if (std::fabs(local.x - anchor.x) < 1.0e-7f && std::fabs(local.y - anchor.y) < 1.0e-7f) {
    return true;
  }
  anchor = {local.x, local.y};
  const b2JointId jointId = impl_->jointHandles[it->second];
  if (record.kind != JointKind::Belt) {
    if (!b2Joint_IsValid(jointId)) {
      return false;
    }
    const b2Transform frame{{anchor.x, anchor.y}, b2MakeRot(first ? record.localAngleA : record.localAngleB)};
    if (first) {
      b2Joint_SetLocalFrameA(jointId, frame);
    } else {
      b2Joint_SetLocalFrameB(jointId, frame);
    }
  }
  const b2BodyId bodyA = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, record.bodyA);
  const b2BodyId bodyB = resolveBodyHandle(impl_->groundBodyId, impl_->bodies, impl_->idToIndex, record.bodyB);
  wakePair(bodyA, bodyB);
  changed = true;
  return true;
}

bool PhysicsWorld::hasTransmissionPair(JointKind kind, std::uint32_t bodyA, std::uint32_t bodyB) const {
  if (!jointIsTransmission(kind)) {
    return false;
  }
  for (const JointRecord& joint : joints_) {
    if (joint.kind != kind) {
      continue;
    }
    if ((joint.bodyA == bodyA && joint.bodyB == bodyB) || (joint.bodyA == bodyB && joint.bodyB == bodyA)) {
      return true;
    }
  }
  return false;
}

Vec2 PhysicsWorld::bodyGeometricCenter(std::uint32_t id) const {
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || it->second >= staticBodies_.size()) {
    return {};
  }
  const b2BodyId bodyId = impl_->bodies[it->second];
  if (B2_IS_NULL(bodyId) || !b2Body_IsValid(bodyId)) {
    return {};
  }
  const BodyStaticDesc& desc = staticBodies_[it->second];
  if (desc.shape == ShapeKind::Polygon && !desc.vertices.empty()) {
    Vec2 local{};
    for (const Vec2& vertex : desc.vertices) {
      local.x += vertex.x;
      local.y += vertex.y;
    }
    const float inv = 1.0f / static_cast<float>(desc.vertices.size());
    local.x *= inv;
    local.y *= inv;
    const b2Pos world = b2Body_GetWorldPoint(bodyId, {local.x, local.y});
    return {static_cast<float>(world.x), static_cast<float>(world.y)};
  }
  const b2Pos world = b2Body_GetPosition(bodyId);
  return {static_cast<float>(world.x), static_cast<float>(world.y)};
}

const FigureStaticDesc* PhysicsWorld::pulleyFigure(std::uint32_t bodyId, std::uint32_t figureId) const {
  if (figureId != 0) {
    const FigureStaticDesc* figure = findFigure(figureId);
    if (!figure || figure->bodyId != bodyId || figure->shape != ShapeKind::Circle) {
      return nullptr;
    }
    if (std::hypot(figure->localX, figure->localY) > kBeltCenterTolerance) {
      return nullptr;
    }
    return figure;
  }
  const FigureStaticDesc* found = nullptr;
  for (std::uint32_t id : bodyFigureIds(bodyId)) {
    const FigureStaticDesc* figure = findFigure(id);
    if (!figure || figure->shape != ShapeKind::Circle) {
      continue;
    }
    if (std::hypot(figure->localX, figure->localY) > kBeltCenterTolerance) {
      continue;
    }
    if (found) {
      return nullptr;
    }
    found = figure;
  }
  return found;
}

std::uint32_t PhysicsWorld::resolveJointFigure(std::uint32_t bodyId, std::uint32_t figureId, JointKind kind) const {
  if (bodyId == 0) {
    return 0;
  }
  if (figureId != 0) {
    const FigureStaticDesc* figure = findFigure(figureId);
    if (!figure || figure->bodyId != bodyId) {
      return 0;
    }
    if (kind == JointKind::Belt && !pulleyFigure(bodyId, figureId)) {
      return 0;
    }
    return figureId;
  }
  if (kind == JointKind::Belt) {
    const FigureStaticDesc* pulley = pulleyFigure(bodyId, 0);
    return pulley ? pulley->id : 0;
  }
  const std::vector<std::uint32_t>& ids = bodyFigureIds(bodyId);
  return ids.empty() ? 0 : ids.front();
}

bool PhysicsWorld::transmissionBodiesValid(const JointRecord& record) const {
  if (!jointIsTransmission(record.kind) || record.bodyA == 0 || record.bodyB == 0 || record.bodyA == record.bodyB) {
    return false;
  }
  const auto indexA = impl_->idToIndex.find(record.bodyA);
  const auto indexB = impl_->idToIndex.find(record.bodyB);
  if (indexA == impl_->idToIndex.end() || indexB == impl_->idToIndex.end() || indexA->second >= staticBodies_.size() ||
      indexB->second >= staticBodies_.size() || indexA->second >= impl_->bodies.size() || indexB->second >= impl_->bodies.size()) {
    return false;
  }
  const BodyStaticDesc& descA = staticBodies_[indexA->second];
  const BodyStaticDesc& descB = staticBodies_[indexB->second];
  if (record.kind == JointKind::Belt) {
    const FigureStaticDesc* figureA = pulleyFigure(record.bodyA, record.figureA);
    const FigureStaticDesc* figureB = pulleyFigure(record.bodyB, record.figureB);
    if (!figureA || !figureB) {
      return false;
    }
    if (!(figureA->radius > 0.0f) || !(figureB->radius > 0.0f) || !std::isfinite(figureA->radius) || !std::isfinite(figureB->radius)) {
      return false;
    }
  }
  const b2BodyId bodyA = impl_->bodies[indexA->second];
  const b2BodyId bodyB = impl_->bodies[indexB->second];
  if (B2_IS_NULL(bodyA) || B2_IS_NULL(bodyB) || !b2Body_IsValid(bodyA) || !b2Body_IsValid(bodyB)) {
    return false;
  }
  auto canRespond = [](b2BodyId bodyId, BodyKind kind) {
    if (kind != BodyKind::Dynamic || b2Body_GetType(bodyId) != b2_dynamicBody) {
      return false;
    }
    const float inertia = b2Body_GetRotationalInertia(bodyId);
    return std::isfinite(inertia) && inertia > 0.0f;
  };
  return canRespond(bodyA, descA.kind) || canRespond(bodyB, descB.kind);
}

bool PhysicsWorld::transmissionRadii(const JointRecord& record, float& radiusA, float& radiusB) const {
  if (record.kind == JointKind::Coupling) {
    radiusA = 1.0f;
    radiusB = 1.0f;
    return true;
  }
  const auto indexA = impl_->idToIndex.find(record.bodyA);
  const auto indexB = impl_->idToIndex.find(record.bodyB);
  if (indexA == impl_->idToIndex.end() || indexB == impl_->idToIndex.end() || indexA->second >= staticBodies_.size() ||
      indexB->second >= staticBodies_.size()) {
    return false;
  }
  const FigureStaticDesc* figureA = pulleyFigure(record.bodyA, record.figureA);
  const FigureStaticDesc* figureB = pulleyFigure(record.bodyB, record.figureB);
  if (!figureA || !figureB) {
    return false;
  }
  radiusA = figureA->radius;
  radiusB = figureB->radius;
  return radiusA > 0.0f && radiusB > 0.0f && std::isfinite(radiusA) && std::isfinite(radiusB);
}

namespace {

float unwrapAngleDelta(float delta) {
  while (delta > kPi) {
    delta -= 2.0f * kPi;
  }
  while (delta < -kPi) {
    delta += 2.0f * kPi;
  }
  return delta;
}

bool transmissionSolvedInCallback(const JointRecord& joint) {
  return jointIsTransmission(joint.kind) && joint.enableMotor && (joint.kind == JointKind::Belt || joint.rigidSync);
}

}  // namespace

bool PhysicsWorld::bodyHasTransmission(std::uint32_t bodyId) const {
  for (const JointRecord& joint : joints_) {
    if (jointIsTransmission(joint.kind) && (joint.bodyA == bodyId || joint.bodyB == bodyId)) {
      return true;
    }
  }
  return false;
}

void PhysicsWorld::dropUnusedAngleTracks() {
  for (auto it = impl_->angleTracks.begin(); it != impl_->angleTracks.end();) {
    if (!bodyHasTransmission(it->first)) {
      it = impl_->angleTracks.erase(it);
    } else {
      ++it;
    }
  }
}

void PhysicsWorld::ensureAngleTrack(std::uint32_t bodyId) {
  Impl::AngleTrack& track = impl_->angleTracks[bodyId];
  if (track.ready) {
    return;
  }
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !b2Body_IsValid(impl_->bodies[it->second])) {
    return;
  }
  const float wrapped = b2Rot_GetAngle(b2Body_GetRotation(impl_->bodies[it->second]));
  track.continuous = wrapped;
  track.wrapped = wrapped;
  track.ready = true;
}

void PhysicsWorld::updateAngleTracks(bool solverPose) {
  bool any = false;
  for (const JointRecord& joint : joints_) {
    if (jointIsTransmission(joint.kind)) {
      any = true;
      break;
    }
  }
  if (!any) {
    return;
  }
  for (std::size_t i = 0; i < staticBodies_.size() && i < impl_->bodies.size(); ++i) {
    const b2BodyId bodyId = impl_->bodies[i];
    if (!b2Body_IsValid(bodyId)) {
      continue;
    }
    bool tracked = false;
    for (const JointRecord& joint : joints_) {
      if (jointIsTransmission(joint.kind) && (joint.bodyA == staticBodies_[i].id || joint.bodyB == staticBodies_[i].id)) {
        tracked = true;
        break;
      }
    }
    if (!tracked) {
      continue;
    }
    const float wrapped = b2Rot_GetAngle(solverPose ? b2Body_GetSolverRotation(bodyId) : b2Body_GetRotation(bodyId));
    Impl::AngleTrack& track = impl_->angleTracks[staticBodies_[i].id];
    if (!track.ready) {
      track.continuous = wrapped;
      track.wrapped = wrapped;
      track.ready = true;
      continue;
    }
    track.continuous += static_cast<double>(unwrapAngleDelta(wrapped - track.wrapped));
    track.wrapped = wrapped;
  }
}

void PhysicsWorld::reconcileAngleTracks() {
  bool any = false;
  for (const JointRecord& joint : joints_) {
    if (jointIsTransmission(joint.kind)) {
      any = true;
      break;
    }
  }
  if (!any) {
    return;
  }
  updateAngleTracks(false);
  publishTransmissionPhases();
}

void PhysicsWorld::followAuthoredRotation(std::uint32_t bodyId, float oldAngle, float newAngle) {
  if (!bodyHasTransmission(bodyId)) {
    impl_->angleTracks.erase(bodyId);
    return;
  }
  Impl::AngleTrack& track = impl_->angleTracks[bodyId];
  if (!track.ready) {
    track.continuous = newAngle;
    track.wrapped = newAngle;
    track.ready = true;
    return;
  }
  track.continuous += static_cast<double>(unwrapAngleDelta(newAngle - oldAngle));
  track.wrapped = newAngle;
}

void PhysicsWorld::recaptureJointPhase(JointRecord& joint) {
  if (!jointIsTransmission(joint.kind)) {
    return;
  }
  ensureAngleTrack(joint.bodyA);
  ensureAngleTrack(joint.bodyB);
  float radiusA = 1.0f;
  float radiusB = 1.0f;
  if (!transmissionRadii(joint, radiusA, radiusB)) {
    return;
  }
  joint.phaseA = impl_->angleTracks[joint.bodyA].continuous;
  joint.phaseB = impl_->angleTracks[joint.bodyB].continuous;
  joint.phaseTarget = static_cast<double>(radiusA) * joint.phaseA - static_cast<double>(radiusB) * joint.phaseB;
  joint.phaseStored = true;
}

void PhysicsWorld::recaptureBodyTransmissions(std::uint32_t bodyId, bool beltsOnly) {
  for (JointRecord& joint : joints_) {
    if (!jointIsTransmission(joint.kind) || (joint.bodyA != bodyId && joint.bodyB != bodyId)) {
      continue;
    }
    if (beltsOnly && joint.kind != JointKind::Belt) {
      continue;
    }
    recaptureJointPhase(joint);
  }
}

void PhysicsWorld::recaptureFigureBelts(std::uint32_t figureId) {
  for (JointRecord& joint : joints_) {
    if (joint.kind != JointKind::Belt) {
      continue;
    }
    if (joint.figureA == figureId || joint.figureB == figureId) {
      recaptureJointPhase(joint);
    }
  }
}

double PhysicsWorld::continuousAngle(std::uint32_t bodyId) {
  const auto it = impl_->angleTracks.find(bodyId);
  if (it != impl_->angleTracks.end() && it->second.ready) {
    return it->second.continuous;
  }
  const auto bodyIt = impl_->idToIndex.find(bodyId);
  if (bodyIt == impl_->idToIndex.end() || bodyIt->second >= impl_->bodies.size() || !b2Body_IsValid(impl_->bodies[bodyIt->second])) {
    return 0.0;
  }
  return b2Rot_GetAngle(b2Body_GetRotation(impl_->bodies[bodyIt->second]));
}

void PhysicsWorld::restoreAngleTrack(std::uint32_t bodyId, double continuous) {
  const auto bodyIt = impl_->idToIndex.find(bodyId);
  if (bodyIt == impl_->idToIndex.end() || bodyIt->second >= impl_->bodies.size() || !b2Body_IsValid(impl_->bodies[bodyIt->second])) {
    return;
  }
  Impl::AngleTrack& track = impl_->angleTracks[bodyId];
  track.continuous = continuous;
  track.wrapped = b2Rot_GetAngle(b2Body_GetRotation(impl_->bodies[bodyIt->second]));
  track.ready = true;
}

bool PhysicsWorld::remappedTransmissionsValid(const std::vector<JointRecord>& joints, std::string& error) const {
  error.clear();
  for (std::size_t i = 0; i < joints.size(); ++i) {
    const JointRecord& joint = joints[i];
    if (joint.bodyA != 0 && joint.bodyA == joint.bodyB) {
      error = "После объединения соединение связало тело с самим собой.";
      return false;
    }
    if (!jointIsTransmission(joint.kind)) {
      continue;
    }
    if (joint.bodyA == 0 || joint.bodyB == 0 || joint.bodyA == joint.bodyB) {
      error = "После объединения передача стала недопустимой.";
      return false;
    }
    const FigureStaticDesc* figureA = findFigure(joint.figureA);
    const FigureStaticDesc* figureB = findFigure(joint.figureB);
    if (!figureA || !figureB) {
      error = "После объединения передача потеряла фигуру.";
      return false;
    }
    if (joint.kind == JointKind::Belt) {
      if (figureA->shape != ShapeKind::Circle || figureB->shape != ShapeKind::Circle) {
        error = "После объединения ремень потерял шкив.";
        return false;
      }
    }
    for (std::size_t j = i + 1; j < joints.size(); ++j) {
      const JointRecord& other = joints[j];
      if (other.kind != joint.kind || !jointIsTransmission(other.kind)) {
        continue;
      }
      if ((other.bodyA == joint.bodyA && other.bodyB == joint.bodyB) || (other.bodyA == joint.bodyB && other.bodyB == joint.bodyA)) {
        error = "После объединения появился дубликат передачи.";
        return false;
      }
    }
  }

  auto radiusOf = [&](const JointRecord& joint, bool first, float& radius) -> bool {
    if (joint.kind == JointKind::Coupling) {
      radius = 1.0f;
      return true;
    }
    const FigureStaticDesc* figure = findFigure(first ? joint.figureA : joint.figureB);
    if (!figure || !(figure->radius > 0.0f) || !std::isfinite(figure->radius)) {
      return false;
    }
    radius = figure->radius;
    return true;
  };

  for (const JointRecord& candidate : joints) {
    if (!candidate.rigidSync || !jointIsTransmission(candidate.kind)) {
      continue;
    }
    float radiusA = 1.0f;
    float radiusB = 1.0f;
    if (!radiusOf(candidate, true, radiusA) || !radiusOf(candidate, false, radiusB) || !(radiusA > 0.0f)) {
      error = "После объединения жёсткая передача стала недопустимой.";
      return false;
    }
    std::unordered_map<std::uint32_t, double> ratio;
    ratio[candidate.bodyA] = 1.0;
    std::vector<std::uint32_t> queue{candidate.bodyA};
    auto link = [&](const JointRecord& joint) {
      if (!joint.rigidSync || !jointIsTransmission(joint.kind)) {
        return true;
      }
      float rA = 1.0f;
      float rB = 1.0f;
      if (!radiusOf(joint, true, rA) || !radiusOf(joint, false, rB) || !(rA > 0.0f)) {
        return false;
      }
      const bool haveA = ratio.find(joint.bodyA) != ratio.end();
      const bool haveB = ratio.find(joint.bodyB) != ratio.end();
      if (!haveA && !haveB) {
        return true;
      }
      if (haveA && !haveB) {
        ratio[joint.bodyB] = ratio[joint.bodyA] * static_cast<double>(rA) / static_cast<double>(rB);
        queue.push_back(joint.bodyB);
        return true;
      }
      if (!haveA && haveB) {
        ratio[joint.bodyA] = ratio[joint.bodyB] * static_cast<double>(rB) / static_cast<double>(rA);
        queue.push_back(joint.bodyA);
        return true;
      }
      const double expected = ratio[joint.bodyA] * static_cast<double>(rA) / static_cast<double>(rB);
      return std::fabs(expected - ratio[joint.bodyB]) <= 1.0e-4 * std::max(1.0, std::fabs(expected));
    };
    if (!link(candidate)) {
      error = "После объединения жёсткая цепь передач стала противоречивой.";
      return false;
    }
    for (std::size_t cursor = 0; cursor < queue.size(); ++cursor) {
      const std::uint32_t body = queue[cursor];
      for (const JointRecord& joint : joints) {
        if (joint.id == candidate.id || !joint.rigidSync || !jointIsTransmission(joint.kind)) {
          continue;
        }
        if (joint.bodyA != body && joint.bodyB != body) {
          continue;
        }
        if (!link(joint)) {
          error = "После объединения жёсткая цепь передач стала противоречивой.";
          return false;
        }
      }
    }
  }
  return true;
}

void PhysicsWorld::retargetTransmission(JointRecord& joint, std::uint32_t /*oldBodyA*/, std::uint32_t /*oldBodyB*/, double oldQA, double oldQB) {
  if (!jointIsTransmission(joint.kind)) {
    return;
  }
  float radiusA = 1.0f;
  float radiusB = 1.0f;
  if (!transmissionRadii(joint, radiusA, radiusB)) {
    return;
  }
  const double newQA = continuousAngle(joint.bodyA);
  const double newQB = continuousAngle(joint.bodyB);
  joint.phaseTarget += static_cast<double>(radiusA) * (newQA - oldQA) - static_cast<double>(radiusB) * (newQB - oldQB);
  joint.phaseA = newQA;
  joint.phaseB = newQB;
  joint.phaseStored = true;
}

void PhysicsWorld::recaptureRotatedTransmissions(
    const std::vector<std::uint32_t>& ids,
    const std::vector<float>& oldAngles,
    const std::vector<float>& newAngles) {
  if (ids.size() != oldAngles.size() || ids.size() != newAngles.size()) {
    return;
  }
  std::vector<std::uint32_t> rotated;
  for (std::size_t i = 0; i < ids.size(); ++i) {
    if (std::fabs(unwrapAngleDelta(newAngles[i] - oldAngles[i])) <= 1.0e-6f) {
      continue;
    }
    followAuthoredRotation(ids[i], oldAngles[i], newAngles[i]);
    rotated.push_back(ids[i]);
  }
  if (rotated.empty()) {
    return;
  }
  for (JointRecord& joint : joints_) {
    if (!jointIsTransmission(joint.kind)) {
      continue;
    }
    const bool touches = std::find(rotated.begin(), rotated.end(), joint.bodyA) != rotated.end() ||
                         std::find(rotated.begin(), rotated.end(), joint.bodyB) != rotated.end();
    if (touches) {
      recaptureJointPhase(joint);
    }
  }
}

void PhysicsWorld::publishTransmissionPhases() {
  for (JointRecord& joint : joints_) {
    if (!jointIsTransmission(joint.kind)) {
      continue;
    }
    ensureAngleTrack(joint.bodyA);
    ensureAngleTrack(joint.bodyB);
    joint.phaseA = impl_->angleTracks[joint.bodyA].continuous;
    joint.phaseB = impl_->angleTracks[joint.bodyB].continuous;
  }
}

void PhysicsWorld::wakeTransmissionGraph() {
  if (B2_IS_NULL(impl_->worldId) || joints_.empty()) {
    return;
  }
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> links;
  for (const JointRecord& joint : joints_) {
    if (!transmissionSolvedInCallback(joint)) {
      continue;
    }
    links[joint.bodyA].push_back(joint.bodyB);
    links[joint.bodyB].push_back(joint.bodyA);
  }
  if (links.empty()) {
    return;
  }
  std::unordered_map<std::uint32_t, bool> seen;
  for (const auto& entry : links) {
    if (seen[entry.first]) {
      continue;
    }
    std::vector<std::uint32_t> component;
    std::vector<std::uint32_t> stack{entry.first};
    seen[entry.first] = true;
    bool anyActive = false;
    while (!stack.empty()) {
      const std::uint32_t bodyId = stack.back();
      stack.pop_back();
      component.push_back(bodyId);
      const auto bodyIt = impl_->idToIndex.find(bodyId);
      if (bodyIt != impl_->idToIndex.end() && bodyIt->second < impl_->bodies.size() && b2Body_IsValid(impl_->bodies[bodyIt->second]) &&
          b2Body_GetType(impl_->bodies[bodyIt->second]) == b2_dynamicBody && b2Body_IsAwake(impl_->bodies[bodyIt->second])) {
        const b2Vec2 linear = b2Body_GetLinearVelocity(impl_->bodies[bodyIt->second]);
        const float omega = b2Body_GetAngularVelocity(impl_->bodies[bodyIt->second]);
        if (std::hypot(linear.x, linear.y) > 0.02f || std::fabs(omega) > 0.02f) {
          anyActive = true;
        }
      }
      for (std::uint32_t next : links[bodyId]) {
        if (!seen[next]) {
          seen[next] = true;
          stack.push_back(next);
        }
      }
    }
    if (!anyActive) {
      continue;
    }
    for (std::uint32_t bodyId : component) {
      const auto bodyIt = impl_->idToIndex.find(bodyId);
      if (bodyIt == impl_->idToIndex.end() || bodyIt->second >= impl_->bodies.size() || !b2Body_IsValid(impl_->bodies[bodyIt->second])) {
        continue;
      }
      const b2BodyId handle = impl_->bodies[bodyIt->second];
      if (b2Body_GetType(handle) == b2_dynamicBody && !b2Body_IsAwake(handle)) {
        b2Body_SetAwake(handle, true);
      }
    }
  }
}

bool PhysicsWorld::rigidTransmissionCompatible(const JointRecord& candidate) const {
  float radiusA = 1.0f;
  float radiusB = 1.0f;
  if (!transmissionRadii(candidate, radiusA, radiusB) || !(radiusA > 0.0f)) {
    return false;
  }
  std::unordered_map<std::uint32_t, double> ratio;
  ratio[candidate.bodyA] = 1.0;
  std::vector<std::uint32_t> queue{candidate.bodyA};
  auto link = [&](const JointRecord& joint) {
    float rA = 1.0f;
    float rB = 1.0f;
    if (!joint.rigidSync || !jointIsTransmission(joint.kind) || !transmissionRadii(joint, rA, rB) || !(rA > 0.0f)) {
      return true;
    }
    const bool haveA = ratio.find(joint.bodyA) != ratio.end();
    const bool haveB = ratio.find(joint.bodyB) != ratio.end();
    if (!haveA && !haveB) {
      return true;
    }
    if (haveA && !haveB) {
      ratio[joint.bodyB] = ratio[joint.bodyA] * static_cast<double>(rA) / static_cast<double>(rB);
      queue.push_back(joint.bodyB);
      return true;
    }
    if (!haveA && haveB) {
      ratio[joint.bodyA] = ratio[joint.bodyB] * static_cast<double>(rB) / static_cast<double>(rA);
      queue.push_back(joint.bodyA);
      return true;
    }
    const double expected = ratio[joint.bodyA] * static_cast<double>(rA) / static_cast<double>(rB);
    return std::fabs(expected - ratio[joint.bodyB]) <= 1.0e-4 * std::max(1.0, std::fabs(expected));
  };
  if (!link(candidate)) {
    return false;
  }
  for (std::size_t cursor = 0; cursor < queue.size(); ++cursor) {
    const std::uint32_t body = queue[cursor];
    for (const JointRecord& joint : joints_) {
      if (joint.id == candidate.id || !joint.rigidSync || !jointIsTransmission(joint.kind)) {
        continue;
      }
      if (joint.bodyA != body && joint.bodyB != body) {
        continue;
      }
      if (!link(joint)) {
        return false;
      }
    }
  }
  return true;
}

void PhysicsWorld::solveTransmissions(float dt) {
  if (!(dt > 0.0f) || !std::isfinite(dt) || joints_.empty()) {
    return;
  }
  bool any = false;
  for (const JointRecord& joint : joints_) {
    if (jointIsTransmission(joint.kind) && (joint.kind == JointKind::Belt || joint.rigidSync)) {
      any = true;
      break;
    }
  }
  if (!any) {
    return;
  }
  updateAngleTracks(true);

  auto invInertia = [](b2BodyId bodyId) {
    if (B2_IS_NULL(bodyId) || !b2Body_IsValid(bodyId) || b2Body_GetType(bodyId) != b2_dynamicBody) {
      return 0.0f;
    }
    const float inertia = b2Body_GetRotationalInertia(bodyId);
    if (!(inertia > 1.0e-12f) || !std::isfinite(inertia)) {
      return 0.0f;
    }
    return 1.0f / inertia;
  };

  std::vector<float> remaining(joints_.size(), 0.0f);
  for (std::size_t i = 0; i < joints_.size(); ++i) {
    if (!joints_[i].rigidSync && jointIsTransmission(joints_[i].kind)) {
      remaining[i] = std::max(0.0f, joints_[i].maxMotorForce * dt);
    }
  }
  const int iterations = 8;
  for (int iteration = 0; iteration < iterations; ++iteration) {
    for (std::size_t jointIndex = 0; jointIndex < joints_.size(); ++jointIndex) {
      JointRecord& joint = joints_[jointIndex];
      const bool solve = jointIsTransmission(joint.kind) && joint.enableMotor && (joint.kind == JointKind::Belt || joint.rigidSync);
      if (!solve) {
        continue;
      }
      float rA = 1.0f;
      float rB = 1.0f;
      if (!transmissionRadii(joint, rA, rB) || !std::isfinite(joint.maxMotorForce)) {
        continue;
      }
      const auto indexA = impl_->idToIndex.find(joint.bodyA);
      const auto indexB = impl_->idToIndex.find(joint.bodyB);
      if (indexA == impl_->idToIndex.end() || indexB == impl_->idToIndex.end()) {
        continue;
      }
      const b2BodyId bodyA = impl_->bodies[indexA->second];
      const b2BodyId bodyB = impl_->bodies[indexB->second];
      if (B2_IS_NULL(bodyA) || B2_IS_NULL(bodyB) || !b2Body_IsValid(bodyA) || !b2Body_IsValid(bodyB)) {
        continue;
      }
      const bool awakeA = b2Body_GetType(bodyA) != b2_dynamicBody || b2Body_IsAwake(bodyA);
      const bool awakeB = b2Body_GetType(bodyB) != b2_dynamicBody || b2Body_IsAwake(bodyB);
      if (!awakeA || !awakeB) {
        continue;
      }
      const float omegaA = b2Body_GetAngularVelocity(bodyA);
      const float omegaB = b2Body_GetAngularVelocity(bodyB);
      if (!std::isfinite(omegaA) || !std::isfinite(omegaB)) {
        continue;
      }
      const float invIA = invInertia(bodyA);
      const float invIB = invInertia(bodyB);
      const float denom = rA * rA * invIA + rB * rB * invIB;
      if (!(denom > 1.0e-12f) || !std::isfinite(denom)) {
        continue;
      }
      float bias = 0.0f;
      if (joint.rigidSync) {
        const double phaseA = impl_->angleTracks[joint.bodyA].continuous;
        const double phaseB = impl_->angleTracks[joint.bodyB].continuous;
        const double phaseError = static_cast<double>(rA) * phaseA - static_cast<double>(rB) * phaseB - joint.phaseTarget;
        bias = static_cast<float>(std::max(-8.0, std::min(8.0, 0.2 * phaseError / static_cast<double>(dt))));
      }
      const float error = rA * omegaA - rB * omegaB + bias;
      if (!std::isfinite(error)) {
        continue;
      }
      float impulse = error / denom;
      if (!joint.rigidSync) {
        const float limit = remaining[jointIndex];
        if (!(limit >= 0.0f)) {
          continue;
        }
        impulse = std::max(-limit, std::min(limit, impulse));
        remaining[jointIndex] = std::max(0.0f, limit - std::fabs(impulse));
      }
      if (!std::isfinite(impulse) || std::fabs(impulse) < 1.0e-10f) {
        continue;
      }
      if (invIA > 0.0f) {
        b2Body_ApplyAngularImpulse(bodyA, -rA * impulse, false);
      }
      if (invIB > 0.0f) {
        b2Body_ApplyAngularImpulse(bodyB, rB * impulse, false);
      }
    }
  }

  for (JointRecord& joint : joints_) {
    if (!jointIsTransmission(joint.kind)) {
      continue;
    }
    float rA = 1.0f;
    float rB = 1.0f;
    if (!transmissionRadii(joint, rA, rB)) {
      continue;
    }
    ensureAngleTrack(joint.bodyA);
    ensureAngleTrack(joint.bodyB);
    joint.phaseA = impl_->angleTracks[joint.bodyA].continuous;
    joint.phaseB = impl_->angleTracks[joint.bodyB].continuous;
    if (!joint.phaseStored) {
      joint.phaseTarget = static_cast<double>(rA) * joint.phaseA - static_cast<double>(rB) * joint.phaseB;
      joint.phaseStored = true;
    }
  }
}

}  // namespace physim
