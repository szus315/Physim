#include "physim/physics_world.hpp"

#include "physim/polygon_geometry.hpp"
#include "physim/script_runtime.hpp"
#include "physics_world_impl.hpp"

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

SceneBodyRecord recordFromTemplate(const EmitterRecord& emitter) {
  SceneBodyRecord record;
  record.desc.shape = emitter.templ.shape;
  record.desc.kind = emitter.templ.kind;
  record.desc.color = emitter.templ.color;
  record.desc.radius = emitter.templ.radius;
  record.desc.halfWidth = emitter.templ.halfWidth;
  record.desc.halfHeight = emitter.templ.halfHeight;
  record.desc.vertices = emitter.templ.vertices;
  record.desc.showBorder = emitter.templ.showBorder;
  record.desc.text = emitter.templ.text;
  record.desc.density = emitter.templ.density;
  record.desc.friction = emitter.templ.friction;
  record.desc.restitution = emitter.templ.restitution;
  record.desc.limitRotation = emitter.templ.limitRotation;
  record.desc.collisionLayers = emitter.templ.collisionLayers;
  record.density = emitter.templ.density;
  record.friction = emitter.templ.friction;
  record.restitution = emitter.templ.restitution;
  record.x = emitter.x;
  record.y = emitter.y;
  record.angle = emitter.angle;
  const float c = std::cos(emitter.angle);
  const float s = std::sin(emitter.angle);
  record.vx = emitter.speed * c;
  record.vy = emitter.speed * s;
  record.omega = emitter.omega;
  record.lifetime.enabled = emitter.ttlEnabled;
  record.lifetime.duration = emitter.ttlSeconds;
  record.lifetime.remaining = emitter.ttlSeconds;
  record.emitterId = emitter.id;
  FigureStaticDesc figure;
  figure.shape = emitter.templ.shape;
  figure.color = emitter.templ.color;
  figure.radius = emitter.templ.radius;
  figure.halfWidth = emitter.templ.halfWidth;
  figure.halfHeight = emitter.templ.halfHeight;
  figure.vertices = emitter.templ.vertices;
  figure.showBorder = emitter.templ.showBorder;
  figure.text = emitter.templ.text;
  figure.density = emitter.templ.density;
  figure.friction = emitter.templ.friction;
  figure.restitution = emitter.templ.restitution;
  figure.limitRotation = emitter.templ.limitRotation;
  figure.collisionLayers = emitter.templ.collisionLayers;
  figure.sensor = emitter.templ.sensor;
  figure.contactEvents = emitter.templ.sensor ? false : emitter.templ.contactEvents;
  record.figures.push_back(figure);
  return record;
}

}  // namespace

bool PhysicsWorld::emitterRecordValid(const EmitterRecord& emitter) const {
  if (!std::isfinite(emitter.x) || !std::isfinite(emitter.y) || !std::isfinite(emitter.angle) || !std::isfinite(emitter.rate) ||
      emitter.rate <= 0.0f || emitter.rate > kMaxEmitterRate || !std::isfinite(1.0f / emitter.rate) || emitter.burst < 1 ||
      emitter.burst > kMaxEmitterBurst || !std::isfinite(emitter.speed) || !std::isfinite(emitter.omega) || emitter.maxAlive < 1 ||
      emitter.maxAlive > kMaxEmitterAlive || !std::isfinite(emitter.emitIntervalRemaining) || emitter.emitIntervalRemaining < 0.0f) {
    return false;
  }
  if (emitter.ttlEnabled && (!std::isfinite(emitter.ttlSeconds) || emitter.ttlSeconds < kMinLifetimeSeconds ||
                             emitter.ttlSeconds > kMaxLifetimeSeconds)) {
    return false;
  }
  const EmitterTemplate& templ = emitter.templ;
  if (templ.shape != ShapeKind::Circle && templ.shape != ShapeKind::Box && templ.shape != ShapeKind::Polygon) {
    return false;
  }
  if (templ.kind != BodyKind::Dynamic && templ.kind != BodyKind::Static) {
    return false;
  }
  if (!std::isfinite(templ.radius) || !std::isfinite(templ.halfWidth) || !std::isfinite(templ.halfHeight) || !(templ.density > 0.0f) ||
      !std::isfinite(templ.density) || !std::isfinite(templ.friction) || templ.friction < 0.0f || !std::isfinite(templ.restitution) ||
      templ.restitution < 0.0f) {
    return false;
  }
  if (templ.sensor && templ.contactEvents) {
    return false;
  }
  FigureStaticDesc figure;
  figure.shape = templ.shape;
  figure.radius = templ.radius;
  figure.halfWidth = templ.halfWidth;
  figure.halfHeight = templ.halfHeight;
  figure.vertices = templ.vertices;
  return figureGeometryValid(figure);
}

std::uint64_t PhysicsWorld::lifetimeSteps(float seconds) const {
  if (!(seconds > 0.0f) || !(impl_->physicsDt > 0.0f)) {
    return 1;
  }
  const double steps = static_cast<double>(seconds) / static_cast<double>(impl_->physicsDt);
  const double nearest = std::round(steps);
  const double snapped = std::fabs(steps - nearest) <= 1.0e-4 ? nearest : steps;
  const auto rounded = static_cast<std::uint64_t>(std::ceil(snapped - 1.0e-9));
  return rounded == 0 ? 1 : rounded;
}

void PhysicsWorld::scheduleLifetime(std::uint32_t bodyId, const BodyLifetime& lifetime, bool restartClock) {
  dropLifetime(bodyId);
  if (!lifetime.enabled) {
    return;
  }
  if (!finite(lifetime.duration) || lifetime.duration < kMinLifetimeSeconds || lifetime.duration > kMaxLifetimeSeconds) {
    return;
  }
  Impl::LifetimeSlot slot;
  slot.settings = lifetime;
  slot.settings.enabled = true;
  const float remain = restartClock ? lifetime.duration : (lifetime.remaining > 0.0f ? lifetime.remaining : 0.0f);
  slot.settings.remaining = remain;
  slot.token = ++impl_->nextLifetimeToken;
  if (slot.token == 0) {
    slot.token = ++impl_->nextLifetimeToken;
  }
  slot.deadlineStep = impl_->stepIndex + lifetimeSteps(remain);
  impl_->lifetimes[bodyId] = slot;
  impl_->lifetimeHeap.push_back({slot.deadlineStep, bodyId, slot.token});
  std::push_heap(impl_->lifetimeHeap.begin(), impl_->lifetimeHeap.end(), std::greater<Impl::LifetimeDeadline>());
  if (impl_->lifetimeHeap.size() > impl_->lifetimes.size() * 4 + 32) {
    std::vector<Impl::LifetimeDeadline> compact;
    compact.reserve(impl_->lifetimes.size());
    for (const auto& entry : impl_->lifetimes) {
      compact.push_back({entry.second.deadlineStep, entry.first, entry.second.token});
    }
    impl_->lifetimeHeap.swap(compact);
    std::make_heap(impl_->lifetimeHeap.begin(), impl_->lifetimeHeap.end(), std::greater<Impl::LifetimeDeadline>());
  }
}

void PhysicsWorld::dropLifetime(std::uint32_t bodyId) {
  auto it = impl_->lifetimes.find(bodyId);
  if (it == impl_->lifetimes.end()) {
    return;
  }
  it->second.token += 1;
  impl_->lifetimes.erase(it);
}

void PhysicsWorld::dropEmitterOwnership(std::uint32_t bodyId) {
  const auto it = impl_->bodyEmitter.find(bodyId);
  if (it == impl_->bodyEmitter.end()) {
    return;
  }
  auto live = impl_->emitterLiveCount.find(it->second);
  if (live != impl_->emitterLiveCount.end() && live->second > 0) {
    live->second -= 1;
  }
  impl_->bodyEmitter.erase(it);
}

bool PhysicsWorld::destroyBodies(const std::vector<std::uint32_t>& bodyIds) {
  std::unordered_set<std::uint32_t> unique;
  std::vector<std::uint32_t> ids;
  for (std::uint32_t id : bodyIds) {
    if (id != 0 && unique.insert(id).second && impl_->idToIndex.find(id) != impl_->idToIndex.end()) {
      ids.push_back(id);
    }
  }
  if (ids.empty()) {
    return false;
  }

  std::unordered_map<std::uint32_t, BodyKind> kinds;
  for (std::uint32_t id : ids) {
    const BodyStaticDesc* body = findStaticBody(id);
    kinds[id] = body ? body->kind : BodyKind::Dynamic;
    if (drag_.active && drag_.bodyId == id) {
      pointerUp();
    }
  }

  std::vector<std::uint32_t> doomedJoints;
  std::unordered_set<std::uint32_t> doomedJointSet;
  for (const JointRecord& joint : joints_) {
    if (unique.find(joint.bodyA) != unique.end() || unique.find(joint.bodyB) != unique.end()) {
      if (doomedJointSet.insert(joint.id).second) {
        doomedJoints.push_back(joint.id);
      }
    }
  }
  destroyJoints(doomedJoints);

  for (std::uint32_t id : ids) {
    const std::vector<std::uint32_t> figures = bodyFigureIds(id);
    for (std::uint32_t figureId : figures) {
      const FigureStaticDesc* figure = findFigure(figureId);
      if (figure) {
        noteFigureReporting(*figure, -1, kinds[id], true);
      }
      emitFigureGone(figureId);
    }
    dropLifetime(id);
    dropEmitterOwnership(id);
    impl_->angleTracks.erase(id);
    const auto indexIt = impl_->idToIndex.find(id);
    if (indexIt != impl_->idToIndex.end() && indexIt->second < impl_->bodies.size() && b2Body_IsValid(impl_->bodies[indexIt->second])) {
      b2DestroyBody(impl_->bodies[indexIt->second]);
    }
  }

  const bool compact = ids.size() >= 32 || ids.size() * 4 >= staticBodies_.size();
  if (compact) {
    std::vector<BodyStaticDesc> keptBodies;
    std::vector<b2BodyId> keptHandles;
    keptBodies.reserve(staticBodies_.size() - ids.size());
    keptHandles.reserve(impl_->bodies.size() - ids.size());
    for (std::uint32_t bodyId : impl_->bodyOrder) {
      if (unique.find(bodyId) != unique.end()) {
        continue;
      }
      const auto indexIt = impl_->idToIndex.find(bodyId);
      if (indexIt == impl_->idToIndex.end() || indexIt->second >= staticBodies_.size()) {
        continue;
      }
      keptBodies.push_back(staticBodies_[indexIt->second]);
      if (indexIt->second < impl_->bodies.size()) {
        keptHandles.push_back(impl_->bodies[indexIt->second]);
      }
    }
    staticBodies_.swap(keptBodies);
    impl_->bodies.swap(keptHandles);
    rebuildIdIndex();

    std::vector<FigureStaticDesc> keptFigures;
    std::vector<std::vector<b2ShapeId>> keptShapes;
    keptFigures.reserve(staticFigures_.size());
    keptShapes.reserve(impl_->figureShapes.size());
    for (std::uint32_t figureId : impl_->figureOrder) {
      const auto figureIt = impl_->figureToIndex.find(figureId);
      if (figureIt == impl_->figureToIndex.end() || figureIt->second >= staticFigures_.size()) {
        continue;
      }
      if (unique.find(staticFigures_[figureIt->second].bodyId) != unique.end()) {
        continue;
      }
      keptFigures.push_back(staticFigures_[figureIt->second]);
      if (figureIt->second < impl_->figureShapes.size()) {
        keptShapes.push_back(impl_->figureShapes[figureIt->second]);
      } else {
        keptShapes.emplace_back();
      }
    }
    staticFigures_.swap(keptFigures);
    impl_->figureShapes.swap(keptShapes);
    rebuildFigureIndex();
    rebuildDrawOrder();
  } else {
    std::vector<std::size_t> doomedFigureIndices;
    for (std::uint32_t id : ids) {
      const std::vector<std::uint32_t> figureIds = bodyFigureIds(id);
      for (std::uint32_t figureId : figureIds) {
        const auto figureIt = impl_->figureToIndex.find(figureId);
        if (figureIt != impl_->figureToIndex.end()) {
          doomedFigureIndices.push_back(figureIt->second);
        }
      }
      impl_->bodyFigureIds.erase(id);
    }
    std::sort(doomedFigureIndices.begin(), doomedFigureIndices.end(), std::greater<std::size_t>());
    for (std::size_t index : doomedFigureIndices) {
      swapRemoveFigureAt(index, false);
    }

    std::vector<std::size_t> doomedBodyIndices;
    doomedBodyIndices.reserve(ids.size());
    for (std::uint32_t id : ids) {
      const auto indexIt = impl_->idToIndex.find(id);
      if (indexIt != impl_->idToIndex.end()) {
        doomedBodyIndices.push_back(indexIt->second);
      }
    }
    std::sort(doomedBodyIndices.begin(), doomedBodyIndices.end(), std::greater<std::size_t>());
    for (std::size_t index : doomedBodyIndices) {
      swapRemoveBodyAt(index, false);
    }
    impl_->figureOrder.erase(std::remove_if(impl_->figureOrder.begin(), impl_->figureOrder.end(),
                                           [&](std::uint32_t figureId) { return impl_->figureToIndex.find(figureId) == impl_->figureToIndex.end(); }),
                             impl_->figureOrder.end());
    impl_->bodyOrder.erase(std::remove_if(impl_->bodyOrder.begin(), impl_->bodyOrder.end(),
                                         [&](std::uint32_t bodyId) { return impl_->idToIndex.find(bodyId) == impl_->idToIndex.end(); }),
                           impl_->bodyOrder.end());
  }
  dropUnusedAngleTracks();
  syncEventReportingMode();
  pruneScriptBindings();
  impl_->topologyChanged = true;
  return true;
}

bool PhysicsWorld::setBodyLifetime(std::uint32_t id, bool enabled, float duration, bool restart) {
  if (impl_->idToIndex.find(id) == impl_->idToIndex.end()) {
    return false;
  }
  if (enabled && (!finite(duration) || duration < kMinLifetimeSeconds || duration > kMaxLifetimeSeconds)) {
    return false;
  }
  BodyLifetime current;
  bodyLifetime(id, current);
  if (!restart && current.enabled == enabled && (!enabled || std::fabs(current.duration - duration) <= 1.0e-9f)) {
    return true;
  }
  BodyLifetime next;
  next.enabled = enabled;
  next.duration = enabled ? duration : 0.0f;
  next.remaining = enabled ? duration : 0.0f;
  scheduleLifetime(id, next, true);
  return true;
}

bool PhysicsWorld::restartBodyLifetime(std::uint32_t id) {
  BodyLifetime current;
  if (!bodyLifetime(id, current) || !current.enabled) {
    return false;
  }
  return setBodyLifetime(id, true, current.duration, true);
}

bool PhysicsWorld::bodyLifetime(std::uint32_t id, BodyLifetime& out) const {
  out = {};
  const auto it = impl_->lifetimes.find(id);
  if (it == impl_->lifetimes.end()) {
    return impl_->idToIndex.find(id) != impl_->idToIndex.end();
  }
  out = it->second.settings;
  if (out.enabled) {
    const float remainSteps = it->second.deadlineStep > impl_->stepIndex ? static_cast<float>(it->second.deadlineStep - impl_->stepIndex) : 0.0f;
    out.remaining = remainSteps * impl_->physicsDt;
  }
  return true;
}

void PhysicsWorld::copyLifetimeRuntime(std::vector<LifetimeRuntime>& out) const {
  out.clear();
  out.reserve(impl_->lifetimes.size());
  for (const auto& entry : impl_->lifetimes) {
    if (!entry.second.settings.enabled) {
      continue;
    }
    LifetimeRuntime runtime;
    runtime.bodyId = entry.first;
    runtime.duration = entry.second.settings.duration;
    const float remainSteps =
        entry.second.deadlineStep > impl_->stepIndex ? static_cast<float>(entry.second.deadlineStep - impl_->stepIndex) : 0.0f;
    runtime.remaining = remainSteps * impl_->physicsDt;
    out.push_back(runtime);
  }
}

void PhysicsWorld::expireLifetimes() {
  if (impl_->lifetimeHeap.empty()) {
    return;
  }
  std::vector<std::uint32_t> expired;
  while (!impl_->lifetimeHeap.empty() && impl_->lifetimeHeap.front().deadlineStep <= impl_->stepIndex) {
    std::pop_heap(impl_->lifetimeHeap.begin(), impl_->lifetimeHeap.end(), std::greater<Impl::LifetimeDeadline>());
    const Impl::LifetimeDeadline item = impl_->lifetimeHeap.back();
    impl_->lifetimeHeap.pop_back();
    const auto it = impl_->lifetimes.find(item.bodyId);
    if (it == impl_->lifetimes.end() || it->second.token != item.token || !it->second.settings.enabled) {
      continue;
    }
    expired.push_back(item.bodyId);
  }
  if (!expired.empty()) {
    destroyBodies(expired);
  }
}

std::uint32_t PhysicsWorld::spawnEmitter(const EmitterRecord& record) {
  EmitterRecord emitter = record;
  if (emitter.id == 0) {
    if (impl_->nextEmitterId == 0) {
      return 0;
    }
    emitter.id = impl_->nextEmitterId++;
  } else if (impl_->emitters.find(emitter.id) != impl_->emitters.end()) {
    return 0;
  } else if (impl_->nextEmitterId != 0 && emitter.id >= impl_->nextEmitterId) {
    impl_->nextEmitterId = emitter.id == 0xffffffffu ? 0 : emitter.id + 1;
  }
  if (!emitterRecordValid(emitter)) {
    return 0;
  }
  if (emitter.emitIntervalRemaining <= 0.0f) {
    emitter.emitIntervalRemaining = 1.0f / emitter.rate;
  }
  impl_->emitters[emitter.id] = emitter;
  impl_->emitterLiveCount[emitter.id] = impl_->emitterLiveCount[emitter.id];
  noteEntityCreated(ScriptOwnerKind::Emitter, emitter.id);
  impl_->topologyChanged = true;
  return emitter.id;
}

bool PhysicsWorld::destroyEmitter(std::uint32_t id) {
  if (impl_->emitters.erase(id) == 0) {
    return false;
  }
  impl_->emitterLiveCount.erase(id);
  std::vector<std::uint32_t> owned;
  for (const auto& entry : impl_->bodyEmitter) {
    if (entry.second == id) {
      owned.push_back(entry.first);
    }
  }
  for (std::uint32_t bodyId : owned) {
    impl_->bodyEmitter.erase(bodyId);
  }
  unbindScript(ScriptOwnerKind::Emitter, id);
  pruneScriptBindings();
  impl_->topologyChanged = true;
  return true;
}

bool PhysicsWorld::setEmitterTransform(std::uint32_t id, float x, float y, float angle) {
  auto it = impl_->emitters.find(id);
  if (it == impl_->emitters.end() || !finite(x) || !finite(y) || !finite(angle)) {
    return false;
  }
  if (std::fabs(it->second.x - x) <= 1.0e-8f && std::fabs(it->second.y - y) <= 1.0e-8f && std::fabs(it->second.angle - angle) <= 1.0e-8f) {
    return true;
  }
  it->second.x = x;
  it->second.y = y;
  it->second.angle = angle;
  impl_->topologyChanged = true;
  return true;
}

bool PhysicsWorld::setEmitterProperties(std::uint32_t id, const EmitterRecord& patch, bool& changed) {
  changed = false;
  auto it = impl_->emitters.find(id);
  if (it == impl_->emitters.end()) {
    return false;
  }
  EmitterRecord next = it->second;
  next.enabled = patch.enabled;
  next.rate = patch.rate;
  next.burst = patch.burst;
  next.speed = patch.speed;
  next.omega = patch.omega;
  next.ttlEnabled = patch.ttlEnabled;
  next.ttlSeconds = patch.ttlSeconds;
  next.maxAlive = patch.maxAlive;
  if (!emitterRecordValid(next)) {
    return false;
  }
  if (!it->second.enabled && next.enabled) {
    next.emitIntervalRemaining = 1.0f / next.rate;
  } else if (std::fabs(next.rate - it->second.rate) > 1.0e-9f) {
    next.emitIntervalRemaining = 1.0f / next.rate;
  } else {
    next.emitIntervalRemaining = it->second.emitIntervalRemaining;
  }
  if (next.enabled == it->second.enabled && std::fabs(next.rate - it->second.rate) <= 1.0e-9f && next.burst == it->second.burst &&
      std::fabs(next.speed - it->second.speed) <= 1.0e-9f && std::fabs(next.omega - it->second.omega) <= 1.0e-9f &&
      next.ttlEnabled == it->second.ttlEnabled && std::fabs(next.ttlSeconds - it->second.ttlSeconds) <= 1.0e-9f &&
      next.maxAlive == it->second.maxAlive) {
    changed = false;
    return true;
  }
  it->second = next;
  changed = true;
  impl_->topologyChanged = true;
  return true;
}

bool PhysicsWorld::setEmitterTemplate(std::uint32_t emitterId, const EmitterTemplate& templ, std::string& error) {
  error.clear();
  auto emitterIt = impl_->emitters.find(emitterId);
  if (emitterIt == impl_->emitters.end()) {
    error = "Генератор не найден.";
    return false;
  }
  EmitterRecord probe = emitterIt->second;
  probe.templ = templ;
  if (!emitterRecordValid(probe)) {
    error = "Шаблон генератора недопустим.";
    return false;
  }
  if (templ.bodyScriptId != 0) {
    const ScriptResource* script = findScript(templ.bodyScriptId);
    if (!script || script->ownerKind != ScriptOwnerKind::Body) {
      error = "Шаблон ссылается на несовместимый скрипт тела.";
      return false;
    }
  }
  if (templ.figureScriptId != 0) {
    const ScriptResource* script = findScript(templ.figureScriptId);
    if (!script || script->ownerKind != ScriptOwnerKind::Figure) {
      error = "Шаблон ссылается на несовместимый скрипт фигуры.";
      return false;
    }
  }
  const EmitterTemplate& current = emitterIt->second.templ;
  const bool sameVertices = current.vertices.size() == templ.vertices.size() &&
                            std::equal(current.vertices.begin(), current.vertices.end(), templ.vertices.begin(),
                                       [](const Vec2& a, const Vec2& b) { return a.x == b.x && a.y == b.y; });
  if (current.shape == templ.shape && current.kind == templ.kind && current.color.r == templ.color.r && current.color.g == templ.color.g &&
      current.color.b == templ.color.b && current.radius == templ.radius && current.halfWidth == templ.halfWidth &&
      current.halfHeight == templ.halfHeight && sameVertices && current.showBorder == templ.showBorder && current.text == templ.text &&
      current.density == templ.density && current.friction == templ.friction && current.restitution == templ.restitution &&
      current.limitRotation == templ.limitRotation && current.collisionLayers == templ.collisionLayers && current.sensor == templ.sensor &&
      current.contactEvents == templ.contactEvents && current.bodyScriptId == templ.bodyScriptId &&
      current.bodyScriptEnabled == templ.bodyScriptEnabled && current.figureScriptId == templ.figureScriptId &&
      current.figureScriptEnabled == templ.figureScriptEnabled) {
    return true;
  }
  emitterIt->second.templ = templ;
  impl_->topologyChanged = true;
  return true;
}

bool PhysicsWorld::setEmitterTemplateFromBody(std::uint32_t emitterId, std::uint32_t bodyId, std::string& error) {
  error.clear();
  auto emitterIt = impl_->emitters.find(emitterId);
  const BodyStaticDesc* body = findStaticBody(bodyId);
  if (emitterIt == impl_->emitters.end() || !body) {
    error = "Генератор или тело не найдены.";
    return false;
  }
  if (figureCount(bodyId) != 1) {
    error = "Шаблон можно взять только из простого тела с одной фигурой.";
    return false;
  }
  const FigureStaticDesc* figure = findFigure(bodyFigureIds(bodyId).front());
  if (!figure) {
    error = "Фигура шаблона не найдена.";
    return false;
  }
  EmitterTemplate templ;
  templ.shape = figure->shape;
  templ.kind = body->kind;
  templ.color = figure->color;
  templ.radius = figure->radius;
  templ.halfWidth = figure->halfWidth;
  templ.halfHeight = figure->halfHeight;
  templ.vertices = figure->vertices;
  templ.showBorder = figure->showBorder;
  templ.text = figure->text;
  templ.density = figure->density;
  templ.friction = figure->friction;
  templ.restitution = figure->restitution;
  templ.limitRotation = figure->limitRotation;
  templ.collisionLayers = figure->collisionLayers;
  templ.sensor = figure->sensor;
  templ.contactEvents = figure->contactEvents;
  EmitterRecord probe = emitterIt->second;
  probe.templ = templ;
  if (!emitterRecordValid(probe)) {
    error = "Шаблон объекта недопустим.";
    return false;
  }
  if (const ScriptBinding* bodyBinding = findBinding(ScriptOwnerKind::Body, bodyId)) {
    templ.bodyScriptId = bodyBinding->scriptId;
    templ.bodyScriptEnabled = bodyBinding->enabled;
  }
  if (const ScriptBinding* figureBinding = findBinding(ScriptOwnerKind::Figure, figure->id)) {
    templ.figureScriptId = figureBinding->scriptId;
    templ.figureScriptEnabled = figureBinding->enabled;
  }
  emitterIt->second.templ = templ;
  impl_->topologyChanged = true;
  return true;
}

bool PhysicsWorld::spawnEmitterInstance(EmitterRecord& emitter, std::uint32_t& createdId) {
  createdId = 0;
  const int live = impl_->emitterLiveCount[emitter.id];
  if (live >= emitter.maxAlive) {
    return false;
  }
  if (impl_->emitterSpawnBudget <= 0) {
    return false;
  }
  SceneBodyRecord record = recordFromTemplate(emitter);
  std::uint32_t bodyScriptId = emitter.templ.bodyScriptId;
  bool bodyScriptEnabled = emitter.templ.bodyScriptEnabled;
  std::uint32_t figureScriptId = emitter.templ.figureScriptId;
  bool figureScriptEnabled = emitter.templ.figureScriptEnabled;
  if (scriptRuntime_ && scriptRuntime_->permitted()) {
    std::string error;
    const ScriptRuntime::EmitPrepare prepared =
        scriptRuntime_->prepareEmit(emitter, record, bodyScriptId, bodyScriptEnabled, figureScriptId, figureScriptEnabled, error);
    if (prepared == ScriptRuntime::EmitPrepare::Skip) {
      createdId = 0;
      return true;
    }
    if (prepared == ScriptRuntime::EmitPrepare::Failed) {
      return false;
    }
  }
  createdId = spawnBody(record);
  if (createdId == 0) {
    return false;
  }
  impl_->emitterSpawnBudget -= 1;
  std::string error;
  if (bodyScriptId != 0) {
    bindScript(ScriptOwnerKind::Body, createdId, bodyScriptId, bodyScriptEnabled, error);
  }
  const std::vector<std::uint32_t>& figures = bodyFigureIds(createdId);
  if (!figures.empty() && figureScriptId != 0) {
    bindScript(ScriptOwnerKind::Figure, figures.front(), figureScriptId, figureScriptEnabled, error);
  }
  impl_->topologyChanged = true;
  return true;
}

bool PhysicsWorld::fireEmitterOnce(std::uint32_t id, std::vector<std::uint32_t>& createdIds, std::string& error) {
  createdIds.clear();
  error.clear();
  auto it = impl_->emitters.find(id);
  if (it == impl_->emitters.end()) {
    error = "Генератор не найден.";
    return false;
  }
  EmitterRecord& emitter = it->second;
  if (!impl_->emitterBudgetFresh && impl_->emitterSpawnBudget <= 0) {
    impl_->emitterSpawnBudget = kEmitterSpawnBudgetPerStep;
  }
  bool attempted = false;
  for (int i = 0; i < emitter.burst; ++i) {
    std::uint32_t created = 0;
    if (!spawnEmitterInstance(emitter, created)) {
      if (!attempted) {
        error = impl_->emitterLiveCount[emitter.id] >= emitter.maxAlive ? "Достигнут лимит живых экземпляров."
                                                                       : "Не удалось создать экземпляр.";
        return false;
      }
      break;
    }
    attempted = true;
    if (created != 0) {
      createdIds.push_back(created);
    }
  }
  return attempted;
}

const EmitterRecord* PhysicsWorld::findEmitter(std::uint32_t id) const {
  const auto it = impl_->emitters.find(id);
  return it == impl_->emitters.end() ? nullptr : &it->second;
}

std::vector<EmitterRecord> PhysicsWorld::emitters() const {
  std::vector<EmitterRecord> out;
  out.reserve(impl_->emitters.size());
  for (const auto& entry : impl_->emitters) {
    out.push_back(entry.second);
  }
  std::sort(out.begin(), out.end(), [](const EmitterRecord& a, const EmitterRecord& b) { return a.id < b.id; });
  return out;
}

int PhysicsWorld::emitterLiveCount(std::uint32_t id) const {
  const auto it = impl_->emitterLiveCount.find(id);
  return it == impl_->emitterLiveCount.end() ? 0 : it->second;
}

void PhysicsWorld::resetEmitterSpawnBudget() {
  impl_->emitterSpawnBudget = kEmitterSpawnBudgetPerStep;
  impl_->emitterBudgetFresh = true;
}

int PhysicsWorld::remainingEmitterSpawnBudget() const {
  return impl_->emitterSpawnBudget;
}

void PhysicsWorld::copyEmitterRuntime(std::vector<EmitterRuntime>& out) const {
  out.clear();
  out.reserve(impl_->emitters.size());
  for (const auto& entry : impl_->emitters) {
    EmitterRuntime runtime;
    runtime.emitterId = entry.first;
    runtime.liveCount = 0;
    const auto live = impl_->emitterLiveCount.find(entry.first);
    if (live != impl_->emitterLiveCount.end()) {
      runtime.liveCount = live->second;
    }
    runtime.atLimit = runtime.liveCount >= entry.second.maxAlive;
    runtime.enabled = entry.second.enabled;
    out.push_back(runtime);
  }
}

void PhysicsWorld::tickEmitters() {
  if (impl_->emitters.empty() || !(impl_->physicsDt > 0.0f)) {
    return;
  }
  std::vector<std::uint32_t> ids;
  ids.reserve(impl_->emitters.size());
  for (const auto& entry : impl_->emitters) {
    if (entry.second.enabled) {
      ids.push_back(entry.first);
    }
  }
  if (ids.empty()) {
    return;
  }
  std::sort(ids.begin(), ids.end());
  struct DueEmitter {
    std::uint32_t id = 0;
    int shots = 0;
  };
  std::vector<DueEmitter> due;
  due.reserve(ids.size());
  impl_->lastSpawnSkipped = 0;
  for (std::uint32_t id : ids) {
    auto it = impl_->emitters.find(id);
    if (it == impl_->emitters.end() || !it->second.enabled) {
      continue;
    }
    EmitterRecord& emitter = it->second;
    emitter.emitIntervalRemaining -= impl_->physicsDt;
    int shots = 0;
    int guard = 0;
    while (emitter.emitIntervalRemaining <= 1.0e-8f && guard < 8) {
      guard += 1;
      shots += emitter.burst;
      emitter.emitIntervalRemaining += 1.0f / emitter.rate;
    }
    if (emitter.emitIntervalRemaining <= 1.0e-8f) {
      emitter.emitIntervalRemaining = 1.0f / emitter.rate;
    }
    if (shots > 0) {
      due.push_back({id, shots});
    }
  }
  if (due.empty()) {
    impl_->emitterCursor = (impl_->emitterCursor + 1) % ids.size();
    return;
  }
  if (impl_->emitterCursor >= due.size()) {
    impl_->emitterCursor = 0;
  }
  bool progressed = true;
  while (impl_->emitterSpawnBudget > 0 && progressed) {
    progressed = false;
    for (std::size_t n = 0; n < due.size() && impl_->emitterSpawnBudget > 0; ++n) {
      DueEmitter& item = due[(impl_->emitterCursor + n) % due.size()];
      if (item.shots <= 0) {
        continue;
      }
      auto it = impl_->emitters.find(item.id);
      if (it == impl_->emitters.end()) {
        impl_->lastSpawnSkipped += item.shots;
        item.shots = 0;
        continue;
      }
      std::uint32_t created = 0;
      if (!spawnEmitterInstance(it->second, created)) {
        impl_->lastSpawnSkipped += item.shots;
        item.shots = 0;
        continue;
      }
      item.shots -= 1;
      progressed = true;
    }
  }
  for (const DueEmitter& item : due) {
    if (item.shots > 0) {
      impl_->lastSpawnSkipped += item.shots;
    }
  }
  impl_->emitterCursor = (impl_->emitterCursor + 1) % due.size();
}

}  // namespace physim
