#include "physim/physics_world.hpp"

#include "collision_filter.hpp"
#include "physim/demo_scene.hpp"
#include "physim/polygon_geometry.hpp"
#include "physics_world_impl.hpp"

#include <box2d/box2d.h>
#include <box2d/collision.h>
#include <box2d/math_functions.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace physim {
namespace {

bool bodyContainsWorldPoint(b2BodyId bodyId, b2Pos point) {
  const int count = b2Body_GetShapeCount(bodyId);
  if (count <= 0) {
    return false;
  }
  std::vector<b2ShapeId> shapes(static_cast<std::size_t>(count));
  const int got = b2Body_GetShapes(bodyId, shapes.data(), count);
  for (int i = 0; i < got; ++i) {
    if (b2Shape_TestPoint(shapes[static_cast<std::size_t>(i)], point)) {
      return true;
    }
  }
  return false;
}

std::uint32_t bodyUserId(b2BodyId bodyId) {
  return static_cast<std::uint32_t>(reinterpret_cast<uintptr_t>(b2Body_GetUserData(bodyId)));
}

}  // namespace

void PhysicsWorld::onSubStep(float subStepDt, void* context) {
  if (context != nullptr) {
    static_cast<PhysicsWorld*>(context)->solveTransmissions(subStepDt);
  }
}

namespace {
void subStepThunk(b2WorldId, float subStepDt, void* context) {
  PhysicsWorld::onSubStep(subStepDt, context);
}
}  // namespace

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
  b2World_SetSubStepCallback(impl_->worldId, &subStepThunk, this);
  ensureGround();
}

void PhysicsWorld::destroy() {
  pointerUp();
  clearJoints();
  destroyWalls();
  if (B2_IS_NON_NULL(impl_->worldId)) {
    b2DestroyWorld(impl_->worldId);
    impl_->worldId = b2_nullWorldId;
  }
  impl_->bodies.clear();
  impl_->idToIndex.clear();
  impl_->figureToIndex.clear();
  impl_->bodyFigureIds.clear();
  impl_->figureShapes.clear();
  impl_->groundBodyId = b2_nullBodyId;
  staticBodies_.clear();
  staticFigures_.clear();
  impl_->bodyOrder.clear();
  impl_->figureOrder.clear();
  orderedBodies_.clear();
  orderedFigures_.clear();
  clearEventRuntime();
  impl_->sensorReporting = false;
  impl_->contactReporting = false;
  impl_->staticContactReporting = false;
  impl_->sensorFigureCount = 0;
  impl_->contactFigureCount = 0;
  impl_->staticContactFigureCount = 0;
  impl_->notedReportingFigures.clear();
  impl_->sensorObservers.clear();
  impl_->contactObservers.clear();
  impl_->dirtyReconcileFigures.clear();
  impl_->reconcileAllObservers = false;
  impl_->lifetimes.clear();
  impl_->lifetimeHeap.clear();
  impl_->emitters.clear();
  impl_->bodyEmitter.clear();
  impl_->emitterLiveCount.clear();
  impl_->nextEmitterId = 1;
  impl_->nextLifetimeToken = 1;
  impl_->emitterCursor = 0;
  impl_->topologyChanged = false;
  impl_->stepIndex = 0;
  nextBodyId_ = 1;
  nextFigureId_ = 1;
  nextJointId_ = 1;
}

void PhysicsWorld::clearBodies() {
  pointerUp();
  clearJoints();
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
  impl_->figureToIndex.clear();
  impl_->bodyFigureIds.clear();
  impl_->figureShapes.clear();
  impl_->angleTracks.clear();
  staticBodies_.clear();
  staticFigures_.clear();
  impl_->bodyOrder.clear();
  impl_->figureOrder.clear();
  orderedBodies_.clear();
  orderedFigures_.clear();
  clearEventRuntime();
  impl_->sensorReporting = false;
  impl_->contactReporting = false;
  impl_->staticContactReporting = false;
  impl_->sensorFigureCount = 0;
  impl_->contactFigureCount = 0;
  impl_->staticContactFigureCount = 0;
  impl_->notedReportingFigures.clear();
  impl_->sensorObservers.clear();
  impl_->contactObservers.clear();
  impl_->dirtyReconcileFigures.clear();
  impl_->reconcileAllObservers = false;
  impl_->lifetimes.clear();
  impl_->lifetimeHeap.clear();
  impl_->emitters.clear();
  impl_->bodyEmitter.clear();
  impl_->emitterLiveCount.clear();
  impl_->nextEmitterId = 1;
  impl_->nextLifetimeToken = 1;
  impl_->emitterCursor = 0;
  impl_->topologyChanged = false;
  impl_->stepEvents.clear();
  impl_->bodyGeneration.clear();
  impl_->figureGeneration.clear();
  impl_->jointGeneration.clear();
  impl_->emitterGeneration.clear();
}

void PhysicsWorld::adoptScene(const DemoSceneResult& scene) {
  staticBodies_ = scene.bodies;
  bounds_ = scene.bounds;
  walls_ = {};
  impl_->bodies = scene.bodyIds;
  impl_->idToIndex.clear();
  staticFigures_.clear();
  impl_->figureShapes.clear();
  for (std::size_t i = 0; i < staticBodies_.size(); ++i) {
    impl_->idToIndex[staticBodies_[i].id] = i;
    SceneBodyRecord record;
    record.desc = staticBodies_[i];
    record.density = staticBodies_[i].density;
    record.friction = staticBodies_[i].friction;
    record.restitution = staticBodies_[i].restitution;
    FigureStaticDesc figure = makeFigureFromBody(record, allocateFigureId());
    staticFigures_.push_back(figure);
    impl_->figureShapes.emplace_back();
    if (i < impl_->bodies.size() && b2Body_IsValid(impl_->bodies[i])) {
      const int count = b2Body_GetShapeCount(impl_->bodies[i]);
      std::vector<b2ShapeId> shapes(static_cast<std::size_t>(std::max(count, 0)));
      if (count > 0) {
        b2Body_GetShapes(impl_->bodies[i], shapes.data(), count);
      }
      for (const b2ShapeId shapeId : shapes) {
        b2Shape_SetUserData(shapeId, reinterpret_cast<void*>(static_cast<uintptr_t>(figure.id)));
      }
      impl_->figureShapes.back() = std::move(shapes);
    }
    indexFigure(staticFigures_.size() - 1);
  }
  rebuildDrawOrder();
  rebuildWalls();
}

void PhysicsWorld::rebuildDemoScene() {
  clearBodies();
  if (B2_IS_NULL(impl_->worldId)) {
    return;
  }
  adoptScene(buildDemoScene(impl_->worldId, seed_));
  syncNextBodyId();
}

void PhysicsWorld::configureWorld(const SceneBounds& bounds, const SceneWalls& walls) {
  bounds_ = bounds;
  walls_ = walls;
  rebuildWalls();
}

void PhysicsWorld::loadEmptyScene() {
  clearBodies();
  nextBodyId_ = 1;
  nextJointId_ = 1;
  scripts_ = {};
  rebuildWalls();
}

void PhysicsWorld::destroyWalls() {
  if (!impl_) {
    return;
  }
  for (b2BodyId& wall : impl_->walls) {
    if (B2_IS_NON_NULL(wall) && b2Body_IsValid(wall)) {
      b2DestroyBody(wall);
    }
    wall = b2_nullBodyId;
  }
}

void PhysicsWorld::rebuildWalls() {
  destroyWalls();
  if (B2_IS_NULL(impl_->worldId)) {
    return;
  }
  const float width = bounds_.maxX - bounds_.minX;
  const float height = bounds_.maxY - bounds_.minY;
  if (!(width > 0.0f) || !(height > 0.0f)) {
    return;
  }
  const float thickness = 2.0f;
  const float cx = (bounds_.minX + bounds_.maxX) * 0.5f;
  const float cy = (bounds_.minY + bounds_.maxY) * 0.5f;
  const bool enabled[4] = {walls_.left, walls_.right, walls_.bottom, walls_.top};
  const float posX[4] = {bounds_.minX - thickness * 0.5f, bounds_.maxX + thickness * 0.5f, cx, cx};
  const float posY[4] = {cy, cy, bounds_.minY - thickness * 0.5f, bounds_.maxY + thickness * 0.5f};
  const float halfW[4] = {thickness * 0.5f, thickness * 0.5f, width * 0.5f + thickness, width * 0.5f + thickness};
  const float halfH[4] = {height * 0.5f, height * 0.5f, thickness * 0.5f, thickness * 0.5f};
  for (int i = 0; i < 4; ++i) {
    if (!enabled[i]) {
      continue;
    }
    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = b2_staticBody;
    bodyDef.position = {posX[i], posY[i]};
    const b2BodyId bodyId = b2CreateBody(impl_->worldId, &bodyDef);
    b2ShapeDef shapeDef = b2DefaultShapeDef();
    shapeDef.material.friction = 0.7f;
    shapeDef.material.restitution = 0.05f;
    fillCollisionFilter(shapeDef, kAllCollisionLayers);
    const b2Polygon box = b2MakeBox(halfW[i], halfH[i]);
    b2CreatePolygonShape(bodyId, &shapeDef, &box);
    impl_->walls[i] = bodyId;
  }
}

const std::vector<BodyStaticDesc>& PhysicsWorld::staticBodies() const {
  orderedBodies_.clear();
  orderedBodies_.reserve(impl_->bodyOrder.size());
  for (std::uint32_t id : impl_->bodyOrder) {
    const BodyStaticDesc* body = findStaticBody(id);
    if (body) {
      orderedBodies_.push_back(*body);
    }
  }
  return orderedBodies_;
}

const std::vector<FigureStaticDesc>& PhysicsWorld::staticFigures() const {
  orderedFigures_.clear();
  orderedFigures_.reserve(impl_->figureOrder.size());
  for (std::uint32_t id : impl_->figureOrder) {
    const FigureStaticDesc* figure = findFigure(id);
    if (figure) {
      orderedFigures_.push_back(*figure);
    }
  }
  return orderedFigures_;
}

const BodyStaticDesc* PhysicsWorld::findStaticBody(std::uint32_t id) const {
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= staticBodies_.size() || staticBodies_[it->second].id != id) {
    return nullptr;
  }
  return &staticBodies_[it->second];
}

void PhysicsWorld::refreshStaticMaterials() {
  for (std::size_t i = 0; i < staticFigures_.size() && i < impl_->figureShapes.size(); ++i) {
    if (impl_->figureShapes[i].empty()) {
      continue;
    }
    const b2ShapeId shapeId = impl_->figureShapes[i].front();
    staticFigures_[i].density = b2Shape_GetDensity(shapeId);
    staticFigures_[i].friction = b2Shape_GetFriction(shapeId);
    staticFigures_[i].restitution = b2Shape_GetRestitution(shapeId);
  }
  for (std::size_t i = 0; i < staticBodies_.size(); ++i) {
    syncPrimaryBodyDesc(i);
  }
}

void PhysicsWorld::captureScene(SceneCapture& out) const {
  out.bounds = bounds_;
  out.walls = walls_;
  out.bodies.clear();
  out.joints = joints_;
  out.emitters.clear();
  out.emitters.reserve(impl_->emitters.size());
  for (const auto& entry : impl_->emitters) {
    out.emitters.push_back(entry.second);
  }
  out.bodies.reserve(staticBodies_.size());
  for (std::uint32_t orderedId : impl_->bodyOrder) {
    const auto indexIt = impl_->idToIndex.find(orderedId);
    if (indexIt == impl_->idToIndex.end() || indexIt->second >= staticBodies_.size()) {
      continue;
    }
    const std::size_t i = indexIt->second;
    SceneBodyRecord record;
    record.desc = staticBodies_[i];
    if (i < impl_->bodies.size() && b2Body_IsValid(impl_->bodies[i])) {
      const b2BodyId bodyId = impl_->bodies[i];
      const b2Pos p = b2Body_GetPosition(bodyId);
      const b2Vec2 v = b2Body_GetLinearVelocity(bodyId);
      record.x = static_cast<float>(p.x);
      record.y = static_cast<float>(p.y);
      record.angle = b2Rot_GetAngle(b2Body_GetRotation(bodyId));
      record.vx = v.x;
      record.vy = v.y;
      record.omega = b2Body_GetAngularVelocity(bodyId);
      record.mass = b2Body_GetMass(bodyId);
      record.inertia = b2Body_GetRotationalInertia(bodyId);
      record.linearDamping = b2Body_GetLinearDamping(bodyId);
      record.angularDamping = b2Body_GetAngularDamping(bodyId);
      record.awake = b2Body_IsAwake(bodyId);
      b2ShapeId shapeId = b2_nullShapeId;
      if (b2Body_GetShapes(bodyId, &shapeId, 1) > 0) {
        record.density = b2Shape_GetDensity(shapeId);
        record.friction = b2Shape_GetFriction(shapeId);
        record.restitution = b2Shape_GetRestitution(shapeId);
      }
    }
    for (std::uint32_t figureId : bodyFigureIds(record.desc.id)) {
      const FigureStaticDesc* figure = findFigure(figureId);
      if (figure) {
        record.figures.push_back(*figure);
      }
    }
    const auto lifetimeIt = impl_->lifetimes.find(record.desc.id);
    if (lifetimeIt != impl_->lifetimes.end()) {
      record.lifetime = lifetimeIt->second.settings;
      if (record.lifetime.enabled) {
        const float remainSteps = lifetimeIt->second.deadlineStep > impl_->stepIndex
                                      ? static_cast<float>(lifetimeIt->second.deadlineStep - impl_->stepIndex)
                                      : 0.0f;
        record.lifetime.remaining = remainSteps * impl_->physicsDt;
      }
    }
    const auto emitterIt = impl_->bodyEmitter.find(record.desc.id);
    if (emitterIt != impl_->bodyEmitter.end() && impl_->emitters.find(emitterIt->second) != impl_->emitters.end()) {
      record.emitterId = emitterIt->second;
    }
    if (!record.figures.empty()) {
      record.density = record.figures.front().density;
      record.friction = record.figures.front().friction;
      record.restitution = record.figures.front().restitution;
    }
    out.bodies.push_back(record);
  }
  out.scripts = scripts_;
}

bool PhysicsWorld::addBody(const SceneBodyRecord& record) {
  if (B2_IS_NULL(impl_->worldId)) {
    return false;
  }
  if (record.desc.id == 0 || impl_->idToIndex.find(record.desc.id) != impl_->idToIndex.end() || !std::isfinite(record.x) ||
      !std::isfinite(record.y) || !std::isfinite(record.angle) || !std::isfinite(record.vx) || !std::isfinite(record.vy) ||
      !std::isfinite(record.omega) || !(record.density > 0.0f) || !std::isfinite(record.density) ||
      !std::isfinite(record.friction) || record.friction < 0.0f || !std::isfinite(record.restitution) ||
      record.restitution < 0.0f || !std::isfinite(record.linearDamping) || record.linearDamping < 0.0f ||
      !std::isfinite(record.angularDamping) || record.angularDamping < 0.0f) {
    return false;
  }
  if (record.desc.kind != BodyKind::Dynamic && record.desc.kind != BodyKind::Static) {
    return false;
  }
  if (record.desc.shape != ShapeKind::Circle && record.desc.shape != ShapeKind::Box && record.desc.shape != ShapeKind::Polygon) {
    return false;
  }

  b2BodyDef bodyDef = b2DefaultBodyDef();
  bodyDef.type = record.desc.kind == BodyKind::Static ? b2_staticBody : b2_dynamicBody;
  bodyDef.position = {record.x, record.y};
  bodyDef.rotation = b2MakeRot(record.angle);
  bodyDef.linearVelocity = {record.vx, record.vy};
  bodyDef.angularVelocity = record.omega;
  bodyDef.linearDamping = record.linearDamping;
  bodyDef.angularDamping = record.angularDamping;
  const bool compound = record.figures.size() > 1;
  const bool unlockedCircle = !compound && ((record.figures.size() == 1 && record.figures[0].shape == ShapeKind::Circle &&
                                             !record.figures[0].limitRotation) ||
                                            (record.figures.empty() && record.desc.shape == ShapeKind::Circle && !record.desc.limitRotation));
  bodyDef.allowFastRotation = unlockedCircle;
  const b2BodyId bodyId = b2CreateBody(impl_->worldId, &bodyDef);
  if (B2_IS_NULL(bodyId)) {
    return false;
  }

  if (!record.figures.empty()) {
    if (record.figures.size() > static_cast<std::size_t>(kMaxFiguresPerBody)) {
      b2DestroyBody(bodyId);
      return false;
    }
    staticBodies_.push_back(record.desc);
    impl_->bodies.push_back(bodyId);
    impl_->idToIndex[record.desc.id] = staticBodies_.size() - 1;
    if (std::find(impl_->bodyOrder.begin(), impl_->bodyOrder.end(), record.desc.id) == impl_->bodyOrder.end()) {
      impl_->bodyOrder.push_back(record.desc.id);
    }
    int shapes = 0;
    for (FigureStaticDesc figure : record.figures) {
      if (figure.id == 0 || impl_->figureToIndex.find(figure.id) != impl_->figureToIndex.end()) {
        destroyBody(record.desc.id);
        return false;
      }
      if (nextFigureId_ != 0 && figure.id >= nextFigureId_) {
        nextFigureId_ = figure.id == 0xffffffffu ? 0 : figure.id + 1;
      }
      figure.bodyId = record.desc.id;
      staticFigures_.push_back(figure);
      impl_->figureShapes.emplace_back();
      indexFigure(staticFigures_.size() - 1);
      if (!attachFigureShapes(staticFigures_.size() - 1, bodyId)) {
        destroyBody(record.desc.id);
        return false;
      }
      noteFigureReporting(staticFigures_.back(), 1);
      applyFigureEventFlags(staticFigures_.size() - 1);
      shapes += static_cast<int>(impl_->figureShapes.back().size());
    }
    if (shapes > kMaxCollisionShapesPerBody) {
      destroyBody(record.desc.id);
      return false;
    }
    b2Body_SetTransform(bodyId, {record.x, record.y}, b2MakeRot(record.angle));
    b2Body_SetLinearVelocity(bodyId, {record.vx, record.vy});
    b2Body_SetAngularVelocity(bodyId, record.omega);
    b2Body_SetAwake(bodyId, record.awake);
    b2Body_SetUserData(bodyId, reinterpret_cast<void*>(static_cast<uintptr_t>(record.desc.id)));
    b2Body_UpdateMassFromShapes(bodyId);
    syncPrimaryBodyDesc(staticBodies_.size() - 1);
    syncEventReportingMode();
    scheduleLifetime(record.desc.id, record.lifetime, record.lifetime.remaining <= 0.0f);
    if (record.emitterId != 0 && impl_->emitters.find(record.emitterId) != impl_->emitters.end()) {
      impl_->bodyEmitter[record.desc.id] = record.emitterId;
      impl_->emitterLiveCount[record.emitterId] += 1;
    }
    return true;
  }

  b2ShapeDef shapeDef = b2DefaultShapeDef();
  shapeDef.density = record.density;
  shapeDef.material.friction = record.friction;
  shapeDef.material.restitution = record.restitution;
  fillCollisionFilter(shapeDef, record.desc.collisionLayers);
  shapeDef.enableSensorEvents = impl_->sensorReporting;
  shapeDef.enableContactEvents = impl_->staticContactReporting && record.desc.kind == BodyKind::Dynamic;

  std::vector<Vec2> polygonContour = record.desc.vertices;
  float spawnX = record.x;
  float spawnY = record.y;

  if (record.desc.shape == ShapeKind::Circle) {
    if (!circleRadiusValid(record.desc.radius) || !std::isfinite(record.desc.radius)) {
      b2DestroyBody(bodyId);
      return false;
    }
    const b2Circle circle{{0.0f, 0.0f}, record.desc.radius};
    b2CreateCircleShape(bodyId, &shapeDef, &circle);
  } else if (record.desc.shape == ShapeKind::Box) {
    if (!boxHalfValid(record.desc.halfWidth) || !boxHalfValid(record.desc.halfHeight) || !std::isfinite(record.desc.halfWidth) ||
        !std::isfinite(record.desc.halfHeight)) {
      b2DestroyBody(bodyId);
      return false;
    }
    const b2Polygon box = b2MakeBox(record.desc.halfWidth, record.desc.halfHeight);
    b2CreatePolygonShape(bodyId, &shapeDef, &box);
  } else {
    PolygonBuild built;
    if (!buildPolygonCollision(record.desc.vertices, built)) {
      b2DestroyBody(bodyId);
      return false;
    }
    float originX = record.x;
    float originY = record.y;
    if (record.polygonWorldVertices) {
      originX = built.centroid.x;
      originY = built.centroid.y;
      if (!recenterPolygon(built)) {
        b2DestroyBody(bodyId);
        return false;
      }
    }
    for (const std::vector<Vec2>& part : built.parts) {
      b2Vec2 points[kMaxConvexPartVertices];
      for (std::size_t i = 0; i < part.size(); ++i) {
        points[i] = {part[i].x, part[i].y};
      }
      const b2Hull hull = b2ComputeHull(points, static_cast<int>(part.size()));
      if (hull.count < 3 || !b2ValidateHull(&hull)) {
        b2DestroyBody(bodyId);
        return false;
      }
      const b2Polygon poly = b2MakePolygon(&hull, 0.0f);
      const b2ShapeId shapeId = b2CreatePolygonShape(bodyId, &shapeDef, &poly);
      if (B2_IS_NULL(shapeId)) {
        b2DestroyBody(bodyId);
        return false;
      }
    }
    polygonContour = built.contour;
    spawnX = originX;
    spawnY = originY;
  }

  b2Body_SetTransform(bodyId, {spawnX, spawnY}, b2MakeRot(record.polygonWorldVertices ? 0.0f : record.angle));
  b2Body_SetLinearVelocity(bodyId, {record.vx, record.vy});
  b2Body_SetAngularVelocity(bodyId, record.omega);
  b2Body_SetAwake(bodyId, record.awake);
  b2Body_SetUserData(bodyId, reinterpret_cast<void*>(static_cast<uintptr_t>(record.desc.id)));

  BodyStaticDesc desc = record.desc;
  desc.density = record.density;
  desc.friction = record.friction;
  desc.restitution = record.restitution;
  desc.limitRotation = desc.shape == ShapeKind::Circle ? record.desc.limitRotation : true;
  desc.collisionLayers = record.desc.collisionLayers;
  if (desc.shape == ShapeKind::Polygon) {
    desc.vertices = polygonContour;
  }
  if (desc.shape == ShapeKind::Box && desc.vertices.empty()) {
    desc.vertices = {{-desc.halfWidth, -desc.halfHeight},
                     {desc.halfWidth, -desc.halfHeight},
                     {desc.halfWidth, desc.halfHeight},
                     {-desc.halfWidth, desc.halfHeight}};
  }
  staticBodies_.push_back(desc);
  impl_->bodies.push_back(bodyId);
  impl_->idToIndex[desc.id] = staticBodies_.size() - 1;
  if (std::find(impl_->bodyOrder.begin(), impl_->bodyOrder.end(), desc.id) == impl_->bodyOrder.end()) {
    impl_->bodyOrder.push_back(desc.id);
  }
  SceneBodyRecord figureRecord = record;
  figureRecord.desc = desc;
  FigureStaticDesc figure = makeFigureFromBody(figureRecord, allocateFigureId());
  staticFigures_.push_back(figure);
  impl_->figureShapes.emplace_back();
  const int count = b2Body_GetShapeCount(bodyId);
  std::vector<b2ShapeId> shapes(static_cast<std::size_t>(std::max(count, 0)));
  if (count > 0) {
    b2Body_GetShapes(bodyId, shapes.data(), count);
  }
  for (const b2ShapeId shapeId : shapes) {
    b2Shape_SetUserData(shapeId, reinterpret_cast<void*>(static_cast<uintptr_t>(figure.id)));
  }
  impl_->figureShapes.back() = std::move(shapes);
  indexFigure(staticFigures_.size() - 1);
  noteFigureReporting(staticFigures_.back(), 1);
  applyFigureEventFlags(staticFigures_.size() - 1);
  syncEventReportingMode();
  scheduleLifetime(record.desc.id, record.lifetime, record.lifetime.remaining <= 0.0f);
  if (record.emitterId != 0 && impl_->emitters.find(record.emitterId) != impl_->emitters.end()) {
    impl_->bodyEmitter[record.desc.id] = record.emitterId;
    impl_->emitterLiveCount[record.emitterId] += 1;
  }
  noteEntityCreated(ScriptOwnerKind::Body, record.desc.id);
  for (std::uint32_t figureId : bodyFigureIds(record.desc.id)) {
    noteEntityCreated(ScriptOwnerKind::Figure, figureId);
  }
  return true;
}

bool PhysicsWorld::loadScene(const SceneCapture& scene) {
  if (B2_IS_NULL(impl_->worldId)) {
    return false;
  }
  if (!std::isfinite(scene.bounds.minX) || !std::isfinite(scene.bounds.minY) || !std::isfinite(scene.bounds.maxX) ||
      !std::isfinite(scene.bounds.maxY) || !(scene.bounds.minX < scene.bounds.maxX) || !(scene.bounds.minY < scene.bounds.maxY)) {
    return false;
  }
  if (!validateLoadedScene(scene)) {
    return false;
  }

  publishTransmissionPhases();
  SceneCapture live;
  captureScene(live);
  const std::uint32_t liveNextBody = nextBodyId_;
  const std::uint32_t liveNextJoint = nextJointId_;
  const auto restoreLive = [&]() {
    pointerUp();
    clearBodies();
    bounds_ = live.bounds;
    walls_ = live.walls;
    for (const EmitterRecord& emitter : live.emitters) {
      spawnEmitter(emitter);
    }
    for (const SceneBodyRecord& record : live.bodies) {
      addBody(record);
    }
    for (const JointRecord& joint : live.joints) {
      restoreJoint(joint);
    }
    nextBodyId_ = liveNextBody;
    nextFigureId_ = 1;
    syncNextFigureId();
    nextJointId_ = liveNextJoint;
    scripts_ = live.scripts;
    rebuildWalls();
    refreshEventReporting();
  };

  pointerUp();
  clearBodies();
  bounds_ = scene.bounds;
  walls_ = scene.walls;
  staticBodies_.reserve(scene.bodies.size());
  impl_->bodies.reserve(scene.bodies.size());

  for (const EmitterRecord& emitter : scene.emitters) {
    if (spawnEmitter(emitter) == 0) {
      restoreLive();
      return false;
    }
  }
  for (const SceneBodyRecord& record : scene.bodies) {
    if (!addBody(record)) {
      restoreLive();
      return false;
    }
    if (record.lifetime.enabled && !(record.lifetime.remaining > 0.0f)) {
      scheduleLifetime(record.desc.id, record.lifetime, false);
    }
  }
  syncNextBodyId();
  syncNextFigureId();
  for (const JointRecord& joint : scene.joints) {
    if (restoreJoint(joint) == 0) {
      restoreLive();
      return false;
    }
  }
  syncNextJointId();
  rebuildWalls();
  scripts_ = scene.scripts;
  pruneScriptBindings();
  clearEventRuntime();
  refreshEventReporting();
  dropUnusedAngleTracks();
  impl_->topologyChanged = true;
  return true;
}

void PhysicsWorld::syncNextBodyId() {
  std::uint32_t maxId = 0;
  for (const BodyStaticDesc& body : staticBodies_) {
    maxId = std::max(maxId, body.id);
  }
  nextBodyId_ = maxId == 0xffffffffu ? 0 : maxId + 1;
}

std::uint32_t PhysicsWorld::allocateBodyId() {
  if (nextBodyId_ == 0) {
    return 0;
  }
  const std::uint32_t id = nextBodyId_;
  nextBodyId_ = id == 0xffffffffu ? 0 : id + 1;
  return id;
}

std::uint32_t PhysicsWorld::nextBodyId() const {
  return nextBodyId_;
}

std::uint32_t PhysicsWorld::spawnBody(const SceneBodyRecord& record) {
  SceneBodyRecord spawned = record;
  if (spawned.desc.id == 0) {
    spawned.desc.id = allocateBodyId();
    if (spawned.desc.id == 0) {
      return 0;
    }
  } else if (nextBodyId_ != 0 && spawned.desc.id >= nextBodyId_) {
    nextBodyId_ = spawned.desc.id == 0xffffffffu ? 0 : spawned.desc.id + 1;
  }
  if (!assignSpawnFigureIds(spawned) || !addBody(spawned)) {
    return 0;
  }
  return spawned.desc.id;
}

void PhysicsWorld::rebuildIdIndex() {
  impl_->idToIndex.clear();
  for (std::size_t i = 0; i < staticBodies_.size(); ++i) {
    impl_->idToIndex[staticBodies_[i].id] = i;
  }
}

void PhysicsWorld::rebuildDrawOrder() {
  impl_->bodyOrder.clear();
  impl_->figureOrder.clear();
  impl_->bodyOrder.reserve(staticBodies_.size());
  impl_->figureOrder.reserve(staticFigures_.size());
  for (const BodyStaticDesc& body : staticBodies_) {
    impl_->bodyOrder.push_back(body.id);
  }
  for (const FigureStaticDesc& figure : staticFigures_) {
    impl_->figureOrder.push_back(figure.id);
  }
}

void PhysicsWorld::eraseOrderedId(std::vector<std::uint32_t>& order, std::uint32_t id) {
  order.erase(std::remove(order.begin(), order.end(), id), order.end());
}

void PhysicsWorld::swapRemoveBodyAt(std::size_t index, bool updateOrder) {
  if (index >= staticBodies_.size()) {
    return;
  }
  const std::uint32_t id = staticBodies_[index].id;
  const std::size_t last = staticBodies_.size() - 1;
  if (index != last) {
    staticBodies_[index] = std::move(staticBodies_[last]);
    if (last < impl_->bodies.size()) {
      impl_->bodies[index] = impl_->bodies[last];
    }
    impl_->idToIndex[staticBodies_[index].id] = index;
  }
  staticBodies_.pop_back();
  if (!impl_->bodies.empty()) {
    impl_->bodies.pop_back();
  }
  impl_->idToIndex.erase(id);
  if (updateOrder) {
    eraseOrderedId(impl_->bodyOrder, id);
  }
}

void PhysicsWorld::swapRemoveFigureAt(std::size_t index, bool updateOrder) {
  if (index >= staticFigures_.size()) {
    return;
  }
  const std::uint32_t id = staticFigures_[index].id;
  const std::size_t last = staticFigures_.size() - 1;
  if (index != last) {
    staticFigures_[index] = std::move(staticFigures_[last]);
    if (last < impl_->figureShapes.size()) {
      impl_->figureShapes[index] = std::move(impl_->figureShapes[last]);
    }
    impl_->figureToIndex[staticFigures_[index].id] = index;
  }
  staticFigures_.pop_back();
  if (!impl_->figureShapes.empty()) {
    impl_->figureShapes.pop_back();
  }
  impl_->figureToIndex.erase(id);
  if (updateOrder) {
    eraseOrderedId(impl_->figureOrder, id);
  }
}

bool PhysicsWorld::destroyBody(std::uint32_t id) {
  return destroyBodies({id});
}

bool PhysicsWorld::setBodyTransform(std::uint32_t id, float x, float y, float angle) {
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(angle)) {
    return false;
  }
  const b2BodyId bodyId = impl_->bodies[it->second];
  if (!b2Body_IsValid(bodyId)) {
    return false;
  }
  const b2Pos oldPos = b2Body_GetPosition(bodyId);
  const float oldAngle = b2Rot_GetAngle(b2Body_GetRotation(bodyId));
  b2Body_SetTransform(bodyId, {x, y}, b2MakeRot(angle));
  b2Body_SetAwake(bodyId, true);
  followWorldJoints({id}, {static_cast<float>(oldPos.x)}, {static_cast<float>(oldPos.y)}, {oldAngle});
  recaptureRotatedTransmissions({id}, {oldAngle}, {angle});
  return true;
}

void PhysicsWorld::followWorldJoints(
    const std::vector<std::uint32_t>& ids,
    const std::vector<float>& oldX,
    const std::vector<float>& oldY,
    const std::vector<float>& oldAngle) {
  lastJointFrameUpdates_.clear();
  if (ids.size() != oldX.size() || ids.size() != oldY.size() || ids.size() != oldAngle.size()) {
    return;
  }
  std::unordered_map<std::uint32_t, std::size_t> moved;
  for (std::size_t i = 0; i < ids.size(); ++i) {
    moved[ids[i]] = i;
  }
  for (JointRecord& record : joints_) {
    if (record.kind != JointKind::Revolute && record.kind != JointKind::Weld) {
      continue;
    }
    const bool worldA = record.bodyA == 0;
    const bool worldB = record.bodyB == 0;
    if (worldA == worldB) {
      continue;
    }
    const std::uint32_t bodyId = worldA ? record.bodyB : record.bodyA;
    const auto found = moved.find(bodyId);
    if (found == moved.end()) {
      continue;
    }
    const auto bodyIt = impl_->idToIndex.find(bodyId);
    if (bodyIt == impl_->idToIndex.end() || bodyIt->second >= impl_->bodies.size()) {
      continue;
    }
    const b2BodyId handle = impl_->bodies[bodyIt->second];
    if (!b2Body_IsValid(handle) || B2_IS_NULL(impl_->groundBodyId) || !b2Body_IsValid(impl_->groundBodyId)) {
      continue;
    }
    const std::size_t slot = found->second;
    const b2Pos now = b2Body_GetPosition(handle);
    const float nowAngle = b2Rot_GetAngle(b2Body_GetRotation(handle));
    const float delta = nowAngle - oldAngle[slot];
    const float c = std::cos(delta);
    const float s = std::sin(delta);
    Vec2& worldAnchor = worldA ? record.localAnchorA : record.localAnchorB;
    float& worldFrameAngle = worldA ? record.localAngleA : record.localAngleB;
    const b2Pos worldOld = b2Body_GetWorldPoint(impl_->groundBodyId, {worldAnchor.x, worldAnchor.y});
    const float dx = static_cast<float>(worldOld.x) - oldX[slot];
    const float dy = static_cast<float>(worldOld.y) - oldY[slot];
    const b2Vec2 worldNew{static_cast<float>(now.x) + dx * c - dy * s, static_cast<float>(now.y) + dx * s + dy * c};
    const b2Vec2 localNew = b2Body_GetLocalPoint(impl_->groundBodyId, worldNew);
    const float localAngleNew = worldFrameAngle + delta;
    if (std::fabs(localNew.x - worldAnchor.x) < 1.0e-7f && std::fabs(localNew.y - worldAnchor.y) < 1.0e-7f &&
        std::fabs(delta) < 1.0e-7f) {
      continue;
    }
    worldAnchor = {localNew.x, localNew.y};
    worldFrameAngle = localAngleNew;
    const auto jointIt = impl_->jointIndex.find(record.id);
    if (jointIt == impl_->jointIndex.end() || jointIt->second >= impl_->jointHandles.size()) {
      continue;
    }
    const b2JointId jointId = impl_->jointHandles[jointIt->second];
    if (!b2Joint_IsValid(jointId)) {
      continue;
    }
    const b2Transform frame{{worldAnchor.x, worldAnchor.y}, b2MakeRot(worldFrameAngle)};
    if (worldA) {
      b2Joint_SetLocalFrameA(jointId, frame);
    } else {
      b2Joint_SetLocalFrameB(jointId, frame);
    }
    lastJointFrameUpdates_.push_back(record.id);
  }
}

bool PhysicsWorld::setBodyKind(std::uint32_t id, BodyKind kind) {
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size()) {
    return false;
  }
  const b2BodyId bodyId = impl_->bodies[it->second];
  if (!b2Body_IsValid(bodyId)) {
    return false;
  }
  if (drag_.active && drag_.bodyId == id) {
    pointerUp();
  }
  b2Body_SetType(bodyId, kind == BodyKind::Static ? b2_staticBody : b2_dynamicBody);
  if (kind == BodyKind::Static) {
    b2Body_SetLinearVelocity(bodyId, {0.0f, 0.0f});
    b2Body_SetAngularVelocity(bodyId, 0.0f);
  }
  b2Body_SetAwake(bodyId, true);
  staticBodies_[it->second].kind = kind;
  refreshEventReporting();
  for (std::uint32_t figureId : bodyFigureIds(id)) {
    const auto figureIt = impl_->figureToIndex.find(figureId);
    if (figureIt != impl_->figureToIndex.end()) {
      applyFigureEventFlags(figureIt->second);
    }
  }
  return true;
}

bool PhysicsWorld::setBodyMaterial(std::uint32_t id, const MaterialPatch& patch, bool& changed) {
  changed = false;
  if (!patch.hasDensity && !patch.hasFriction && !patch.hasRestitution) {
    return false;
  }
  if (patch.hasDensity && (!(patch.density > 0.0f) || !std::isfinite(patch.density))) {
    return false;
  }
  if (patch.hasFriction && (!std::isfinite(patch.friction) || patch.friction < 0.0f)) {
    return false;
  }
  if (patch.hasRestitution && (!std::isfinite(patch.restitution) || patch.restitution < 0.0f)) {
    return false;
  }
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size()) {
    return false;
  }
  const b2BodyId bodyId = impl_->bodies[it->second];
  if (!b2Body_IsValid(bodyId)) {
    return false;
  }
  const int shapeCount = b2Body_GetShapeCount(bodyId);
  if (shapeCount <= 0) {
    return false;
  }
  std::vector<b2ShapeId> shapes(static_cast<std::size_t>(shapeCount));
  if (b2Body_GetShapes(bodyId, shapes.data(), shapeCount) <= 0) {
    return false;
  }
  bool densityChanged = false;
  for (std::uint32_t figureId : bodyFigureIds(id)) {
    bool figureChanged = false;
    if (!setFigureMaterial(figureId, patch, figureChanged, false)) {
      return false;
    }
    densityChanged = densityChanged || (figureChanged && patch.hasDensity);
    changed = changed || figureChanged;
  }
  if (densityChanged) {
    b2Body_UpdateMassFromShapes(bodyId);
  }
  if (changed) {
    b2Body_SetAwake(bodyId, true);
    if (it->second < staticBodies_.size()) {
      syncPrimaryBodyDesc(it->second);
    }
  }
  return true;
}

bool PhysicsWorld::setBodyAppearance(std::uint32_t id, const AppearancePatch& patch, bool& changed) {
  changed = false;
  if (!patch.hasColor && !patch.hasShowBorder && !patch.hasText) {
    return false;
  }
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= staticBodies_.size()) {
    return false;
  }
  AppearancePatch clipped = patch;
  if (clipped.hasText && clipped.text.size() > 512) {
    clipped.text = clipped.text.substr(0, 512);
  }
  for (std::uint32_t figureId : bodyFigureIds(id)) {
    bool figureChanged = false;
    if (!setFigureAppearance(figureId, clipped, figureChanged)) {
      return false;
    }
    changed = changed || figureChanged;
  }
  return true;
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

  if (!impl_->emitterBudgetFresh) {
    impl_->emitterSpawnBudget = kEmitterSpawnBudgetPerStep;
  }
  impl_->emitterBudgetFresh = false;
  wakeTransmissionGraph();
  impl_->stepEvents.clear();
  b2World_Step(impl_->worldId, dt, substeps);
  impl_->stepIndex += 1;
  impl_->physicsDt = dt > 0.0f ? dt : impl_->physicsDt;
  collectFigureEvents();
  expireLifetimes();
  tickEmitters();
  reconcileAngleTracks();
  wakeTransmissionGraph();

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

  b2BodyId grabbed = b2_nullBodyId;
  const b2Pos point{worldX, worldY};
  for (int i = static_cast<int>(impl_->bodies.size()) - 1; i >= 0; --i) {
    const b2BodyId bodyId = impl_->bodies[static_cast<std::size_t>(i)];
    if (!b2Body_IsValid(bodyId) || b2Body_GetType(bodyId) != b2_dynamicBody) {
      continue;
    }
    if (bodyContainsWorldPoint(bodyId, point)) {
      grabbed = bodyId;
      break;
    }
  }
  if (B2_IS_NULL(grabbed)) {
    return false;
  }

  pendingCursorX_ = worldX;
  pendingCursorY_ = worldY;
  impl_->mouseCursorX = worldX;
  impl_->mouseCursorY = worldY;
  impl_->grabbedBodyId = grabbed;
  impl_->localGrab = b2Body_GetLocalPoint(grabbed, point);

  b2BodyDef bodyDef = b2DefaultBodyDef();
  bodyDef.type = b2_kinematicBody;
  bodyDef.position = {worldX, worldY};
  bodyDef.enableSleep = false;
  impl_->mouseBodyId = b2CreateBody(impl_->worldId, &bodyDef);

  const b2MassData massData = b2Body_GetMassData(grabbed);
  const float g = std::max(0.1f, b2Length(b2World_GetGravity(impl_->worldId)));
  const float mg = std::max(0.05f, massData.mass) * g;

  b2MotorJointDef jointDef = b2DefaultMotorJointDef();
  jointDef.base.bodyIdA = impl_->mouseBodyId;
  jointDef.base.bodyIdB = grabbed;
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
  drag_.bodyId = bodyUserId(grabbed);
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
  const b2Pos point{worldX, worldY};
  for (int i = static_cast<int>(impl_->bodyOrder.size()) - 1; i >= 0; --i) {
    const auto indexIt = impl_->idToIndex.find(impl_->bodyOrder[static_cast<std::size_t>(i)]);
    if (indexIt == impl_->idToIndex.end() || indexIt->second >= impl_->bodies.size()) {
      continue;
    }
    const b2BodyId handle = impl_->bodies[indexIt->second];
    if (!b2Body_IsValid(handle) || b2Body_GetType(handle) != b2_dynamicBody) {
      continue;
    }
    if (!bodyContainsWorldPoint(handle, point)) {
      continue;
    }
    bodyId = bodyUserId(handle);
    const b2Pos p = b2Body_GetPosition(handle);
    bodyX = static_cast<float>(p.x);
    bodyY = static_cast<float>(p.y);
    return true;
  }
  return false;
}

void PhysicsWorld::applyForceToCenter(std::uint32_t bodyId, float fx, float fy) {
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size()) {
    return;
  }
  b2Body_ApplyForceToCenter(impl_->bodies[it->second], {fx, fy}, true);
}

bool PhysicsWorld::applyForce(std::uint32_t bodyId, float fx, float fy, float worldX, float worldY) {
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !std::isfinite(fx) || !std::isfinite(fy) ||
      !std::isfinite(worldX) || !std::isfinite(worldY)) {
    return false;
  }
  b2Body_ApplyForce(impl_->bodies[it->second], {fx, fy}, {worldX, worldY}, true);
  return true;
}

bool PhysicsWorld::applyLinearImpulse(std::uint32_t bodyId, float ix, float iy, float worldX, float worldY) {
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !std::isfinite(ix) || !std::isfinite(iy) ||
      !std::isfinite(worldX) || !std::isfinite(worldY)) {
    return false;
  }
  b2Body_ApplyLinearImpulse(impl_->bodies[it->second], {ix, iy}, {worldX, worldY}, true);
  return true;
}

bool PhysicsWorld::applyTorque(std::uint32_t bodyId, float torque) {
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !std::isfinite(torque)) {
    return false;
  }
  b2Body_ApplyTorque(impl_->bodies[it->second], torque, true);
  return true;
}

bool PhysicsWorld::applyAngularImpulse(std::uint32_t bodyId, float impulse) {
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !std::isfinite(impulse)) {
    return false;
  }
  b2Body_ApplyAngularImpulse(impl_->bodies[it->second], impulse, true);
  return true;
}

bool PhysicsWorld::readBodyDynamic(std::uint32_t bodyId, BodyDynamicState& out, float& mass, float& inertia) const {
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !b2Body_IsValid(impl_->bodies[it->second])) {
    return false;
  }
  const b2BodyId handle = impl_->bodies[it->second];
  const b2Pos p = b2Body_GetPosition(handle);
  const b2Vec2 v = b2Body_GetLinearVelocity(handle);
  out.id = bodyId;
  out.x = static_cast<float>(p.x);
  out.y = static_cast<float>(p.y);
  out.angle = b2Rot_GetAngle(b2Body_GetRotation(handle));
  out.vx = v.x;
  out.vy = v.y;
  out.omega = b2Body_GetAngularVelocity(handle);
  mass = b2Body_GetMass(handle);
  inertia = b2Body_GetRotationalInertia(handle);
  return true;
}

bool PhysicsWorld::readBodyDamping(std::uint32_t bodyId, float& linear, float& angular) const {
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !b2Body_IsValid(impl_->bodies[it->second])) {
    return false;
  }
  linear = b2Body_GetLinearDamping(impl_->bodies[it->second]);
  angular = b2Body_GetAngularDamping(impl_->bodies[it->second]);
  return true;
}

bool PhysicsWorld::setBodyDamping(std::uint32_t bodyId, bool hasLinear, float linear, bool hasAngular, float angular, bool& changed) {
  changed = false;
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !b2Body_IsValid(impl_->bodies[it->second])) {
    return false;
  }
  if ((hasLinear && (!std::isfinite(linear) || linear < 0.0f)) || (hasAngular && (!std::isfinite(angular) || angular < 0.0f))) {
    return false;
  }
  const b2BodyId handle = impl_->bodies[it->second];
  if (hasLinear) {
    const float current = b2Body_GetLinearDamping(handle);
    if (std::fabs(current - linear) > 1.0e-8f) {
      b2Body_SetLinearDamping(handle, linear);
      changed = true;
    }
  }
  if (hasAngular) {
    const float current = b2Body_GetAngularDamping(handle);
    if (std::fabs(current - angular) > 1.0e-8f) {
      b2Body_SetAngularDamping(handle, angular);
      changed = true;
    }
  }
  return true;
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
      const b2Vec2 velocity = b2Body_GetLinearVelocity(bodyId);
      state.vx = velocity.x;
      state.vy = velocity.y;
      state.omega = b2Body_GetAngularVelocity(bodyId);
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

bool PhysicsWorld::hasWorld() const {
  return B2_IS_NON_NULL(impl_->worldId);
}

bool PhysicsWorld::bodyCenterOfMass(std::uint32_t id, float& x, float& y) const {
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !b2Body_IsValid(impl_->bodies[it->second])) {
    return false;
  }
  const b2Pos center = b2Body_GetWorldCenter(impl_->bodies[it->second]);
  x = static_cast<float>(center.x);
  y = static_cast<float>(center.y);
  return std::isfinite(x) && std::isfinite(y);
}

int PhysicsWorld::collisionShapeCount(std::uint32_t id) const {
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !b2Body_IsValid(impl_->bodies[it->second])) {
    return 0;
  }
  return b2Body_GetShapeCount(impl_->bodies[it->second]);
}

bool PhysicsWorld::assignSpawnFigureIds(SceneBodyRecord& record) {
  std::unordered_set<std::uint32_t> seen;
  for (FigureStaticDesc& figure : record.figures) {
    if (figure.id == 0) {
      figure.id = allocateFigureId();
      if (figure.id == 0) {
        return false;
      }
    } else if (impl_->figureToIndex.find(figure.id) != impl_->figureToIndex.end() || seen.count(figure.id) != 0) {
      return false;
    } else if (nextFigureId_ != 0 && figure.id >= nextFigureId_) {
      nextFigureId_ = figure.id == 0xffffffffu ? 0 : figure.id + 1;
    }
    seen.insert(figure.id);
  }
  return true;
}

void PhysicsWorld::restoreIdCounters(std::uint32_t nextBody, std::uint32_t nextFigure, std::uint32_t nextJoint) {
  if (nextBody == 0 || nextBodyId_ == 0) {
    nextBodyId_ = 0;
  } else {
    nextBodyId_ = std::max(nextBodyId_, nextBody);
  }
  if (nextFigure == 0 || nextFigureId_ == 0) {
    nextFigureId_ = nextFigureId_ == 0 ? 0 : nextFigureId_;
  } else if (nextFigureId_ != 0) {
    nextFigureId_ = std::max(nextFigureId_, nextFigure);
  }
  if (nextJoint == 0 || nextJointId_ == 0) {
    nextJointId_ = 0;
  } else {
    nextJointId_ = std::max(nextJointId_, nextJoint);
  }
}

bool PhysicsWorld::validateLoadedScene(const SceneCapture& scene) const {
  std::unordered_set<std::uint32_t> bodyIds;
  std::unordered_set<std::uint32_t> figureIds;
  std::unordered_map<std::uint32_t, std::uint32_t> figureOwner;
  for (const SceneBodyRecord& body : scene.bodies) {
    if (body.desc.id == 0 || !bodyIds.insert(body.desc.id).second || body.figures.empty() ||
        body.figures.size() > static_cast<std::size_t>(kMaxFiguresPerBody)) {
      return false;
    }
    if (!std::isfinite(body.x) || !std::isfinite(body.y) || !std::isfinite(body.angle) || !std::isfinite(body.vx) ||
        !std::isfinite(body.vy) || !std::isfinite(body.omega)) {
      return false;
    }
    if (body.lifetime.enabled) {
      if (!std::isfinite(body.lifetime.duration) || !std::isfinite(body.lifetime.remaining) ||
          body.lifetime.duration < kMinLifetimeSeconds || body.lifetime.duration > kMaxLifetimeSeconds ||
          body.lifetime.remaining < 0.0f || body.lifetime.remaining > body.lifetime.duration + 0.02f) {
        return false;
      }
    }
    for (const FigureStaticDesc& figure : body.figures) {
      if (figure.id == 0 || !figureIds.insert(figure.id).second) {
        return false;
      }
      if (figure.bodyId != 0 && figure.bodyId != body.desc.id) {
        return false;
      }
      if (!std::isfinite(figure.localX) || !std::isfinite(figure.localY) || !std::isfinite(figure.localAngle) ||
          !(figure.density > 0.0f) || !std::isfinite(figure.density) || !std::isfinite(figure.friction) || figure.friction < 0.0f ||
          !std::isfinite(figure.restitution) || figure.restitution < 0.0f || !figureGeometryValid(figure)) {
        return false;
      }
      if (figure.sensor && figure.contactEvents) {
        return false;
      }
      figureOwner[figure.id] = body.desc.id;
    }
  }
  for (const JointRecord& joint : scene.joints) {
    if (joint.id == 0) {
      return false;
    }
    if (joint.bodyA == 0) {
      if (joint.figureA != 0) {
        return false;
      }
    } else {
      const auto owner = figureOwner.find(joint.figureA);
      if (joint.figureA == 0 || owner == figureOwner.end() || owner->second != joint.bodyA || bodyIds.count(joint.bodyA) == 0) {
        return false;
      }
    }
    if (joint.bodyB == 0) {
      if (joint.figureB != 0) {
        return false;
      }
    } else {
      const auto owner = figureOwner.find(joint.figureB);
      if (joint.figureB == 0 || owner == figureOwner.end() || owner->second != joint.bodyB || bodyIds.count(joint.bodyB) == 0) {
        return false;
      }
    }
  }
  std::unordered_set<std::uint32_t> emitterIds;
  for (const EmitterRecord& emitter : scene.emitters) {
    if (emitter.id == 0 || !emitterIds.insert(emitter.id).second || !emitterRecordValid(emitter)) {
      return false;
    }
  }
  for (const SceneBodyRecord& body : scene.bodies) {
    if (body.emitterId != 0 && emitterIds.find(body.emitterId) == emitterIds.end()) {
      return false;
    }
  }
  std::string scriptError;
  if (!validateScriptCatalog(scene.scripts, scriptError)) {
    return false;
  }
  for (const ScriptBinding& binding : scene.scripts.bindings) {
    if (binding.ownerKind == ScriptOwnerKind::Scene) {
      continue;
    }
    if (binding.ownerKind == ScriptOwnerKind::Body && bodyIds.count(binding.ownerId) == 0) {
      return false;
    }
    if (binding.ownerKind == ScriptOwnerKind::Figure && figureIds.count(binding.ownerId) == 0) {
      return false;
    }
    if (binding.ownerKind == ScriptOwnerKind::Emitter && emitterIds.count(binding.ownerId) == 0) {
      return false;
    }
    if (scriptOwnerIsJoint(binding.ownerKind)) {
      bool found = false;
      for (const JointRecord& joint : scene.joints) {
        if (joint.id == binding.ownerId && scriptOwnerKindFromJoint(joint.kind) == binding.ownerKind) {
          found = true;
          break;
        }
      }
      if (!found) {
        return false;
      }
    }
  }
  for (const EmitterRecord& emitter : scene.emitters) {
    if (emitter.templ.bodyScriptId != 0) {
      const ScriptResource* script = nullptr;
      for (const ScriptResource& item : scene.scripts.scripts) {
        if (item.id == emitter.templ.bodyScriptId) {
          script = &item;
          break;
        }
      }
      if (!script || script->ownerKind != ScriptOwnerKind::Body) {
        return false;
      }
    }
    if (emitter.templ.figureScriptId != 0) {
      const ScriptResource* script = nullptr;
      for (const ScriptResource& item : scene.scripts.scripts) {
        if (item.id == emitter.templ.figureScriptId) {
          script = &item;
          break;
        }
      }
      if (!script || script->ownerKind != ScriptOwnerKind::Figure) {
        return false;
      }
    }
  }
  return true;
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
