#include "physim/physics_world.hpp"

#include "collision_filter.hpp"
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

Vec2 rotateVec(float x, float y, float angle) {
  const float c = std::cos(angle);
  const float s = std::sin(angle);
  return {x * c - y * s, x * s + y * c};
}

Vec2 worldFromBody(float bodyX, float bodyY, float bodyAngle, float localX, float localY) {
  const Vec2 rotated = rotateVec(localX, localY, bodyAngle);
  return {bodyX + rotated.x, bodyY + rotated.y};
}

Vec2 localFromWorld(float bodyX, float bodyY, float bodyAngle, float worldX, float worldY) {
  return rotateVec(worldX - bodyX, worldY - bodyY, -bodyAngle);
}

float cross2(float ax, float ay, float bx, float by) {
  return ax * by - ay * bx;
}

bool finite(float value) {
  return std::isfinite(value);
}

}  // namespace

void PhysicsWorld::rebuildFigureIndex() {
  impl_->figureToIndex.clear();
  impl_->bodyFigureIds.clear();
  for (std::size_t i = 0; i < staticFigures_.size(); ++i) {
    impl_->figureToIndex[staticFigures_[i].id] = i;
  }
  if (impl_->figureOrder.size() == staticFigures_.size()) {
    for (std::uint32_t figureId : impl_->figureOrder) {
      const auto it = impl_->figureToIndex.find(figureId);
      if (it == impl_->figureToIndex.end() || it->second >= staticFigures_.size()) {
        continue;
      }
      impl_->bodyFigureIds[staticFigures_[it->second].bodyId].push_back(figureId);
    }
    return;
  }
  impl_->figureOrder.clear();
  for (std::size_t i = 0; i < staticFigures_.size(); ++i) {
    impl_->figureOrder.push_back(staticFigures_[i].id);
    impl_->bodyFigureIds[staticFigures_[i].bodyId].push_back(staticFigures_[i].id);
  }
}

void PhysicsWorld::indexFigure(std::size_t figureIndex) {
  if (figureIndex >= staticFigures_.size()) {
    return;
  }
  const FigureStaticDesc& figure = staticFigures_[figureIndex];
  impl_->figureToIndex[figure.id] = figureIndex;
  impl_->bodyFigureIds[figure.bodyId].push_back(figure.id);
  impl_->figureOrder.push_back(figure.id);
}

void PhysicsWorld::syncNextFigureId() {
  std::uint32_t maxId = 0;
  for (const FigureStaticDesc& figure : staticFigures_) {
    maxId = std::max(maxId, figure.id);
  }
  nextFigureId_ = maxId == 0xffffffffu ? 0 : maxId + 1;
  if (nextFigureId_ == 0) {
    nextFigureId_ = 1;
  }
}

std::uint32_t PhysicsWorld::allocateFigureId() {
  if (nextFigureId_ == 0) {
    return 0;
  }
  const std::uint32_t id = nextFigureId_;
  nextFigureId_ = nextFigureId_ == 0xffffffffu ? 0 : nextFigureId_ + 1;
  return id;
}

const FigureStaticDesc* PhysicsWorld::findFigure(std::uint32_t id) const {
  const auto it = impl_->figureToIndex.find(id);
  if (it == impl_->figureToIndex.end() || it->second >= staticFigures_.size()) {
    return nullptr;
  }
  return &staticFigures_[it->second];
}

std::uint32_t PhysicsWorld::figureBodyId(std::uint32_t figureId) const {
  const FigureStaticDesc* figure = findFigure(figureId);
  return figure ? figure->bodyId : 0;
}

int PhysicsWorld::figureCount(std::uint32_t bodyId) const {
  return static_cast<int>(bodyFigureIds(bodyId).size());
}

const std::vector<std::uint32_t>& PhysicsWorld::bodyFigureIds(std::uint32_t bodyId) const {
  static const std::vector<std::uint32_t> kEmpty;
  const auto it = impl_->bodyFigureIds.find(bodyId);
  return it == impl_->bodyFigureIds.end() ? kEmpty : it->second;
}

void PhysicsWorld::syncPrimaryBodyDesc(std::size_t bodyIndex) {
  if (bodyIndex >= staticBodies_.size()) {
    return;
  }
  BodyStaticDesc& body = staticBodies_[bodyIndex];
  const std::vector<std::uint32_t>& ids = bodyFigureIds(body.id);
  const FigureStaticDesc* primary = ids.empty() ? nullptr : findFigure(ids.front());
  if (!primary) {
    return;
  }
  body.shape = primary->shape;
  body.color = primary->color;
  body.radius = primary->radius;
  body.halfWidth = primary->halfWidth;
  body.halfHeight = primary->halfHeight;
  body.vertices = primary->vertices;
  body.showBorder = primary->showBorder;
  body.text = primary->text;
  body.density = primary->density;
  body.friction = primary->friction;
  body.restitution = primary->restitution;
  body.collisionLayers = primary->collisionLayers;
  body.limitRotation = ids.size() > 1 ? true : (primary->shape == ShapeKind::Circle ? primary->limitRotation : true);
}

FigureStaticDesc PhysicsWorld::makeFigureFromBody(const SceneBodyRecord& record, std::uint32_t figureId) const {
  FigureStaticDesc figure;
  figure.id = figureId;
  figure.bodyId = record.desc.id;
  figure.shape = record.desc.shape;
  figure.color = record.desc.color;
  figure.radius = record.desc.radius;
  figure.halfWidth = record.desc.halfWidth;
  figure.halfHeight = record.desc.halfHeight;
  figure.vertices = record.desc.vertices;
  figure.showBorder = record.desc.showBorder;
  figure.text = record.desc.text;
  figure.density = record.density;
  figure.friction = record.friction;
  figure.restitution = record.restitution;
  figure.limitRotation = record.desc.shape == ShapeKind::Circle ? record.desc.limitRotation : true;
  figure.collisionLayers = record.desc.collisionLayers;
  return figure;
}

void PhysicsWorld::removeFiguresOfBody(std::uint32_t bodyId) {
  const BodyStaticDesc* body = findStaticBody(bodyId);
  const BodyKind kind = body ? body->kind : BodyKind::Dynamic;
  const bool kindKnown = body != nullptr;
  std::vector<std::uint32_t> doomed = bodyFigureIds(bodyId);
  for (std::uint32_t figureId : doomed) {
    const FigureStaticDesc* figure = findFigure(figureId);
    if (figure) {
      noteFigureReporting(*figure, -1, kind, kindKnown);
    }
  }
  std::vector<std::size_t> indices;
  indices.reserve(doomed.size());
  for (std::uint32_t figureId : doomed) {
    const auto it = impl_->figureToIndex.find(figureId);
    if (it != impl_->figureToIndex.end()) {
      indices.push_back(it->second);
    }
  }
  std::sort(indices.begin(), indices.end(), std::greater<std::size_t>());
  for (std::size_t index : indices) {
    swapRemoveFigureAt(index);
  }
  impl_->bodyFigureIds.erase(bodyId);
}

bool PhysicsWorld::attachFigureShapes(std::size_t figureIndex, b2BodyId bodyId) {
  if (figureIndex >= staticFigures_.size() || B2_IS_NULL(bodyId)) {
    return false;
  }
  FigureStaticDesc& figure = staticFigures_[figureIndex];
  b2ShapeDef shapeDef = b2DefaultShapeDef();
  shapeDef.density = figure.density;
  shapeDef.material.friction = figure.friction;
  shapeDef.material.restitution = figure.restitution;
  fillCollisionFilter(shapeDef, figure.collisionLayers);
  shapeDef.isSensor = figure.sensor;
  shapeDef.enableSensorEvents = impl_->sensorReporting;
  const BodyStaticDesc* owner = findStaticBody(figure.bodyId);
  shapeDef.enableContactEvents = !figure.sensor && (figure.contactEvents || (impl_->staticContactReporting && owner && owner->kind == BodyKind::Dynamic));
  std::vector<b2ShapeId> created;

  if (!figureGeometryValid(figure)) {
    return false;
  }

  if (figure.shape == ShapeKind::Circle) {
    if (!finite(figure.localX) || !finite(figure.localY)) {
      return false;
    }
    const b2Circle circle{{figure.localX, figure.localY}, figure.radius};
    const b2ShapeId shapeId = b2CreateCircleShape(bodyId, &shapeDef, &circle);
    if (B2_IS_NULL(shapeId)) {
      return false;
    }
    b2Shape_SetUserData(shapeId, reinterpret_cast<void*>(static_cast<uintptr_t>(figure.id)));
    created.push_back(shapeId);
  } else if (figure.shape == ShapeKind::Box) {
    if (!finite(figure.localX) || !finite(figure.localY) || !finite(figure.localAngle)) {
      return false;
    }
    const b2Polygon box = b2MakeOffsetBox(figure.halfWidth, figure.halfHeight, {figure.localX, figure.localY}, b2MakeRot(figure.localAngle));
    const b2ShapeId shapeId = b2CreatePolygonShape(bodyId, &shapeDef, &box);
    if (B2_IS_NULL(shapeId)) {
      return false;
    }
    b2Shape_SetUserData(shapeId, reinterpret_cast<void*>(static_cast<uintptr_t>(figure.id)));
    created.push_back(shapeId);
    if (figure.vertices.empty()) {
      figure.vertices = {{-figure.halfWidth, -figure.halfHeight},
                         {figure.halfWidth, -figure.halfHeight},
                         {figure.halfWidth, figure.halfHeight},
                         {-figure.halfWidth, figure.halfHeight}};
    }
  } else if (figure.shape == ShapeKind::Polygon) {
    PolygonBuild built;
    if (!buildPolygonCollision(figure.vertices, built)) {
      return false;
    }
    figure.vertices = built.contour;
    for (const std::vector<Vec2>& part : built.parts) {
      b2Vec2 points[kMaxConvexPartVertices];
      for (std::size_t i = 0; i < part.size(); ++i) {
        const Vec2 rotated = rotateVec(part[i].x, part[i].y, figure.localAngle);
        points[i] = {figure.localX + rotated.x, figure.localY + rotated.y};
      }
      const b2Hull hull = b2ComputeHull(points, static_cast<int>(part.size()));
      if (hull.count < 3 || !b2ValidateHull(&hull)) {
        return false;
      }
      const b2Polygon poly = b2MakePolygon(&hull, 0.0f);
      const b2ShapeId shapeId = b2CreatePolygonShape(bodyId, &shapeDef, &poly);
      if (B2_IS_NULL(shapeId)) {
        return false;
      }
      b2Shape_SetUserData(shapeId, reinterpret_cast<void*>(static_cast<uintptr_t>(figure.id)));
      created.push_back(shapeId);
    }
  } else {
    return false;
  }

  if (figureIndex >= impl_->figureShapes.size()) {
    impl_->figureShapes.resize(figureIndex + 1);
  }
  impl_->figureShapes[figureIndex] = std::move(created);
  applyFigureEventFlags(figureIndex);
  return !impl_->figureShapes[figureIndex].empty();
}

bool PhysicsWorld::bodyHasUnlockedCircle(std::uint32_t bodyId) const {
  for (std::uint32_t figureId : bodyFigureIds(bodyId)) {
    const FigureStaticDesc* figure = findFigure(figureId);
    if (figure && figure->shape == ShapeKind::Circle && !figure->limitRotation) {
      return true;
    }
  }
  return false;
}

bool PhysicsWorld::bodyAllowsFastRotation(std::uint32_t bodyId) const {
  const std::vector<std::uint32_t>& ids = bodyFigureIds(bodyId);
  if (ids.size() != 1) {
    return false;
  }
  const FigureStaticDesc* figure = findFigure(ids.front());
  return figure && figure->shape == ShapeKind::Circle && !figure->limitRotation;
}

bool PhysicsWorld::setFigureMaterial(std::uint32_t figureId, const MaterialPatch& patch, bool& changed, bool updateMass) {
  changed = false;
  const auto it = impl_->figureToIndex.find(figureId);
  if (it == impl_->figureToIndex.end() || it->second >= staticFigures_.size() || it->second >= impl_->figureShapes.size()) {
    return false;
  }
  if (patch.hasDensity && (!(patch.density > 0.0f) || !finite(patch.density))) {
    return false;
  }
  if (patch.hasFriction && (!finite(patch.friction) || patch.friction < 0.0f)) {
    return false;
  }
  if (patch.hasRestitution && (!finite(patch.restitution) || patch.restitution < 0.0f)) {
    return false;
  }
  FigureStaticDesc& figure = staticFigures_[it->second];
  const auto bodyIt = impl_->idToIndex.find(figure.bodyId);
  if (bodyIt == impl_->idToIndex.end() || bodyIt->second >= impl_->bodies.size()) {
    return false;
  }
  const b2BodyId bodyId = impl_->bodies[bodyIt->second];
  if (patch.hasDensity && figure.density != patch.density) {
    for (const b2ShapeId shapeId : impl_->figureShapes[it->second]) {
      b2Shape_SetDensity(shapeId, patch.density, false);
    }
    if (updateMass) {
      b2Body_UpdateMassFromShapes(bodyId);
    }
    figure.density = patch.density;
    changed = true;
  }
  if (patch.hasFriction && figure.friction != patch.friction) {
    for (const b2ShapeId shapeId : impl_->figureShapes[it->second]) {
      b2Shape_SetFriction(shapeId, patch.friction);
    }
    figure.friction = patch.friction;
    changed = true;
  }
  if (patch.hasRestitution) {
    const float restitution = std::min(1.0f, patch.restitution);
    if (figure.restitution != restitution) {
      for (const b2ShapeId shapeId : impl_->figureShapes[it->second]) {
        b2Shape_SetRestitution(shapeId, restitution);
      }
      figure.restitution = restitution;
      changed = true;
    }
  }
  if (changed) {
    b2Body_SetAwake(bodyId, true);
    syncPrimaryBodyDesc(bodyIt->second);
  }
  return true;
}

bool PhysicsWorld::setFigureAppearance(std::uint32_t figureId, const AppearancePatch& patch, bool& changed) {
  changed = false;
  const auto it = impl_->figureToIndex.find(figureId);
  if (it == impl_->figureToIndex.end() || it->second >= staticFigures_.size()) {
    return false;
  }
  FigureStaticDesc& figure = staticFigures_[it->second];
  if (patch.hasColor && (figure.color.r != patch.color.r || figure.color.g != patch.color.g || figure.color.b != patch.color.b)) {
    figure.color = patch.color;
    changed = true;
  }
  if (patch.hasShowBorder && figure.showBorder != patch.showBorder) {
    figure.showBorder = patch.showBorder;
    changed = true;
  }
  if (patch.hasText && figure.text != patch.text) {
    figure.text = patch.text;
    changed = true;
  }
  if (changed) {
    const auto bodyIt = impl_->idToIndex.find(figure.bodyId);
    if (bodyIt != impl_->idToIndex.end()) {
      syncPrimaryBodyDesc(bodyIt->second);
    }
  }
  return true;
}

bool PhysicsWorld::setFigureCircle(std::uint32_t figureId, const CirclePatch& patch, bool& changed) {
  changed = false;
  const auto it = impl_->figureToIndex.find(figureId);
  if (it == impl_->figureToIndex.end() || it->second >= staticFigures_.size() || it->second >= impl_->figureShapes.size()) {
    return false;
  }
  FigureStaticDesc& figure = staticFigures_[it->second];
  if (figure.shape != ShapeKind::Circle) {
    return false;
  }
  if (patch.hasRadius && (!circleRadiusValid(patch.radius) || !finite(patch.radius))) {
    return false;
  }
  const auto bodyIt = impl_->idToIndex.find(figure.bodyId);
  if (bodyIt == impl_->idToIndex.end() || bodyIt->second >= impl_->bodies.size()) {
    return false;
  }
  const b2BodyId bodyId = impl_->bodies[bodyIt->second];
  if (patch.hasRadius && figure.radius != patch.radius) {
    if (impl_->figureShapes[it->second].size() != 1) {
      return false;
    }
    const b2Circle circle{{figure.localX, figure.localY}, patch.radius};
    b2Shape_SetCircle(impl_->figureShapes[it->second][0], &circle);
    const b2Vec2 velocity = b2Body_GetLinearVelocity(bodyId);
    const float omega = b2Body_GetAngularVelocity(bodyId);
    b2Body_UpdateMassFromShapes(bodyId);
    b2Body_SetLinearVelocity(bodyId, velocity);
    b2Body_SetAngularVelocity(bodyId, omega);
    figure.radius = patch.radius;
    recaptureFigureBelts(figure.id);
    dropFigureNativePairs(figure.id);
    changed = true;
  }
  if (patch.hasLimitRotation && figureCount(figure.bodyId) == 1 && figure.limitRotation != patch.limitRotation) {
    figure.limitRotation = patch.limitRotation;
    if (!recreateCircleBody(bodyIt->second, patch.limitRotation)) {
      return false;
    }
    changed = true;
    return true;
  }
  if (changed) {
    b2Body_SetAwake(bodyId, true);
    syncPrimaryBodyDesc(bodyIt->second);
  }
  return true;
}

bool PhysicsWorld::setFigureCollisionLayers(std::uint32_t figureId, const CollisionPatch& patch, bool& changed) {
  changed = false;
  const auto it = impl_->figureToIndex.find(figureId);
  if (it == impl_->figureToIndex.end() || it->second >= staticFigures_.size() || it->second >= impl_->figureShapes.size()) {
    return false;
  }
  FigureStaticDesc& figure = staticFigures_[it->second];
  std::uint16_t next = figure.collisionLayers;
  if (patch.hasMask) {
    next = patch.mask;
  } else if (patch.hasLayer) {
    if (patch.layer < 1 || patch.layer > 16) {
      return false;
    }
    const std::uint16_t bit = static_cast<std::uint16_t>(1u << (patch.layer - 1));
    next = patch.enabled ? static_cast<std::uint16_t>(next | bit) : static_cast<std::uint16_t>(next & ~bit);
  }
  if (next == figure.collisionLayers) {
    return true;
  }
  for (const b2ShapeId shapeId : impl_->figureShapes[it->second]) {
    b2Filter filter = b2Shape_GetFilter(shapeId);
    filter.categoryBits = next;
    filter.maskBits = next;
    filter.groupIndex = 0;
    b2Shape_SetFilter(shapeId, filter);
  }
  figure.collisionLayers = next;
  changed = true;
  markReconcileDirty(figure.id);
  const auto bodyIt = impl_->idToIndex.find(figure.bodyId);
  if (bodyIt != impl_->idToIndex.end()) {
    syncPrimaryBodyDesc(bodyIt->second);
  }
  return true;
}

bool PhysicsWorld::scaleBodyMass(std::uint32_t bodyId, float mass, bool& changed) {
  changed = false;
  if (!(mass > 0.0f) || !finite(mass)) {
    return false;
  }
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size()) {
    return false;
  }
  const float current = b2Body_GetMass(impl_->bodies[it->second]);
  if (!(current > 0.0f)) {
    return false;
  }
  if (std::fabs(current - mass) <= 1.0e-6f) {
    return true;
  }
  const float scale = mass / current;
  bool densityChanged = false;
  for (std::uint32_t figureId : bodyFigureIds(bodyId)) {
    const FigureStaticDesc* figure = findFigure(figureId);
    if (!figure) {
      return false;
    }
    MaterialPatch patch;
    patch.hasDensity = true;
    patch.density = figure->density * scale;
    bool figureChanged = false;
    if (!setFigureMaterial(figureId, patch, figureChanged, false)) {
      return false;
    }
    densityChanged = densityChanged || figureChanged;
    changed = changed || figureChanged;
  }
  if (densityChanged) {
    b2Body_UpdateMassFromShapes(impl_->bodies[it->second]);
  }
  return true;
}

bool PhysicsWorld::mergeBodies(const std::vector<std::uint32_t>& bodyIds, std::uint32_t primaryId, std::uint32_t& mergedId,
                               std::string& error) {
  mergedId = 0;
  error.clear();
  if (bodyIds.size() < 2) {
    error = "Нужно выбрать не меньше двух тел.";
    return false;
  }
  std::unordered_set<std::uint32_t> unique(bodyIds.begin(), bodyIds.end());
  if (unique.size() != bodyIds.size()) {
    error = "В объединении есть повторяющиеся тела.";
    return false;
  }
  if (primaryId == 0) {
    primaryId = bodyIds.front();
  }
  if (unique.find(primaryId) == unique.end()) {
    error = "Первичное тело не входит в выделение.";
    return false;
  }

  publishTransmissionPhases();
  updateAngleTracks(false);
  SceneCapture capture;
  captureScene(capture);
  std::unordered_map<std::uint32_t, const SceneBodyRecord*> records;
  for (const SceneBodyRecord& body : capture.bodies) {
    records[body.desc.id] = &body;
  }
  const SceneBodyRecord* primary = records.count(primaryId) ? records[primaryId] : nullptr;
  if (!primary) {
    error = "Первичное тело не найдено.";
    return false;
  }
  int figureTotal = 0;
  for (std::uint32_t id : bodyIds) {
    const auto it = records.find(id);
    if (it == records.end()) {
      error = "Одно из выбранных тел не найдено.";
      return false;
    }
    if (it->second->desc.kind != primary->desc.kind) {
      error = "Нельзя объединять динамические и статические тела.";
      return false;
    }
    const BodyLifetime& a = it->second->lifetime;
    const BodyLifetime& b = primary->lifetime;
    const bool sameLifetime = a.enabled == b.enabled &&
                              (!a.enabled || (std::fabs(a.duration - b.duration) <= 1.0e-6f && std::fabs(a.remaining - b.remaining) <= 1.0e-4f));
    if (!sameLifetime) {
      error = "Нельзя объединять тела с разным временем жизни.";
      return false;
    }
    figureTotal += static_cast<int>(it->second->figures.size());
  }
  if (figureTotal < 2 || figureTotal > kMaxFiguresPerBody) {
    error = "Слишком много фигур для одного тела.";
    return false;
  }
  if (!prepareMergeScriptBindings(bodyIds, primaryId, error)) {
    return false;
  }

  std::uint32_t beltBody = 0;
  for (const JointRecord& joint : capture.joints) {
    const bool aSel = unique.find(joint.bodyA) != unique.end();
    const bool bSel = unique.find(joint.bodyB) != unique.end();
    if (aSel && bSel) {
      if (joint.kind == JointKind::Weld) {
        continue;
      }
      error = "Внутри выбранных тел есть соединение. Удалите его или разъедините механизм.";
      return false;
    }
    if (joint.kind == JointKind::Belt && (aSel || bSel)) {
      const std::uint32_t pulleyBody = aSel ? joint.bodyA : joint.bodyB;
      const std::uint32_t pulleyFigure = aSel ? joint.figureA : joint.figureB;
      if (beltBody != 0 && beltBody != pulleyBody) {
        error = "Нельзя сохранить ремни с разными осями при объединении.";
        return false;
      }
      beltBody = pulleyBody;
      const FigureStaticDesc* figure = nullptr;
      for (const FigureStaticDesc& item : records[pulleyBody]->figures) {
        if (item.id == pulleyFigure || (pulleyFigure == 0 && item.shape == ShapeKind::Circle)) {
          figure = &item;
          break;
        }
      }
      if (!figure || figure->shape != ShapeKind::Circle || std::hypot(figure->localX, figure->localY) > kBeltCenterTolerance) {
        error = "Ремень можно сохранить только для круга в центре тела.";
        return false;
      }
    }
  }
  if (beltBody != 0) {
    primaryId = beltBody;
    primary = records[primaryId];
  }

  std::unordered_map<std::uint32_t, double> oldAngles;
  for (const SceneBodyRecord& body : capture.bodies) {
    oldAngles[body.desc.id] = continuousAngle(body.desc.id);
  }
  const bool primaryWasFast = bodyAllowsFastRotation(primaryId);
  const std::uint32_t savedNextBody = nextBodyId_;
  const std::uint32_t savedNextFigure = nextFigureId_;
  const std::uint32_t savedNextJoint = nextJointId_;
  const std::vector<ScriptBinding> savedBindings = scripts_.bindings;
  auto rollbackMerge = [&]() {
    if (!loadScene(capture)) {
      error = "Не удалось восстановить сцену после ошибки объединения.";
    }
    restoreIdCounters(savedNextBody, savedNextFigure, savedNextJoint);
  };

  const auto primaryIt = impl_->idToIndex.find(primaryId);
  if (primaryIt == impl_->idToIndex.end() || primaryIt->second >= impl_->bodies.size()) {
    error = "Первичное тело недоступно.";
    return false;
  }
  const b2BodyId primaryHandle = impl_->bodies[primaryIt->second];
  const b2Pos primaryPos = b2Body_GetPosition(primaryHandle);
  const float primaryAngle = b2Rot_GetAngle(b2Body_GetRotation(primaryHandle));

  struct PreparedFigure {
    FigureStaticDesc figure;
  };
  std::vector<PreparedFigure> prepared;
  bool unlocked = false;
  struct BodyKinematic {
    float mass = 0.0f;
    float inertia = 0.0f;
    float comX = 0.0f;
    float comY = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float omega = 0.0f;
  };
  std::vector<BodyKinematic> kinematics;
  float massSum = 0.0f;
  float px = 0.0f;
  float py = 0.0f;
  float lx = 0.0f;
  float ly = 0.0f;
  float angular = 0.0f;
  for (std::uint32_t id : bodyIds) {
    const auto bodyIt = impl_->idToIndex.find(id);
    if (bodyIt == impl_->idToIndex.end()) {
      error = "Тело исчезло до объединения.";
      return false;
    }
    const b2BodyId handle = impl_->bodies[bodyIt->second];
    const b2Pos pos = b2Body_GetPosition(handle);
    const float angle = b2Rot_GetAngle(b2Body_GetRotation(handle));
    const b2Pos com = b2Body_GetWorldCenter(handle);
    const float mass = b2Body_GetMass(handle);
    const b2Vec2 vel = b2Body_GetLinearVelocity(handle);
    const float omega = b2Body_GetAngularVelocity(handle);
    const float inertia = b2Body_GetRotationalInertia(handle);
    kinematics.push_back({mass, inertia, static_cast<float>(com.x), static_cast<float>(com.y), vel.x, vel.y, omega});
    massSum += mass;
    px += mass * static_cast<float>(com.x);
    py += mass * static_cast<float>(com.y);
    lx += mass * vel.x;
    ly += mass * vel.y;
    angular += inertia * omega;
    for (const FigureStaticDesc& source : records[id]->figures) {
      FigureStaticDesc figure = source;
      const Vec2 world = worldFromBody(static_cast<float>(pos.x), static_cast<float>(pos.y), angle, source.localX, source.localY);
      const Vec2 local = localFromWorld(static_cast<float>(primaryPos.x), static_cast<float>(primaryPos.y), primaryAngle, world.x, world.y);
      figure.bodyId = primaryId;
      figure.localX = local.x;
      figure.localY = local.y;
      figure.localAngle = source.localAngle + angle - primaryAngle;
      if (figure.shape == ShapeKind::Circle && !figure.limitRotation) {
        unlocked = true;
      }
      prepared.push_back({figure});
    }
  }
  if (prepared.size() > static_cast<std::size_t>(kMaxFiguresPerBody)) {
    error = "Слишком много фигур для одного тела.";
    return false;
  }
  int preparedShapes = 0;
  for (std::uint32_t id : bodyIds) {
    preparedShapes += collisionShapeCount(id);
  }
  if (preparedShapes > kMaxCollisionShapesPerBody) {
    error = "Слишком много частей столкновения.";
    return false;
  }

  std::vector<JointRecord> previewJoints;
  for (JointRecord joint : capture.joints) {
    const bool aSel = unique.find(joint.bodyA) != unique.end();
    const bool bSel = unique.find(joint.bodyB) != unique.end();
    if (aSel && bSel) {
      continue;
    }
    auto remapPreview = [&](std::uint32_t& body, std::uint32_t& figure) {
      if (!unique.count(body)) {
        return;
      }
      const SceneBodyRecord* record = records[body];
      if (figure == 0) {
        figure = record->figures.empty() ? 0 : record->figures.front().id;
      }
      body = primaryId;
    };
    remapPreview(joint.bodyA, joint.figureA);
    remapPreview(joint.bodyB, joint.figureB);
    previewJoints.push_back(joint);
  }
  if (!remappedTransmissionsValid(previewJoints, error)) {
    return false;
  }

  if (drag_.active && unique.find(drag_.bodyId) != unique.end()) {
    pointerUp();
  }

  std::vector<b2ShapeId> oldPrimaryShapes;
  {
    const int count = b2Body_GetShapeCount(primaryHandle);
    oldPrimaryShapes.resize(static_cast<std::size_t>(std::max(count, 0)));
    if (count > 0) {
      b2Body_GetShapes(primaryHandle, oldPrimaryShapes.data(), count);
    }
  }
  for (const b2ShapeId shapeId : oldPrimaryShapes) {
    b2DestroyShape(shapeId, false);
  }
  for (std::uint32_t id : bodyIds) {
    for (std::uint32_t figureId : bodyFigureIds(id)) {
      dropFigureNativePairs(figureId);
    }
  }
  removeFiguresOfBody(primaryId);
  for (std::uint32_t id : bodyIds) {
    if (id == primaryId) {
      continue;
    }
    removeFiguresOfBody(id);
  }

  int shapeTotal = 0;
  for (const PreparedFigure& item : prepared) {
    FigureStaticDesc figure = item.figure;
    if (figure.id == 0 || impl_->figureToIndex.find(figure.id) != impl_->figureToIndex.end()) {
      error = "Некорректный id фигуры при объединении.";
      rollbackMerge();
      return false;
    }
    staticFigures_.push_back(figure);
    impl_->figureShapes.emplace_back();
    indexFigure(staticFigures_.size() - 1);
    if (!attachFigureShapes(staticFigures_.size() - 1, primaryHandle)) {
      error = "Не удалось создать фигуры составного тела.";
      rollbackMerge();
      return false;
    }
    shapeTotal += static_cast<int>(impl_->figureShapes.back().size());
  }
  if (shapeTotal > kMaxCollisionShapesPerBody) {
    error = "Слишком много частей столкновения.";
    rollbackMerge();
    return false;
  }

  b2Body_UpdateMassFromShapes(primaryHandle);
  if (primary->desc.kind == BodyKind::Dynamic && massSum > 0.0f) {
    const float cx = px / massSum;
    const float cy = py / massSum;
    const float vx = lx / massSum;
    const float vy = ly / massSum;
    float l = angular;
    for (const BodyKinematic& item : kinematics) {
      l += item.mass * cross2(item.comX - cx, item.comY - cy, item.vx - vx, item.vy - vy);
    }
    const float inertia = b2Body_GetRotationalInertia(primaryHandle);
    b2Body_SetLinearVelocity(primaryHandle, {vx, vy});
    b2Body_SetAngularVelocity(primaryHandle, inertia > 0.0f ? l / inertia : 0.0f);
  } else {
    b2Body_SetLinearVelocity(primaryHandle, {0.0f, 0.0f});
    b2Body_SetAngularVelocity(primaryHandle, 0.0f);
  }
  b2Body_SetAngularDamping(primaryHandle, primary->angularDamping);
  b2Body_SetLinearDamping(primaryHandle, primary->linearDamping);

  std::vector<JointRecord> keptJoints;
  std::vector<std::uint32_t> affectedJoints;
  bool removedWelds = false;
  for (JointRecord joint : capture.joints) {
    const bool aSel = unique.find(joint.bodyA) != unique.end();
    const bool bSel = unique.find(joint.bodyB) != unique.end();
    if (aSel || bSel) {
      affectedJoints.push_back(joint.id);
    }
    if (aSel && bSel) {
      removedWelds = removedWelds || joint.kind == JointKind::Weld;
      continue;
    }
    const std::uint32_t oldBodyA = joint.bodyA;
    const std::uint32_t oldBodyB = joint.bodyB;
    auto remapEnd = [&](std::uint32_t& body, std::uint32_t& figure, Vec2& local, float& localAngle) {
      if (!unique.count(body)) {
        return;
      }
      const SceneBodyRecord* record = records[body];
      const Vec2 world = worldFromBody(record->x, record->y, record->angle, local.x, local.y);
      local = localFromWorld(static_cast<float>(primaryPos.x), static_cast<float>(primaryPos.y), primaryAngle, world.x, world.y);
      localAngle = localAngle + record->angle - primaryAngle;
      if (figure == 0) {
        figure = record->figures.empty() ? 0 : record->figures.front().id;
      }
      body = primaryId;
    };
    remapEnd(joint.bodyA, joint.figureA, joint.localAnchorA, joint.localAngleA);
    remapEnd(joint.bodyB, joint.figureB, joint.localAnchorB, joint.localAngleB);
    if (jointIsTransmission(joint.kind) && (oldBodyA != joint.bodyA || oldBodyB != joint.bodyB)) {
      joint.phaseA = oldAngles[oldBodyA];
      joint.phaseB = oldAngles[oldBodyB];
    }
    keptJoints.push_back(joint);
  }

  for (std::uint32_t jointId : affectedJoints) {
    destroyJoint(jointId);
  }
  for (std::uint32_t id : bodyIds) {
    if (id != primaryId) {
      destroyBody(id);
    }
  }
  restoreAngleTrack(primaryId, oldAngles[primaryId]);
  for (JointRecord& joint : keptJoints) {
    const bool affected = unique.count(joint.bodyA) || unique.count(joint.bodyB) || joint.bodyA == primaryId || joint.bodyB == primaryId;
    if (!affected) {
      continue;
    }
    if (jointIsTransmission(joint.kind)) {
      const double oldQA = joint.phaseA;
      const double oldQB = joint.phaseB;
      // phaseA/phaseB still hold the pre-merge continuous angles of the original endpoints.
      std::uint32_t oldBodyA = joint.bodyA;
      std::uint32_t oldBodyB = joint.bodyB;
      for (const JointRecord& original : capture.joints) {
        if (original.id == joint.id) {
          oldBodyA = original.bodyA;
          oldBodyB = original.bodyB;
          break;
        }
      }
      retargetTransmission(joint, oldBodyA, oldBodyB, oldQA, oldQB);
    }
    if (restoreJoint(joint) == 0) {
      error = "Не удалось перенести соединения.";
      rollbackMerge();
      return false;
    }
  }
  if (removedWelds && error.empty()) {
    error = "Внутренние склейки удалены и не восстанавливаются автоматически.";
  }
  const auto stillPrimary = impl_->idToIndex.find(primaryId);
  if (stillPrimary != impl_->idToIndex.end()) {
    staticBodies_[stillPrimary->second].limitRotation = true;
    syncPrimaryBodyDesc(stillPrimary->second);
    if (primaryWasFast) {
      const double kept = continuousAngle(primaryId);
      if (!recreateBodyKeepingFigures(stillPrimary->second, true)) {
        error = "Не удалось включить ограничение вращения составного тела.";
        rollbackMerge();
        return false;
      }
      restoreAngleTrack(primaryId, kept);
    }
    if (unlocked) {
      error = "Ограничение вращения составного тела оставлено включённым.";
    }
  }
  mergedId = primaryId;
  scripts_.bindings = savedBindings;
  finishMergeScriptBindings(bodyIds, mergedId);
  dropUnusedAngleTracks();
  refreshEventReporting();
  return true;
}

bool PhysicsWorld::splitBody(std::uint32_t bodyId, std::vector<std::uint32_t>& createdIds, std::string& error) {
  createdIds.clear();
  error.clear();
  const auto it = impl_->idToIndex.find(bodyId);
  if (it == impl_->idToIndex.end() || it->second >= staticBodies_.size()) {
    error = "Тело не найдено.";
    return false;
  }
  publishTransmissionPhases();
  updateAngleTracks(false);
  SceneCapture capture;
  captureScene(capture);
  const SceneBodyRecord* source = nullptr;
  for (const SceneBodyRecord& body : capture.bodies) {
    if (body.desc.id == bodyId) {
      source = &body;
      break;
    }
  }
  if (!source || source->figures.size() < 2) {
    error = "Разъединять можно только составное тело.";
    return false;
  }
  const std::vector<FigureStaticDesc> sourceFigures = source->figures;
  const double compoundAngle = continuousAngle(bodyId);
  std::unordered_map<std::uint32_t, double> oldAngles;
  for (const SceneBodyRecord& body : capture.bodies) {
    oldAngles[body.desc.id] = continuousAngle(body.desc.id);
  }
  const std::uint32_t savedNextBody = nextBodyId_;
  const std::uint32_t savedNextFigure = nextFigureId_;
  const std::uint32_t savedNextJoint = nextJointId_;
  const std::vector<ScriptBinding> savedBindings = scripts_.bindings;
  auto rollbackSplit = [&]() {
    if (!loadScene(capture)) {
      error = "Не удалось восстановить сцену после ошибки разъединения.";
    }
    restoreIdCounters(savedNextBody, savedNextFigure, savedNextJoint);
  };
  if (drag_.active && drag_.bodyId == bodyId) {
    pointerUp();
  }

  const b2BodyId handle = impl_->bodies[it->second];
  const b2Pos pos = b2Body_GetPosition(handle);
  const float angle = b2Rot_GetAngle(b2Body_GetRotation(handle));
  const b2Pos com = b2Body_GetWorldCenter(handle);
  const b2Vec2 vel = b2Body_GetLinearVelocity(handle);
  const float omega = b2Body_GetAngularVelocity(handle);

  std::vector<SceneBodyRecord> spawned;
  for (std::size_t i = 0; i < sourceFigures.size(); ++i) {
    const FigureStaticDesc& figure = sourceFigures[i];
    SceneBodyRecord record;
    record.desc.id = i == 0 ? bodyId : 0;
    record.desc.kind = source->desc.kind;
    record.desc.heavy = source->desc.heavy;
    record.desc.shape = figure.shape;
    record.desc.color = figure.color;
    record.desc.radius = figure.radius;
    record.desc.halfWidth = figure.halfWidth;
    record.desc.halfHeight = figure.halfHeight;
    record.desc.vertices = figure.vertices;
    record.desc.showBorder = figure.showBorder;
    record.desc.text = figure.text;
    record.desc.limitRotation = figure.limitRotation;
    record.desc.collisionLayers = figure.collisionLayers;
    record.density = figure.density;
    record.friction = figure.friction;
    record.restitution = figure.restitution;
    record.linearDamping = source->linearDamping;
    record.angularDamping = source->angularDamping;
    record.awake = source->awake;
    record.lifetime = source->lifetime;
    if (i == 0) {
      record.emitterId = source->emitterId;
    }
    const Vec2 world = worldFromBody(static_cast<float>(pos.x), static_cast<float>(pos.y), angle, figure.localX, figure.localY);
    record.x = world.x;
    record.y = world.y;
    record.angle = angle + figure.localAngle;
      if (source->desc.kind == BodyKind::Dynamic) {
      record.omega = omega;
      Vec2 figureCom = world;
      if (figure.shape == ShapeKind::Polygon && figure.vertices.size() >= 3) {
        const Vec2 localCom = polygonAreaCentroid(figure.vertices);
        const Vec2 rotated = rotateVec(localCom.x, localCom.y, figure.localAngle);
        figureCom = worldFromBody(static_cast<float>(pos.x), static_cast<float>(pos.y), angle, figure.localX + rotated.x,
                                  figure.localY + rotated.y);
      }
      const float rx = figureCom.x - static_cast<float>(com.x);
      const float ry = figureCom.y - static_cast<float>(com.y);
      record.vx = vel.x - omega * ry;
      record.vy = vel.y + omega * rx;
    }
    FigureStaticDesc localFigure = figure;
    localFigure.bodyId = 0;
    localFigure.localX = 0.0f;
    localFigure.localY = 0.0f;
    localFigure.localAngle = 0.0f;
    record.figures = {localFigure};
    spawned.push_back(record);
  }

  std::vector<JointRecord> savedJoints;
  std::unordered_map<std::uint32_t, float> figureLocalAngle;
  for (const FigureStaticDesc& figure : sourceFigures) {
    figureLocalAngle[figure.id] = figure.localAngle;
  }
  for (const JointRecord& joint : joints_) {
    if (joint.bodyA == bodyId || joint.bodyB == bodyId) {
      savedJoints.push_back(joint);
    }
  }
  destroyBody(bodyId);
  std::unordered_map<std::uint32_t, std::uint32_t> figureToBody;
  for (SceneBodyRecord& record : spawned) {
    const std::uint32_t keepFigure = record.figures.front().id;
    if (record.desc.id == 0) {
      record.desc.id = allocateBodyId();
    }
    record.figures.front().id = keepFigure;
    record.figures.front().bodyId = record.desc.id;
    if (!addBody(record)) {
      error = "Не удалось восстановить фигуру после разъединения.";
      rollbackSplit();
      createdIds.clear();
      return false;
    }
    createdIds.push_back(record.desc.id);
    figureToBody[keepFigure] = record.desc.id;
    const float localAngle = figureLocalAngle[keepFigure];
    restoreAngleTrack(record.desc.id, compoundAngle + static_cast<double>(localAngle));
  }

  for (const auto& entry : oldAngles) {
    if (entry.first != bodyId && impl_->idToIndex.find(entry.first) != impl_->idToIndex.end()) {
      restoreAngleTrack(entry.first, entry.second);
    }
  }

  for (JointRecord joint : savedJoints) {
    const std::uint32_t oldBodyA = joint.bodyA;
    const std::uint32_t oldBodyB = joint.bodyB;
    const double oldQA = oldAngles[oldBodyA];
    const double oldQB = oldAngles[oldBodyB];
    auto remap = [&](std::uint32_t& body, std::uint32_t figure, Vec2& local, float& localAngle) {
      if (body != bodyId) {
        return;
      }
      const auto mapped = figureToBody.find(figure);
      const std::uint32_t nextBody = mapped == figureToBody.end() ? createdIds.front() : mapped->second;
      const FigureStaticDesc* fig = nullptr;
      for (const FigureStaticDesc& item : sourceFigures) {
        if (item.id == figure) {
          fig = &item;
          break;
        }
      }
      if (fig) {
        const Vec2 world = worldFromBody(static_cast<float>(pos.x), static_cast<float>(pos.y), angle, local.x, local.y);
        const Vec2 origin = worldFromBody(static_cast<float>(pos.x), static_cast<float>(pos.y), angle, fig->localX, fig->localY);
        local = localFromWorld(origin.x, origin.y, angle + fig->localAngle, world.x, world.y);
        localAngle = localAngle - fig->localAngle;
      }
      body = nextBody;
    };
    remap(joint.bodyA, joint.figureA, joint.localAnchorA, joint.localAngleA);
    remap(joint.bodyB, joint.figureB, joint.localAnchorB, joint.localAngleB);
    if (jointIsTransmission(joint.kind)) {
      retargetTransmission(joint, oldBodyA, oldBodyB, oldQA, oldQB);
    }
    if (restoreJoint(joint) == 0) {
      error = "Не удалось перенести соединения после разъединения.";
      rollbackSplit();
      createdIds.clear();
      return false;
    }
  }
  scripts_.bindings = savedBindings;
  finishSplitScriptBindings(bodyId, createdIds);
  dropUnusedAngleTracks();
  refreshEventReporting();
  return true;
}

}  // namespace physim
