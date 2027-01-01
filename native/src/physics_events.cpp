#include "physim/physics_world.hpp"

#include "physim/polygon_geometry.hpp"
#include "physics_world_impl.hpp"

#include <box2d/box2d.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace physim {
namespace {

std::uint64_t packShape(b2ShapeId id) {
  return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(id.index1)) << 32) | static_cast<std::uint32_t>(id.generation);
}

std::uint64_t nativePairKey(b2ShapeId first, b2ShapeId second, bool directed) {
  std::uint64_t a = packShape(first);
  std::uint64_t b = packShape(second);
  if (!directed && a > b) {
    std::swap(a, b);
  }
  return a ^ (b + 0x9e3779b97f4a7c15ULL + (a << 6) + (a >> 2));
}

std::uint64_t figurePairKey(std::uint32_t first, std::uint32_t second, bool sensor) {
  if (!sensor && first > second) {
    std::swap(first, second);
  }
  return (static_cast<std::uint64_t>(first) << 32) | second;
}

std::uint32_t figureIdFromUserData(b2ShapeId shapeId) {
  if (!b2Shape_IsValid(shapeId)) {
    return 0;
  }
  return static_cast<std::uint32_t>(reinterpret_cast<uintptr_t>(b2Shape_GetUserData(shapeId)));
}

}  // namespace

bool PhysicsWorld::figureGeometryValid(const FigureStaticDesc& figure) const {
  if (!std::isfinite(figure.localX) || !std::isfinite(figure.localY) || !std::isfinite(figure.localAngle)) {
    return false;
  }
  if (figure.shape == ShapeKind::Circle) {
    return circleRadiusValid(figure.radius);
  }
  if (figure.shape == ShapeKind::Box) {
    return boxHalfValid(figure.halfWidth) && boxHalfValid(figure.halfHeight);
  }
  if (figure.shape == ShapeKind::Polygon) {
    PolygonBuild built;
    return buildPolygonCollision(figure.vertices, built);
  }
  return false;
}

void PhysicsWorld::applyFigureEventFlags(std::size_t figureIndex) {
  if (figureIndex >= staticFigures_.size() || figureIndex >= impl_->figureShapes.size()) {
    return;
  }
  const FigureStaticDesc& figure = staticFigures_[figureIndex];
  const BodyStaticDesc* body = findStaticBody(figure.bodyId);
  const bool dynamic = body && body->kind == BodyKind::Dynamic;
  const bool enableSensor = impl_->sensorReporting;
  const bool enableContact = !figure.sensor && (figure.contactEvents || (impl_->staticContactReporting && dynamic));
  for (const b2ShapeId shapeId : impl_->figureShapes[figureIndex]) {
    if (!b2Shape_IsValid(shapeId)) {
      continue;
    }
    if (b2Shape_AreSensorEventsEnabled(shapeId) != enableSensor) {
      b2Shape_EnableSensorEvents(shapeId, enableSensor);
    }
    if (b2Shape_AreContactEventsEnabled(shapeId) != enableContact) {
      b2Shape_EnableContactEvents(shapeId, enableContact);
    }
  }
}

void PhysicsWorld::refreshEventReporting() {
  bool anySensor = false;
  bool anyContact = false;
  bool anyStaticContact = false;
  for (const FigureStaticDesc& figure : staticFigures_) {
    if (figure.sensor) {
      anySensor = true;
    } else if (figure.contactEvents) {
      anyContact = true;
      const BodyStaticDesc* body = findStaticBody(figure.bodyId);
      if (body && body->kind == BodyKind::Static) {
        anyStaticContact = true;
      }
    }
  }
  const bool changed = anySensor != impl_->sensorReporting || anyContact != impl_->contactReporting ||
                       anyStaticContact != impl_->staticContactReporting;
  impl_->sensorReporting = anySensor;
  impl_->contactReporting = anyContact;
  impl_->staticContactReporting = anyStaticContact;
  if (!changed && !anySensor && !anyContact) {
    return;
  }
  for (std::size_t i = 0; i < staticFigures_.size(); ++i) {
    applyFigureEventFlags(i);
  }
  if (!anySensor && !anyContact) {
    impl_->nativePairs.clear();
    impl_->figurePairCounts.clear();
    impl_->sensorVisitors.clear();
  }
}

bool PhysicsWorld::recreateFigureShapes(std::size_t figureIndex) {
  if (figureIndex >= staticFigures_.size() || figureIndex >= impl_->figureShapes.size()) {
    return false;
  }
  FigureStaticDesc& figure = staticFigures_[figureIndex];
  if (!figureGeometryValid(figure)) {
    return false;
  }
  const auto bodyIt = impl_->idToIndex.find(figure.bodyId);
  if (bodyIt == impl_->idToIndex.end() || bodyIt->second >= impl_->bodies.size()) {
    return false;
  }
  const b2BodyId bodyId = impl_->bodies[bodyIt->second];
  if (!b2Body_IsValid(bodyId)) {
    return false;
  }
  emitFigureGone(figure.id);
  const b2Vec2 velocity = b2Body_GetLinearVelocity(bodyId);
  const float omega = b2Body_GetAngularVelocity(bodyId);
  for (const b2ShapeId shapeId : impl_->figureShapes[figureIndex]) {
    if (b2Shape_IsValid(shapeId)) {
      b2DestroyShape(shapeId, false);
    }
  }
  impl_->figureShapes[figureIndex].clear();
  if (!attachFigureShapes(figureIndex, bodyId)) {
    return false;
  }
  b2Body_UpdateMassFromShapes(bodyId);
  b2Body_SetLinearVelocity(bodyId, velocity);
  b2Body_SetAngularVelocity(bodyId, omega);
  refreshEventReporting();
  return true;
}

bool PhysicsWorld::setFigureSensor(std::uint32_t figureId, const SensorPatch& patch, bool& changed) {
  changed = false;
  const auto it = impl_->figureToIndex.find(figureId);
  if (it == impl_->figureToIndex.end() || it->second >= staticFigures_.size()) {
    return false;
  }
  FigureStaticDesc& figure = staticFigures_[it->second];
  if (!figureGeometryValid(figure)) {
    return false;
  }
  const bool nextSensor = patch.hasSensor ? patch.sensor : figure.sensor;
  bool nextContact = patch.hasContactEvents ? patch.contactEvents : figure.contactEvents;
  if (nextSensor) {
    nextContact = false;
  }
  if (nextSensor == figure.sensor && nextContact == figure.contactEvents) {
    return true;
  }
  const bool recreate = nextSensor != figure.sensor;
  figure.sensor = nextSensor;
  figure.contactEvents = nextContact;
  if (recreate) {
    if (!recreateFigureShapes(it->second)) {
      figure.sensor = !nextSensor;
      figure.contactEvents = patch.hasContactEvents ? !nextContact : figure.contactEvents;
      return false;
    }
  } else {
    emitFigureGone(figure.id);
    refreshEventReporting();
  }
  changed = true;
  return true;
}

void PhysicsWorld::pushFigureEvent(FigureEvent event) {
  event.sequence = ++impl_->eventSequence;
  if (impl_->events.size() >= static_cast<std::size_t>(kMaxFigureEvents)) {
    impl_->events.erase(impl_->events.begin());
    impl_->eventOverflow = true;
  }
  impl_->events.push_back(event);
}

void PhysicsWorld::emitFigureGone(std::uint32_t figureId) {
  std::vector<std::uint64_t> doomedNative;
  for (const auto& entry : impl_->nativePairs) {
    if (entry.second.figureA == figureId || entry.second.figureB == figureId) {
      doomedNative.push_back(entry.first);
    }
  }
  for (std::uint64_t key : doomedNative) {
    const Impl::NativePair pair = impl_->nativePairs[key];
    impl_->nativePairs.erase(key);
    const std::uint64_t pairKey = figurePairKey(pair.figureA, pair.figureB, pair.sensor);
    auto countIt = impl_->figurePairCounts.find(pairKey);
    if (countIt == impl_->figurePairCounts.end()) {
      continue;
    }
    countIt->second -= 1;
    if (countIt->second > 0) {
      continue;
    }
    impl_->figurePairCounts.erase(countIt);
    if (pair.sensor) {
      auto visitors = impl_->sensorVisitors.find(pair.figureA);
      if (visitors != impl_->sensorVisitors.end()) {
        visitors->second.erase(pair.figureB);
        if (visitors->second.empty()) {
          impl_->sensorVisitors.erase(visitors);
        }
      }
    }
    const FigureStaticDesc* sensor = findFigure(pair.figureA);
    const FigureStaticDesc* visitor = findFigure(pair.figureB);
    if (pair.sensor) {
      if (sensor && sensor->id != figureId) {
        FigureEvent event;
        event.kind = FigureEventKind::SensorExit;
        event.figureA = pair.figureA;
        event.figureB = pair.figureB;
        event.bodyA = pair.bodyA;
        event.bodyB = pair.bodyB;
        event.stepIndex = impl_->stepIndex;
        pushFigureEvent(event);
      }
    } else if ((sensor && sensor->id != figureId) || (visitor && visitor->id != figureId)) {
      FigureEvent event;
      event.kind = FigureEventKind::ContactEnd;
      event.figureA = pair.figureA;
      event.figureB = pair.figureB;
      event.bodyA = pair.bodyA;
      event.bodyB = pair.bodyB;
      event.stepIndex = impl_->stepIndex;
      pushFigureEvent(event);
    }
  }
}

void PhysicsWorld::collectFigureEvents() {
  if (B2_IS_NULL(impl_->worldId) || (!impl_->sensorReporting && !impl_->contactReporting)) {
    return;
  }

  auto beginPair = [&](b2ShapeId shapeA, b2ShapeId shapeB, bool sensorEvent) {
    const std::uint32_t figureA = figureIdFromUserData(shapeA);
    const std::uint32_t figureB = figureIdFromUserData(shapeB);
    if (figureA == 0 || figureB == 0 || figureA == figureB) {
      return;
    }
    const FigureStaticDesc* first = findFigure(figureA);
    const FigureStaticDesc* second = findFigure(figureB);
    if (!first || !second || first->bodyId == second->bodyId) {
      return;
    }
    if (sensorEvent) {
      if (!first->sensor) {
        return;
      }
    } else if (first->sensor || second->sensor) {
      return;
    } else if (!first->contactEvents && !second->contactEvents) {
      return;
    }
    const std::uint64_t nativeKey = nativePairKey(shapeA, shapeB, sensorEvent);
    if (impl_->nativePairs.find(nativeKey) != impl_->nativePairs.end()) {
      return;
    }
    Impl::NativePair pair;
    pair.figureA = figureA;
    pair.figureB = figureB;
    pair.bodyA = first->bodyId;
    pair.bodyB = second->bodyId;
    pair.sensor = sensorEvent;
    impl_->nativePairs[nativeKey] = pair;
    const std::uint64_t pairKey = figurePairKey(figureA, figureB, sensorEvent);
    int& count = impl_->figurePairCounts[pairKey];
    count += 1;
    if (count != 1) {
      return;
    }
    FigureEvent event;
    event.kind = sensorEvent ? FigureEventKind::SensorEnter : FigureEventKind::ContactBegin;
    event.figureA = figureA;
    event.figureB = figureB;
    event.bodyA = first->bodyId;
    event.bodyB = second->bodyId;
    event.stepIndex = impl_->stepIndex;
    pushFigureEvent(event);
    if (sensorEvent) {
      impl_->sensorVisitors[figureA].insert(figureB);
    }
  };

  auto endPair = [&](b2ShapeId shapeA, b2ShapeId shapeB, bool sensorEvent) {
    const std::uint64_t nativeKey = nativePairKey(shapeA, shapeB, sensorEvent);
    const auto it = impl_->nativePairs.find(nativeKey);
    if (it == impl_->nativePairs.end()) {
      return;
    }
    const Impl::NativePair pair = it->second;
    impl_->nativePairs.erase(it);
    const std::uint64_t pairKey = figurePairKey(pair.figureA, pair.figureB, pair.sensor);
    auto countIt = impl_->figurePairCounts.find(pairKey);
    if (countIt == impl_->figurePairCounts.end()) {
      return;
    }
    countIt->second -= 1;
    if (countIt->second > 0) {
      return;
    }
    impl_->figurePairCounts.erase(countIt);
    if (pair.sensor) {
      auto visitors = impl_->sensorVisitors.find(pair.figureA);
      if (visitors != impl_->sensorVisitors.end()) {
        visitors->second.erase(pair.figureB);
        if (visitors->second.empty()) {
          impl_->sensorVisitors.erase(visitors);
        }
      }
    }
    FigureEvent event;
    event.kind = pair.sensor ? FigureEventKind::SensorExit : FigureEventKind::ContactEnd;
    event.figureA = pair.figureA;
    event.figureB = pair.figureB;
    event.bodyA = pair.bodyA;
    event.bodyB = pair.bodyB;
    event.stepIndex = impl_->stepIndex;
    pushFigureEvent(event);
  };

  if (impl_->sensorReporting) {
    const b2SensorEvents sensorEvents = b2World_GetSensorEvents(impl_->worldId);
    for (int i = 0; i < sensorEvents.beginCount; ++i) {
      beginPair(sensorEvents.beginEvents[i].sensorShapeId, sensorEvents.beginEvents[i].visitorShapeId, true);
    }
    for (int i = 0; i < sensorEvents.endCount; ++i) {
      endPair(sensorEvents.endEvents[i].sensorShapeId, sensorEvents.endEvents[i].visitorShapeId, true);
    }
  }
  if (impl_->contactReporting) {
    const b2ContactEvents contactEvents = b2World_GetContactEvents(impl_->worldId);
    for (int i = 0; i < contactEvents.beginCount; ++i) {
      beginPair(contactEvents.beginEvents[i].shapeIdA, contactEvents.beginEvents[i].shapeIdB, false);
    }
    for (int i = 0; i < contactEvents.endCount; ++i) {
      endPair(contactEvents.endEvents[i].shapeIdA, contactEvents.endEvents[i].shapeIdB, false);
    }
  }
}

const std::vector<FigureEvent>& PhysicsWorld::recentEvents() const {
  return impl_->events;
}

std::uint32_t PhysicsWorld::eventSequence() const {
  return impl_->eventSequence;
}

bool PhysicsWorld::eventOverflow() const {
  return impl_->eventOverflow;
}

std::uint32_t PhysicsWorld::sensorVisitorCount(std::uint32_t figureId) const {
  const auto it = impl_->sensorVisitors.find(figureId);
  return it == impl_->sensorVisitors.end() ? 0 : static_cast<std::uint32_t>(it->second.size());
}

void PhysicsWorld::copySensorRuntime(std::vector<SensorRuntime>& out) const {
  out.clear();
  if (!impl_->sensorReporting) {
    return;
  }
  out.reserve(impl_->sensorVisitors.size());
  for (const FigureStaticDesc& figure : staticFigures_) {
    if (!figure.sensor) {
      continue;
    }
    SensorRuntime runtime;
    runtime.figureId = figure.id;
    runtime.visitorCount = sensorVisitorCount(figure.id);
    out.push_back(runtime);
  }
}

void PhysicsWorld::clearEventRuntime() {
  impl_->nativePairs.clear();
  impl_->figurePairCounts.clear();
  impl_->sensorVisitors.clear();
  impl_->events.clear();
  impl_->eventOverflow = false;
}

void PhysicsWorld::clearLiveOverlaps() {
  std::vector<std::uint32_t> ids;
  ids.reserve(staticFigures_.size());
  for (const FigureStaticDesc& figure : staticFigures_) {
    ids.push_back(figure.id);
  }
  for (std::uint32_t id : ids) {
    emitFigureGone(id);
  }
}

std::uint64_t PhysicsWorld::stepIndex() const {
  return impl_->stepIndex;
}

}  // namespace physim
