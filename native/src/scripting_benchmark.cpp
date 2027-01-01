#include "physim/physics_world.hpp"
#include "physim/script_runtime.hpp"
#include "physim/script_types.hpp"
#include "physim/types.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

struct Sample {
  std::vector<double> stepMs;
  std::vector<double> scriptMs;
  std::vector<double> physicsMs;
};

double percentile(std::vector<double> values, double p) {
  if (values.empty()) {
    return 0.0;
  }
  std::sort(values.begin(), values.end());
  const double idx = p * static_cast<double>(values.size() - 1);
  const std::size_t lo = static_cast<std::size_t>(idx);
  const std::size_t hi = std::min(values.size() - 1, lo + 1);
  const double frac = idx - static_cast<double>(lo);
  return values[lo] * (1.0 - frac) + values[hi] * frac;
}

physim::SceneBodyRecord circleAt(float x, float y) {
  physim::SceneBodyRecord record;
  record.x = x;
  record.y = y;
  record.desc.shape = physim::ShapeKind::Circle;
  record.desc.kind = physim::BodyKind::Dynamic;
  record.desc.radius = 0.18f;
  return record;
}

void fillBodies(physim::PhysicsWorld& world, int count) {
  const int cols = std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(count)))));
  for (int i = 0; i < count; ++i) {
    const float x = -12.0f + static_cast<float>(i % cols) * 0.42f;
    const float y = 1.0f + static_cast<float>(i / cols) * 0.42f;
    world.spawnBody(circleAt(x, y));
  }
}

void runCase(const char* name, int bodies, int bindings, bool catalogOnly, bool events, bool emission, bool onEmit = false, float emitRate = 40.0f) {
  physim::SimulationParams params;
  params.workerAuto = false;
  params.workerCount = 1;
  params.physicsHz = 320.0f;
  params.substeps = 4;
  physim::PhysicsWorld world;
  world.createEmpty(params);
  world.configureWorld(physim::boundsFromWorldSize(40.0f, 24.0f), physim::allWallsEnabled());
  world.loadEmptyScene();
  fillBodies(world, bodies);

  physim::ScriptCatalog catalog;
  if (bindings > 0 || catalogOnly) {
    physim::ScriptResource script;
    script.id = 1;
    script.name = "bench";
    script.ownerKind = events ? physim::ScriptOwnerKind::Figure : physim::ScriptOwnerKind::Body;
    script.source = events ? "function onSensorEnter(figure, event, state) { state.n = (state.n || 0) + 1; }\n"
                           : "function onStep(body, state) { state.n = (state.n || 0) + 1; const x = body.x + body.vx * global.dt; }\n";
    catalog.scripts.push_back(script);
    catalog.nextScriptId = 2;
    if (!catalogOnly) {
      if (events) {
        for (const physim::FigureStaticDesc& figure : world.staticFigures()) {
          if (static_cast<int>(catalog.bindings.size()) >= bindings) {
            break;
          }
          bool changed = false;
          physim::SensorPatch patch;
          patch.hasSensor = true;
          patch.sensor = true;
          world.setFigureSensor(figure.id, patch, changed);
          catalog.bindings.push_back({physim::ScriptOwnerKind::Figure, figure.id, 1, true});
        }
      } else {
        for (const physim::BodyStaticDesc& body : world.staticBodies()) {
          if (static_cast<int>(catalog.bindings.size()) >= bindings) {
            break;
          }
          catalog.bindings.push_back({physim::ScriptOwnerKind::Body, body.id, 1, true});
        }
      }
    }
  }

  if (emission) {
    physim::EmitterRecord emitter;
    emitter.y = 10.0f;
    emitter.rate = emitRate;
    emitter.ttlEnabled = true;
    emitter.ttlSeconds = 0.4f;
    emitter.templ.bodyScriptId = (!onEmit && !catalog.scripts.empty()) ? 1 : 0;
    const std::uint32_t emitterId = world.spawnEmitter(emitter);
    if (onEmit) {
      physim::ScriptResource emitScript;
      emitScript.id = catalog.nextScriptId++;
      emitScript.name = "emit";
      emitScript.ownerKind = physim::ScriptOwnerKind::Emitter;
      emitScript.source =
          "function onEmit(emitter, draft, state) { state.n = (state.n || 0) + 1; return { ...draft, velocity: { x: 0, y: -1 } }; }\n";
      catalog.scripts.push_back(emitScript);
      catalog.bindings.push_back({physim::ScriptOwnerKind::Emitter, emitterId, emitScript.id, true});
    }
  }

  std::string error;
  world.setScriptCatalog(catalog, error);
  physim::ScriptRuntime runtime;
  runtime.setWorld(&world);
  world.setScriptRuntime(&runtime);
  runtime.applyCatalog(catalog, error);
  runtime.setPermitted(!catalog.scripts.empty());

  const float dt = 1.0f / 320.0f;
  physim::ScriptStepClock clock;
  clock.dt = dt;
  clock.hz = 320.0f;
  for (int i = 0; i < 20; ++i) {
    clock.tick = static_cast<std::uint64_t>(i + 1);
    clock.time = static_cast<double>(i) * dt;
    runtime.beforeStep(clock);
    world.step(dt, 4);
    runtime.afterEvents(clock);
  }

  Sample sample;
  const int steps = 160;
  const int bodiesBegin = static_cast<int>(world.staticBodies().size());
  int topologyPublishes = 0;
  int spawned = 0;
  int removed = 0;
  const auto wallBegin = Clock::now();
  for (int i = 0; i < steps; ++i) {
    clock.tick = static_cast<std::uint64_t>(21 + i);
    clock.time = static_cast<double>(20 + i) * dt;
    const auto begin = Clock::now();
    runtime.beforeStep(clock);
    const auto afterScripts = Clock::now();
    const int beforeBodies = static_cast<int>(world.staticBodies().size());
    world.step(dt, 4);
    const int afterBodies = static_cast<int>(world.staticBodies().size());
    if (afterBodies > beforeBodies) {
      spawned += afterBodies - beforeBodies;
    } else if (afterBodies < beforeBodies) {
      removed += beforeBodies - afterBodies;
    }
    if (world.consumeTopologyChanged()) {
      topologyPublishes += 1;
    }
    const auto afterPhysics = Clock::now();
    runtime.afterEvents(clock);
    sample.stepMs.push_back(std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
    sample.scriptMs.push_back(std::chrono::duration<double, std::milli>(afterScripts - begin).count() +
                              std::chrono::duration<double, std::milli>(Clock::now() - afterPhysics).count());
    sample.physicsMs.push_back(std::chrono::duration<double, std::milli>(afterPhysics - afterScripts).count());
  }
  const double wall = std::chrono::duration<double>(Clock::now() - wallBegin).count();
  double sum = 0.0;
  double scriptSum = 0.0;
  double physicsSum = 0.0;
  for (double value : sample.stepMs) {
    sum += value;
  }
  for (double value : sample.scriptMs) {
    scriptSum += value;
  }
  for (double value : sample.physicsMs) {
    physicsSum += value;
  }
  const physim::ScriptRuntimeStats stats = runtime.stats();
  std::cout << "SCRIPT_BENCH name=" << name << " bodies=" << world.staticBodies().size() << " bindings=" << catalog.bindings.size()
            << " mean_ms=" << (sum / static_cast<double>(sample.stepMs.size())) << " p95_ms=" << percentile(sample.stepMs, 0.95)
            << " p99_ms=" << percentile(sample.stepMs, 0.99) << " script_mean_ms=" << (scriptSum / static_cast<double>(sample.scriptMs.size()))
            << " box2d_mean_ms=" << (physicsSum / static_cast<double>(sample.physicsMs.size()))
            << " achievedHz=" << (wall > 0.0 ? steps / wall : 0.0)
            << " compileCount=" << stats.compileCount << " compileMs=" << stats.compileMs << " dispatchCount=" << stats.dispatchCount
            << " dispatchMs=" << stats.dispatchMs << " memoryBytes=" << stats.memoryBytes << " droppedSteps=0 backlogSteps=0"
            << " bodiesBegin=" << bodiesBegin << " bodiesEnd=" << world.staticBodies().size() << " spawned=" << spawned
            << " removed=" << removed << " topologyPublishes=" << topologyPublishes << "\n";
}

}  // namespace

int main() {
  runCase("no-scripts", 500, 0, false, false, false);
  runCase("catalog-only", 500, 0, true, false, false);
  runCase("onstep-1", 500, 1, false, false, false);
  runCase("onstep-100", 500, 100, false, false, false);
  runCase("onstep-1000", 1000, 1000, false, false, false);
  runCase("event-only-1000", 1000, 1000, false, true, false);
  runCase("sensor-events", 200, 40, false, true, false);
  runCase("emission-ttl", 80, 1, false, false, true);
  runCase("emission-no-onemit", 80, 0, false, false, true);
  runCase("emission-onemit-100", 80, 0, false, false, true, true, 100.0f);
  runCase("emission-onemit-1000", 80, 0, false, false, true, true, 1000.0f);
  runCase("emission-onemit-5000", 5000, 0, false, false, true, true, 100.0f);
  runCase("few-scripts-5000", 5000, 4, false, false, false);
  return 0;
}
