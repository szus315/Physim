#include "physim/physics_world.hpp"

#include "collision_filter.hpp"
#include "physics_world_impl.hpp"

#include <box2d/box2d.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace physim {
namespace {

bool finite(float value) {
  return std::isfinite(value);
}

float polygonArea(const std::vector<Vec2>& vertices) {
  if (vertices.size() < 3) {
    return 0.0f;
  }
  float sum = 0.0f;
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    const Vec2& a = vertices[i];
    const Vec2& b = vertices[(i + 1) % vertices.size()];
    sum += a.x * b.y - b.x * a.y;
  }
  return std::abs(sum) * 0.5f;
}

float bodyArea(const BodyStaticDesc& desc) {
  if (desc.shape == ShapeKind::Circle) {
    return 3.14159265358979323846f * desc.radius * desc.radius;
  }
  if (desc.shape == ShapeKind::Box) {
    return 4.0f * desc.halfWidth * desc.halfHeight;
  }
  return polygonArea(desc.vertices);
}

}  // namespace

bool PhysicsWorld::destroyMany(const std::vector<std::uint32_t>& bodyIds, const std::vector<std::uint32_t>& jointIds) {
  bool any = false;
  for (std::uint32_t id : jointIds) {
    if (destroyJoint(id)) {
      any = true;
    }
  }
  if (destroyBodies(bodyIds)) {
    any = true;
  }
  return any || (bodyIds.empty() && jointIds.empty());
}

bool PhysicsWorld::cloneBodies(const std::vector<std::uint32_t>& bodyIds, float dx, float dy, std::vector<std::uint32_t>& createdIds) {
  createdIds.clear();
  if (bodyIds.empty() || !finite(dx) || !finite(dy)) {
    return false;
  }
  SceneCapture capture;
  captureScene(capture);
  std::unordered_map<std::uint32_t, const SceneBodyRecord*> bodies;
  for (const SceneBodyRecord& body : capture.bodies) {
    bodies[body.desc.id] = &body;
  }
  std::unordered_map<std::uint32_t, std::uint32_t> remap;
  for (std::uint32_t id : bodyIds) {
    const auto it = bodies.find(id);
    if (it == bodies.end()) {
      for (std::uint32_t created : createdIds) {
        destroyBody(created);
      }
      createdIds.clear();
      return false;
    }
    SceneBodyRecord copy = *it->second;
    copy.desc.id = 0;
    copy.emitterId = 0;
    if (copy.lifetime.enabled) {
      copy.lifetime.remaining = copy.lifetime.duration;
    }
    copy.x += dx;
    copy.y += dy;
    for (FigureStaticDesc& figure : copy.figures) {
      figure.id = 0;
      figure.bodyId = 0;
    }
    const std::uint32_t created = spawnBody(copy);
    if (created == 0) {
      for (std::uint32_t previous : createdIds) {
        destroyBody(previous);
      }
      createdIds.clear();
      return false;
    }
    remap[id] = created;
    createdIds.push_back(created);
  }
  std::unordered_map<std::uint32_t, std::uint32_t> figureRemap;
  for (std::uint32_t id : bodyIds) {
    const SceneBodyRecord* original = bodies[id];
    const std::vector<std::uint32_t>& clonedFigures = bodyFigureIds(remap[id]);
    if (clonedFigures.size() != original->figures.size()) {
      for (std::uint32_t created : createdIds) {
        destroyBody(created);
      }
      createdIds.clear();
      return false;
    }
    for (std::size_t i = 0; i < original->figures.size(); ++i) {
      figureRemap[original->figures[i].id] = clonedFigures[i];
    }
  }
  for (const JointRecord& joint : capture.joints) {
    const bool aCloned = joint.bodyA != 0 && remap.find(joint.bodyA) != remap.end();
    const bool bCloned = joint.bodyB != 0 && remap.find(joint.bodyB) != remap.end();
    if (!aCloned || !bCloned) {
      continue;
    }
    JointRecord copy = joint;
    copy.id = 0;
    copy.bodyA = remap[joint.bodyA];
    copy.bodyB = remap[joint.bodyB];
    if (joint.figureA != 0 && figureRemap.count(joint.figureA)) {
      copy.figureA = figureRemap[joint.figureA];
    }
    if (joint.figureB != 0 && figureRemap.count(joint.figureB)) {
      copy.figureB = figureRemap[joint.figureB];
    }
    if (restoreJoint(copy) == 0) {
      for (std::uint32_t created : createdIds) {
        destroyBody(created);
      }
      createdIds.clear();
      return false;
    }
  }
  copyCloneScriptBindings(bodyIds, createdIds);
  return true;
}

bool PhysicsWorld::transformBodies(
    const std::vector<std::uint32_t>& ids,
    const std::vector<float>& xs,
    const std::vector<float>& ys,
    const std::vector<float>& angles) {
  if (ids.size() != xs.size() || ids.size() != ys.size() || ids.size() != angles.size()) {
    return false;
  }
  std::vector<float> oldX(ids.size());
  std::vector<float> oldY(ids.size());
  std::vector<float> oldAngle(ids.size());
  for (std::size_t i = 0; i < ids.size(); ++i) {
    const auto it = impl_->idToIndex.find(ids[i]);
    if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size() || !b2Body_IsValid(impl_->bodies[it->second]) ||
        !std::isfinite(xs[i]) || !std::isfinite(ys[i]) || !std::isfinite(angles[i])) {
      return false;
    }
    const b2Pos pos = b2Body_GetPosition(impl_->bodies[it->second]);
    oldX[i] = static_cast<float>(pos.x);
    oldY[i] = static_cast<float>(pos.y);
    oldAngle[i] = b2Rot_GetAngle(b2Body_GetRotation(impl_->bodies[it->second]));
  }
  for (std::size_t i = 0; i < ids.size(); ++i) {
    const auto it = impl_->idToIndex.find(ids[i]);
    if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size()) {
      return false;
    }
    const b2BodyId bodyId = impl_->bodies[it->second];
    if (!b2Body_IsValid(bodyId)) {
      return false;
    }
    b2Body_SetTransform(bodyId, {xs[i], ys[i]}, b2MakeRot(angles[i]));
    b2Body_SetAwake(bodyId, true);
  }
  followWorldJoints(ids, oldX, oldY, oldAngle);
  recaptureRotatedTransmissions(ids, oldAngle, angles);
  return true;
}

bool PhysicsWorld::setBodyVelocity(
    std::uint32_t id,
    bool hasVx,
    float vx,
    bool hasVy,
    float vy,
    bool hasOmega,
    float omega,
    bool hasSpeed,
    float speed,
    bool hasHeading,
    float heading) {
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size()) {
    return false;
  }
  if ((hasVx && !finite(vx)) || (hasVy && !finite(vy)) || (hasOmega && !finite(omega)) || (hasSpeed && (!finite(speed) || speed < 0.0f)) ||
      (hasHeading && !finite(heading))) {
    return false;
  }
  const b2BodyId bodyId = impl_->bodies[it->second];
  if (!b2Body_IsValid(bodyId)) {
    return false;
  }
  b2Vec2 linear = b2Body_GetLinearVelocity(bodyId);
  float angular = b2Body_GetAngularVelocity(bodyId);
  if (hasSpeed || hasHeading) {
    float magnitude = std::hypot(linear.x, linear.y);
    float direction = std::atan2(linear.y, linear.x);
    if (hasSpeed) {
      magnitude = speed;
    }
    if (hasHeading) {
      direction = heading;
    }
    linear.x = std::cos(direction) * magnitude;
    linear.y = std::sin(direction) * magnitude;
  }
  if (hasVx) {
    linear.x = vx;
  }
  if (hasVy) {
    linear.y = vy;
  }
  if (hasOmega) {
    angular = omega;
  }
  b2Body_SetLinearVelocity(bodyId, linear);
  b2Body_SetAngularVelocity(bodyId, angular);
  b2Body_SetAwake(bodyId, true);
  return true;
}

bool PhysicsWorld::setBodiesKind(const std::vector<std::uint32_t>& ids, BodyKind kind) {
  if (kind != BodyKind::Dynamic && kind != BodyKind::Static) {
    return false;
  }
  for (std::uint32_t id : ids) {
    if (!setBodyKind(id, kind)) {
      return false;
    }
  }
  return !ids.empty();
}

bool PhysicsWorld::convertBodiesShape(const std::vector<std::uint32_t>& ids, ShapeKind shape) {
  if (shape != ShapeKind::Circle && shape != ShapeKind::Box) {
    return false;
  }
  for (std::uint32_t id : ids) {
    for (const JointRecord& joint : joints_) {
      if (joint.bodyA == id || joint.bodyB == id) {
        return false;
      }
    }
  }
  for (std::uint32_t id : ids) {
    const auto it = impl_->idToIndex.find(id);
    if (it == impl_->idToIndex.end() || it->second >= impl_->bodies.size()) {
      return false;
    }
    if (figureCount(id) != 1) {
      return false;
    }
    BodyStaticDesc& desc = staticBodies_[it->second];
    if (desc.shape == ShapeKind::Polygon) {
      return false;
    }
    if (desc.shape == shape) {
      continue;
    }
    const float area = bodyArea(desc);
    if (!(area > 1.0e-6f)) {
      return false;
    }
    if (shape == ShapeKind::Circle) {
      const float radius = std::sqrt(area / 3.14159265358979323846f);
      if (!circleRadiusValid(radius)) {
        return false;
      }
    } else {
      const float half = std::sqrt(area) * 0.5f;
      if (!boxHalfValid(half)) {
        return false;
      }
    }
    const bool previousLimit = desc.limitRotation;
    const b2BodyId bodyId = impl_->bodies[it->second];
    const int count = b2Body_GetShapeCount(bodyId);
    std::vector<b2ShapeId> shapes(static_cast<std::size_t>(std::max(count, 0)));
    if (count > 0) {
      b2Body_GetShapes(bodyId, shapes.data(), count);
    }
    float density = desc.density;
    float friction = desc.friction;
    float restitution = desc.restitution;
    if (count > 0) {
      density = b2Shape_GetDensity(shapes[0]);
      friction = b2Shape_GetFriction(shapes[0]);
      restitution = b2Shape_GetRestitution(shapes[0]);
    }
    for (int i = 0; i < count; ++i) {
      b2DestroyShape(shapes[static_cast<std::size_t>(i)], false);
    }
    if (count > 0) {
      b2Body_UpdateMassFromShapes(bodyId);
    }
    b2ShapeDef shapeDef = b2DefaultShapeDef();
    shapeDef.density = density;
    shapeDef.material.friction = friction;
    shapeDef.material.restitution = restitution;
    fillCollisionFilter(shapeDef, desc.collisionLayers);
    const FigureStaticDesc* currentFigure = findFigure(bodyFigureIds(id).empty() ? 0 : bodyFigureIds(id).front());
    if (currentFigure) {
      dropFigureNativePairs(currentFigure->id);
      shapeDef.isSensor = currentFigure->sensor;
      shapeDef.enableSensorEvents = impl_->sensorReporting;
      shapeDef.enableContactEvents = !currentFigure->sensor && currentFigure->contactEvents;
    }
    if (shape == ShapeKind::Circle) {
      desc.shape = ShapeKind::Circle;
      desc.radius = std::sqrt(area / 3.14159265358979323846f);
      desc.halfWidth = 0.0f;
      desc.halfHeight = 0.0f;
      desc.vertices.clear();
      const b2Circle circle{{0.0f, 0.0f}, desc.radius};
      b2CreateCircleShape(bodyId, &shapeDef, &circle);
    } else {
      const float side = std::sqrt(area);
      desc.shape = ShapeKind::Box;
      desc.radius = 0.0f;
      desc.halfWidth = side * 0.5f;
      desc.halfHeight = side * 0.5f;
      desc.vertices = {
          {-desc.halfWidth, -desc.halfHeight},
          {desc.halfWidth, -desc.halfHeight},
          {desc.halfWidth, desc.halfHeight},
          {-desc.halfWidth, desc.halfHeight},
      };
      const b2Polygon box = b2MakeBox(desc.halfWidth, desc.halfHeight);
      b2CreatePolygonShape(bodyId, &shapeDef, &box);
    }
    desc.density = density;
    desc.limitRotation = desc.shape == ShapeKind::Circle ? desc.limitRotation : true;
    for (std::uint32_t figureId : bodyFigureIds(id)) {
      const auto figureIt = impl_->figureToIndex.find(figureId);
      if (figureIt == impl_->figureToIndex.end() || figureIt->second >= staticFigures_.size()) {
        return false;
      }
      FigureStaticDesc& figure = staticFigures_[figureIt->second];
      figure.shape = desc.shape;
      figure.radius = desc.radius;
      figure.halfWidth = desc.halfWidth;
      figure.halfHeight = desc.halfHeight;
      figure.vertices = desc.vertices;
      figure.limitRotation = desc.limitRotation;
      figure.localX = 0.0f;
      figure.localY = 0.0f;
      figure.localAngle = 0.0f;
      impl_->figureShapes[impl_->figureToIndex[figure.id]].clear();
      const int shapeCount = b2Body_GetShapeCount(bodyId);
      std::vector<b2ShapeId> created(static_cast<std::size_t>(std::max(shapeCount, 0)));
      if (shapeCount > 0) {
        b2Body_GetShapes(bodyId, created.data(), shapeCount);
      }
      for (const b2ShapeId shapeId : created) {
        b2Shape_SetUserData(shapeId, reinterpret_cast<void*>(static_cast<uintptr_t>(figure.id)));
      }
      impl_->figureShapes[impl_->figureToIndex[figure.id]] = std::move(created);
      applyFigureEventFlags(impl_->figureToIndex[figure.id]);
    }
    refreshEventReporting();
    b2Body_SetAwake(bodyId, true);
    if (desc.shape != ShapeKind::Circle && !previousLimit) {
      const auto indexIt = impl_->idToIndex.find(id);
      if (indexIt == impl_->idToIndex.end() || !recreateCircleBody(indexIt->second, true)) {
        return false;
      }
    }
  }
  return !ids.empty();
}

bool PhysicsWorld::flipBodies(const std::vector<std::uint32_t>& ids, bool horizontal) {
  if (ids.empty()) {
    return false;
  }
  std::unordered_set<std::uint32_t> selected(ids.begin(), ids.end());
  for (const JointRecord& joint : joints_) {
    const bool aSel = joint.bodyA != 0 && selected.find(joint.bodyA) != selected.end();
    const bool bSel = joint.bodyB != 0 && selected.find(joint.bodyB) != selected.end();
    const bool aWorld = joint.bodyA == 0;
    const bool bWorld = joint.bodyB == 0;
    if ((aSel || bSel) && !((aSel || aWorld) && (bSel || bWorld))) {
      return false;
    }
  }
  float cx = 0.0f;
  float cy = 0.0f;
  SceneCapture capture;
  captureScene(capture);
  int count = 0;
  std::unordered_map<std::uint32_t, SceneBodyRecord> bodies;
  for (const SceneBodyRecord& body : capture.bodies) {
    bodies[body.desc.id] = body;
    if (selected.find(body.desc.id) != selected.end()) {
      cx += body.x;
      cy += body.y;
      count += 1;
    }
  }
  if (count != static_cast<int>(ids.size())) {
    return false;
  }
  cx /= static_cast<float>(count);
  cy /= static_cast<float>(count);

  for (std::uint32_t id : ids) {
    SceneBodyRecord body = bodies[id];
    if (horizontal) {
      body.x = 2.0f * cx - body.x;
      body.angle = -body.angle;
      body.vx = -body.vx;
      body.omega = -body.omega;
    } else {
      body.y = 2.0f * cy - body.y;
      body.angle = -body.angle;
      body.vy = -body.vy;
      body.omega = -body.omega;
    }
    if (body.desc.shape == ShapeKind::Polygon) {
      for (Vec2& vertex : body.desc.vertices) {
        if (horizontal) {
          vertex.x = -vertex.x;
        } else {
          vertex.y = -vertex.y;
        }
      }
      std::reverse(body.desc.vertices.begin(), body.desc.vertices.end());
    }
    for (FigureStaticDesc& figure : body.figures) {
      if (horizontal) {
        figure.localX = -figure.localX;
      } else {
        figure.localY = -figure.localY;
      }
      figure.localAngle = -figure.localAngle;
      if (figure.shape == ShapeKind::Polygon) {
        for (Vec2& vertex : figure.vertices) {
          if (horizontal) {
            vertex.x = -vertex.x;
          } else {
            vertex.y = -vertex.y;
          }
        }
        std::reverse(figure.vertices.begin(), figure.vertices.end());
      }
    }
    destroyBody(id);
    body.desc.id = id;
    if (spawnBody(body) != id) {
      return false;
    }
  }

  for (JointRecord joint : capture.joints) {
    const bool aSel = joint.bodyA != 0 && selected.find(joint.bodyA) != selected.end();
    const bool bSel = joint.bodyB != 0 && selected.find(joint.bodyB) != selected.end();
    const bool aWorld = joint.bodyA == 0;
    const bool bWorld = joint.bodyB == 0;
    if (!((aSel || aWorld) && (bSel || bWorld) && (aSel || bSel))) {
      continue;
    }
    if (aSel) {
      if (horizontal) {
        joint.localAnchorA.x = -joint.localAnchorA.x;
      } else {
        joint.localAnchorA.y = -joint.localAnchorA.y;
      }
      joint.localAngleA = -joint.localAngleA;
    } else if (aWorld) {
      if (horizontal) {
        joint.localAnchorA.x = 2.0f * cx - joint.localAnchorA.x;
      } else {
        joint.localAnchorA.y = 2.0f * cy - joint.localAnchorA.y;
      }
      joint.localAngleA = -joint.localAngleA;
    }
    if (bSel) {
      if (horizontal) {
        joint.localAnchorB.x = -joint.localAnchorB.x;
      } else {
        joint.localAnchorB.y = -joint.localAnchorB.y;
      }
      joint.localAngleB = -joint.localAngleB;
    } else if (bWorld) {
      if (horizontal) {
        joint.localAnchorB.x = 2.0f * cx - joint.localAnchorB.x;
      } else {
        joint.localAnchorB.y = 2.0f * cy - joint.localAnchorB.y;
      }
      joint.localAngleB = -joint.localAngleB;
    }
    joint.motorSpeed = -joint.motorSpeed;
    restoreJoint(joint);
  }
  return true;
}

bool PhysicsWorld::createJoints(const std::vector<JointCreateDesc>& descs, std::vector<std::uint32_t>& createdIds) {
  createdIds.clear();
  for (const JointCreateDesc& desc : descs) {
    const std::uint32_t id = createJoint(desc);
    if (id == 0) {
      for (std::uint32_t created : createdIds) {
        destroyJoint(created);
      }
      createdIds.clear();
      return false;
    }
    createdIds.push_back(id);
  }
  return true;
}

bool PhysicsWorld::recreateBodyKeepingFigures(std::size_t index, bool limitRotation) {
  if (index >= staticBodies_.size() || index >= impl_->bodies.size()) {
    return false;
  }
  publishTransmissionPhases();
  SceneCapture capture;
  captureScene(capture);
  const std::uint32_t capturedId = staticBodies_[index].id;
  const SceneBodyRecord* found = nullptr;
  for (const SceneBodyRecord& body : capture.bodies) {
    if (body.desc.id == capturedId) {
      found = &body;
      break;
    }
  }
  if (!found) {
    return false;
  }
  const SceneBodyRecord original = *found;
  SceneBodyRecord record = original;
  record.desc.limitRotation = record.figures.size() > 1 ? true : (record.desc.shape == ShapeKind::Circle ? limitRotation : true);
  const double keptAngle = continuousAngle(record.desc.id);
  if (drag_.active && drag_.bodyId == record.desc.id) {
    pointerUp();
  }
  const std::uint32_t id = record.desc.id;

  auto placeBody = [&](const SceneBodyRecord& body) -> bool {
    if (index >= impl_->bodies.size()) {
      return false;
    }
    if (b2Body_IsValid(impl_->bodies[index])) {
      b2DestroyBody(impl_->bodies[index]);
    }
    impl_->bodies[index] = b2_nullBodyId;
    impl_->idToIndex.erase(id);
    for (std::uint32_t figureId : bodyFigureIds(id)) {
      dropFigureNativePairs(figureId);
    }
    removeFiguresOfBody(id);
    if (!addBody(body)) {
      return false;
    }
    staticBodies_[index] = staticBodies_.back();
    impl_->bodies[index] = impl_->bodies.back();
    staticBodies_.pop_back();
    impl_->bodies.pop_back();
    rebuildIdIndex();
    return true;
  };

  auto restoreJoints = [&]() -> bool {
    bool restored = true;
    for (std::size_t jointIndex = 0; jointIndex < joints_.size(); ++jointIndex) {
      if (joints_[jointIndex].bodyA != id && joints_[jointIndex].bodyB != id) {
        continue;
      }
      if (!rebuildJointHandle(jointIndex)) {
        restored = false;
      }
    }
    return restored;
  };

  if (placeBody(record) && restoreJoints()) {
    restoreAngleTrack(id, keptAngle);
    return true;
  }
  placeBody(original);
  restoreJoints();
  restoreAngleTrack(id, keptAngle);
  return false;
}

bool PhysicsWorld::recreateCircleBody(std::size_t index, bool limitRotation) {
  if (index >= staticBodies_.size() || index >= impl_->bodies.size()) {
    return false;
  }
  SceneCapture capture;
  captureScene(capture);
  const std::uint32_t capturedId = staticBodies_[index].id;
  const SceneBodyRecord* found = nullptr;
  for (const SceneBodyRecord& body : capture.bodies) {
    if (body.desc.id == capturedId) {
      found = &body;
      break;
    }
  }
  if (!found) {
    return false;
  }
  const SceneBodyRecord original = *found;
  SceneBodyRecord record = original;
  record.desc.limitRotation = record.desc.shape == ShapeKind::Circle ? limitRotation : true;
  if (record.figures.size() == 1) {
    record.figures.front().limitRotation = record.desc.limitRotation;
  }
  if (drag_.active && drag_.bodyId == record.desc.id) {
    pointerUp();
  }
  const std::uint32_t id = record.desc.id;

  auto placeBody = [&](const SceneBodyRecord& body) -> bool {
    if (index >= impl_->bodies.size()) {
      return false;
    }
    if (b2Body_IsValid(impl_->bodies[index])) {
      b2DestroyBody(impl_->bodies[index]);
    }
    impl_->bodies[index] = b2_nullBodyId;
    impl_->idToIndex.erase(id);
    for (std::uint32_t figureId : bodyFigureIds(id)) {
      dropFigureNativePairs(figureId);
    }
    removeFiguresOfBody(id);
    if (!addBody(body)) {
      return false;
    }
    staticBodies_[index] = staticBodies_.back();
    impl_->bodies[index] = impl_->bodies.back();
    staticBodies_.pop_back();
    impl_->bodies.pop_back();
    rebuildIdIndex();
    return true;
  };

  auto restoreJoints = [&]() -> bool {
    bool restored = true;
    for (std::size_t jointIndex = 0; jointIndex < joints_.size(); ++jointIndex) {
      if (joints_[jointIndex].bodyA != id && joints_[jointIndex].bodyB != id) {
        continue;
      }
      if (!rebuildJointHandle(jointIndex)) {
        restored = false;
      }
    }
    return restored;
  };

  if (placeBody(record) && restoreJoints()) {
    return true;
  }
  placeBody(original);
  restoreJoints();
  return false;
}

bool PhysicsWorld::setBodyCircle(std::uint32_t id, const CirclePatch& patch, bool& changed) {
  changed = false;
  if (figureCount(id) == 1) {
    const std::vector<std::uint32_t>& ids = bodyFigureIds(id);
    if (!ids.empty()) {
      return setFigureCircle(ids.front(), patch, changed);
    }
  }
  if (!patch.hasRadius && !patch.hasLimitRotation) {
    return false;
  }
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= staticBodies_.size() || it->second >= impl_->bodies.size()) {
    return false;
  }
  BodyStaticDesc& desc = staticBodies_[it->second];
  if (desc.shape != ShapeKind::Circle) {
    return false;
  }
  if (patch.hasRadius && (!circleRadiusValid(patch.radius) || !std::isfinite(patch.radius))) {
    return false;
  }
  const float nextRadius = patch.hasRadius ? patch.radius : desc.radius;
  const bool nextLimit = patch.hasLimitRotation ? patch.limitRotation : desc.limitRotation;
  if (nextRadius == desc.radius && nextLimit == desc.limitRotation) {
    return true;
  }
  const b2BodyId bodyId = impl_->bodies[it->second];
  if (!b2Body_IsValid(bodyId)) {
    return false;
  }
  if (nextRadius != desc.radius) {
    b2ShapeId shapeId = b2_nullShapeId;
    if (b2Body_GetShapeCount(bodyId) != 1 || b2Body_GetShapes(bodyId, &shapeId, 1) <= 0) {
      return false;
    }
    const b2Vec2 velocity = b2Body_GetLinearVelocity(bodyId);
    const float omega = b2Body_GetAngularVelocity(bodyId);
    const b2Circle circle{{0.0f, 0.0f}, nextRadius};
    b2Shape_SetCircle(shapeId, &circle);
    b2Body_UpdateMassFromShapes(bodyId);
    b2Body_SetLinearVelocity(bodyId, velocity);
    b2Body_SetAngularVelocity(bodyId, omega);
    b2Body_SetAwake(bodyId, true);
    desc.radius = nextRadius;
    recaptureBodyTransmissions(id, true);
    changed = true;
  }
  if (nextLimit != desc.limitRotation) {
    if (!recreateCircleBody(it->second, nextLimit)) {
      return false;
    }
    changed = true;
  }
  return true;
}

bool PhysicsWorld::setBodyCollisionLayers(std::uint32_t id, const CollisionPatch& patch, bool& changed) {
  changed = false;
  if (!patch.hasMask && !patch.hasLayer) {
    return false;
  }
  if (patch.hasLayer && (patch.layer < 1 || patch.layer > 16)) {
    return false;
  }
  const auto it = impl_->idToIndex.find(id);
  if (it == impl_->idToIndex.end() || it->second >= staticBodies_.size() || it->second >= impl_->bodies.size()) {
    return false;
  }
  for (std::uint32_t figureId : bodyFigureIds(id)) {
    bool figureChanged = false;
    if (!setFigureCollisionLayers(figureId, patch, figureChanged)) {
      return false;
    }
    changed = changed || figureChanged;
  }
  if (changed) {
    const b2BodyId bodyId = impl_->bodies[it->second];
    if (b2Body_IsValid(bodyId)) {
      b2Body_SetAwake(bodyId, true);
    }
  }
  return true;
}

}  // namespace physim
