#include "physim/physics_world.hpp"

#include "physim/demo_scene.hpp"

#include <box2d/box2d.h>
#include <box2d/math_functions.h>

#include <cmath>
#include <unordered_map>
#include <vector>

namespace physim {
namespace {

struct QueryHit {
  b2Pos point{};
  b2BodyId bodyId = b2_nullBodyId;
};

bool overlapCallback(b2ShapeId shapeId, void* context) {
  auto* hit = static_cast<QueryHit*>(context);
  const b2BodyId bodyId = b2Shape_GetBody(shapeId);
  if (b2Body_GetType(bodyId) != b2_dynamicBody) {
    return true;
  }
  if (b2Shape_TestPoint(shapeId, hit->point)) {
    hit->bodyId = bodyId;
    return false;
  }
  return true;
}

std::uint32_t bodyUserId(b2BodyId bodyId) {
  return static_cast<std::uint32_t>(reinterpret_cast<uintptr_t>(b2Body_GetUserData(bodyId)));
}

}  // namespace

struct PhysicsWorld::Impl {
  b2WorldId worldId = b2_nullWorldId;
  std::vector<b2BodyId> bodies;
  std::unordered_map<std::uint32_t, std::size_t> idToIndex;
  b2BodyId mouseBodyId = b2_nullBodyId;
  b2JointId mouseJointId = b2_nullJointId;
  b2BodyId grabbedBodyId = b2_nullBodyId;
  b2Vec2 localGrab{0.0f, 0.0f};
  float mouseCursorX = 0.0f;
  float mouseCursorY = 0.0f;
};

PhysicsWorld::PhysicsWorld() : impl_(new Impl()) {}

PhysicsWorld::~PhysicsWorld() {
  destroy();
  delete impl_;
}

void PhysicsWorld::create(const SimulationParams& params) {
  createEmpty(params);
  rebuildDemoScene();
}

void PhysicsWorld::createEmpty(const SimulationParams& params) {
  destroy();
  workerCount_ = resolveWorkerCount(params.workerAuto, params.workerCount);
  seed_ = params.seed == 0 ? kDemoSeed : params.seed;

  b2WorldDef worldDef = b2DefaultWorldDef();
  worldDef.gravity = {0.0f, -std::fabs(params.gravity)};
  worldDef.workerCount = workerCount_;
  worldDef.enableSleep = params.sleeping;
  worldDef.enableContinuous = params.ccd;
  worldDef.hitEventThreshold = 1.0f;
  impl_->worldId = b2CreateWorld(&worldDef);
}

void PhysicsWorld::destroy() {
  pointerUp();
  if (B2_IS_NON_NULL(impl_->worldId)) {
    b2DestroyWorld(impl_->worldId);
    impl_->worldId = b2_nullWorldId;
  }
  impl_->bodies.clear();
  impl_->idToIndex.clear();
  staticBodies_.clear();
}

void PhysicsWorld::clearBodies() {
  pointerUp();
  if (B2_IS_NULL(impl_->worldId)) {
    return;
  }
  for (b2BodyId bodyId : impl_->bodies) {
    if (b2Body_IsValid(bodyId)) {
      b2DestroyBody(bodyId);
    }
  }
  impl_->bodies.clear();
  impl_->idToIndex.clear();
  staticBodies_.clear();
}

void PhysicsWorld::adoptScene(const DemoSceneResult& scene) {
  staticBodies_ = scene.bodies;
  bounds_ = scene.bounds;
  impl_->bodies = scene.bodyIds;
  impl_->idToIndex.clear();
  for (std::size_t i = 0; i < staticBodies_.size(); ++i) {
    impl_->idToIndex[staticBodies_[i].id] = i;
  }
}

void PhysicsWorld::rebuildDemoScene() {
  clearBodies();
  if (B2_IS_NULL(impl_->worldId)) {
    return;
  }
  adoptScene(buildDemoScene(impl_->worldId, seed_));
}

void PhysicsWorld::setGravity(float gravityY) {
  if (B2_IS_NON_NULL(impl_->worldId)) {
    b2World_SetGravity(impl_->worldId, {0.0f, -std::fabs(gravityY)});
  }
}

void PhysicsWorld::setCcd(bool enabled) {
  if (B2_IS_NON_NULL(impl_->worldId)) {
    b2World_EnableContinuous(impl_->worldId, enabled);
  }
}

void PhysicsWorld::setSleeping(bool enabled) {
  if (B2_IS_NON_NULL(impl_->worldId)) {
    b2World_EnableSleeping(impl_->worldId, enabled);
  }
}

void PhysicsWorld::step(float dt, int substeps) {
  if (B2_IS_NULL(impl_->worldId)) {
    return;
  }

  if (B2_IS_NON_NULL(impl_->mouseJointId) && !b2Joint_IsValid(impl_->mouseJointId)) {
    pointerUp();
  }

  if (B2_IS_NON_NULL(impl_->mouseBodyId) && dt > 0.0f) {
    b2WorldTransform target{};
    target.p = {pendingCursorX_, pendingCursorY_};
    target.q = b2Rot_identity;
    b2Body_SetTargetTransform(impl_->mouseBodyId, target, dt, true);
    impl_->mouseCursorX = pendingCursorX_;
    impl_->mouseCursorY = pendingCursorY_;
  }

  b2World_Step(impl_->worldId, dt, substeps);

  if (drag_.active && B2_IS_NON_NULL(impl_->grabbedBodyId) && b2Body_IsValid(impl_->grabbedBodyId)) {
    const b2Pos bodyPos = b2Body_GetPosition(impl_->grabbedBodyId);
    const b2Rot rot = b2Body_GetRotation(impl_->grabbedBodyId);
    const b2Vec2 worldGrab = b2Add(b2Vec2{static_cast<float>(bodyPos.x), static_cast<float>(bodyPos.y)},
                                   b2RotateVector(rot, impl_->localGrab));
    drag_.grabX = worldGrab.x;
    drag_.grabY = worldGrab.y;
    drag_.cursorX = impl_->mouseCursorX;
    drag_.cursorY = impl_->mouseCursorY;
  }
}

bool PhysicsWorld::pointerDown(float worldX, float worldY) {
  if (B2_IS_NULL(impl_->worldId)) {
    return false;
  }
  pointerUp();

  QueryHit hit;
  hit.point = {worldX, worldY};
  const b2Vec2 d{0.001f, 0.001f};
  const b2AABB box{b2Neg(d), d};
  b2World_OverlapAABB(impl_->worldId, hit.point, box, b2DefaultQueryFilter(), overlapCallback, &hit);
  if (B2_IS_NULL(hit.bodyId)) {
    return false;
  }

  pendingCursorX_ = worldX;
  pendingCursorY_ = worldY;
  impl_->mouseCursorX = worldX;
  impl_->mouseCursorY = worldY;
  impl_->grabbedBodyId = hit.bodyId;
  impl_->localGrab = b2Body_GetLocalPoint(hit.bodyId, hit.point);

  b2BodyDef bodyDef = b2DefaultBodyDef();
  bodyDef.type = b2_kinematicBody;
  bodyDef.position = {worldX, worldY};
  bodyDef.enableSleep = false;
  impl_->mouseBodyId = b2CreateBody(impl_->worldId, &bodyDef);

  const b2MassData massData = b2Body_GetMassData(hit.bodyId);
  const float g = std::max(0.1f, b2Length(b2World_GetGravity(impl_->worldId)));
  const float mg = std::max(0.05f, massData.mass) * g;

  b2MotorJointDef jointDef = b2DefaultMotorJointDef();
  jointDef.base.bodyIdA = impl_->mouseBodyId;
  jointDef.base.bodyIdB = hit.bodyId;
  jointDef.base.localFrameA.p = {0.0f, 0.0f};
  jointDef.base.localFrameB.p = impl_->localGrab;
  jointDef.base.collideConnected = false;
  jointDef.linearHertz = 6.5f;
  jointDef.linearDampingRatio = 0.85f;
  jointDef.maxSpringForce = 90.0f * mg;
  if (massData.mass > 0.0f) {
    const float lever = std::sqrt(massData.rotationalInertia / massData.mass);
    jointDef.maxVelocityTorque = 0.35f * lever * mg;
  }
  impl_->mouseJointId = b2CreateMotorJoint(impl_->worldId, &jointDef);

  drag_.active = true;
  drag_.bodyId = bodyUserId(hit.bodyId);
  drag_.grabX = worldX;
  drag_.grabY = worldY;
  drag_.cursorX = worldX;
  drag_.cursorY = worldY;
  return true;
}

bool PhysicsWorld::findDynamicBody(float worldX, float worldY, std::uint32_t& bodyId, float& bodyX, float& bodyY) const {
  if (B2_IS_NULL(impl_->worldId)) {
    return false;
  }
  QueryHit hit;
  hit.point = {worldX, worldY};
  const b2Vec2 d{0.001f, 0.001f};
  const b2AABB box{b2Neg(d), d};
  b2World_OverlapAABB(impl_->worldId, hit.point, box, b2DefaultQueryFilter(), overlapCallback, &hit);
  if (B2_IS_NULL(hit.bodyId)) {
    return false;
  }
  bodyId = bodyUserId(hit.bodyId);
  const b2Pos p = b2Body_GetPosition(hit.bodyId);
  bodyX = static_cast<float>(p.x);
  bodyY = static_cast<float>(p.y);
  return true;
}

void PhysicsWorld::applyForceToCenter(std::uint32_t bodyId, float fx, float fy) {
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size()) {
    return;
  }
  b2Body_ApplyForceToCenter(impl_->bodies[it->second], {fx, fy}, true);
}

void PhysicsWorld::setLinearVelocity(std::uint32_t bodyId, float vx, float vy) {
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size()) {
    return;
  }
  b2Body_SetLinearVelocity(impl_->bodies[it->second], {vx, vy});
}

void PhysicsWorld::pointerMove(float worldX, float worldY) {
  pendingCursorX_ = worldX;
  pendingCursorY_ = worldY;
  if (drag_.active) {
    drag_.cursorX = worldX;
    drag_.cursorY = worldY;
  }
}

void PhysicsWorld::pointerUp() {
  if (B2_IS_NON_NULL(impl_->mouseJointId) && b2Joint_IsValid(impl_->mouseJointId)) {
    b2DestroyJoint(impl_->mouseJointId);
  }
  impl_->mouseJointId = b2_nullJointId;
  if (B2_IS_NON_NULL(impl_->mouseBodyId) && b2Body_IsValid(impl_->mouseBodyId)) {
    b2DestroyBody(impl_->mouseBodyId);
  }
  impl_->mouseBodyId = b2_nullBodyId;
  impl_->grabbedBodyId = b2_nullBodyId;
  drag_ = {};
}

void PhysicsWorld::captureDynamicState(std::vector<BodyDynamicState>& out) const {
  out.clear();
  out.reserve(impl_->bodies.size());
  for (std::size_t i = 0; i < staticBodies_.size(); ++i) {
    const BodyStaticDesc& desc = staticBodies_[i];
    BodyDynamicState state;
    state.id = desc.id;
    if (i < impl_->bodies.size() && b2Body_IsValid(impl_->bodies[i])) {
      const b2BodyId bodyId = impl_->bodies[i];
      const b2Pos p = b2Body_GetPosition(bodyId);
      state.x = static_cast<float>(p.x);
      state.y = static_cast<float>(p.y);
      state.angle = b2Rot_GetAngle(b2Body_GetRotation(bodyId));
      if (!b2Body_IsAwake(bodyId) && desc.kind == BodyKind::Dynamic) {
        state.flags |= FlagSleeping;
      }
    }
    if (desc.kind == BodyKind::Static) {
      state.flags |= FlagStatic;
    }
    if (desc.heavy) {
      state.flags |= FlagHeavy;
    }
    if (drag_.active && drag_.bodyId == desc.id) {
      state.flags |= FlagGrabbed;
    }
    out.push_back(state);
  }
}

void PhysicsWorld::captureKinematics(std::vector<BodyKinematics>& out) const {
  out.clear();
  out.reserve(staticBodies_.size());
  for (std::size_t i = 0; i < staticBodies_.size(); ++i) {
    BodyKinematics kin;
    kin.id = staticBodies_[i].id;
    kin.kind = staticBodies_[i].kind;
    if (i < impl_->bodies.size() && b2Body_IsValid(impl_->bodies[i])) {
      const b2BodyId bodyId = impl_->bodies[i];
      const b2Pos p = b2Body_GetPosition(bodyId);
      const b2Vec2 v = b2Body_GetLinearVelocity(bodyId);
      kin.x = static_cast<float>(p.x);
      kin.y = static_cast<float>(p.y);
      kin.angle = b2Rot_GetAngle(b2Body_GetRotation(bodyId));
      kin.vx = v.x;
      kin.vy = v.y;
      kin.omega = b2Body_GetAngularVelocity(bodyId);
      kin.mass = b2Body_GetMass(bodyId);
      kin.inertia = b2Body_GetRotationalInertia(bodyId);
      kin.awake = b2Body_IsAwake(bodyId);
    }
    out.push_back(kin);
  }
}

std::uint32_t PhysicsWorld::dynamicBodyCount() const {
  std::uint32_t count = 0;
  for (const BodyStaticDesc& body : staticBodies_) {
    if (body.kind == BodyKind::Dynamic) {
      count += 1;
    }
  }
  return count;
}

WorldProfile PhysicsWorld::profile() const {
  WorldProfile out;
  if (B2_IS_NULL(impl_->worldId)) {
    return out;
  }
  const b2Profile p = b2World_GetProfile(impl_->worldId);
  out.stepMs = p.step;
  out.pairsMs = p.pairs;
  out.collideMs = p.collide;
  out.solveMs = p.solve;
  out.transformsMs = p.transforms;
  return out;
}

std::uint64_t PhysicsWorld::box2dBytes() const {
  if (B2_IS_NULL(impl_->worldId)) {
    return 0;
  }
  return static_cast<std::uint64_t>(b2World_GetCounters(impl_->worldId).byteCount);
}

void* PhysicsWorld::nativeWorldHandle() const {
  return reinterpret_cast<void*>(static_cast<uintptr_t>(b2StoreWorldId(impl_->worldId)));
}

std::uint32_t PhysicsWorld::contactCount() const {
  if (B2_IS_NULL(impl_->worldId)) {
    return 0;
  }
  return static_cast<std::uint32_t>(b2World_GetCounters(impl_->worldId).contactCount);
}

std::uint32_t PhysicsWorld::awakeCount() const {
  if (B2_IS_NULL(impl_->worldId)) {
    return 0;
  }
  return static_cast<std::uint32_t>(b2World_GetAwakeBodyCount(impl_->worldId));
}

}  // namespace physim
