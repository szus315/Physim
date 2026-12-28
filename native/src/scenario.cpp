#include "physim/scenario.hpp"

#include <box2d/box2d.h>
#include <box2d/math_functions.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <random>
#include <vector>

namespace physim {
namespace {

constexpr float kPi = 3.14159265358979323846f;

struct Rng {
  explicit Rng(std::uint32_t seed) : engine(seed == 0 ? kDemoSeed : seed) {}
  std::mt19937 engine;
  float uniform(float a, float b) {
    std::uniform_real_distribution<float> dist(a, b);
    return dist(engine);
  }
  int uniformInt(int a, int b) {
    std::uniform_int_distribution<int> dist(a, b);
    return dist(engine);
  }
};

ColorRgb colorFromHue(float h) {
  h = std::fmod(h, 360.0f);
  if (h < 0) {
    h += 360.0f;
  }
  const float c = 0.75f;
  const float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
  float r = 0, g = 0, b = 0;
  if (h < 60) {
    r = c;
    g = x;
  } else if (h < 120) {
    r = x;
    g = c;
  } else if (h < 180) {
    g = c;
    b = x;
  } else if (h < 240) {
    g = x;
    b = c;
  } else if (h < 300) {
    r = x;
    b = c;
  } else {
    r = c;
    b = x;
  }
  return {static_cast<std::uint8_t>((r + 0.15f) * 255), static_cast<std::uint8_t>((g + 0.15f) * 255),
          static_cast<std::uint8_t>((b + 0.15f) * 255)};
}

b2WorldId worldIdOf(PhysicsWorld& world) {
  return b2LoadWorldId(static_cast<std::uint32_t>(reinterpret_cast<uintptr_t>(world.nativeWorldHandle())));
}

b2BodyId addStaticBox(b2WorldId world, float cx, float cy, float hx, float hy, std::uint32_t id, DemoSceneResult& scene,
                      ColorRgb color) {
  b2BodyDef bodyDef = b2DefaultBodyDef();
  bodyDef.type = b2_staticBody;
  bodyDef.position = {cx, cy};
  const b2BodyId bodyId = b2CreateBody(world, &bodyDef);
  b2ShapeDef shapeDef = b2DefaultShapeDef();
  shapeDef.material.friction = 0.6f;
  shapeDef.material.restitution = 0.05f;
  const b2Polygon box = b2MakeBox(hx, hy);
  b2CreatePolygonShape(bodyId, &shapeDef, &box);
  b2Body_SetUserData(bodyId, reinterpret_cast<void*>(static_cast<uintptr_t>(id)));

  BodyStaticDesc desc;
  desc.id = id;
  desc.shape = ShapeKind::Box;
  desc.kind = BodyKind::Static;
  desc.color = color;
  desc.halfWidth = hx;
  desc.halfHeight = hy;
  desc.vertices = {{-hx, -hy}, {hx, -hy}, {hx, hy}, {-hx, hy}};
  scene.bodies.push_back(desc);
  scene.bodyIds.push_back(bodyId);
  return bodyId;
}

b2BodyId addCircle(b2WorldId world, float x, float y, float radius, float density, float friction, float restitution,
                   std::uint32_t id, DemoSceneResult& scene, ColorRgb color, bool awake = true) {
  b2BodyDef bodyDef = b2DefaultBodyDef();
  bodyDef.type = b2_dynamicBody;
  bodyDef.position = {x, y};
  bodyDef.isAwake = awake;
  const b2BodyId bodyId = b2CreateBody(world, &bodyDef);
  b2ShapeDef shapeDef = b2DefaultShapeDef();
  shapeDef.density = density;
  shapeDef.material.friction = friction;
  shapeDef.material.restitution = restitution;
  b2Circle circle{{0.0f, 0.0f}, radius};
  b2CreateCircleShape(bodyId, &shapeDef, &circle);
  b2Body_SetUserData(bodyId, reinterpret_cast<void*>(static_cast<uintptr_t>(id)));

  BodyStaticDesc desc;
  desc.id = id;
  desc.shape = ShapeKind::Circle;
  desc.kind = BodyKind::Dynamic;
  desc.color = color;
  desc.radius = radius;
  scene.bodies.push_back(desc);
  scene.bodyIds.push_back(bodyId);
  return bodyId;
}

b2BodyId addBox(b2WorldId world, float x, float y, float hx, float hy, float angle, float density, float friction,
                float restitution, std::uint32_t id, DemoSceneResult& scene, ColorRgb color) {
  b2BodyDef bodyDef = b2DefaultBodyDef();
  bodyDef.type = b2_dynamicBody;
  bodyDef.position = {x, y};
  bodyDef.rotation = b2MakeRot(angle);
  const b2BodyId bodyId = b2CreateBody(world, &bodyDef);
  b2ShapeDef shapeDef = b2DefaultShapeDef();
  shapeDef.density = density;
  shapeDef.material.friction = friction;
  shapeDef.material.restitution = restitution;
  const b2Polygon box = b2MakeBox(hx, hy);
  b2CreatePolygonShape(bodyId, &shapeDef, &box);
  b2Body_SetUserData(bodyId, reinterpret_cast<void*>(static_cast<uintptr_t>(id)));

  BodyStaticDesc desc;
  desc.id = id;
  desc.shape = ShapeKind::Box;
  desc.kind = BodyKind::Dynamic;
  desc.color = color;
  desc.halfWidth = hx;
  desc.halfHeight = hy;
  desc.vertices = {{-hx, -hy}, {hx, -hy}, {hx, hy}, {-hx, hy}};
  scene.bodies.push_back(desc);
  scene.bodyIds.push_back(bodyId);
  return bodyId;
}

void addClosedArena(b2WorldId world, float halfW, float halfH, DemoSceneResult& scene, std::uint32_t& nextId) {
  const ColorRgb wall{78, 86, 102};
  addStaticBox(world, 0.0f, -0.5f, halfW + 0.5f, 0.5f, nextId++, scene, wall);
  addStaticBox(world, 0.0f, halfH * 2.0f + 0.5f, halfW + 0.5f, 0.5f, nextId++, scene, wall);
  addStaticBox(world, -halfW - 0.5f, halfH, 0.5f, halfH + 1.0f, nextId++, scene, wall);
  addStaticBox(world, halfW + 0.5f, halfH, 0.5f, halfH + 1.0f, nextId++, scene, wall);
  scene.bounds = {-halfW - 1.2f, -1.2f, halfW + 1.2f, halfH * 2.0f + 1.2f};
}

float densityScale(int bodyCount) {
  return std::sqrt(std::max(1, bodyCount) / 600.0f);
}

void packBodies(PhysicsWorld& world, const ScenarioConfig& config, DemoSceneResult& scene, float halfW, float spawnTop,
                bool moving) {
  const b2WorldId worldId = worldIdOf(world);
  Rng rng(config.seed);
  std::uint32_t nextId = static_cast<std::uint32_t>(scene.bodies.size() + 1);
  const int count = std::max(1, config.bodyCount);
  const float radius = 0.16f;
  const int cols = std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<float>(count) * (halfW / std::max(1.0f, spawnTop))))));
  const float cell = std::max(0.36f, (halfW * 2.0f - 0.6f) / static_cast<float>(cols));

  for (int i = 0; i < count; ++i) {
    const int col = i % cols;
    const int row = i / cols;
    float x = -halfW + 0.4f + (static_cast<float>(col) + 0.5f) * cell + rng.uniform(-0.03f, 0.03f);
    float y = 0.6f + (static_cast<float>(row) + 0.5f) * cell + rng.uniform(-0.03f, 0.03f);
    x = std::clamp(x, -halfW + 0.35f, halfW - 0.35f);
    y = std::clamp(y, 0.45f, spawnTop);
    const bool box = (i % 5) == 0;
    const ColorRgb color = colorFromHue(rng.uniform(0.0f, 360.0f));
    b2BodyId bodyId;
    if (box) {
      bodyId = addBox(worldId, x, y, 0.14f, 0.12f, rng.uniform(0.0f, kPi), rng.uniform(0.7f, 1.6f), rng.uniform(0.15f, 0.55f),
                      moving ? 0.35f : 0.08f, nextId++, scene, color);
    } else {
      bodyId = addCircle(worldId, x, y, radius, rng.uniform(0.7f, 1.5f), rng.uniform(0.12f, 0.5f), moving ? 0.4f : 0.1f,
                         nextId++, scene, color);
    }
    if (moving) {
      b2Body_SetLinearVelocity(bodyId, {rng.uniform(-6.0f, 6.0f), rng.uniform(-2.0f, 6.0f)});
    }
  }
}

class DenseContactsScenario : public Scenario {
 public:
  const char* name() const override { return "dense-contacts"; }

  void setup(PhysicsWorld& world, const ScenarioConfig& config) override {
    world.clearBodies();
    DemoSceneResult scene;
    std::uint32_t nextId = 1;
    const float scale = densityScale(config.bodyCount);
    const float halfW = 8.0f * scale;
    const float halfH = 6.0f * scale;
    addClosedArena(worldIdOf(world), halfW, halfH, scene, nextId);
    packBodies(world, config, scene, halfW, halfH * 1.7f, false);
    paddleId_ = nextId;
    // Kinematic disturber keeps contacts alive without teleporting dynamic bodies.
    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = b2_kinematicBody;
    bodyDef.position = {0.0f, 1.2f * scale};
    paddleBody_ = b2CreateBody(worldIdOf(world), &bodyDef);
    b2ShapeDef shapeDef = b2DefaultShapeDef();
    shapeDef.material.friction = 0.4f;
    const b2Polygon box = b2MakeBox(0.35f * scale, 1.1f * scale);
    b2CreatePolygonShape(paddleBody_, &shapeDef, &box);
    b2Body_SetUserData(paddleBody_, reinterpret_cast<void*>(static_cast<uintptr_t>(paddleId_)));
    BodyStaticDesc desc;
    desc.id = paddleId_;
    desc.shape = ShapeKind::Box;
    desc.kind = BodyKind::Static;
    desc.color = {230, 190, 70};
    desc.halfWidth = 0.35f * scale;
    desc.halfHeight = 1.1f * scale;
    desc.vertices = {{-desc.halfWidth, -desc.halfHeight},
                     {desc.halfWidth, -desc.halfHeight},
                     {desc.halfWidth, desc.halfHeight},
                     {-desc.halfWidth, desc.halfHeight}};
    scene.bodies.push_back(desc);
    scene.bodyIds.push_back(paddleBody_);
    world.adoptScene(scene);
    scale_ = scale;
  }

  void beforeStep(PhysicsWorld& world, int stepIndex, float dt) override {
    (void)world;
    const float t = static_cast<float>(stepIndex) * dt;
    const float x = std::sin(t * 2.2f) * 3.4f * scale_;
    b2WorldTransform target{};
    target.p = {x, 1.2f * scale_};
    target.q = b2Rot_identity;
    b2Body_SetTargetTransform(paddleBody_, target, dt, true);
  }

  CorrectnessReport evaluate(PhysicsWorld& world, const ScenarioConfig& config) const override {
    CorrectnessReport report;
    checkFiniteState(world, report);
    checkClosedBounds(world, report, 1.5f);
    if (static_cast<int>(world.dynamicBodyCount()) != config.bodyCount) {
      report.passed = false;
      report.issues.push_back({"body-count", "dense-contacts body count mismatch"});
    }
    if (world.contactCount() < 10 && config.bodyCount >= 100) {
      report.passed = false;
      report.issues.push_back({"contacts", "dense-contacts produced too few contacts"});
    }
    return report;
  }

 private:
  b2BodyId paddleBody_ = b2_nullBodyId;
  std::uint32_t paddleId_ = 0;
  float scale_ = 1.0f;
};

class StackStabilityScenario final : public Scenario {
 public:
  const char* name() const override { return "stack-stability"; }

  void setup(PhysicsWorld& world, const ScenarioConfig& config) override {
    world.clearBodies();
    DemoSceneResult scene;
    std::uint32_t nextId = 1;
    const int count = std::max(1, config.bodyCount);
    const int cols = std::max(4, static_cast<int>(std::ceil(std::sqrt(static_cast<float>(count)))));
    const float hx = 0.25f;
    const float hy = 0.18f;
    const float width = static_cast<float>(cols) * (hx * 2.0f + 0.02f);
    addStaticBox(worldIdOf(world), 0.0f, -0.5f, width * 0.5f + 1.5f, 0.5f, nextId++, scene, {78, 86, 102});
    scene.bounds = {-width, -1.2f, width, static_cast<float>((count / cols) + 4) * (hy * 2.0f) + 1.0f};

    int placed = 0;
    int row = 0;
    while (placed < count) {
      const int rowCols = std::max(1, cols - row / 3);
      for (int c = 0; c < rowCols && placed < count; ++c) {
        const float x = (static_cast<float>(c) - 0.5f * static_cast<float>(rowCols - 1)) * (hx * 2.0f + 0.01f);
        const float y = hy + 0.01f + static_cast<float>(row) * (hy * 2.0f + 0.005f);
        addBox(worldIdOf(world), x, y, hx, hy, 0.0f, 1.0f, 0.6f, 0.0f, nextId++, scene, colorFromHue(30.0f + row * 8.0f));
        placed += 1;
      }
      row += 1;
    }
    world.adoptScene(scene);
  }

  void beforeStep(PhysicsWorld&, int, float) override {}

  CorrectnessReport evaluate(PhysicsWorld& world, const ScenarioConfig& config) const override {
    CorrectnessReport report;
    checkFiniteState(world, report);
    std::vector<BodyKinematics> bodies;
    world.captureKinematics(bodies);
    float maxSpeed = 0.0f;
    float kinetic = 0.0f;
    int dynamic = 0;
    for (const BodyKinematics& body : bodies) {
      if (body.kind != BodyKind::Dynamic) {
        continue;
      }
      dynamic += 1;
      const float speed = std::sqrt(body.vx * body.vx + body.vy * body.vy);
      maxSpeed = std::max(maxSpeed, speed);
      kinetic += 0.5f * body.mass * (body.vx * body.vx + body.vy * body.vy) + 0.5f * body.inertia * body.omega * body.omega;
      if (body.y < -0.2f) {
        report.passed = false;
        report.issues.push_back({"stack-escape", "a stack body fell through the floor"});
      }
    }
    report.maxSpeed = maxSpeed;
    report.residualKinetic = kinetic;
    if (dynamic != config.bodyCount) {
      report.passed = false;
      report.issues.push_back({"body-count", "stack body count mismatch"});
    }
    if (maxSpeed > 0.35f) {
      report.passed = false;
      report.issues.push_back({"stack-motion", "stack residual speed is too high"});
    }
    return report;
  }
};

class ContinuousMotionScenario final : public Scenario {
 public:
  const char* name() const override { return "continuous-motion"; }

  void setup(PhysicsWorld& world, const ScenarioConfig& config) override {
    world.clearBodies();
    DemoSceneResult scene;
    std::uint32_t nextId = 1;
    const float scale = densityScale(config.bodyCount);
    const float halfW = 9.0f * scale;
    const float halfH = 6.5f * scale;
    addClosedArena(worldIdOf(world), halfW, halfH, scene, nextId);
    packBodies(world, config, scene, halfW, halfH * 1.6f, true);
    world.adoptScene(scene);
    scale_ = scale;
  }

  void beforeStep(PhysicsWorld& world, int stepIndex, float) override {
    if ((stepIndex % 45) != 0) {
      return;
    }
    const auto& bodies = world.staticBodies();
    int kicked = 0;
    for (const BodyStaticDesc& body : bodies) {
      if (body.kind != BodyKind::Dynamic) {
        continue;
      }
      if ((body.id + static_cast<std::uint32_t>(stepIndex)) % 17u == 0u) {
        const float dir = ((body.id & 1u) == 0u) ? 1.0f : -1.0f;
        world.applyForceToCenter(body.id, dir * 18.0f * scale_, 10.0f * scale_);
        kicked += 1;
      }
      if (kicked > 24) {
        break;
      }
    }
  }

  CorrectnessReport evaluate(PhysicsWorld& world, const ScenarioConfig& config) const override {
    CorrectnessReport report;
    checkFiniteState(world, report);
    checkClosedBounds(world, report, 1.5f);
    if (static_cast<int>(world.dynamicBodyCount()) != config.bodyCount) {
      report.passed = false;
      report.issues.push_back({"body-count", "continuous-motion body count mismatch"});
    }
    return report;
  }

 private:
  float scale_ = 1.0f;
};

class ScalabilityScenario final : public DenseContactsScenario {
 public:
  const char* name() const override { return "scalability"; }
};

class ScriptedDragScenario final : public Scenario {
 public:
  const char* name() const override { return "scripted-drag"; }

  void setup(PhysicsWorld& world, const ScenarioConfig& config) override {
    world.clearBodies();
    if (config.bodyCount > 0 && config.bodyCount != 600) {
      DemoSceneResult scene;
      std::uint32_t nextId = 1;
      const float scale = densityScale(config.bodyCount);
      const float halfW = 8.0f * scale;
      const float halfH = 6.0f * scale;
      addClosedArena(worldIdOf(world), halfW, halfH, scene, nextId);
      packBodies(world, config, scene, halfW, halfH * 1.7f, false);
      world.adoptScene(scene);
    } else {
      world.adoptScene(buildDemoScene(worldIdOf(world), config.seed));
    }
    grabbed_ = false;
    released_ = false;
    startX_ = 0;
    startY_ = 0;
    targetId_ = 0;
  }

  void beforeStep(PhysicsWorld& world, int stepIndex, float dt) override {
    const float t = static_cast<float>(stepIndex) * dt;
    if (!grabbed_ && stepIndex >= 90) {
      std::vector<BodyKinematics> bodies;
      world.captureKinematics(bodies);
      for (const BodyKinematics& body : bodies) {
        if (body.kind != BodyKind::Dynamic) {
          continue;
        }
        std::uint32_t id = 0;
        float x = 0;
        float y = 0;
        if (world.findDynamicBody(body.x, body.y, id, x, y)) {
          world.pointerDown(body.x, body.y);
          grabbed_ = world.dragState().active;
          startX_ = body.x;
          startY_ = body.y;
          targetId_ = id;
          break;
        }
      }
    }
    if (grabbed_ && !released_) {
      const float x = startX_ + std::sin(t * 2.4f) * 2.4f;
      const float y = startY_ + 1.1f + std::cos(t * 1.7f) * 0.8f;
      world.pointerMove(x, y);
    }
    if (grabbed_ && !released_ && stepIndex >= 420) {
      world.pointerUp();
      released_ = true;
    }
  }

  CorrectnessReport evaluate(PhysicsWorld& world, const ScenarioConfig&) const override {
    CorrectnessReport report;
    checkFiniteState(world, report);
    if (!grabbed_) {
      report.passed = false;
      report.issues.push_back({"drag-grab", "scripted drag failed to grab a body"});
      return report;
    }
    std::vector<BodyKinematics> bodies;
    world.captureKinematics(bodies);
    for (const BodyKinematics& body : bodies) {
      if (body.id == targetId_) {
        report.dragDistance = std::hypot(body.x - startX_, body.y - startY_);
      }
    }
    if (report.dragDistance < 0.15f) {
      report.passed = false;
      report.issues.push_back({"drag-move", "scripted drag did not move the body"});
    }
    if (world.dragState().active) {
      report.passed = false;
      report.issues.push_back({"drag-release", "scripted drag joint was not released"});
    }
    return report;
  }

 private:
  bool grabbed_ = false;
  bool released_ = false;
  float startX_ = 0.0f;
  float startY_ = 0.0f;
  std::uint32_t targetId_ = 0;
};

class ConservationScenario final : public Scenario {
 public:
  explicit ConservationScenario(bool energy) : energy_(energy) {}
  const char* name() const override { return energy_ ? "conservation-energy" : "conservation-momentum"; }

  void setup(PhysicsWorld& world, const ScenarioConfig& config) override {
    world.clearBodies();
    world.setGravity(0.0f);
    DemoSceneResult scene;
    std::uint32_t nextId = 1;
    scene.bounds = {-8, -4, 8, 4};
    const float restitution = energy_ ? 1.0f : 1.0f;
    b2BodyId a = addCircle(worldIdOf(world), -2.0f, 0.0f, 0.4f, 1.0f, 0.0f, restitution, nextId++, scene, {80, 180, 255});
    b2BodyId b = addCircle(worldIdOf(world), 2.0f, 0.0f, 0.4f, 1.0f, 0.0f, restitution, nextId++, scene, {255, 160, 80});
    b2Body_SetLinearVelocity(a, {3.5f, 0.0f});
    b2Body_SetLinearVelocity(b, {-1.5f, 0.0f});
    (void)config;
    world.adoptScene(scene);
    initial_ = measure(world);
    collided_ = false;
  }

  void beforeStep(PhysicsWorld& world, int, float) override {
    if (world.contactCount() > 0) {
      collided_ = true;
    }
  }

  CorrectnessReport evaluate(PhysicsWorld& world, const ScenarioConfig&) const override {
    CorrectnessReport report;
    checkFiniteState(world, report);
    const Measurement now = measure(world);
    report.momentumError = std::fabs(now.px - initial_.px) + std::fabs(now.py - initial_.py);
    report.energyError = std::fabs(now.energy - initial_.energy) / std::max(0.001f, initial_.energy);
    if (!collided_) {
      report.passed = false;
      report.issues.push_back({"no-collision", "isolated conservation bodies never collided"});
    }
    if (report.momentumError > 0.08f) {
      report.passed = false;
      report.issues.push_back({"momentum", "linear momentum was not conserved"});
    }
    if (energy_ && report.energyError > 0.08f) {
      report.passed = false;
      report.issues.push_back({"energy", "kinetic energy was not conserved in the elastic isolated test"});
    }
    return report;
  }

 private:
  struct Measurement {
    float px = 0;
    float py = 0;
    float energy = 0;
  };

  static Measurement measure(PhysicsWorld& world) {
    Measurement m;
    std::vector<BodyKinematics> bodies;
    world.captureKinematics(bodies);
    for (const BodyKinematics& body : bodies) {
      if (body.kind != BodyKind::Dynamic) {
        continue;
      }
      m.px += body.mass * body.vx;
      m.py += body.mass * body.vy;
      m.energy += 0.5f * body.mass * (body.vx * body.vx + body.vy * body.vy) + 0.5f * body.inertia * body.omega * body.omega;
    }
    return m;
  }

  bool energy_ = false;
  bool collided_ = false;
  Measurement initial_{};
};

enum class TunnelKind { CircleWall, CircleCircle, BoxObstacle, SpinObstacle };

class TunnelingScenario final : public Scenario {
 public:
  explicit TunnelingScenario(TunnelKind kind) : kind_(kind) {}

  const char* name() const override {
    switch (kind_) {
      case TunnelKind::CircleWall:
        return "tunnel-circle-wall";
      case TunnelKind::CircleCircle:
        return "tunnel-circle-circle";
      case TunnelKind::BoxObstacle:
        return "tunnel-box-obstacle";
      case TunnelKind::SpinObstacle:
        return "tunnel-spin-obstacle";
    }
    return "tunnel-circle-wall";
  }

  void setup(PhysicsWorld& world, const ScenarioConfig& config) override {
    world.clearBodies();
    world.setGravity(0.0f);
    DemoSceneResult scene;
    scene.bounds = {-8, -4, 8, 4};
    std::uint32_t nextId = 1;
    const b2WorldId worldId = worldIdOf(world);
    hadContact_ = false;
    tunneled_ = false;
    maxPenetration_ = 0.0f;
    minSeparation_ = 1.0e9f;
    startOrder_ = 1.0f;

    if (kind_ == TunnelKind::CircleWall || kind_ == TunnelKind::BoxObstacle) {
      addStaticBox(worldId, 0.0f, 0.0f, 0.05f, 1.6f, nextId++, scene, {90, 96, 112});
    } else if (kind_ == TunnelKind::SpinObstacle) {
      addStaticBox(worldId, 0.85f, 0.0f, 0.08f, 0.7f, nextId++, scene, {90, 96, 112});
    }

    if (kind_ == TunnelKind::CircleWall) {
      projectile_ = addCircle(worldId, -2.4f, 0.0f, 0.2f, 1.0f, 0.0f, 0.0f, nextId++, scene, {80, 180, 255});
      b2Body_SetLinearVelocity(projectile_, {90.0f, 0.0f});
      b2Body_SetBullet(projectile_, false);
    } else if (kind_ == TunnelKind::CircleCircle) {
      projectile_ = addCircle(worldId, -2.0f, 0.0f, 0.25f, 1.0f, 0.0f, 0.2f, nextId++, scene, {80, 180, 255});
      target_ = addCircle(worldId, 2.0f, 0.0f, 0.25f, 1.0f, 0.0f, 0.2f, nextId++, scene, {255, 160, 80});
      b2Body_SetLinearVelocity(projectile_, {45.0f, 0.0f});
      b2Body_SetLinearVelocity(target_, {-45.0f, 0.0f});
      b2Body_SetBullet(projectile_, false);
      b2Body_SetBullet(target_, false);
      startOrder_ = -1.0f;
    } else if (kind_ == TunnelKind::BoxObstacle) {
      projectile_ = addBox(worldId, -2.4f, 0.0f, 0.22f, 0.18f, 0.0f, 1.0f, 0.0f, 0.0f, nextId++, scene, {120, 210, 140});
      b2Body_SetLinearVelocity(projectile_, {90.0f, 0.0f});
    } else {
      projectile_ = addBox(worldId, 0.0f, 0.0f, 0.55f, 0.12f, 0.0f, 1.0f, 0.2f, 0.0f, nextId++, scene, {230, 190, 70});
      b2Body_SetAngularVelocity(projectile_, 80.0f);
      b2Body_SetLinearVelocity(projectile_, {0.4f, 0.0f});
    }

    (void)config;
    world.adoptScene(scene);
  }

  void beforeStep(PhysicsWorld&, int, float) override {}

  void afterStep(PhysicsWorld& world, int, float) override {
    sampleContacts(world);
    std::vector<BodyKinematics> bodies;
    world.captureKinematics(bodies);
    float ax = 0.0f;
    float bx = 0.0f;
    bool haveA = false;
    bool haveB = false;
    for (const BodyKinematics& body : bodies) {
      if (body.kind != BodyKind::Dynamic) {
        continue;
      }
      if (!haveA) {
        ax = body.x;
        haveA = true;
      } else {
        bx = body.x;
        haveB = true;
      }
    }
    if (kind_ == TunnelKind::CircleCircle && haveA && haveB) {
      const float order = ax - bx;
      if (startOrder_ < 0.0f && order > 0.05f) {
        tunneled_ = true;
      }
    } else if (haveA) {
      if (kind_ == TunnelKind::SpinObstacle) {
        if (ax > 1.15f) {
          tunneled_ = true;
        }
      } else if (ax > 0.45f) {
        tunneled_ = true;
      }
    }
  }

  CorrectnessReport evaluate(PhysicsWorld& world, const ScenarioConfig& config) const override {
    CorrectnessReport report;
    checkFiniteState(world, report);
    report.tunneled = tunneled_;
    report.hadContact = hadContact_;
    report.maxPenetration = maxPenetration_;
    report.minSeparation = minSeparation_ > 1.0e8f ? 0.0f : minSeparation_;
    if (!hadContact_ && !tunneled_) {
      report.passed = false;
      report.issues.push_back({"no-contact", "tunneling scene never registered a contact"});
    }
    if (config.ccd && tunneled_ && kind_ != TunnelKind::CircleCircle) {
      report.passed = false;
      report.issues.push_back({"ccd-tunnel", "continuous collision allowed a body to pass through an obstacle"});
    }
    if (config.ccd && tunneled_ && kind_ == TunnelKind::CircleCircle) {
      report.issues.push_back({"dynamic-ccd", "non-bullet dynamic bodies tunneled through each other"});
    }
    return report;
  }

 private:
  void sampleContacts(PhysicsWorld& world) {
    if (world.contactCount() > 0) {
      hadContact_ = true;
    }
    const int capacity = b2Body_GetContactCapacity(projectile_);
    if (capacity <= 0) {
      return;
    }
    std::vector<b2ContactData> contacts(static_cast<std::size_t>(capacity));
    const int count = b2Body_GetContactData(projectile_, contacts.data(), capacity);
    for (int i = 0; i < count; ++i) {
      for (int p = 0; p < contacts[static_cast<std::size_t>(i)].manifold.pointCount; ++p) {
        const float separation = contacts[static_cast<std::size_t>(i)].manifold.points[p].separation;
        minSeparation_ = std::min(minSeparation_, separation);
        if (separation < 0.0f) {
          maxPenetration_ = std::max(maxPenetration_, -separation);
        }
      }
    }
  }

  TunnelKind kind_;
  b2BodyId projectile_ = b2_nullBodyId;
  b2BodyId target_ = b2_nullBodyId;
  bool hadContact_ = false;
  bool tunneled_ = false;
  float maxPenetration_ = 0.0f;
  float minSeparation_ = 1.0e9f;
  float startOrder_ = 1.0f;
};

}  // namespace

void Scenario::afterStep(PhysicsWorld&, int, float) {}

CorrectnessReport Scenario::evaluate(PhysicsWorld& world, const ScenarioConfig&) const {
  CorrectnessReport report;
  checkFiniteState(world, report);
  return report;
}

void checkFiniteState(PhysicsWorld& world, CorrectnessReport& report) {
  std::vector<BodyKinematics> bodies;
  world.captureKinematics(bodies);
  for (const BodyKinematics& body : bodies) {
    if (!std::isfinite(body.x) || !std::isfinite(body.y) || !std::isfinite(body.angle) || !std::isfinite(body.vx) ||
        !std::isfinite(body.vy) || !std::isfinite(body.omega)) {
      report.passed = false;
      report.issues.push_back({"non-finite", "body state contains NaN or Inf"});
      return;
    }
  }
}

void checkClosedBounds(PhysicsWorld& world, CorrectnessReport& report, float margin) {
  const SceneBounds bounds = world.bounds();
  std::vector<BodyKinematics> bodies;
  world.captureKinematics(bodies);
  float maxEscape = 0.0f;
  for (const BodyKinematics& body : bodies) {
    if (body.kind != BodyKind::Dynamic) {
      continue;
    }
    const float dx = std::max(0.0f, std::max(bounds.minX - body.x, body.x - bounds.maxX));
    const float dy = std::max(0.0f, std::max(bounds.minY - body.y, body.y - bounds.maxY));
    maxEscape = std::max(maxEscape, std::max(dx, dy));
  }
  report.maxEscape = maxEscape;
  if (maxEscape > margin) {
    report.passed = false;
    report.issues.push_back({"escape", "a body left the closed scene"});
  }
}

std::vector<std::string> scenarioNames() {
  return {"dense-contacts", "stack-stability", "continuous-motion", "scalability", "scripted-drag",
          "conservation-momentum", "conservation-energy"};
}

std::unique_ptr<Scenario> createScenario(const std::string& name) {
  if (name == "dense-contacts") {
    return std::make_unique<DenseContactsScenario>();
  }
  if (name == "stack-stability") {
    return std::make_unique<StackStabilityScenario>();
  }
  if (name == "continuous-motion") {
    return std::make_unique<ContinuousMotionScenario>();
  }
  if (name == "scalability") {
    return std::make_unique<ScalabilityScenario>();
  }
  if (name == "scripted-drag") {
    return std::make_unique<ScriptedDragScenario>();
  }
  if (name == "conservation-momentum") {
    return std::make_unique<ConservationScenario>(false);
  }
  if (name == "conservation-energy") {
    return std::make_unique<ConservationScenario>(true);
  }
  if (name == "tunnel-circle-wall") {
    return std::make_unique<TunnelingScenario>(TunnelKind::CircleWall);
  }
  if (name == "tunnel-circle-circle") {
    return std::make_unique<TunnelingScenario>(TunnelKind::CircleCircle);
  }
  if (name == "tunnel-box-obstacle") {
    return std::make_unique<TunnelingScenario>(TunnelKind::BoxObstacle);
  }
  if (name == "tunnel-spin-obstacle") {
    return std::make_unique<TunnelingScenario>(TunnelKind::SpinObstacle);
  }
  return nullptr;
}

ScenarioConfig defaultConfigFor(const std::string& name, bool quick) {
  ScenarioConfig config;
  config.name = name;
  config.bodyCount = (name == "scripted-drag") ? 600 : 600;
  config.physicsHz = 320.0f;
  config.substeps = 4;
  config.workerAuto = true;
  config.ccd = true;
  config.sleeping = name != "continuous-motion";
  config.seed = kDemoSeed;
  config.repeats = quick ? 2 : 3;
  if (name == "stack-stability") {
    config.warmupSteps = quick ? 400 : 720;
    config.measureSteps = quick ? 320 : 640;
    config.bodyCount = quick ? 120 : 300;
  } else if (name == "scripted-drag") {
    config.warmupSteps = 0;
    config.measureSteps = 480;
  } else if (name.rfind("conservation", 0) == 0) {
    config.bodyCount = 2;
    config.warmupSteps = 0;
    config.measureSteps = 480;
    config.sleeping = false;
    config.ccd = true;
  } else if (name == "realtime-loop") {
    config.realtime = true;
    config.repeats = 1;
    config.durationSec = quick ? 1.0f : 2.0f;
    config.warmupSteps = 0;
    config.measureSteps = 0;
  } else if (name.rfind("tunnel-", 0) == 0) {
    config.bodyCount = name == "tunnel-circle-circle" ? 2 : 1;
    config.warmupSteps = 0;
    config.measureSteps = 48;
    config.sleeping = false;
    config.ccd = true;
    config.workerAuto = false;
    config.workerCount = 1;
    config.repeats = quick ? 2 : 5;
  } else {
    config.warmupSteps = quick ? 80 : 160;
    config.measureSteps = quick ? 320 : 640;
  }
  return config;
}

}  // namespace physim
