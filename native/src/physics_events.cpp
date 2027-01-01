#include "physim/physics_world.hpp"

#include "physim/polygon_geometry.hpp"
#include "physics_world_impl.hpp"

#include <box2d/box2d.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace physim {
namespace {

PhysicsWorld::Impl::FigurePairKey makeFigurePairKey(std::uint32_t first, std::uint32_t second, bool sensor) {
  PhysicsWorld::Impl::FigurePairKey key;
  key.sensor = sensor;
  if (!sensor && first > second) {
    std::swap(first, second);
  }
  key.figureA = first;
  key.figureB = second;
  return key;
}

std::uint32_t figureIdFromUserData(b2ShapeId shapeId) {
  if (!b2Shape_IsValid(shapeId)) {
    return 0;
  }
  return static_cast<std::uint32_t>(reinterpret_cast<uintptr_t>(b2Shape_GetUserData(shapeId)));
}

void rememberFigurePair(PhysicsWorld::Impl& impl, std::uint32_t figureId, const PhysicsWorld::Impl::NativePairKey& key) {
  impl.figureNativePairs[figureId].push_back(key);
}

void forgetFigurePair(PhysicsWorld::Impl& impl, std::uint32_t figureId, const PhysicsWorld::Impl::NativePairKey& key) {
  auto it = impl.figureNativePairs.find(figureId);
  if (it == impl.figureNativePairs.end()) {
    return;
  }
  auto& keys = it->second;
  keys.erase(std::remove(keys.begin(), keys.end(), key), keys.end());
  if (keys.empty()) {
    impl.figureNativePairs.erase(it);
  }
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

void PhysicsWorld::noteFigureReporting(const FigureStaticDesc& figure, int delta) {
  noteFigureReporting(figure, delta, BodyKind::Dynamic, false);
}

void PhysicsWorld::noteFigureReporting(const FigureStaticDesc& figure, int delta, BodyKind kind, bool kindKnown) {
  if (delta == 0) {
    return;
  }
  if (delta > 0) {
    if (!impl_->notedReportingFigures.insert(figure.id).second) {
      return;
    }
  } else if (impl_->notedReportingFigures.erase(figure.id) == 0) {
    return;
  }
  BodyKind bodyKind = kind;
  if (!kindKnown) {
    const BodyStaticDesc* body = findStaticBody(figure.bodyId);
    if (!body) {
      if (delta > 0) {
        impl_->notedReportingFigures.erase(figure.id);
      } else {
        impl_->notedReportingFigures.insert(figure.id);
      }
      return;
    }
    bodyKind = body->kind;
  }
  if (figure.sensor) {
    impl_->sensorFigureCount += delta;
    if (delta > 0) {
      impl_->sensorObservers.insert(figure.id);
    } else {
      impl_->sensorObservers.erase(figure.id);
    }
  } else if (figure.contactEvents) {
    impl_->contactFigureCount += delta;
    if (delta > 0) {
      impl_->contactObservers.insert(figure.id);
    } else {
      impl_->contactObservers.erase(figure.id);
    }
    if (bodyKind == BodyKind::Static) {
      impl_->staticContactFigureCount += delta;
    }
  }
}

void PhysicsWorld::syncEventReportingMode() {
  const bool anySensor = impl_->sensorFigureCount > 0;
  const bool anyContact = impl_->contactFigureCount > 0;
  const bool anyStaticContact = impl_->staticContactFigureCount > 0;
  const bool sensorChanged = anySensor != impl_->sensorReporting;
  const bool contactChanged = anyContact != impl_->contactReporting;
  const bool staticChanged = anyStaticContact != impl_->staticContactReporting;
  impl_->sensorReporting = anySensor;
  impl_->contactReporting = anyContact;
  impl_->staticContactReporting = anyStaticContact;
  if (sensorChanged || staticChanged || (contactChanged && !anyContact)) {
    impl_->reportingRefreshCount += 1;
    for (std::size_t i = 0; i < staticFigures_.size(); ++i) {
      applyFigureEventFlags(i);
    }
  }
  if (!anySensor && !anyContact) {
    impl_->nativePairs.clear();
    impl_->figurePairCounts.clear();
    impl_->figureNativePairs.clear();
    impl_->sensorVisitors.clear();
  }
}

void PhysicsWorld::refreshEventReporting() {
  impl_->sensorFigureCount = 0;
  impl_->contactFigureCount = 0;
  impl_->staticContactFigureCount = 0;
  impl_->notedReportingFigures.clear();
  impl_->sensorObservers.clear();
  impl_->contactObservers.clear();
  for (const FigureStaticDesc& figure : staticFigures_) {
    const BodyStaticDesc* body = findStaticBody(figure.bodyId);
    noteFigureReporting(figure, 1, body ? body->kind : BodyKind::Dynamic, body != nullptr);
  }
  impl_->reconcileAllObservers = true;
  syncEventReportingMode();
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
  dropFigureNativePairs(figure.id);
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
  applyFigureEventFlags(figureIndex);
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
  const FigureStaticDesc previous = figure;
  const bool recreate = nextSensor != figure.sensor;
  noteFigureReporting(previous, -1);
  figure.sensor = nextSensor;
  figure.contactEvents = nextContact;
  if (recreate) {
    if (!recreateFigureShapes(it->second)) {
      figure = previous;
      noteFigureReporting(previous, 1);
      return false;
    }
    if (previous.sensor && !figure.sensor) {
      emitFigureGone(figure.id);
    }
  } else {
    dropFigureNativePairs(figure.id);
    markReconcileDirty(figure.id);
    applyFigureEventFlags(it->second);
  }
  noteFigureReporting(figure, 1);
  syncEventReportingMode();
  changed = true;
  return true;
}

void PhysicsWorld::pushFigureEvent(FigureEvent event) {
  event.sequence = ++impl_->eventSequence;
  impl_->stepEvents.push_back(event);
  if (impl_->events.size() >= static_cast<std::size_t>(kMaxFigureEvents)) {
    impl_->events.erase(impl_->events.begin());
    impl_->eventOverflow = true;
  }
  impl_->events.push_back(event);
}

const std::vector<FigureEvent>& PhysicsWorld::stepFigureEvents() const {
  return impl_->stepEvents;
}

void PhysicsWorld::markReconcileDirty(std::uint32_t figureId) {
  if (figureId != 0) {
    impl_->dirtyReconcileFigures.insert(figureId);
  }
}

void PhysicsWorld::dropFigureNativePairs(std::uint32_t figureId) {
  markReconcileDirty(figureId);
  auto indexIt = impl_->figureNativePairs.find(figureId);
  if (indexIt == impl_->figureNativePairs.end()) {
    return;
  }
  const std::vector<Impl::NativePairKey> keys = indexIt->second;
  for (const Impl::NativePairKey& key : keys) {
    const auto pairIt = impl_->nativePairs.find(key);
    if (pairIt == impl_->nativePairs.end()) {
      continue;
    }
    const Impl::NativePair pair = pairIt->second;
    impl_->nativePairs.erase(pairIt);
    forgetFigurePair(*impl_, pair.figureA, key);
    forgetFigurePair(*impl_, pair.figureB, key);
  }
  impl_->figureNativePairs.erase(figureId);
}

void PhysicsWorld::emitFigureGone(std::uint32_t figureId) {
  dropFigureNativePairs(figureId);
  std::vector<Impl::FigurePairKey> keys;
  for (const auto& entry : impl_->figurePairCounts) {
    if (entry.first.figureA == figureId || entry.first.figureB == figureId) {
      keys.push_back(entry.first);
    }
  }
  for (const Impl::FigurePairKey& pairKey : keys) {
    const auto countIt = impl_->figurePairCounts.find(pairKey);
    if (countIt == impl_->figurePairCounts.end()) {
      continue;
    }
    impl_->figurePairCounts.erase(countIt);
    const FigureStaticDesc* figureA = findFigure(pairKey.figureA);
    const FigureStaticDesc* figureB = findFigure(pairKey.figureB);
    if (pairKey.sensor) {
      auto visitors = impl_->sensorVisitors.find(pairKey.figureA);
      if (visitors != impl_->sensorVisitors.end()) {
        visitors->second.erase(pairKey.figureB);
        if (visitors->second.empty()) {
          impl_->sensorVisitors.erase(visitors);
        }
      }
      if (figureA && figureA->id != figureId && figureA->sensor && figureB) {
        FigureEvent event;
        event.kind = FigureEventKind::SensorExit;
        event.figureA = pairKey.figureA;
        event.figureB = pairKey.figureB;
        event.bodyA = figureA->bodyId;
        event.bodyB = figureB->bodyId;
        event.stepIndex = impl_->stepIndex;
        pushFigureEvent(event);
      }
    } else if ((figureA && figureA->id != figureId) || (figureB && figureB->id != figureId)) {
      FigureEvent event;
      event.kind = FigureEventKind::ContactEnd;
      event.figureA = pairKey.figureA;
      event.figureB = pairKey.figureB;
      event.bodyA = figureA ? figureA->bodyId : 0;
      event.bodyB = figureB ? figureB->bodyId : 0;
      event.stepIndex = impl_->stepIndex;
      pushFigureEvent(event);
    }
  }
  impl_->sensorVisitors.erase(figureId);
  impl_->dirtyReconcileFigures.erase(figureId);
}

void PhysicsWorld::collectFigureEvents() {
  // Pause keeps the last stepped overlap/contact state for figures that still exist.
  // The next real step reconciles native pairs with Box2D sensor/contact data.
  impl_->stepEvents.clear();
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
    const Impl::NativePairKey nativeKey = makeNativePairKey(shapeA, shapeB, sensorEvent);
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
    rememberFigurePair(*impl_, figureA, nativeKey);
    rememberFigurePair(*impl_, figureB, nativeKey);
    const Impl::FigurePairKey pairKey = makeFigurePairKey(figureA, figureB, sensorEvent);
    int& count = impl_->figurePairCounts[pairKey];
    const bool fresh = count == 0;
    count += 1;
    if (!fresh) {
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
    const Impl::NativePairKey nativeKey = makeNativePairKey(shapeA, shapeB, sensorEvent);
    const auto it = impl_->nativePairs.find(nativeKey);
    if (it == impl_->nativePairs.end()) {
      return;
    }
    const Impl::NativePair pair = it->second;
    impl_->nativePairs.erase(it);
    forgetFigurePair(*impl_, pair.figureA, nativeKey);
    forgetFigurePair(*impl_, pair.figureB, nativeKey);
    const Impl::FigurePairKey pairKey = makeFigurePairKey(pair.figureA, pair.figureB, pair.sensor);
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

  reconcileLivePairs();
}

void PhysicsWorld::reconcileLivePairs() {
  if (B2_IS_NULL(impl_->worldId) || (!impl_->sensorReporting && !impl_->contactReporting)) {
    impl_->dirtyReconcileFigures.clear();
    impl_->reconcileAllObservers = false;
    return;
  }
  if (!impl_->reconcileAllObservers && impl_->dirtyReconcileFigures.empty()) {
    return;
  }

  const auto previousCounts = impl_->figurePairCounts;
  std::unordered_set<Impl::NativePairKey, Impl::NativePairKeyHash> live;
  std::unordered_set<std::uint32_t> queriedFigures;
  auto addLivePair = [&](b2ShapeId shapeA, b2ShapeId shapeB, bool sensorEvent) {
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
    const Impl::NativePairKey key = makeNativePairKey(shapeA, shapeB, sensorEvent);
    live.insert(key);
    if (impl_->nativePairs.find(key) != impl_->nativePairs.end()) {
      return;
    }
    Impl::NativePair pair;
    pair.figureA = figureA;
    pair.figureB = figureB;
    pair.bodyA = first->bodyId;
    pair.bodyB = second->bodyId;
    pair.sensor = sensorEvent;
    impl_->nativePairs[key] = pair;
    rememberFigurePair(*impl_, figureA, key);
    rememberFigurePair(*impl_, figureB, key);
    const Impl::FigurePairKey pairKey = makeFigurePairKey(figureA, figureB, sensorEvent);
    impl_->figurePairCounts[pairKey] += 1;
    if (sensorEvent) {
      impl_->sensorVisitors[figureA].insert(figureB);
    }
  };

  auto shouldQuery = [&](std::uint32_t figureId) {
    return impl_->reconcileAllObservers || impl_->dirtyReconcileFigures.find(figureId) != impl_->dirtyReconcileFigures.end();
  };

  auto querySensor = [&](std::uint32_t figureId) {
    const auto it = impl_->figureToIndex.find(figureId);
    if (it == impl_->figureToIndex.end() || it->second >= impl_->figureShapes.size()) {
      return;
    }
    queriedFigures.insert(figureId);
    for (const b2ShapeId sensorShape : impl_->figureShapes[it->second]) {
      if (!b2Shape_IsValid(sensorShape) || !b2Shape_IsSensor(sensorShape)) {
        continue;
      }
      const int capacity = b2Shape_GetSensorCapacity(sensorShape);
      if (capacity <= 0) {
        continue;
      }
      std::vector<b2ShapeId> visitors(static_cast<std::size_t>(capacity));
      const int got = b2Shape_GetSensorData(sensorShape, visitors.data(), capacity);
      for (int v = 0; v < got; ++v) {
        addLivePair(sensorShape, visitors[static_cast<std::size_t>(v)], true);
      }
    }
  };

  auto queryContact = [&](std::uint32_t figureId) {
    const auto it = impl_->figureToIndex.find(figureId);
    if (it == impl_->figureToIndex.end() || it->second >= impl_->figureShapes.size()) {
      return;
    }
    queriedFigures.insert(figureId);
    for (const b2ShapeId shapeId : impl_->figureShapes[it->second]) {
      if (!b2Shape_IsValid(shapeId) || !b2Shape_AreContactEventsEnabled(shapeId)) {
        continue;
      }
      const int capacity = b2Shape_GetContactCapacity(shapeId);
      if (capacity <= 0) {
        continue;
      }
      std::vector<b2ContactData> contacts(static_cast<std::size_t>(capacity));
      const int got = b2Shape_GetContactData(shapeId, contacts.data(), capacity);
      for (int c = 0; c < got; ++c) {
        const b2ContactData& contact = contacts[static_cast<std::size_t>(c)];
        const b2ShapeId other = B2_ID_EQUALS(contact.shapeIdA, shapeId) ? contact.shapeIdB : contact.shapeIdA;
        if (b2Shape_IsValid(other)) {
          addLivePair(shapeId, other, false);
        }
      }
    }
  };

  if (impl_->sensorReporting) {
    for (std::uint32_t figureId : impl_->sensorObservers) {
      if (shouldQuery(figureId)) {
        querySensor(figureId);
      }
    }
    for (std::uint32_t dirtyId : impl_->dirtyReconcileFigures) {
      for (std::uint32_t sensorId : impl_->sensorObservers) {
        if (queriedFigures.find(sensorId) != queriedFigures.end()) {
          continue;
        }
        const auto visitors = impl_->sensorVisitors.find(sensorId);
        if (visitors != impl_->sensorVisitors.end() && visitors->second.find(dirtyId) != visitors->second.end()) {
          querySensor(sensorId);
        }
      }
    }
  }

  if (impl_->contactReporting) {
    for (std::uint32_t figureId : impl_->contactObservers) {
      if (shouldQuery(figureId)) {
        queryContact(figureId);
      }
    }
    if (impl_->staticContactReporting) {
      for (std::uint32_t dirtyId : impl_->dirtyReconcileFigures) {
        if (queriedFigures.find(dirtyId) == queriedFigures.end()) {
          queryContact(dirtyId);
        }
      }
    }
  }

  std::vector<Impl::NativePairKey> stale;
  for (const auto& entry : impl_->nativePairs) {
    if (live.find(entry.first) != live.end()) {
      continue;
    }
    if (impl_->reconcileAllObservers || queriedFigures.find(entry.second.figureA) != queriedFigures.end() ||
        queriedFigures.find(entry.second.figureB) != queriedFigures.end() ||
        impl_->dirtyReconcileFigures.find(entry.second.figureA) != impl_->dirtyReconcileFigures.end() ||
        impl_->dirtyReconcileFigures.find(entry.second.figureB) != impl_->dirtyReconcileFigures.end()) {
      stale.push_back(entry.first);
    }
  }
  impl_->dirtyReconcileFigures.clear();
  impl_->reconcileAllObservers = false;
  for (const Impl::NativePairKey& key : stale) {
    const auto it = impl_->nativePairs.find(key);
    if (it == impl_->nativePairs.end()) {
      continue;
    }
    const Impl::NativePair pair = it->second;
    impl_->nativePairs.erase(it);
    forgetFigurePair(*impl_, pair.figureA, key);
    forgetFigurePair(*impl_, pair.figureB, key);
  }

  std::unordered_map<Impl::FigurePairKey, int, Impl::FigurePairKeyHash> rebuiltCounts;
  std::unordered_map<Impl::FigurePairKey, Impl::NativePair, Impl::FigurePairKeyHash> rebuiltSample;
  impl_->sensorVisitors.clear();
  for (const auto& entry : impl_->nativePairs) {
    const Impl::FigurePairKey pairKey = makeFigurePairKey(entry.second.figureA, entry.second.figureB, entry.second.sensor);
    rebuiltCounts[pairKey] += 1;
    rebuiltSample[pairKey] = entry.second;
    if (entry.second.sensor) {
      impl_->sensorVisitors[entry.second.figureA].insert(entry.second.figureB);
    }
  }
  for (const auto& entry : previousCounts) {
    if (rebuiltCounts.find(entry.first) != rebuiltCounts.end()) {
      continue;
    }
    const FigureStaticDesc* figureA = findFigure(entry.first.figureA);
    const FigureStaticDesc* figureB = findFigure(entry.first.figureB);
    if (!figureA || !figureB) {
      continue;
    }
    FigureEvent event;
    event.kind = entry.first.sensor ? FigureEventKind::SensorExit : FigureEventKind::ContactEnd;
    event.figureA = entry.first.sensor ? entry.first.figureA : entry.first.figureA;
    event.figureB = entry.first.figureB;
    event.bodyA = figureA->bodyId;
    event.bodyB = figureB->bodyId;
    event.stepIndex = impl_->stepIndex;
    pushFigureEvent(event);
  }
  for (const auto& entry : rebuiltCounts) {
    if (previousCounts.find(entry.first) != previousCounts.end()) {
      continue;
    }
    const Impl::NativePair& sample = rebuiltSample[entry.first];
    FigureEvent event;
    event.kind = entry.first.sensor ? FigureEventKind::SensorEnter : FigureEventKind::ContactBegin;
    event.figureA = sample.figureA;
    event.figureB = sample.figureB;
    event.bodyA = sample.bodyA;
    event.bodyB = sample.bodyB;
    event.stepIndex = impl_->stepIndex;
    pushFigureEvent(event);
  }
  impl_->figurePairCounts.swap(rebuiltCounts);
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
  out.reserve(impl_->sensorObservers.size());
  for (std::uint32_t figureId : impl_->sensorObservers) {
    SensorRuntime runtime;
    runtime.figureId = figureId;
    runtime.visitorCount = sensorVisitorCount(figureId);
    out.push_back(runtime);
  }
}

void PhysicsWorld::clearEventRuntime() {
  impl_->nativePairs.clear();
  impl_->figurePairCounts.clear();
  impl_->figureNativePairs.clear();
  impl_->sensorVisitors.clear();
  impl_->events.clear();
  impl_->stepEvents.clear();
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

int PhysicsWorld::reportingSensorCount() const {
  return impl_->sensorFigureCount;
}

int PhysicsWorld::reportingContactCount() const {
  return impl_->contactFigureCount;
}

int PhysicsWorld::reportingRefreshCount() const {
  return impl_->reportingRefreshCount;
}

int PhysicsWorld::reportingStaticContactCount() const {
  return impl_->staticContactFigureCount;
}

bool PhysicsWorld::consumeTopologyChanged() {
  const bool changed = impl_->topologyChanged;
  impl_->topologyChanged = false;
  return changed;
}

}  // namespace physim
