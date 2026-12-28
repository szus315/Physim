#include "physim/physics_world.hpp"
#include "physim/scene_capture.hpp"
#include "physim/simulation.hpp"
#include "physim/snapshot.hpp"
#include "physim/types.hpp"

#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
#include <vector>

namespace {

int fail(const char* message) {
  std::cerr << "FAIL: " << message << "\n";
  return 1;
}

}  // namespace

int main() {
  using namespace physim;

  PhysicsWorld world;
  SimulationParams params;
  params.workerAuto = false;
  params.workerCount = 1;
  params.physicsHz = 320.0f;
  params.substeps = 4;
  params.gravity = 9.81f;
  params.ccd = true;
  world.create(params);

  const auto& bodies = world.staticBodies();
  int circles = 0;
  int boxes = 0;
  int polygons = 0;
  int dynamicCount = 0;
  int heavy = 0;
  for (const BodyStaticDesc& body : bodies) {
    if (body.kind != BodyKind::Dynamic) {
      continue;
    }
    dynamicCount += 1;
    if (body.heavy) {
      heavy += 1;
    }
    if (body.shape == ShapeKind::Circle) {
      circles += 1;
    } else if (body.shape == ShapeKind::Box) {
      boxes += 1;
    } else {
      polygons += 1;
    }
  }

  if (dynamicCount != kDemoDynamicCount) {
    return fail("dynamic body count");
  }
  if (circles != kDemoCircleCount || boxes != kDemoBoxCount || polygons != kDemoPolygonCount) {
    return fail("shape mix");
  }
  if (heavy < 4) {
    return fail("heavy bodies missing");
  }

  std::vector<BodyDynamicState> before;
  world.captureDynamicState(before);
  float startY = 0.0f;
  int dynamicSeen = 0;
  for (std::size_t i = 0; i < bodies.size(); ++i) {
    if (bodies[i].kind == BodyKind::Dynamic) {
      startY += before[i].y;
      dynamicSeen += 1;
    }
  }
  startY /= static_cast<float>(dynamicSeen);

  const float dt = 1.0f / 320.0f;
  for (int i = 0; i < 320; ++i) {
    world.step(dt, 4);
  }

  std::vector<BodyDynamicState> after;
  world.captureDynamicState(after);
  float endY = 0.0f;
  dynamicSeen = 0;
  for (std::size_t i = 0; i < bodies.size(); ++i) {
    if (bodies[i].kind == BodyKind::Dynamic) {
      endY += after[i].y;
      dynamicSeen += 1;
      if (!std::isfinite(after[i].x) || !std::isfinite(after[i].y) || !std::isfinite(after[i].angle)) {
        return fail("non-finite transform");
      }
    }
  }
  endY /= static_cast<float>(dynamicSeen);
  if (!(endY < startY - 0.2f)) {
    return fail("bodies did not fall under gravity");
  }

  // Grab a heavy body near the top of the spawn region.
  BodyDynamicState heavyState{};
  bool foundHeavy = false;
  for (std::size_t i = 0; i < bodies.size(); ++i) {
    if (bodies[i].heavy) {
      heavyState = after[i];
      foundHeavy = true;
      break;
    }
  }
  if (!foundHeavy) {
    return fail("heavy state");
  }
  if (!world.pointerDown(heavyState.x, heavyState.y)) {
    // After falling the body may have moved; query a few nearby samples from current state.
    bool grabbed = false;
    world.captureDynamicState(after);
    for (std::size_t i = 0; i < bodies.size(); ++i) {
      if (bodies[i].kind == BodyKind::Dynamic && world.pointerDown(after[i].x, after[i].y)) {
        grabbed = true;
        heavyState = after[i];
        break;
      }
    }
    if (!grabbed) {
      return fail("pointerDown missed all bodies");
    }
  }

  const float targetX = heavyState.x + 1.5f;
  const float targetY = heavyState.y + 1.0f;
  for (int i = 0; i < 80; ++i) {
    world.pointerMove(targetX, targetY);
    world.step(dt, 4);
  }
  const DragState drag = world.dragState();
  if (!drag.active) {
    return fail("drag inactive");
  }
  world.captureDynamicState(after);
  float grabbedX = 0.0f;
  float grabbedY = 0.0f;
  for (const BodyDynamicState& state : after) {
    if (state.id == drag.bodyId) {
      grabbedX = state.x;
      grabbedY = state.y;
    }
  }
  const float dist = std::hypot(grabbedX - heavyState.x, grabbedY - heavyState.y);
  if (!(dist > 0.05f)) {
    return fail("dragged body did not move");
  }
  world.pointerUp();
  if (world.dragState().active) {
    return fail("drag still active after pointerUp");
  }

  SceneCapture captured;
  world.captureScene(captured);
  if (captured.bodies.size() != bodies.size()) {
    return fail("scene capture body count");
  }
  std::vector<BodyKinematics> beforeLoad;
  world.captureKinematics(beforeLoad);
  if (!world.loadScene(captured)) {
    return fail("scene load");
  }
  std::vector<BodyKinematics> afterLoad;
  world.captureKinematics(afterLoad);
  if (afterLoad.size() != beforeLoad.size()) {
    return fail("scene load body count");
  }
  for (std::size_t i = 0; i < beforeLoad.size(); ++i) {
    if (afterLoad[i].id != beforeLoad[i].id) {
      return fail("scene load body id");
    }
    if (std::fabs(afterLoad[i].x - beforeLoad[i].x) > 1.0e-4f || std::fabs(afterLoad[i].y - beforeLoad[i].y) > 1.0e-4f ||
        std::fabs(afterLoad[i].angle - beforeLoad[i].angle) > 2.0e-3f) {
      return fail("scene load transform");
    }
    if (std::fabs(afterLoad[i].vx - beforeLoad[i].vx) > 1.0e-3f || std::fabs(afterLoad[i].vy - beforeLoad[i].vy) > 1.0e-3f ||
        std::fabs(afterLoad[i].omega - beforeLoad[i].omega) > 1.0e-3f) {
      return fail("scene load velocity");
    }
  }
  SceneCapture recaptured;
  world.captureScene(recaptured);
  if (recaptured.bodies.size() != captured.bodies.size()) {
    return fail("scene recapture body count");
  }
  for (std::size_t i = 0; i < captured.bodies.size(); ++i) {
    const SceneBodyRecord& a = captured.bodies[i];
    const SceneBodyRecord& b = recaptured.bodies[i];
    if (a.desc.id != b.desc.id || a.desc.shape != b.desc.shape || a.desc.kind != b.desc.kind) {
      return fail("scene recapture identity");
    }
    if (std::fabs(a.density - b.density) > 1.0e-4f || std::fabs(a.friction - b.friction) > 1.0e-4f ||
        std::fabs(a.restitution - b.restitution) > 1.0e-4f) {
      return fail("scene recapture material");
    }
    if (a.desc.shape == ShapeKind::Circle && std::fabs(a.desc.radius - b.desc.radius) > 1.0e-5f) {
      return fail("scene recapture circle radius");
    }
    if (a.desc.shape == ShapeKind::Box &&
        (std::fabs(a.desc.halfWidth - b.desc.halfWidth) > 1.0e-5f || std::fabs(a.desc.halfHeight - b.desc.halfHeight) > 1.0e-5f)) {
      return fail("scene recapture box size");
    }
  }

  world.loadEmptyScene();
  SceneBodyRecord spawnedCircle;
  spawnedCircle.desc.shape = ShapeKind::Circle;
  spawnedCircle.desc.kind = BodyKind::Dynamic;
  spawnedCircle.desc.radius = 0.4f;
  spawnedCircle.x = 1.0f;
  spawnedCircle.y = 2.0f;
  const std::uint32_t circleId = world.spawnBody(spawnedCircle);
  SceneBodyRecord spawnedBox;
  spawnedBox.desc.shape = ShapeKind::Box;
  spawnedBox.desc.kind = BodyKind::Static;
  spawnedBox.desc.halfWidth = 0.8f;
  spawnedBox.desc.halfHeight = 0.3f;
  spawnedBox.x = -1.5f;
  spawnedBox.y = 0.5f;
  spawnedBox.angle = 0.4f;
  const std::uint32_t boxId = world.spawnBody(spawnedBox);
  if (circleId == 0 || boxId == 0 || world.staticBodies().size() != 2) {
    return fail("spawn body");
  }
  if (!world.setBodyTransform(circleId, 1.25f, 2.5f, 0.3f)) {
    return fail("move spawned body");
  }
  if (!world.setBodyKind(boxId, BodyKind::Dynamic)) {
    return fail("change body kind");
  }
  SceneCapture edited;
  world.captureScene(edited);
  if (edited.bodies.size() != 2) {
    return fail("edited capture count");
  }
  const SceneBodyRecord* capturedCircle = nullptr;
  const SceneBodyRecord* capturedBox = nullptr;
  for (const SceneBodyRecord& body : edited.bodies) {
    if (body.desc.id == circleId) {
      capturedCircle = &body;
    }
    if (body.desc.id == boxId) {
      capturedBox = &body;
    }
  }
  if (!capturedCircle || std::fabs(capturedCircle->x - 1.25f) > 1.0e-4f || std::fabs(capturedCircle->y - 2.5f) > 1.0e-4f ||
      std::fabs(capturedCircle->angle - 0.3f) > 2.0e-3f) {
    return fail("edited circle transform");
  }
  if (!capturedBox || capturedBox->desc.kind != BodyKind::Dynamic) {
    return fail("edited box kind");
  }
  if (!world.destroyBody(circleId) || world.staticBodies().size() != 1) {
    return fail("destroy body");
  }
  if (!world.setBodyMaterial(boxId, 2.5f, 0.2f, 0.1f)) {
    return fail("set material");
  }
  if (!world.setBodyAppearance(boxId, {10, 20, 30}, false, "box")) {
    return fail("set appearance");
  }
  SceneCapture materialCapture;
  world.captureScene(materialCapture);
  if (materialCapture.bodies.size() != 1 || std::fabs(materialCapture.bodies[0].density - 2.5f) > 1.0e-4f ||
      std::fabs(materialCapture.bodies[0].friction - 0.2f) > 1.0e-4f || materialCapture.bodies[0].desc.showBorder ||
      materialCapture.bodies[0].desc.text != "box" || materialCapture.bodies[0].desc.color.r != 10) {
    return fail("material capture");
  }
  const float area = materialCapture.bodies[0].desc.halfWidth * materialCapture.bodies[0].desc.halfHeight * 4.0f;
  if (!(materialCapture.bodies[0].mass > 0.0f) || std::fabs(materialCapture.bodies[0].mass - 2.5f * area) > 1.0e-3f) {
    return fail("density mass relation");
  }

  world.destroy();

  Simulation sim;
  sim.start();
  std::this_thread::sleep_for(std::chrono::milliseconds(250));
  const auto bytes = sim.copySnapshotBytes();
  if (bytes.size() < sizeof(SnapshotHeader)) {
    sim.stop();
    return fail("snapshot too small");
  }
  const auto* header = reinterpret_cast<const SnapshotHeader*>(bytes.data());
  if (header->magic != kSnapshotMagic || header->version != kSnapshotVersion || header->bodyCount == 0) {
    sim.stop();
    return fail("snapshot header");
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const Snapshot beforeReset = sim.copySnapshot();
  sim.resetScene();
  std::this_thread::sleep_for(std::chrono::milliseconds(350));
  const Snapshot afterReset = sim.copySnapshot();
  if (!(afterReset.header.simTime + 0.05 < beforeReset.header.simTime) && afterReset.header.simTime > 0.8) {
    sim.stop();
    return fail("simTime was not reset with the scene");
  }
  if (afterReset.header.droppedSteps > 0) {
    sim.stop();
    return fail("droppedSteps accumulated immediately after scene reset");
  }
  const auto staticBytes = sim.copyStaticBytes();
  if (staticBytes.size() < sizeof(StaticHeader)) {
    sim.stop();
    return fail("static scene missing");
  }
  sim.setPaused(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  sim.requestSingleStep();
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  sim.newEmptyScene();
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  SceneBodyRecord liveCircle;
  liveCircle.desc.shape = ShapeKind::Circle;
  liveCircle.desc.kind = BodyKind::Dynamic;
  liveCircle.desc.radius = 0.35f;
  liveCircle.x = 0.0f;
  liveCircle.y = 3.0f;
  const std::uint32_t liveId = sim.spawnBody(liveCircle);
  if (liveId == 0) {
    sim.stop();
    return fail("simulation spawn");
  }
  if (!sim.setBodyTransform(liveId, 0.5f, 3.2f, 0.2f) || !sim.setBodyKind(liveId, BodyKind::Static)) {
    sim.stop();
    return fail("simulation edit");
  }
  const SceneCapture liveCapture = sim.captureScene();
  if (liveCapture.bodies.size() != 1 || liveCapture.bodies[0].desc.kind != BodyKind::Static ||
      std::fabs(liveCapture.bodies[0].x - 0.5f) > 1.0e-3f) {
    sim.stop();
    return fail("simulation capture after edit");
  }
  if (!sim.destroyBody(liveId) || !sim.captureScene().bodies.empty()) {
    sim.stop();
    return fail("simulation destroy");
  }

  const std::uint32_t keepId = sim.spawnBody(liveCircle);
  if (keepId == 0) {
    sim.stop();
    return fail("transaction spawn");
  }
  SceneCapture valid = sim.captureScene();
  SceneCapture invalid = valid;
  invalid.bodies[0].density = -1.0f;
  if (sim.loadScene(invalid) || sim.captureScene().bodies.size() != 1 || sim.captureScene().bodies[0].desc.id != keepId) {
    sim.stop();
    return fail("invalid load mutated the live scene");
  }
  invalid = valid;
  invalid.bodies[0].desc.shape = ShapeKind::Polygon;
  invalid.bodies[0].desc.vertices = {{0.0f, 0.0f}, {1.0f, 0.0f}, {2.0f, 0.0f}};
  if (sim.loadScene(invalid) || sim.captureScene().bodies.size() != 1) {
    sim.stop();
    return fail("degenerate polygon load mutated the live scene");
  }
  invalid = valid;
  invalid.bodies[0].x = static_cast<float>(1.0e40);
  if (std::isfinite(invalid.bodies[0].x) || sim.loadScene(invalid) || sim.captureScene().bodies[0].desc.id != keepId) {
    sim.stop();
    return fail("non-finite load mutated the live scene");
  }
  sim.stop();
  const SceneCapture afterStop = sim.captureScene();
  if (afterStop.bodies.size() != 1 || afterStop.bodies[0].desc.id != keepId) {
    return fail("capture after stop lost the last scene");
  }

  std::cout << "physim_core_test ok: " << dynamicCount << " dynamic bodies, contacts=" << header->contactCount
            << ", workers_auto=" << hardwareWorkerHint() << "\n";
  return 0;
}
