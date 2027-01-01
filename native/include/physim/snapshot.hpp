#pragma once

#include "physim/joint.hpp"
#include "physim/types.hpp"

#include <cstdint>
#include <vector>

namespace physim {

inline constexpr std::uint32_t kSnapshotMagic = 0x4D595350u;  // 'PSYM'
inline constexpr std::uint32_t kSnapshotVersion = 3;
inline constexpr std::uint32_t kStaticSceneVersion = 10;
inline constexpr std::uint32_t kStaticMagic = 0x54415453u;  // 'STAT'

#pragma pack(push, 1)
struct SnapshotHeader {
  std::uint32_t magic = kSnapshotMagic;
  std::uint32_t version = kSnapshotVersion;
  std::uint64_t sequence = 0;
  std::uint32_t bodyCount = 0;
  std::uint32_t staticGeneration = 0;
  std::uint32_t paused = 0;
  std::uint32_t flags = 0;
  double simTime = 0.0;
  float achievedSpeed = 0.0f;
  float achievedHz = 0.0f;
  float stepMs = 0.0f;
  float lagMs = 0.0f;
  std::uint32_t droppedSteps = 0;
  std::uint32_t contactCount = 0;
  std::uint32_t awakeCount = 0;
  float physicsHz = kDefaultPhysicsHz;
  float timeScale = kDefaultTimeScale;
  std::int32_t substeps = kDefaultSubsteps;
  std::int32_t workerCount = 1;
  std::uint32_t dragActive = 0;
  std::uint32_t dragBodyId = 0;
  float grabX = 0.0f;
  float grabY = 0.0f;
  float cursorX = 0.0f;
  float cursorY = 0.0f;
  float boundsMinX = 0.0f;
  float boundsMinY = 0.0f;
  float boundsMaxX = 0.0f;
  float boundsMaxY = 0.0f;
  std::uint32_t droppedStepsInterval = 0;
  std::uint32_t backlogSteps = 0;
};
static_assert(sizeof(SnapshotHeader) == 132, "SnapshotHeader v2 must stay 132 bytes");

struct SnapshotBody {
  std::uint32_t id = 0;
  float x = 0.0f;
  float y = 0.0f;
  float angle = 0.0f;
  std::uint32_t flags = 0;
  float vx = 0.0f;
  float vy = 0.0f;
  float omega = 0.0f;
};
static_assert(sizeof(SnapshotBody) == 32, "SnapshotBody v3 must stay 32 bytes");

struct StaticHeader {
  std::uint32_t magic = kStaticMagic;
  std::uint32_t version = kStaticSceneVersion;
  std::uint32_t generation = 0;
  std::uint32_t bodyCount = 0;
};
#pragma pack(pop)

struct Snapshot {
  SnapshotHeader header{};
  std::vector<SnapshotBody> bodies;
};

std::vector<std::uint8_t> encodeSnapshot(const Snapshot& snapshot);
std::vector<std::uint8_t> encodeStaticScene(
    std::uint32_t generation,
    const std::vector<FigureStaticDesc>& figures,
    const std::vector<BodyStaticDesc>& bodies,
    const std::vector<JointRecord>& joints = {},
    const std::vector<EmitterRecord>& emitters = {});

}  // namespace physim
