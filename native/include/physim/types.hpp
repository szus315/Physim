#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace physim {

inline constexpr int kDemoCircleCount = 400;
inline constexpr int kDemoBoxCount = 150;
inline constexpr int kDemoPolygonCount = 50;
inline constexpr int kDemoDynamicCount = kDemoCircleCount + kDemoBoxCount + kDemoPolygonCount;
inline constexpr std::uint32_t kDemoSeed = 0xA160D00u;

inline constexpr float kDefaultPhysicsHz = 320.0f;
inline constexpr float kDefaultTimeScale = 1.0f;
inline constexpr int kDefaultSubsteps = 4;
inline constexpr float kDefaultGravity = 9.81f;
inline constexpr int kMaxCatchUpSteps = 8;

enum class ShapeKind : std::uint8_t {
  Circle = 0,
  Box = 1,
  Polygon = 2,
};

enum class BodyKind : std::uint8_t {
  Dynamic = 0,
  Static = 1,
};

enum BodyFlags : std::uint32_t {
  FlagNone = 0,
  FlagSleeping = 1u << 0,
  FlagHeavy = 1u << 1,
  FlagStatic = 1u << 2,
  FlagGrabbed = 1u << 3,
};

struct ColorRgb {
  std::uint8_t r = 200;
  std::uint8_t g = 200;
  std::uint8_t b = 200;
};

struct MaterialPatch {
  bool hasDensity = false;
  bool hasFriction = false;
  bool hasRestitution = false;
  float density = 1.0f;
  float friction = 0.4f;
  float restitution = 0.1f;
};

struct AppearancePatch {
  bool hasColor = false;
  bool hasShowBorder = false;
  bool hasText = false;
  ColorRgb color{};
  bool showBorder = true;
  std::string text;
};

struct CirclePatch {
  bool hasRadius = false;
  bool hasLimitRotation = false;
  float radius = 0.0f;
  bool limitRotation = true;
};

struct SensorPatch {
  bool hasSensor = false;
  bool sensor = false;
  bool hasContactEvents = false;
  bool contactEvents = false;
};

inline constexpr std::uint16_t kDefaultCollisionLayers = 1;
inline constexpr std::uint16_t kAllCollisionLayers = 0xFFFFu;

struct CollisionPatch {
  bool hasMask = false;
  bool hasLayer = false;
  std::uint16_t mask = kDefaultCollisionLayers;
  int layer = 1;
  bool enabled = true;
};

struct BodyPropertyUpdate {
  std::uint32_t id = 0;
  MaterialPatch material{};
  AppearancePatch appearance{};
  CirclePatch circle{};
  bool hasCollisionLayers = false;
  std::uint16_t collisionLayers = kDefaultCollisionLayers;
};

struct Vec2 {
  float x = 0.0f;
  float y = 0.0f;
};

inline constexpr int kMaxFiguresPerBody = 32;
inline constexpr int kMaxCollisionShapesPerBody = 256;
inline constexpr float kBeltCenterTolerance = 1.0e-3f;
inline constexpr float kMinGridStep = 0.015625f;
inline constexpr float kMinCircleRadius = 0.0078125f;
inline constexpr float kMinBoxHalfExtent = 0.0078125f;
inline constexpr float kMaxFigureExtent = 10000.0f;
inline constexpr int kMaxFigureEvents = 256;

inline bool circleRadiusValid(float radius) {
  return radius >= kMinCircleRadius && radius <= kMaxFigureExtent;
}

inline bool boxHalfValid(float half) {
  return half >= kMinBoxHalfExtent && half <= kMaxFigureExtent;
}

struct FigureStaticDesc {
  std::uint32_t id = 0;
  std::uint32_t bodyId = 0;
  ShapeKind shape = ShapeKind::Circle;
  ColorRgb color{};
  float radius = 0.0f;
  float halfWidth = 0.0f;
  float halfHeight = 0.0f;
  std::vector<Vec2> vertices;
  bool showBorder = true;
  std::string text;
  float density = 1.0f;
  float friction = 0.4f;
  float restitution = 0.1f;
  bool limitRotation = true;
  std::uint16_t collisionLayers = kDefaultCollisionLayers;
  bool sensor = false;
  bool contactEvents = false;
  float localX = 0.0f;
  float localY = 0.0f;
  float localAngle = 0.0f;
};

enum class FigureEventKind : std::uint8_t {
  SensorEnter = 0,
  SensorExit = 1,
  ContactBegin = 2,
  ContactEnd = 3,
};

struct FigureEvent {
  FigureEventKind kind = FigureEventKind::SensorEnter;
  std::uint32_t figureA = 0;
  std::uint32_t figureB = 0;
  std::uint32_t bodyA = 0;
  std::uint32_t bodyB = 0;
  std::uint64_t stepIndex = 0;
  std::uint32_t sequence = 0;
};

struct SensorRuntime {
  std::uint32_t figureId = 0;
  std::uint32_t visitorCount = 0;
};

inline constexpr float kMaxEmitterRate = 1000.0f;
inline constexpr int kMaxEmitterBurst = 32;
inline constexpr int kDefaultEmitterMaxAlive = 1000;
inline constexpr int kMaxEmitterAlive = 10000;
inline constexpr int kEmitterSpawnBudgetPerStep = 128;
inline constexpr float kMinLifetimeSeconds = 1.0e-6f;
inline constexpr float kMaxLifetimeSeconds = 1.0e6f;

struct BodyLifetime {
  bool enabled = false;
  float duration = 0.0f;
  float remaining = 0.0f;
};

struct LifetimeRuntime {
  std::uint32_t bodyId = 0;
  float remaining = 0.0f;
  float duration = 0.0f;
};

struct EmitterTemplate {
  ShapeKind shape = ShapeKind::Circle;
  BodyKind kind = BodyKind::Dynamic;
  ColorRgb color{};
  float radius = 0.2f;
  float halfWidth = 0.25f;
  float halfHeight = 0.25f;
  std::vector<Vec2> vertices;
  bool showBorder = true;
  std::string text;
  float density = 1.0f;
  float friction = 0.4f;
  float restitution = 0.1f;
  bool limitRotation = true;
  std::uint16_t collisionLayers = kDefaultCollisionLayers;
  bool sensor = false;
  bool contactEvents = false;
  std::uint32_t bodyScriptId = 0;
  bool bodyScriptEnabled = true;
  std::uint32_t figureScriptId = 0;
  bool figureScriptEnabled = true;
};

struct EmitterRecord {
  std::uint32_t id = 0;
  float x = 0.0f;
  float y = 0.0f;
  float angle = 0.0f;
  bool enabled = true;
  float rate = 1.0f;
  int burst = 1;
  float speed = 0.0f;
  float omega = 0.0f;
  bool ttlEnabled = false;
  float ttlSeconds = 0.0f;
  int maxAlive = kDefaultEmitterMaxAlive;
  float emitIntervalRemaining = 0.0f;
  EmitterTemplate templ{};
};

struct EmitterRuntime {
  std::uint32_t emitterId = 0;
  int liveCount = 0;
  bool atLimit = false;
  bool enabled = true;
};

struct BodyStaticDesc {
  std::uint32_t id = 0;
  ShapeKind shape = ShapeKind::Circle;
  BodyKind kind = BodyKind::Dynamic;
  bool heavy = false;
  ColorRgb color{};
  float radius = 0.0f;
  float halfWidth = 0.0f;
  float halfHeight = 0.0f;
  std::vector<Vec2> vertices;
  bool showBorder = true;
  std::string text;
  float density = 1.0f;
  float friction = 0.4f;
  float restitution = 0.1f;
  bool limitRotation = true;
  std::uint16_t collisionLayers = kDefaultCollisionLayers;
};

struct BodyDynamicState {
  std::uint32_t id = 0;
  float x = 0.0f;
  float y = 0.0f;
  float angle = 0.0f;
  std::uint32_t flags = 0;
  float vx = 0.0f;
  float vy = 0.0f;
  float omega = 0.0f;
};

struct DragState {
  bool active = false;
  std::uint32_t bodyId = 0;
  float grabX = 0.0f;
  float grabY = 0.0f;
  float cursorX = 0.0f;
  float cursorY = 0.0f;
};

struct SceneBounds {
  float minX = -16.0f;
  float minY = -2.0f;
  float maxX = 16.0f;
  float maxY = 16.0f;
};

struct SceneWalls {
  bool left = false;
  bool right = false;
  bool bottom = false;
  bool top = false;
};

inline constexpr float kDefaultWorldWidth = 100.0f;
inline constexpr float kDefaultWorldHeight = 60.0f;

inline SceneBounds boundsFromWorldSize(float width, float height) {
  return {-width * 0.5f, 0.0f, width * 0.5f, height};
}

inline SceneWalls allWallsEnabled() {
  return {true, true, true, true};
}

inline std::uint32_t wallFlags(const SceneWalls& walls) {
  return (walls.left ? 1u : 0u) | (walls.right ? 2u : 0u) | (walls.bottom ? 4u : 0u) | (walls.top ? 8u : 0u);
}

inline SceneWalls wallsFromFlags(std::uint32_t flags) {
  return {(flags & 1u) != 0, (flags & 2u) != 0, (flags & 4u) != 0, (flags & 8u) != 0};
}

inline bool worldSizeValid(float width, float height) {
  return width > 0.0f && height > 0.0f && width <= 10000.0f && height <= 10000.0f;
}

struct SimulationParams {
  float physicsHz = kDefaultPhysicsHz;
  float timeScale = kDefaultTimeScale;
  int substeps = kDefaultSubsteps;
  float gravity = kDefaultGravity;
  bool ccd = true;
  bool sleeping = true;
  int workerCount = 1;
  bool workerAuto = true;
  std::uint32_t seed = kDemoSeed;
};

struct BodyKinematics {
  std::uint32_t id = 0;
  BodyKind kind = BodyKind::Dynamic;
  float x = 0.0f;
  float y = 0.0f;
  float angle = 0.0f;
  float vx = 0.0f;
  float vy = 0.0f;
  float omega = 0.0f;
  float mass = 0.0f;
  float inertia = 0.0f;
  bool awake = false;
};

struct WorldProfile {
  float stepMs = 0.0f;
  float pairsMs = 0.0f;
  float collideMs = 0.0f;
  float solveMs = 0.0f;
  float transformsMs = 0.0f;
};

struct SimulationStats {
  float stepMs = 0.0f;
  float achievedHz = 0.0f;
  float achievedSpeed = 0.0f;
  float lagMs = 0.0f;
  std::uint32_t droppedSteps = 0;
  std::uint32_t contactCount = 0;
  std::uint32_t awakeCount = 0;
  std::uint32_t bodyCount = 0;
  std::uint64_t stepIndex = 0;
  double simTime = 0.0;
  bool paused = false;
  int workerCount = 1;
  float physicsHz = kDefaultPhysicsHz;
  float timeScale = kDefaultTimeScale;
  int substeps = kDefaultSubsteps;
};

int resolveWorkerCount(bool workerAuto, int requested);
int hardwareWorkerHint();

}  // namespace physim
