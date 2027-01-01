#include "physim/physics_world.hpp"

#include "physim/polygon_geometry.hpp"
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

bool emitterValid(const EmitterRecord& emitter) {
  if (!finite(emitter.x) || !finite(emitter.y) || !finite(emitter.angle) || !finite(emitter.rate) || emitter.rate <= 0.0f ||
      emitter.rate > kMaxEmitterRate || emitter.burst < 1 || emitter.burst > kMaxEmitterBurst || !finite(emitter.speed) ||
      !finite(emitter.omega) || emitter.maxAlive < 1 || emitter.maxAlive > kMaxEmitterAlive || !finite(emitter.emitIntervalRemaining) ||
      emitter.emitIntervalRemaining < 0.0f) {
    return false;
  }
  if (emitter.ttlEnabled &&
      (!finite(emitter.ttlSeconds) || emitter.ttlSeconds < kMinLifetimeSeconds || emitter.ttlSeconds > kMaxLifetimeSeconds)) {
    return false;
  }
  return true;
}

}  // namespace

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
  for (std::uint32_t jointId : doomedJoints) {
    destroyJoint(jointId);
  }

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

  std::vector<BodyStaticDesc> keptBodies;
  std::vector<b2BodyId> keptHandles;
  keptBodies.reserve(staticBodies_.size());
  keptHandles.reserve(impl_->bodies.size());
  for (std::size_t i = 0; i < staticBodies_.size(); ++i) {
    if (unique.find(staticBodies_[i].id) != unique.end()) {
      continue;
    }
    keptBodies.push_back(staticBodies_[i]);
    if (i < impl_->bodies.size()) {
      keptHandles.push_back(impl_->bodies[i]);
    }
  }
  staticBodies_.swap(keptBodies);
  impl_->bodies.swap(keptHandles);
  rebuildIdIndex();

  std::vector<FigureStaticDesc> keptFigures;
  std::vector<std::vector<b2ShapeId>> keptShapes;
  keptFigures.reserve(staticFigures_.size());
  keptShapes.reserve(impl_->figureShapes.size());
  for (std::size_t i = 0; i < staticFigures_.size(); ++i) {
    if (unique.find(staticFigures_[i].bodyId) != unique.end()) {
      continue;
    }
    keptFigures.push_back(staticFigures_[i]);
    if (i < impl_->figureShapes.size()) {
      keptShapes.push_back(impl_->figureShapes[i]);
    } else {
      keptShapes.emplace_back();
    }
  }
  staticFigures_.swap(keptFigures);
  impl_->figureShapes.swap(keptShapes);
  rebuildFigureIndex();
  dropUnusedAngleTracks();
  syncEventReportingMode();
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
  if (!emitterValid(emitter)) {
    return 0;
  }
  if (emitter.emitIntervalRemaining <= 0.0f) {
    emitter.emitIntervalRemaining = 1.0f / emitter.rate;
  }
  impl_->emitters[emitter.id] = emitter;
  impl_->emitterLiveCount[emitter.id] = impl_->emitterLiveCount[emitter.id];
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
  impl_->topologyChanged = true;
  return true;
}

bool PhysicsWorld::setEmitterTransform(std::uint32_t id, float x, float y, float angle) {
  auto it = impl_->emitters.find(id);
  if (it == impl_->emitters.end() || !finite(x) || !finite(y) || !finite(angle)) {
    return false;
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
  if (!emitterValid(next)) {
    return false;
  }
  if (!it->second.enabled && next.enabled) {
    next.emitIntervalRemaining = 1.0f / next.rate;
  } else if (std::fabs(next.rate - it->second.rate) > 1.0e-9f) {
    next.emitIntervalRemaining = 1.0f / next.rate;
  } else {
    next.emitIntervalRemaining = it->second.emitIntervalRemaining;
  }
  it->second = next;
  changed = true;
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
  SceneBodyRecord record = recordFromTemplate(emitter);
  createdId = spawnBody(record);
  if (createdId == 0) {
    return false;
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
  for (int i = 0; i < emitter.burst; ++i) {
    std::uint32_t created = 0;
    if (!spawnEmitterInstance(emitter, created)) {
      if (createdIds.empty()) {
        error = impl_->emitterLiveCount[emitter.id] >= emitter.maxAlive ? "Достигнут лимит живых экземпляров."
                                                                       : "Не удалось создать экземпляр.";
        return false;
      }
      break;
    }
    createdIds.push_back(created);
  }
  return !createdIds.empty();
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
  if (impl_->emitterCursor >= ids.size()) {
    impl_->emitterCursor = 0;
  }
  int budget = kEmitterSpawnBudgetPerStep;
  impl_->lastSpawnSkipped = 0;
  const std::size_t count = ids.size();
  for (std::size_t n = 0; n < count && budget > 0; ++n) {
    const std::uint32_t id = ids[(impl_->emitterCursor + n) % count];
    auto it = impl_->emitters.find(id);
    if (it == impl_->emitters.end()) {
      continue;
    }
    EmitterRecord& emitter = it->second;
    if (!emitter.enabled) {
      continue;
    }
    emitter.emitIntervalRemaining -= impl_->physicsDt;
    if (emitter.emitIntervalRemaining > 0.0f) {
      continue;
    }
    int guard = 0;
    while (emitter.emitIntervalRemaining <= 1.0e-8f && guard < 8) {
      guard += 1;
      int spawned = 0;
      for (int b = 0; b < emitter.burst && budget > 0; ++b) {
        std::uint32_t created = 0;
        if (!spawnEmitterInstance(emitter, created)) {
          impl_->lastSpawnSkipped += 1;
          break;
        }
        spawned += 1;
        budget -= 1;
      }
      emitter.emitIntervalRemaining += 1.0f / emitter.rate;
      if (spawned == 0) {
        if (emitter.emitIntervalRemaining < 0.0f) {
          emitter.emitIntervalRemaining = 1.0f / emitter.rate;
        }
        break;
      }
    }
    if (emitter.emitIntervalRemaining <= 1.0e-8f) {
      emitter.emitIntervalRemaining = 1.0f / emitter.rate;
    }
  }
  impl_->emitterCursor = (impl_->emitterCursor + 1) % std::max<std::size_t>(count, 1);
}

}  // namespace physim
