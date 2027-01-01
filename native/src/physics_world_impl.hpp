#pragma once

#include "physim/physics_world.hpp"
#include "physim/script_types.hpp"

#include <box2d/box2d.h>

#include <cstdint>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace physim {

struct PhysicsWorld::Impl {
  b2WorldId worldId = b2_nullWorldId;
  std::vector<b2BodyId> bodies;
  std::unordered_map<std::uint32_t, std::size_t> idToIndex;
  std::unordered_map<std::uint32_t, std::size_t> figureToIndex;
  std::vector<std::uint32_t> bodyOrder;
  std::vector<std::uint32_t> figureOrder;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> bodyFigureIds;
  std::vector<std::vector<b2ShapeId>> figureShapes;
  b2BodyId walls[4] = {b2_nullBodyId, b2_nullBodyId, b2_nullBodyId, b2_nullBodyId};
  b2BodyId mouseBodyId = b2_nullBodyId;
  b2JointId mouseJointId = b2_nullJointId;
  b2BodyId grabbedBodyId = b2_nullBodyId;
  b2Vec2 localGrab{0.0f, 0.0f};
  float mouseCursorX = 0.0f;
  float mouseCursorY = 0.0f;
  b2BodyId groundBodyId = b2_nullBodyId;
  std::vector<b2JointId> jointHandles;
  std::unordered_map<std::uint32_t, std::size_t> jointIndex;
  struct AngleTrack {
    double continuous = 0.0;
    float wrapped = 0.0f;
    bool ready = false;
  };
  std::unordered_map<std::uint32_t, AngleTrack> angleTracks;
  struct NativePairKey {
    std::int32_t indexA = 0;
    std::uint16_t worldA = 0;
    std::uint16_t generationA = 0;
    std::int32_t indexB = 0;
    std::uint16_t worldB = 0;
    std::uint16_t generationB = 0;
    bool sensor = false;

    bool operator==(const NativePairKey& other) const {
      return indexA == other.indexA && worldA == other.worldA && generationA == other.generationA && indexB == other.indexB &&
             worldB == other.worldB && generationB == other.generationB && sensor == other.sensor;
    }
  };
  struct NativePairKeyHash {
    std::size_t operator()(const NativePairKey& key) const {
      std::uint64_t hash = static_cast<std::uint32_t>(key.indexA);
      hash = hash * 0x9e3779b97f4a7c15ULL + key.generationA;
      hash = hash * 0x9e3779b97f4a7c15ULL + key.worldA;
      hash = hash * 0x9e3779b97f4a7c15ULL + static_cast<std::uint32_t>(key.indexB);
      hash = hash * 0x9e3779b97f4a7c15ULL + key.generationB;
      hash = hash * 0x9e3779b97f4a7c15ULL + key.worldB;
      hash = hash * 0x9e3779b97f4a7c15ULL + (key.sensor ? 1u : 0u);
      return static_cast<std::size_t>(hash);
    }
  };
  struct FigurePairKey {
    std::uint32_t figureA = 0;
    std::uint32_t figureB = 0;
    bool sensor = false;

    bool operator==(const FigurePairKey& other) const {
      return figureA == other.figureA && figureB == other.figureB && sensor == other.sensor;
    }
  };
  struct FigurePairKeyHash {
    std::size_t operator()(const FigurePairKey& key) const {
      std::uint64_t hash = key.figureA;
      hash = hash * 0x9e3779b97f4a7c15ULL + key.figureB;
      hash = hash * 0x9e3779b97f4a7c15ULL + (key.sensor ? 1u : 0u);
      return static_cast<std::size_t>(hash);
    }
  };
  struct NativePair {
    std::uint32_t figureA = 0;
    std::uint32_t figureB = 0;
    std::uint32_t bodyA = 0;
    std::uint32_t bodyB = 0;
    bool sensor = false;
  };
  std::unordered_map<NativePairKey, NativePair, NativePairKeyHash> nativePairs;
  std::unordered_map<FigurePairKey, int, FigurePairKeyHash> figurePairCounts;
  std::unordered_map<std::uint32_t, std::vector<NativePairKey>> figureNativePairs;
  std::unordered_map<std::uint32_t, std::unordered_set<std::uint32_t>> sensorVisitors;
  std::vector<FigureEvent> events;
  std::uint32_t eventSequence = 0;
  bool eventOverflow = false;
  bool sensorReporting = false;
  bool contactReporting = false;
  bool staticContactReporting = false;
  int sensorFigureCount = 0;
  int contactFigureCount = 0;
  int staticContactFigureCount = 0;
  int reportingRefreshCount = 0;
  std::uint64_t stepIndex = 0;
  std::unordered_set<std::uint32_t> notedReportingFigures;
  std::unordered_set<std::uint32_t> sensorObservers;
  std::unordered_set<std::uint32_t> contactObservers;
  std::unordered_set<std::uint32_t> dirtyReconcileFigures;
  bool reconcileAllObservers = false;
  struct LifetimeSlot {
    BodyLifetime settings{};
    std::uint64_t deadlineStep = 0;
    std::uint32_t token = 0;
  };
  struct LifetimeDeadline {
    std::uint64_t deadlineStep = 0;
    std::uint32_t bodyId = 0;
    std::uint32_t token = 0;
    bool operator>(const LifetimeDeadline& other) const {
      return deadlineStep > other.deadlineStep || (deadlineStep == other.deadlineStep && bodyId > other.bodyId);
    }
  };
  std::unordered_map<std::uint32_t, LifetimeSlot> lifetimes;
  std::vector<LifetimeDeadline> lifetimeHeap;
  std::uint32_t nextLifetimeToken = 1;
  std::unordered_map<std::uint32_t, EmitterRecord> emitters;
  std::unordered_map<std::uint32_t, std::uint32_t> bodyEmitter;
  std::unordered_map<std::uint32_t, int> emitterLiveCount;
  std::uint32_t nextEmitterId = 1;
  std::size_t emitterCursor = 0;
  float physicsDt = 1.0f / 320.0f;
  bool topologyChanged = false;
  int lastSpawnSkipped = 0;
  int emitterSpawnBudget = kEmitterSpawnBudgetPerStep;
  bool emitterBudgetFresh = false;
  std::vector<FigureEvent> stepEvents;
  std::unordered_map<std::uint32_t, std::uint32_t> bodyGeneration;
  std::unordered_map<std::uint32_t, std::uint32_t> figureGeneration;
  std::unordered_map<std::uint32_t, std::uint32_t> jointGeneration;
  std::unordered_map<std::uint32_t, std::uint32_t> emitterGeneration;
  std::uint32_t nextEntityGeneration = 1;
};

inline PhysicsWorld::Impl::NativePairKey makeNativePairKey(b2ShapeId first, b2ShapeId second, bool sensor) {
  PhysicsWorld::Impl::NativePairKey key;
  key.sensor = sensor;
  const bool swap = !sensor && (first.index1 > second.index1 || (first.index1 == second.index1 && first.generation > second.generation) ||
                                (first.index1 == second.index1 && first.generation == second.generation && first.world0 > second.world0));
  const b2ShapeId a = swap ? second : first;
  const b2ShapeId b = swap ? first : second;
  key.indexA = a.index1;
  key.worldA = a.world0;
  key.generationA = a.generation;
  key.indexB = b.index1;
  key.worldB = b.world0;
  key.generationB = b.generation;
  return key;
}

}  // namespace physim
