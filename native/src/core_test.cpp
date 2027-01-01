#include "physim/joint.hpp"
#include "physim/physics_world.hpp"
#include "physim/polygon_geometry.hpp"
#include "physim/scene_capture.hpp"
#include "physim/script_runtime.hpp"
#include "physim/script_types.hpp"
#include "physim/simulation.hpp"
#include "physim/snapshot.hpp"
#include "physim/types.hpp"
#include "physics_world_impl.hpp"

#include <box2d/id.h>
#include <unordered_map>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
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
      if (!std::isfinite(after[i].x) || !std::isfinite(after[i].y) || !std::isfinite(after[i].angle) || !std::isfinite(after[i].vx) ||
          !std::isfinite(after[i].vy) || !std::isfinite(after[i].omega)) {
        return fail("non-finite transform");
      }
    }
  }
  endY /= static_cast<float>(dynamicSeen);
  if (!(endY < startY - 0.2f)) {
    return fail("bodies did not fall under gravity");
  }
  std::vector<BodyKinematics> fallen;
  world.captureKinematics(fallen);
  bool sawFallSpeed = false;
  for (std::size_t i = 0; i < bodies.size(); ++i) {
    if (bodies[i].kind != BodyKind::Dynamic) {
      continue;
    }
    if (std::fabs(after[i].vx - fallen[i].vx) > 1.0e-4f || std::fabs(after[i].vy - fallen[i].vy) > 1.0e-4f ||
        std::fabs(after[i].omega - fallen[i].omega) > 1.0e-4f) {
      return fail("dynamic snapshot velocity mismatch");
    }
    if (after[i].vy < -0.5f) {
      sawFallSpeed = true;
    }
  }
  if (!sawFallSpeed) {
    return fail("falling bodies have no snapshot velocity");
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
  MaterialPatch material;
  material.hasDensity = true;
  material.density = 2.5f;
  material.hasFriction = true;
  material.friction = 0.2f;
  material.hasRestitution = true;
  material.restitution = 0.1f;
  bool materialChanged = false;
  if (!world.setBodyMaterial(boxId, material, materialChanged) || !materialChanged) {
    return fail("set material");
  }
  AppearancePatch appearance;
  appearance.hasColor = true;
  appearance.color = {10, 20, 30};
  appearance.hasShowBorder = true;
  appearance.showBorder = false;
  appearance.hasText = true;
  appearance.text = "box";
  bool appearanceChanged = false;
  if (!world.setBodyAppearance(boxId, appearance, appearanceChanged) || !appearanceChanged) {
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
  if (bytes.size() != sizeof(SnapshotHeader) + static_cast<std::size_t>(header->bodyCount) * sizeof(SnapshotBody)) {
    sim.stop();
    return fail("snapshot body size");
  }
  const Snapshot published = sim.copySnapshot();
  if (published.bodies.empty() || !std::isfinite(published.bodies[0].vy)) {
    sim.stop();
    return fail("snapshot velocity missing");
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
  if (!invalid.bodies[0].figures.empty()) {
    invalid.bodies[0].figures[0].shape = ShapeKind::Polygon;
    invalid.bodies[0].figures[0].vertices = invalid.bodies[0].desc.vertices;
  }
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

  Simulation stage2;
  stage2.start();
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  stage2.newEmptyScene();
  stage2.setPaused(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  const std::uint32_t stage2Keep = stage2.spawnBody(liveCircle);
  if (stage2Keep == 0) {
    stage2.stop();
    return fail("stage2 spawn");
  }

  const auto consistent = stage2.copyFrame(0);
  if (!consistent.hasStatic || consistent.snapshotBytes.size() < sizeof(SnapshotHeader) ||
      consistent.staticBytes.size() < sizeof(StaticHeader)) {
    stage2.stop();
    return fail("frame copy missing");
  }
  const auto* snapHeader = reinterpret_cast<const SnapshotHeader*>(consistent.snapshotBytes.data());
  const auto* staticHeader = reinterpret_cast<const StaticHeader*>(consistent.staticBytes.data());
  if (snapHeader->staticGeneration != staticHeader->generation) {
    stage2.stop();
    return fail("frame static/snapshot generation mismatch");
  }
  const auto unchangedFrame = stage2.copyFrame(snapHeader->staticGeneration);
  if (unchangedFrame.hasStatic) {
    stage2.stop();
    return fail("unchanged generation resent static scene");
  }
  for (int i = 0; i < 16; ++i) {
    const std::uint32_t rapidId = stage2.spawnBody(liveCircle);
    if (rapidId == 0) {
      stage2.stop();
      return fail("rapid generation spawn");
    }
    const auto spawnedFrame = stage2.copyFrame(0);
    if (!spawnedFrame.hasStatic || spawnedFrame.snapshotBytes.size() < sizeof(SnapshotHeader) ||
        spawnedFrame.staticBytes.size() < sizeof(StaticHeader)) {
      stage2.stop();
      return fail("rapid generation frame missing");
    }
    const auto* spawnedSnap = reinterpret_cast<const SnapshotHeader*>(spawnedFrame.snapshotBytes.data());
    const auto* spawnedStatic = reinterpret_cast<const StaticHeader*>(spawnedFrame.staticBytes.data());
    if (spawnedSnap->staticGeneration != spawnedStatic->generation) {
      stage2.stop();
      return fail("rapid generation mismatch");
    }
    if (!stage2.destroyBody(rapidId)) {
      stage2.stop();
      return fail("rapid generation destroy");
    }
    const auto destroyedFrame = stage2.copyFrame(0);
    const auto* destroyedSnap = reinterpret_cast<const SnapshotHeader*>(destroyedFrame.snapshotBytes.data());
    const auto* destroyedStatic = reinterpret_cast<const StaticHeader*>(destroyedFrame.staticBytes.data());
    if (!destroyedFrame.hasStatic || destroyedSnap->staticGeneration != destroyedStatic->generation) {
      stage2.stop();
      return fail("rapid destroy generation mismatch");
    }
  }

  const std::uint32_t reuseA = stage2.spawnBody(liveCircle);
  if (reuseA == 0 || !stage2.destroyBody(reuseA)) {
    stage2.stop();
    return fail("id reuse setup");
  }
  const std::uint32_t reuseB = stage2.spawnBody(liveCircle);
  if (reuseB <= reuseA) {
    stage2.stop();
    return fail("destroyed body id was reused");
  }

  SceneCapture loadedIds = stage2.captureScene();
  std::uint32_t maxLoaded = 0;
  for (const SceneBodyRecord& body : loadedIds.bodies) {
    maxLoaded = std::max(maxLoaded, body.desc.id);
  }
  if (!stage2.loadScene(loadedIds)) {
    stage2.stop();
    return fail("reload for next id");
  }
  const std::uint32_t afterLoadId = stage2.spawnBody(liveCircle);
  if (afterLoadId != maxLoaded + 1) {
    stage2.stop();
    return fail("next id after load");
  }

  const std::uint32_t staleEpoch = stage2.sceneEpoch();
  SceneCapture replacement = stage2.captureScene();
  if (replacement.bodies.empty()) {
    stage2.stop();
    return fail("replacement capture");
  }
  replacement.bodies[0].x = 4.0f;
  if (!stage2.loadScene(replacement)) {
    stage2.stop();
    return fail("replacement load");
  }
  MaterialPatch stalePatch;
  stalePatch.hasDensity = true;
  stalePatch.density = 9.0f;
  if (stage2.setBodyMaterial(replacement.bodies[0].desc.id, stalePatch, staleEpoch)) {
    stage2.stop();
    return fail("stale epoch command applied");
  }
  if (std::fabs(stage2.captureScene().bodies[0].density - 9.0f) < 1.0e-4f) {
    stage2.stop();
    return fail("stale epoch mutated new scene");
  }

  const std::uint32_t patchId = replacement.bodies[0].desc.id;
  MaterialPatch densityOnly;
  densityOnly.hasDensity = true;
  densityOnly.density = 2.2f;
  MaterialPatch frictionOnly;
  frictionOnly.hasFriction = true;
  frictionOnly.friction = 0.55f;
  MaterialPatch restitutionOnly;
  restitutionOnly.hasRestitution = true;
  restitutionOnly.restitution = 0.33f;
  if (!stage2.setBodyMaterial(patchId, densityOnly) || !stage2.setBodyMaterial(patchId, frictionOnly) ||
      !stage2.setBodyMaterial(patchId, restitutionOnly)) {
    stage2.stop();
    return fail("partial material patch");
  }
  const SceneCapture patched = stage2.captureScene();
  const SceneBodyRecord* patchedBody = nullptr;
  for (const SceneBodyRecord& body : patched.bodies) {
    if (body.desc.id == patchId) {
      patchedBody = &body;
    }
  }
  if (!patchedBody || std::fabs(patchedBody->density - 2.2f) > 1.0e-4f || std::fabs(patchedBody->friction - 0.55f) > 1.0e-4f ||
      std::fabs(patchedBody->restitution - 0.33f) > 1.0e-4f) {
    stage2.stop();
    return fail("partial material lost neighboring fields");
  }
  AppearancePatch colorOnly;
  colorOnly.hasColor = true;
  colorOnly.color = {1, 2, 3};
  AppearancePatch borderOnly;
  borderOnly.hasShowBorder = true;
  borderOnly.showBorder = false;
  AppearancePatch textOnly;
  textOnly.hasText = true;
  textOnly.text = "patch";
  if (!stage2.setBodyAppearance(patchId, colorOnly) || !stage2.setBodyAppearance(patchId, borderOnly) ||
      !stage2.setBodyAppearance(patchId, textOnly)) {
    stage2.stop();
    return fail("partial appearance patch");
  }
  const SceneCapture appeared = stage2.captureScene();
  const SceneBodyRecord* appearedBody = nullptr;
  for (const SceneBodyRecord& body : appeared.bodies) {
    if (body.desc.id == patchId) {
      appearedBody = &body;
    }
  }
  if (!appearedBody || appearedBody->desc.color.r != 1 || appearedBody->desc.showBorder || appearedBody->desc.text != "patch") {
    stage2.stop();
    return fail("partial appearance lost neighboring fields");
  }
  const std::uint32_t generationBeforeNoop = stage2.staticGeneration();
  if (!stage2.setBodyMaterial(patchId, densityOnly) || stage2.staticGeneration() != generationBeforeNoop) {
    stage2.stop();
    return fail("noop material published static scene");
  }
  MaterialPatch liveDensity;
  liveDensity.hasDensity = true;
  liveDensity.density = 3.4f;
  const std::uint32_t generationBeforeLive = stage2.staticGeneration();
  if (!stage2.setBodyMaterial(patchId, liveDensity)) {
    stage2.stop();
    return fail("live material patch");
  }
  const SceneCapture afterLive = stage2.captureScene();
  const SceneBodyRecord* liveBody = nullptr;
  for (const SceneBodyRecord& body : afterLive.bodies) {
    if (body.desc.id == patchId) {
      liveBody = &body;
    }
  }
  if (!liveBody || std::fabs(liveBody->density - 3.4f) > 1.0e-4f || stage2.staticGeneration() != generationBeforeLive) {
    stage2.stop();
    return fail("material change rebuilt static generation");
  }
  const auto statsBeforeBurst = stage2.commandStats();
  for (int i = 0; i < 24; ++i) {
    MaterialPatch burst;
    burst.hasDensity = true;
    burst.density = 1.0f + 0.05f * static_cast<float>(i);
    if (!stage2.setBodyMaterial(patchId, burst)) {
      stage2.stop();
      return fail("burst material");
    }
  }
  const SceneCapture afterBurst = stage2.captureScene();
  const SceneBodyRecord* burstBody = nullptr;
  for (const SceneBodyRecord& body : afterBurst.bodies) {
    if (body.desc.id == patchId) {
      burstBody = &body;
    }
  }
  const auto statsAfterBurst = stage2.commandStats();
  if (!burstBody || std::fabs(burstBody->density - (1.0f + 0.05f * 23.0f)) > 1.0e-4f) {
    stage2.stop();
    return fail("burst lost final density");
  }
  if (statsAfterBurst.maxQueueSize > statsBeforeBurst.maxQueueSize + 8 && statsAfterBurst.coalesced == statsBeforeBurst.coalesced) {
    stage2.stop();
    return fail("burst commands were not coalesced");
  }
  MaterialPatch pendingDensity;
  pendingDensity.hasDensity = true;
  pendingDensity.density = 4.1f;
  if (!stage2.setBodyMaterial(patchId, pendingDensity) || !stage2.destroyBody(patchId)) {
    stage2.stop();
    return fail("destroy during pending update");
  }
  for (const SceneBodyRecord& body : stage2.captureScene().bodies) {
    if (body.desc.id == patchId) {
      stage2.stop();
      return fail("destroyed body survived pending update");
    }
  }

  stage2.setPaused(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(80));
  const std::uint64_t pausedSequence = stage2.copySnapshot().header.sequence;
  std::this_thread::sleep_for(std::chrono::milliseconds(320));
  const std::uint64_t laterSequence = stage2.copySnapshot().header.sequence;
  if (laterSequence < pausedSequence || laterSequence - pausedSequence > 4) {
    stage2.stop();
    return fail("paused simulation republished unchanged snapshots");
  }
  const std::uint32_t idleId = stage2.captureScene().bodies[0].desc.id;
  if (!stage2.setBodyTransform(idleId, 1.75f, 2.25f, 0.15f)) {
    stage2.stop();
    return fail("paused transform");
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(80));
  const SceneCapture moved = stage2.captureScene();
  const SceneBodyRecord* movedBody = nullptr;
  for (const SceneBodyRecord& body : moved.bodies) {
    if (body.desc.id == idleId) {
      movedBody = &body;
    }
  }
  if (!movedBody || std::fabs(movedBody->x - 1.75f) > 1.0e-4f || stage2.copySnapshot().header.sequence <= laterSequence) {
    stage2.stop();
    return fail("paused editor command was delayed or unpublished");
  }

  stage2.stop();

  PhysicsWorld empty;
  empty.createEmpty(params);
  empty.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
  empty.loadEmptyScene();
  const SceneBounds sized = empty.bounds();
  if (std::fabs(sized.minX + 20.0f) > 1.0e-5f || std::fabs(sized.maxX - 20.0f) > 1.0e-5f || std::fabs(sized.minY) > 1.0e-5f ||
      std::fabs(sized.maxY - 20.0f) > 1.0e-5f) {
    return fail("world origin or size");
  }
  if (!empty.staticBodies().empty() || empty.nextBodyId() != 1) {
    return fail("walls leaked into user bodies");
  }
  SceneCapture sizedCapture;
  empty.captureScene(sizedCapture);
  if (!sizedCapture.walls.left || !sizedCapture.walls.right || !sizedCapture.walls.bottom || !sizedCapture.walls.top ||
      !sizedCapture.bodies.empty()) {
    return fail("world capture walls");
  }

  auto dropCircle = [](PhysicsWorld& world, float x, float y, float vx, float vy) {
    SceneBodyRecord circle;
    circle.desc.shape = ShapeKind::Circle;
    circle.desc.kind = BodyKind::Dynamic;
    circle.desc.radius = 0.4f;
    circle.x = x;
    circle.y = y;
    circle.vx = vx;
    circle.vy = vy;
    return world.spawnBody(circle);
  };
  auto poseOf = [](PhysicsWorld& world, std::uint32_t id, float& x, float& y) {
    std::vector<BodyDynamicState> states;
    world.captureDynamicState(states);
    for (const BodyDynamicState& state : states) {
      if (state.id == id) {
        x = state.x;
        y = state.y;
        return true;
      }
    }
    return false;
  };
  auto stepFor = [](PhysicsWorld& world, int steps) {
    for (int i = 0; i < steps; ++i) {
      world.step(1.0f / 320.0f, 4);
    }
  };

  const std::uint32_t floorId = dropCircle(empty, 0.0f, 2.0f, 0.0f, 0.0f);
  if (floorId == 0) {
    return fail("floor spawn");
  }
  stepFor(empty, 320 * 3);
  float floorX = 0.0f;
  float floorY = 0.0f;
  if (!poseOf(empty, floorId, floorX, floorY) || floorY < 0.35f || floorY > 0.55f) {
    return fail("bottom wall did not hold the body");
  }

  empty.destroyBody(floorId);
  const std::uint32_t leftId = dropCircle(empty, -18.5f, 2.0f, -12.0f, 0.0f);
  stepFor(empty, 320 * 2);
  float leftX = 0.0f;
  float leftY = 0.0f;
  if (leftId == 0 || !poseOf(empty, leftId, leftX, leftY) || leftX < -19.7f) {
    return fail("left wall did not hold the body");
  }
  empty.destroyBody(leftId);
  const std::uint32_t rightId = dropCircle(empty, 18.5f, 2.0f, 12.0f, 0.0f);
  stepFor(empty, 320 * 2);
  float rightX = 0.0f;
  float rightY = 0.0f;
  if (rightId == 0 || !poseOf(empty, rightId, rightX, rightY) || rightX > 19.7f) {
    return fail("right wall did not hold the body");
  }
  empty.destroyBody(rightId);
  empty.setGravity(0.0f);
  const std::uint32_t topId = dropCircle(empty, 0.0f, 18.5f, 0.0f, 12.0f);
  stepFor(empty, 320 * 2);
  float topX = 0.0f;
  float topY = 0.0f;
  if (topId == 0 || !poseOf(empty, topId, topX, topY) || topY > 19.7f) {
    return fail("top wall did not hold the body");
  }

  PhysicsWorld openWorld;
  openWorld.createEmpty(params);
  SceneWalls openWalls = allWallsEnabled();
  openWalls.bottom = false;
  openWalls.left = false;
  openWalls.right = false;
  openWalls.top = false;
  openWorld.configureWorld(boundsFromWorldSize(40.0f, 20.0f), openWalls);
  openWorld.loadEmptyScene();
  const std::uint32_t fallId = dropCircle(openWorld, 0.0f, 1.0f, 0.0f, 0.0f);
  stepFor(openWorld, 320 * 2);
  float fallX = 0.0f;
  float fallY = 0.0f;
  if (fallId == 0 || !poseOf(openWorld, fallId, fallX, fallY) || fallY > -1.0f) {
    return fail("disabled bottom wall blocked the body");
  }
  openWorld.destroyBody(fallId);
  const std::uint32_t escapeLeft = dropCircle(openWorld, -19.2f, 2.0f, -8.0f, 0.0f);
  openWorld.setGravity(0.0f);
  stepFor(openWorld, 320);
  float escapeX = 0.0f;
  float escapeY = 0.0f;
  if (escapeLeft == 0 || !poseOf(openWorld, escapeLeft, escapeX, escapeY) || escapeX > -20.2f) {
    return fail("disabled left wall blocked the body");
  }

  SceneCapture legacy;
  legacy.bounds = {-16.0f, -2.0f, 16.0f, 16.0f};
  legacy.params = params;
  PhysicsWorld compat;
  compat.createEmpty(params);
  if (!compat.loadScene(legacy) || compat.walls().left || compat.walls().right || compat.walls().bottom || compat.walls().top) {
    return fail("legacy scene gained physical walls");
  }
  if (!compat.loadScene(sizedCapture) || !compat.walls().bottom || compat.staticBodies().size() != sizedCapture.bodies.size()) {
    return fail("world reload duplicated or lost walls");
  }

  Simulation worldSim;
  worldSim.start();
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  SceneWalls resetWalls = allWallsEnabled();
  resetWalls.top = false;
  worldSim.newEmptyScene(30.0f, 12.0f, resetWalls);
  worldSim.setPaused(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  const SceneCapture created = worldSim.captureScene();
  if (std::fabs(created.bounds.minX + 15.0f) > 1.0e-4f || std::fabs(created.bounds.maxY - 12.0f) > 1.0e-4f || created.walls.top ||
      !created.walls.bottom || !created.bodies.empty()) {
    worldSim.stop();
    return fail("new world config");
  }
  const auto worldBytes = worldSim.copySnapshotBytes();
  const auto* worldHeader = reinterpret_cast<const SnapshotHeader*>(worldBytes.data());
  if (!worldHeader || worldHeader->bodyCount != 0 || (worldHeader->flags & 8u) != 0 || (worldHeader->flags & 4u) == 0) {
    worldSim.stop();
    return fail("snapshot wall flags or body count");
  }
  worldSim.resetScene();
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  const SceneCapture resetCapture = worldSim.captureScene();
  if (std::fabs(resetCapture.bounds.maxX - 15.0f) > 1.0e-4f || resetCapture.walls.top || !resetCapture.walls.left) {
    worldSim.stop();
    return fail("reset lost world config");
  }
  worldSim.stop();

  PhysicsWorld jointsWorld;
  params.workerAuto = false;
  params.workerCount = 1;
  jointsWorld.createEmpty(params);
  jointsWorld.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
  SceneBodyRecord pivot;
  pivot.desc.id = 1;
  pivot.desc.shape = ShapeKind::Box;
  pivot.desc.kind = BodyKind::Static;
  pivot.desc.halfWidth = 0.25f;
  pivot.desc.halfHeight = 0.25f;
  pivot.x = 0.0f;
  pivot.y = 8.0f;
  pivot.density = 1.0f;
  SceneBodyRecord bob = pivot;
  bob.desc.id = 2;
  bob.desc.kind = BodyKind::Dynamic;
  bob.desc.shape = ShapeKind::Circle;
  bob.desc.radius = 0.35f;
  bob.x = 1.6f;
  bob.y = 8.0f;
  if (jointsWorld.spawnBody(pivot) != 1 || jointsWorld.spawnBody(bob) != 2) {
    return fail("joint pendulum spawn");
  }
  JointCreateDesc hinge;
  hinge.kind = JointKind::Revolute;
  hinge.bodyA = 1;
  hinge.bodyB = 2;
  hinge.anchorAx = 0.0f;
  hinge.anchorAy = 8.0f;
  hinge.anchorBx = 0.0f;
  hinge.anchorBy = 8.0f;
  const std::uint32_t hingeId = jointsWorld.createJoint(hinge);
  if (hingeId == 0) {
    return fail("revolute create");
  }
  {
    SceneCapture justCreated;
    jointsWorld.captureScene(justCreated);
    if (justCreated.joints.size() != 1 || std::fabs(justCreated.joints.front().motorSpeed - kDefaultRevoluteMotorSpeed) > 1.0e-5f ||
        justCreated.joints.front().enableMotor) {
      return fail("new hinge default speed");
    }
  }
  for (int i = 0; i < 240; ++i) {
    jointsWorld.step(1.0f / 320.0f, 4);
  }
  SceneCapture pendulum;
  jointsWorld.captureScene(pendulum);
  if (pendulum.joints.size() != 1 || pendulum.bodies.size() != 2) {
    return fail("pendulum capture");
  }
  const SceneBodyRecord* swinging = nullptr;
  for (const SceneBodyRecord& body : pendulum.bodies) {
    if (body.desc.id == 2) {
      swinging = &body;
    }
  }
  if (!swinging || !std::isfinite(swinging->x) || !std::isfinite(swinging->y) || swinging->y > 7.6f) {
    return fail("pendulum did not swing");
  }
  const float hingeDist = std::hypot(swinging->x - 0.0f, swinging->y - 8.0f);
  if (std::fabs(hingeDist - 1.6f) > 0.25f) {
    return fail("pendulum left the hinge");
  }

  JointPatch motor;
  motor.hasEnableMotor = true;
  motor.enableMotor = true;
  motor.hasMotorSpeed = true;
  motor.motorSpeed = 8.0f;
  motor.hasMaxMotorForce = true;
  motor.maxMotorForce = 200.0f;
  bool motorChanged = false;
  if (!jointsWorld.setJointProperties(hingeId, motor, motorChanged) || !motorChanged) {
    return fail("revolute motor patch");
  }
  for (int i = 0; i < 160; ++i) {
    jointsWorld.step(1.0f / 320.0f, 4);
  }
  jointsWorld.captureScene(pendulum);
  swinging = nullptr;
  for (const SceneBodyRecord& body : pendulum.bodies) {
    if (body.desc.id == 2) {
      swinging = &body;
    }
  }
  if (!swinging || std::fabs(swinging->omega) < 0.4f) {
    return fail("revolute motor did not spin");
  }

  JointPatch limits;
  limits.hasEnableMotor = true;
  limits.enableMotor = false;
  limits.hasEnableLimit = true;
  limits.enableLimit = true;
  limits.hasLowerLimit = true;
  limits.lowerLimit = -0.2f;
  limits.hasUpperLimit = true;
  limits.upperLimit = 0.2f;
  bool limitChanged = false;
  if (!jointsWorld.setJointProperties(hingeId, limits, limitChanged)) {
    return fail("revolute limit patch");
  }
  jointsWorld.setLinearVelocity(2, 0.0f, 0.0f);
  for (int i = 0; i < 200; ++i) {
    jointsWorld.step(1.0f / 320.0f, 4);
  }
  jointsWorld.captureScene(pendulum);
  swinging = nullptr;
  const SceneBodyRecord* pivotBody = nullptr;
  for (const SceneBodyRecord& body : pendulum.bodies) {
    if (body.desc.id == 2) {
      swinging = &body;
    }
    if (body.desc.id == 1) {
      pivotBody = &body;
    }
  }
  if (!swinging || !pivotBody) {
    return fail("limit bodies missing");
  }
  const float relative = swinging->angle - pivotBody->angle;
  if (relative < -0.35f || relative > 0.35f) {
    return fail("revolute limit exceeded");
  }

  SceneBodyRecord weldA = pivot;
  weldA.desc.id = 3;
  weldA.desc.kind = BodyKind::Dynamic;
  weldA.x = -4.0f;
  weldA.y = 4.0f;
  SceneBodyRecord weldB = weldA;
  weldB.desc.id = 4;
  weldB.x = -2.8f;
  weldB.y = 4.0f;
  if (jointsWorld.spawnBody(weldA) != 3 || jointsWorld.spawnBody(weldB) != 4) {
    return fail("weld spawn");
  }
  JointCreateDesc weld;
  weld.kind = JointKind::Weld;
  weld.bodyA = 3;
  weld.bodyB = 4;
  weld.anchorAx = -3.4f;
  weld.anchorAy = 4.0f;
  weld.anchorBx = -3.4f;
  weld.anchorBy = 4.0f;
  if (jointsWorld.createJoint(weld) == 0) {
    return fail("weld create");
  }
  for (int i = 0; i < 180; ++i) {
    jointsWorld.step(1.0f / 320.0f, 4);
  }
  jointsWorld.captureScene(pendulum);
  const SceneBodyRecord* wa = nullptr;
  const SceneBodyRecord* wb = nullptr;
  for (const SceneBodyRecord& body : pendulum.bodies) {
    if (body.desc.id == 3) {
      wa = &body;
    }
    if (body.desc.id == 4) {
      wb = &body;
    }
  }
  if (!wa || !wb || std::hypot(wb->x - wa->x, wb->y - wa->y) > 1.5f || std::fabs(wb->angle - wa->angle) > 0.25f) {
    return fail("weld did not hold relative pose");
  }

  SceneBodyRecord springA = pivot;
  springA.desc.id = 5;
  springA.desc.kind = BodyKind::Static;
  springA.x = 4.0f;
  springA.y = 6.0f;
  SceneBodyRecord springB = springA;
  springB.desc.id = 6;
  springB.desc.kind = BodyKind::Dynamic;
  springB.y = 4.2f;
  if (jointsWorld.spawnBody(springA) != 5 || jointsWorld.spawnBody(springB) != 6) {
    return fail("spring spawn");
  }
  JointCreateDesc spring;
  spring.kind = JointKind::Distance;
  spring.bodyA = 5;
  spring.bodyB = 6;
  spring.anchorAx = 4.0f;
  spring.anchorAy = 6.0f;
  spring.anchorBx = 4.0f;
  spring.anchorBy = 4.2f;
  const std::uint32_t springId = jointsWorld.createJoint(spring);
  if (springId == 0) {
    return fail("distance create");
  }
  JointPatch stiff;
  stiff.hasHertz = true;
  stiff.hertz = 3.0f;
  stiff.hasDampingRatio = true;
  stiff.dampingRatio = 0.12f;
  stiff.hasRestLength = true;
  stiff.restLength = 1.1f;
  bool springChanged = false;
  jointsWorld.setJointProperties(springId, stiff, springChanged);
  float minY = 10.0f;
  float maxY = -10.0f;
  for (int i = 0; i < 280; ++i) {
    jointsWorld.step(1.0f / 320.0f, 4);
    jointsWorld.captureScene(pendulum);
    for (const SceneBodyRecord& body : pendulum.bodies) {
      if (body.desc.id == 6) {
        minY = std::min(minY, body.y);
        maxY = std::max(maxY, body.y);
      }
    }
  }
  if (!(maxY - minY > 0.15f)) {
    return fail("spring did not oscillate");
  }

  SceneBodyRecord rail = pivot;
  rail.desc.id = 7;
  rail.x = -8.0f;
  rail.y = 2.0f;
  rail.desc.halfWidth = 1.2f;
  SceneBodyRecord slider = rail;
  slider.desc.id = 8;
  slider.desc.kind = BodyKind::Dynamic;
  slider.x = -8.0f;
  slider.y = 2.0f;
  slider.desc.halfWidth = 0.3f;
  if (jointsWorld.spawnBody(rail) != 7 || jointsWorld.spawnBody(slider) != 8) {
    return fail("prismatic spawn");
  }
  JointCreateDesc guide;
  guide.kind = JointKind::Prismatic;
  guide.bodyA = 7;
  guide.bodyB = 8;
  guide.anchorAx = -8.0f;
  guide.anchorAy = 2.0f;
  guide.anchorBx = -8.0f;
  guide.anchorBy = 2.0f;
  guide.axisX = 1.0f;
  guide.axisY = 0.0f;
  const std::uint32_t guideId = jointsWorld.createJoint(guide);
  if (guideId == 0) {
    return fail("prismatic create");
  }
  JointPatch slideMotor;
  slideMotor.hasEnableMotor = true;
  slideMotor.enableMotor = true;
  slideMotor.hasMotorSpeed = true;
  slideMotor.motorSpeed = 2.0f;
  slideMotor.hasMaxMotorForce = true;
  slideMotor.maxMotorForce = 80.0f;
  bool slideChanged = false;
  jointsWorld.setJointProperties(guideId, slideMotor, slideChanged);
  for (int i = 0; i < 160; ++i) {
    jointsWorld.step(1.0f / 320.0f, 4);
  }
  jointsWorld.captureScene(pendulum);
  const SceneBodyRecord* slid = nullptr;
  for (const SceneBodyRecord& body : pendulum.bodies) {
    if (body.desc.id == 8) {
      slid = &body;
    }
  }
  if (!slid || slid->x < -7.6f || std::fabs(slid->y - 2.0f) > 0.25f) {
    return fail("prismatic did not slide");
  }

  SceneBodyRecord chassis = pivot;
  chassis.desc.id = 9;
  chassis.desc.kind = BodyKind::Dynamic;
  chassis.x = 8.0f;
  chassis.y = 3.0f;
  chassis.desc.halfWidth = 0.8f;
  SceneBodyRecord wheelBody = chassis;
  wheelBody.desc.id = 10;
  wheelBody.desc.shape = ShapeKind::Circle;
  wheelBody.desc.radius = 0.35f;
  wheelBody.x = 8.0f;
  wheelBody.y = 2.2f;
  if (jointsWorld.spawnBody(chassis) != 9 || jointsWorld.spawnBody(wheelBody) != 10) {
    return fail("wheel spawn");
  }
  JointCreateDesc wheel;
  wheel.kind = JointKind::Wheel;
  wheel.bodyA = 9;
  wheel.bodyB = 10;
  wheel.anchorAx = 8.0f;
  wheel.anchorAy = 2.2f;
  wheel.anchorBx = 8.0f;
  wheel.anchorBy = 2.2f;
  wheel.axisX = 0.0f;
  wheel.axisY = 1.0f;
  const std::uint32_t wheelId = jointsWorld.createJoint(wheel);
  if (wheelId == 0) {
    return fail("wheel create");
  }
  JointPatch wheelMotor;
  wheelMotor.hasEnableMotor = true;
  wheelMotor.enableMotor = true;
  wheelMotor.hasMotorSpeed = true;
  wheelMotor.motorSpeed = 10.0f;
  wheelMotor.hasMaxMotorForce = true;
  wheelMotor.maxMotorForce = 40.0f;
  bool wheelChanged = false;
  jointsWorld.setJointProperties(wheelId, wheelMotor, wheelChanged);
  for (int i = 0; i < 120; ++i) {
    jointsWorld.step(1.0f / 320.0f, 4);
  }
  jointsWorld.captureScene(pendulum);
  const SceneBodyRecord* spun = nullptr;
  for (const SceneBodyRecord& body : pendulum.bodies) {
    if (body.desc.id == 10) {
      spun = &body;
    }
  }
  if (!spun || std::fabs(spun->omega) < 0.5f) {
    return fail("wheel motor did not spin");
  }

  SceneBodyRecord hanging = bob;
  hanging.desc.id = 11;
  hanging.x = 0.0f;
  hanging.y = 3.0f;
  if (jointsWorld.spawnBody(hanging) != 11) {
    return fail("world attach spawn");
  }
  JointCreateDesc worldHinge;
  worldHinge.kind = JointKind::Revolute;
  worldHinge.bodyA = 0;
  worldHinge.bodyB = 11;
  worldHinge.anchorAx = 0.0f;
  worldHinge.anchorAy = 4.2f;
  worldHinge.anchorBx = 0.0f;
  worldHinge.anchorBy = 4.2f;
  if (jointsWorld.createJoint(worldHinge) == 0) {
    return fail("world attach create");
  }
  const float hangY0 = 3.0f;
  for (int i = 0; i < 200; ++i) {
    jointsWorld.step(1.0f / 320.0f, 4);
  }
  jointsWorld.captureScene(pendulum);
  const SceneBodyRecord* hung = nullptr;
  for (const SceneBodyRecord& body : pendulum.bodies) {
    if (body.desc.id == 11) {
      hung = &body;
    }
  }
  if (!hung || hung->y > hangY0 + 0.4f || std::hypot(hung->x, hung->y - 4.2f) > 1.6f) {
    return fail("world attach did not hold");
  }

  JointCreateDesc extra;
  extra.kind = JointKind::Weld;
  extra.bodyA = 2;
  extra.bodyB = 11;
  extra.anchorAx = swinging ? swinging->x : 0.0f;
  extra.anchorAy = swinging ? swinging->y : 6.0f;
  extra.anchorBx = extra.anchorAx;
  extra.anchorBy = extra.anchorAy;
  if (jointsWorld.createJoint(extra) == 0) {
    return fail("second joint create");
  }
  const std::size_t jointsBeforeDelete = jointsWorld.joints().size();
  if (!jointsWorld.destroyBody(2) || jointsWorld.joints().size() >= jointsBeforeDelete) {
    return fail("destroy body did not drop joints");
  }
  if (jointsWorld.findStaticBody(1) == nullptr || jointsWorld.findStaticBody(11) == nullptr) {
    return fail("destroy body removed unrelated bodies");
  }
  if (!jointsWorld.destroyJoint(springId) || jointsWorld.findJoint(springId) != nullptr) {
    return fail("destroy joint");
  }
  if (jointsWorld.findStaticBody(5) == nullptr || jointsWorld.findStaticBody(6) == nullptr) {
    return fail("destroy joint removed body");
  }

  SceneCapture saved;
  jointsWorld.captureScene(saved);
  PhysicsWorld restored;
  restored.createEmpty(params);
  if (!restored.loadScene(saved) || restored.joints().size() != saved.joints.size()) {
    return fail("joint scene restore");
  }
  SceneCapture invalidJoints = saved;
  JointRecord bad = saved.joints.front();
  bad.bodyB = 999;
  invalidJoints.joints.push_back(bad);
  PhysicsWorld reject;
  reject.createEmpty(params);
  if (reject.loadScene(invalidJoints)) {
    return fail("invalid joint load accepted");
  }

  SceneBodyRecord patchA = pivot;
  patchA.desc.id = 12;
  patchA.x = -6.0f;
  patchA.y = 8.0f;
  SceneBodyRecord patchB = bob;
  patchB.desc.id = 13;
  patchB.x = -4.4f;
  patchB.y = 8.0f;
  if (jointsWorld.spawnBody(patchA) != 12 || jointsWorld.spawnBody(patchB) != 13) {
    return fail("patch spawn");
  }
  JointCreateDesc patchHinge = hinge;
  patchHinge.bodyA = 12;
  patchHinge.bodyB = 13;
  patchHinge.anchorAx = -6.0f;
  patchHinge.anchorAy = 8.0f;
  patchHinge.anchorBx = -6.0f;
  patchHinge.anchorBy = 8.0f;
  const std::uint32_t brakeJointId = jointsWorld.createJoint(patchHinge);
  if (brakeJointId == 0) {
    return fail("patch hinge create");
  }
  JointPatch motorKeep;
  motorKeep.hasEnableMotor = true;
  motorKeep.enableMotor = true;
  motorKeep.hasMotorSpeed = true;
  motorKeep.motorSpeed = 2.5f;
  motorKeep.hasMaxMotorForce = true;
  motorKeep.maxMotorForce = 40.0f;
  bool motorKeepChanged = false;
  if (!jointsWorld.setJointProperties(brakeJointId, motorKeep, motorKeepChanged) || !motorKeepChanged) {
    return fail("motor keep patch");
  }

  SceneCapture createdDefaults;
  jointsWorld.captureScene(createdDefaults);
  const JointRecord* createdHinge = nullptr;
  for (const JointRecord& joint : createdDefaults.joints) {
    if (joint.id == brakeJointId) {
      createdHinge = &joint;
    }
  }
  if (!createdHinge) {
    return fail("hinge missing before patch tests");
  }

  JointRecord beforeInvalid = *createdHinge;
  JointPatch invalidPatch;
  invalidPatch.hasEnableMotor = true;
  invalidPatch.enableMotor = false;
  invalidPatch.hasMotorSpeed = true;
  invalidPatch.motorSpeed = std::numeric_limits<float>::quiet_NaN();
  bool invalidChanged = true;
  if (jointsWorld.setJointProperties(brakeJointId, invalidPatch, invalidChanged) || invalidChanged) {
    return fail("invalid composite patch accepted");
  }
  SceneCapture afterInvalid;
  jointsWorld.captureScene(afterInvalid);
  const JointRecord* afterInvalidJoint = nullptr;
  for (const JointRecord& joint : afterInvalid.joints) {
    if (joint.id == brakeJointId) {
      afterInvalidJoint = &joint;
    }
  }
  if (!afterInvalidJoint || afterInvalidJoint->enableMotor != beforeInvalid.enableMotor ||
      std::fabs(afterInvalidJoint->motorSpeed - beforeInvalid.motorSpeed) > 1.0e-6f) {
    return fail("invalid composite patch mutated joint");
  }

  JointPatch sameMotor;
  sameMotor.hasEnableMotor = true;
  sameMotor.enableMotor = beforeInvalid.enableMotor;
  bool sameChanged = true;
  if (!jointsWorld.setJointProperties(brakeJointId, sameMotor, sameChanged) || sameChanged) {
    return fail("no-op joint patch published change");
  }

  JointPatch brakeOn;
  brakeOn.hasBrake = true;
  brakeOn.brake = true;
  brakeOn.hasMaxMotorForce = true;
  brakeOn.maxMotorForce = 80.0f;
  bool brakeChanged = false;
  if (!jointsWorld.setJointProperties(brakeJointId, brakeOn, brakeChanged) || !brakeChanged) {
    return fail("brake patch");
  }
  JointPatch brakeOff;
  brakeOff.hasBrake = true;
  brakeOff.brake = false;
  if (!jointsWorld.setJointProperties(brakeJointId, brakeOff, brakeChanged)) {
    return fail("brake release");
  }
  SceneCapture afterBrake;
  jointsWorld.captureScene(afterBrake);
  const JointRecord* released = nullptr;
  for (const JointRecord& joint : afterBrake.joints) {
    if (joint.id == brakeJointId) {
      released = &joint;
    }
  }
  if (!released || released->brake || released->enableMotor != beforeInvalid.enableMotor ||
      std::fabs(released->motorSpeed - beforeInvalid.motorSpeed) > 1.0e-6f ||
      std::fabs(released->maxMotorForce - 80.0f) > 1.0e-5f) {
    return fail("brake release lost motor settings");
  }

  PhysicsWorld cloneWorld;
  cloneWorld.createEmpty(params);
  SceneBodyRecord cloneA = pivot;
  cloneA.desc.id = 1;
  SceneBodyRecord cloneB = bob;
  cloneB.desc.id = 2;
  SceneBodyRecord cloneC = bob;
  cloneC.desc.id = 3;
  cloneC.x = 3.2f;
  if (cloneWorld.spawnBody(cloneA) != 1 || cloneWorld.spawnBody(cloneB) != 2 || cloneWorld.spawnBody(cloneC) != 3) {
    return fail("clone spawn");
  }
  JointCreateDesc cloneHinge = hinge;
  cloneHinge.bodyA = 1;
  cloneHinge.bodyB = 2;
  JointCreateDesc externalHinge = hinge;
  externalHinge.bodyA = 2;
  externalHinge.bodyB = 3;
  externalHinge.anchorAx = 1.6f;
  externalHinge.anchorBx = 3.2f;
  if (cloneWorld.createJoint(cloneHinge) == 0 || cloneWorld.createJoint(externalHinge) == 0) {
    return fail("clone joints");
  }
  std::vector<std::uint32_t> cloned;
  if (!cloneWorld.cloneBodies({1, 2}, 0.4f, 0.2f, cloned) || cloned.size() != 2) {
    return fail("clone bodies");
  }
  SceneCapture afterClone;
  cloneWorld.captureScene(afterClone);
  int internalClones = 0;
  int externalClones = 0;
  for (const JointRecord& joint : afterClone.joints) {
    const bool clonedA = joint.bodyA == cloned[0] || joint.bodyA == cloned[1];
    const bool clonedB = joint.bodyB == cloned[0] || joint.bodyB == cloned[1];
    if (clonedA && clonedB) {
      internalClones += 1;
    } else if (clonedA || clonedB) {
      externalClones += 1;
    }
  }
  if (internalClones != 1 || externalClones != 0) {
    return fail("clone joint topology");
  }
  SceneBodyRecord rich = bob;
  rich.desc.id = 0;
  rich.desc.text = "clone-src";
  rich.desc.limitRotation = false;
  rich.desc.showBorder = false;
  rich.desc.color = {20, 40, 60};
  rich.vx = 1.25f;
  rich.vy = -0.5f;
  rich.omega = 0.75f;
  rich.linearDamping = 0.2f;
  rich.angularDamping = 0.3f;
  rich.x = -4.0f;
  rich.y = 5.0f;
  rich.angle = 0.4f;
  const std::uint32_t richId = cloneWorld.spawnBody(rich);
  std::vector<std::uint32_t> richClones;
  if (richId == 0 || !cloneWorld.cloneBodies({richId}, 0.35f, 0.35f, richClones) || richClones.size() != 1) {
    return fail("property clone");
  }
  cloneWorld.captureScene(afterClone);
  const SceneBodyRecord* source = nullptr;
  const SceneBodyRecord* copied = nullptr;
  for (const SceneBodyRecord& body : afterClone.bodies) {
    if (body.desc.id == richId) {
      source = &body;
    }
    if (body.desc.id == richClones[0]) {
      copied = &body;
    }
  }
  if (!source || !copied || copied->desc.id == source->desc.id || copied->desc.text != "clone-src" || copied->desc.limitRotation ||
      copied->desc.showBorder || copied->desc.color.r != 20 || std::fabs(copied->vx - 1.25f) > 1.0e-5f ||
      std::fabs(copied->vy + 0.5f) > 1.0e-5f || std::fabs(copied->omega - 0.75f) > 1.0e-5f ||
      std::fabs(copied->linearDamping - 0.2f) > 1.0e-5f || std::fabs(copied->angularDamping - 0.3f) > 1.0e-5f ||
      std::fabs(copied->x - (source->x + 0.35f)) > 1.0e-4f || std::fabs(copied->angle - source->angle) > 2.0e-3f) {
    return fail("clone lost stored body properties");
  }
  const std::uint32_t sourceCount = static_cast<std::uint32_t>(afterClone.bodies.size());
  std::vector<std::uint32_t> missingClone;
  if (cloneWorld.cloneBodies({richId, 9999}, 0.2f, 0.2f, missingClone) || !missingClone.empty()) {
    return fail("failed clone left a partial group");
  }
  cloneWorld.captureScene(afterClone);
  if (afterClone.bodies.size() != sourceCount) {
    return fail("failed clone changed body count");
  }

  Simulation jointSim;
  jointSim.start();
  jointSim.newEmptyScene(40.0f, 24.0f, {});
  jointSim.setPaused(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  SceneBodyRecord simA = pivot;
  simA.desc.id = 0;
  SceneBodyRecord simB = bob;
  simB.desc.id = 0;
  simB.x = 1.2f;
  simB.y = 8.0f;
  const std::uint32_t simPivot = jointSim.spawnBody(simA);
  const std::uint32_t simBob = jointSim.spawnBody(simB);
  JointCreateDesc simHinge = hinge;
  simHinge.bodyA = simPivot;
  simHinge.bodyB = simBob;
  const std::uint32_t simJoint = jointSim.createJoint(simHinge);
  if (simPivot == 0 || simBob == 0 || simJoint == 0) {
    jointSim.stop();
    return fail("simulation joint create");
  }
  JointPatch speed;
  speed.hasEnableMotor = true;
  speed.enableMotor = true;
  speed.hasMotorSpeed = true;
  speed.motorSpeed = 3.0f;
  speed.hasMaxMotorForce = true;
  speed.maxMotorForce = 50.0f;
  if (!jointSim.setJointProperties(simJoint, speed)) {
    jointSim.stop();
    return fail("paused joint patch");
  }
  const std::uint32_t generationBefore = jointSim.staticGeneration();
  speed.motorSpeed = 4.0f;
  if (!jointSim.setJointProperties(simJoint, speed) || jointSim.staticGeneration() != generationBefore) {
    jointSim.stop();
    return fail("joint patch rebuilt static generation");
  }
  jointSim.setPaused(false);
  for (int i = 0; i < 20; ++i) {
    speed.motorSpeed = 2.0f + 0.1f * static_cast<float>(i);
    jointSim.setJointProperties(simJoint, speed);
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(80));
  SceneCapture liveJoints = jointSim.captureScene();
  if (liveJoints.joints.empty() || std::fabs(liveJoints.joints.front().motorSpeed - 3.9f) > 0.05f) {
    jointSim.stop();
    return fail("rapid joint patch lost");
  }
  const std::uint32_t epoch = jointSim.sceneEpoch();
  jointSim.newEmptyScene(30.0f, 20.0f, {});
  if (jointSim.setJointProperties(simJoint, speed, epoch)) {
    jointSim.stop();
    return fail("stale joint command applied");
  }
  jointSim.stop();

  PhysicsWorld drive;
  drive.createEmpty(params);
  drive.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
  drive.setGravity(0.0f);
  auto spawnCircle = [](PhysicsWorld& target, std::uint32_t id, float x, float y, float radius, BodyKind kind) {
    SceneBodyRecord body;
    body.desc.id = id;
    body.desc.shape = ShapeKind::Circle;
    body.desc.kind = kind;
    body.desc.radius = radius;
    body.x = x;
    body.y = y;
    body.density = 1.0f;
    return target.spawnBody(body);
  };
  auto pinCenter = [](PhysicsWorld& target, std::uint32_t bodyId, float x, float y) {
    JointCreateDesc hinge;
    hinge.kind = JointKind::Revolute;
    hinge.bodyA = 0;
    hinge.bodyB = bodyId;
    hinge.anchorAx = x;
    hinge.anchorAy = y;
    hinge.anchorBx = x;
    hinge.anchorBy = y;
    return target.createJoint(hinge);
  };
  auto enableMotor = [](PhysicsWorld& target, std::uint32_t jointId, float speed, float torque) {
    JointPatch patch;
    patch.hasEnableMotor = true;
    patch.enableMotor = true;
    patch.hasMotorSpeed = true;
    patch.motorSpeed = speed;
    patch.hasMaxMotorForce = true;
    patch.maxMotorForce = torque;
    bool changed = false;
    return target.setJointProperties(jointId, patch, changed);
  };
  if (spawnCircle(drive, 1, -2.0f, 4.0f, 0.5f, BodyKind::Dynamic) != 1 || spawnCircle(drive, 2, 2.0f, 4.0f, 0.5f, BodyKind::Dynamic) != 2) {
    return fail("transmission spawn");
  }
  JointCreateDesc coupling;
  coupling.kind = JointKind::Coupling;
  coupling.bodyA = 1;
  coupling.bodyB = 2;
  coupling.anchorAx = 0.0f;
  coupling.anchorAy = 0.0f;
  coupling.anchorBx = 0.0f;
  coupling.anchorBy = 0.0f;
  const std::uint32_t couplingId = drive.createJoint(coupling);
  if (couplingId == 0 || drive.createJoint(coupling) != 0) {
    return fail("coupling create or duplicate");
  }
  SceneCapture couplingCapture;
  drive.captureScene(couplingCapture);
  if (couplingCapture.joints.size() != 1 || !couplingCapture.joints.front().enableMotor ||
      std::fabs(couplingCapture.joints.front().maxMotorForce - 100.0f) > 1.0e-5f || !couplingCapture.joints.front().collideConnected) {
    return fail("coupling defaults");
  }
  const std::uint32_t pinA = pinCenter(drive, 1, -2.0f, 4.0f);
  const std::uint32_t pinB = pinCenter(drive, 2, 2.0f, 4.0f);
  if (pinA == 0 || pinB == 0 || !enableMotor(drive, pinA, 4.0f, 80.0f)) {
    return fail("coupling pins");
  }
  for (int i = 0; i < 240; ++i) {
    drive.step(1.0f / 320.0f, 4);
  }
  SceneCapture coupled;
  drive.captureScene(coupled);
  const SceneBodyRecord* body1 = nullptr;
  const SceneBodyRecord* body2 = nullptr;
  for (const SceneBodyRecord& body : coupled.bodies) {
    if (body.desc.id == 1) {
      body1 = &body;
    }
    if (body.desc.id == 2) {
      body2 = &body;
    }
  }
  if (!body1 || !body2 || std::fabs(body1->omega - body2->omega) > 0.35f || std::fabs(body2->omega) < 1.0f) {
    return fail("coupling did not match angular speeds");
  }
  if (std::hypot(body1->x + 2.0f, body1->y - 4.0f) > 0.05f || std::hypot(body2->x - 2.0f, body2->y - 4.0f) > 0.05f) {
    return fail("coupling moved pinned bodies");
  }

  PhysicsWorld belts;
  belts.createEmpty(params);
  belts.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
  belts.setGravity(0.0f);
  if (spawnCircle(belts, 1, -2.0f, 4.0f, 0.5f, BodyKind::Dynamic) != 1 || spawnCircle(belts, 2, 2.0f, 4.0f, 1.0f, BodyKind::Dynamic) != 2) {
    return fail("belt spawn");
  }
  SceneBodyRecord box;
  box.desc.id = 3;
  box.desc.shape = ShapeKind::Box;
  box.desc.kind = BodyKind::Dynamic;
  box.desc.halfWidth = 0.4f;
  box.desc.halfHeight = 0.4f;
  box.x = 0.0f;
  box.y = 8.0f;
  box.density = 1.0f;
  if (belts.spawnBody(box) != 3) {
    return fail("belt box spawn");
  }
  JointCreateDesc belt;
  belt.kind = JointKind::Belt;
  belt.bodyA = 1;
  belt.bodyB = 3;
  if (belts.createJoint(belt) != 0) {
    return fail("belt accepted a box");
  }
  belt.bodyB = 2;
  const std::uint32_t beltId = belts.createJoint(belt);
  if (beltId == 0 || belts.createJoint(belt) != 0) {
    return fail("belt create or duplicate");
  }
  JointCreateDesc worldBelt = belt;
  worldBelt.bodyA = 0;
  if (belts.createJoint(worldBelt) != 0) {
    return fail("belt accepted world attach");
  }
  const std::uint32_t beltPinA = pinCenter(belts, 1, -2.0f, 4.0f);
  const std::uint32_t beltPinB = pinCenter(belts, 2, 2.0f, 4.0f);
  if (beltPinA == 0 || beltPinB == 0 || !enableMotor(belts, beltPinA, 4.0f, 80.0f)) {
    return fail("belt pins");
  }
  for (int i = 0; i < 320; ++i) {
    belts.step(1.0f / 320.0f, 4);
  }
  SceneCapture ratioScene;
  belts.captureScene(ratioScene);
  const SceneBodyRecord* driveBody = nullptr;
  const SceneBodyRecord* drivenBody = nullptr;
  for (const SceneBodyRecord& body : ratioScene.bodies) {
    if (body.desc.id == 1) {
      driveBody = &body;
    }
    if (body.desc.id == 2) {
      drivenBody = &body;
    }
  }
  if (!driveBody || !drivenBody || std::fabs(drivenBody->omega) < 0.4f) {
    return fail("belt did not transmit rotation");
  }
  const float ratio = driveBody->omega / drivenBody->omega;
  if (std::fabs(ratio - 2.0f) > 0.35f) {
    return fail("belt ratio is not rA/rB");
  }
  if (driveBody->omega * drivenBody->omega < 0.0f) {
    return fail("open belt reversed direction");
  }
  if (!enableMotor(belts, beltPinA, -4.0f, 80.0f)) {
    return fail("belt reverse motor");
  }
  for (int i = 0; i < 320; ++i) {
    belts.step(1.0f / 320.0f, 4);
  }
  SceneCapture reverseScene;
  belts.captureScene(reverseScene);
  float reverseDrive = 0.0f;
  float reverseDriven = 0.0f;
  for (const SceneBodyRecord& body : reverseScene.bodies) {
    if (body.desc.id == 1) {
      reverseDrive = body.omega;
    }
    if (body.desc.id == 2) {
      reverseDriven = body.omega;
    }
  }
  if (reverseDrive > -0.8f || reverseDriven > -0.3f || reverseDrive * reverseDriven < 0.0f) {
    return fail("belt reverse direction failed");
  }
  JointPatch releaseA;
  releaseA.hasEnableMotor = true;
  releaseA.enableMotor = false;
  bool releasedA = false;
  if (!belts.setJointProperties(beltPinA, releaseA, releasedA) || !enableMotor(belts, beltPinB, 3.0f, 80.0f)) {
    return fail("belt unbraked reverse motors");
  }
  for (int i = 0; i < 320; ++i) {
    belts.step(1.0f / 320.0f, 4);
  }
  SceneCapture freeBack;
  belts.captureScene(freeBack);
  float freeA = 0.0f;
  float freeB = 0.0f;
  for (const SceneBodyRecord& body : freeBack.bodies) {
    if (body.desc.id == 1) {
      freeA = body.omega;
    }
    if (body.desc.id == 2) {
      freeB = body.omega;
    }
  }
  if (std::fabs(freeB) < 2.0f || freeA * freeB < 0.0f || std::fabs(freeA / freeB) < 1.4f) {
    return fail("belt did not transmit unbraked reverse load");
  }
  if (!enableMotor(belts, beltPinA, 0.0f, 80.0f) || !enableMotor(belts, beltPinB, 3.0f, 80.0f)) {
    return fail("belt backdrive motors");
  }
  for (int i = 0; i < 320; ++i) {
    belts.step(1.0f / 320.0f, 4);
  }
  SceneCapture backScene;
  belts.captureScene(backScene);
  float backA = 0.0f;
  float backB = 0.0f;
  for (const SceneBodyRecord& body : backScene.bodies) {
    if (body.desc.id == 1) {
      backA = body.omega;
    }
    if (body.desc.id == 2) {
      backB = body.omega;
    }
  }
  // Ordinary belt is solved every substep, so the 80 N.m brake on A now wins against
  // B's 80 N.m drive. Measured steady state is about A=0.32, B=0.16 with ratio 2.
  // Reverse transmission is the shared direction, held ratio, and the speed drop versus
  // the unbraked reverse drive, not the old |B| > 0.4 threshold from the once-per-step solver.
  if (std::fabs(backB) < 0.05f || std::fabs(backB) > 0.5f * std::fabs(freeB) || backA * backB < 0.0f || std::fabs(backA / backB) < 1.4f) {
    return fail("belt did not transmit reverse load");
  }

  PhysicsWorld slipWorld;
  slipWorld.createEmpty(params);
  slipWorld.setGravity(0.0f);
  spawnCircle(slipWorld, 1, -1.5f, 3.0f, 0.4f, BodyKind::Dynamic);
  spawnCircle(slipWorld, 2, 1.5f, 3.0f, 0.4f, BodyKind::Dynamic);
  JointCreateDesc slipBelt = belt;
  const std::uint32_t slipId = slipWorld.createJoint(slipBelt);
  const std::uint32_t slipPinA = pinCenter(slipWorld, 1, -1.5f, 3.0f);
  const std::uint32_t slipPinB = pinCenter(slipWorld, 2, 1.5f, 3.0f);
  JointPatch weak;
  weak.hasMaxMotorForce = true;
  weak.maxMotorForce = 0.02f;
  bool weakChanged = false;
  if (slipId == 0 || slipPinA == 0 || slipPinB == 0 || !slipWorld.setJointProperties(slipId, weak, weakChanged) ||
      !enableMotor(slipWorld, slipPinA, 6.0f, 40.0f) || !enableMotor(slipWorld, slipPinB, 0.0f, 40.0f)) {
    return fail("slip setup");
  }
  for (int i = 0; i < 200; ++i) {
    slipWorld.step(1.0f / 320.0f, 4);
  }
  SceneCapture slipped;
  slipWorld.captureScene(slipped);
  float omegaDrive = 0.0f;
  float omegaLoad = 0.0f;
  for (const SceneBodyRecord& body : slipped.bodies) {
    if (body.desc.id == 1) {
      omegaDrive = body.omega;
    }
    if (body.desc.id == 2) {
      omegaLoad = body.omega;
    }
  }
  if (std::fabs(omegaDrive - omegaLoad) < 0.4f) {
    return fail("limited belt force did not slip");
  }

  PhysicsWorld freeBelts;
  freeBelts.createEmpty(params);
  freeBelts.setGravity(0.0f);
  spawnCircle(freeBelts, 1, -2.0f, 2.0f, 0.4f, BodyKind::Dynamic);
  spawnCircle(freeBelts, 2, 2.0f, 2.0f, 0.4f, BodyKind::Dynamic);
  if (freeBelts.createJoint(belt) == 0) {
    return fail("free belt create");
  }
  freeBelts.setLinearVelocity(1, 0.0f, 0.0f);
  SceneCapture beforeFree;
  freeBelts.captureScene(beforeFree);
  for (int i = 0; i < 160; ++i) {
    freeBelts.step(1.0f / 320.0f, 4);
  }
  SceneCapture afterFree;
  freeBelts.captureScene(afterFree);
  if (afterFree.bodies.size() < 2 || std::fabs(afterFree.bodies[0].x - beforeFree.bodies[0].x) > 0.02f ||
      std::fabs(afterFree.bodies[1].x - beforeFree.bodies[1].x) > 0.02f) {
    return fail("belt applied linear attraction");
  }

  PhysicsWorld energyWorld;
  energyWorld.createEmpty(params);
  energyWorld.setGravity(0.0f);
  spawnCircle(energyWorld, 1, -1.2f, 2.0f, 0.45f, BodyKind::Dynamic);
  spawnCircle(energyWorld, 2, 1.2f, 2.0f, 0.45f, BodyKind::Dynamic);
  if (energyWorld.createJoint(coupling) == 0) {
    return fail("energy coupling create");
  }
  energyWorld.setLinearVelocity(1, 0.0f, 0.0f);
  SceneCapture energyBefore;
  energyWorld.captureScene(energyBefore);
  // Give body 1 spin through a short motor pulse on a temporary pin, then release.
  const std::uint32_t energyPin = pinCenter(energyWorld, 1, -1.2f, 2.0f);
  enableMotor(energyWorld, energyPin, 5.0f, 20.0f);
  for (int i = 0; i < 40; ++i) {
    energyWorld.step(1.0f / 320.0f, 4);
  }
  energyWorld.destroyJoint(energyPin);
  SceneCapture spunCapture;
  energyWorld.captureScene(spunCapture);
  auto kinetic = [](const SceneCapture& capture) {
    float energy = 0.0f;
    for (const SceneBodyRecord& body : capture.bodies) {
      energy += 0.5f * body.mass * (body.vx * body.vx + body.vy * body.vy) + 0.5f * body.inertia * body.omega * body.omega;
    }
    return energy;
  };
  const float startEnergy = kinetic(spunCapture);
  for (int i = 0; i < 240; ++i) {
    energyWorld.step(1.0f / 320.0f, 4);
  }
  SceneCapture energyAfter;
  energyWorld.captureScene(energyAfter);
  if (!(startEnergy > 0.05f) || kinetic(energyAfter) > startEnergy * 1.08f + 0.02f) {
    return fail("passive coupling increased kinetic energy");
  }

  PhysicsWorld invalidWorld;
  invalidWorld.createEmpty(params);
  spawnCircle(invalidWorld, 1, 0.0f, 2.0f, 0.4f, BodyKind::Dynamic);
  spawnCircle(invalidWorld, 2, 1.5f, 2.0f, 0.4f, BodyKind::Static);
  spawnCircle(invalidWorld, 3, 3.0f, 2.0f, 0.4f, BodyKind::Static);
  JointCreateDesc staticPair = coupling;
  staticPair.bodyA = 2;
  staticPair.bodyB = 3;
  if (invalidWorld.createJoint(staticPair) != 0) {
    return fail("two static bodies accepted a coupling");
  }
  JointCreateDesc mixed = coupling;
  mixed.bodyA = 1;
  mixed.bodyB = 2;
  const std::uint32_t mixedId = invalidWorld.createJoint(mixed);
  JointPatch couplingBad;
  couplingBad.hasHertz = true;
  couplingBad.hertz = 3.0f;
  bool couplingBadChanged = true;
  if (mixedId == 0 || invalidWorld.setJointProperties(mixedId, couplingBad, couplingBadChanged) || couplingBadChanged) {
    return fail("invalid coupling patch mutated");
  }
  JointPatch noop;
  noop.hasMaxMotorForce = true;
  noop.maxMotorForce = 100.0f;
  bool noopChanged = true;
  if (!invalidWorld.setJointProperties(mixedId, noop, noopChanged) || noopChanged) {
    return fail("noop coupling patch published change");
  }
  if (!invalidWorld.destroyBody(1) || invalidWorld.findJoint(mixedId) != nullptr) {
    return fail("destroyed body left a coupling");
  }

  PhysicsWorld beltClone;
  beltClone.createEmpty(params);
  spawnCircle(beltClone, 1, -1.0f, 2.0f, 0.4f, BodyKind::Dynamic);
  spawnCircle(beltClone, 2, 1.0f, 2.0f, 0.4f, BodyKind::Dynamic);
  spawnCircle(beltClone, 3, 3.0f, 2.0f, 0.4f, BodyKind::Dynamic);
  JointCreateDesc internalBelt = belt;
  JointCreateDesc externalBelt = belt;
  externalBelt.bodyA = 2;
  externalBelt.bodyB = 3;
  if (beltClone.createJoint(internalBelt) == 0 || beltClone.createJoint(externalBelt) == 0) {
    return fail("clone belt setup");
  }
  std::vector<std::uint32_t> clonedBelts;
  if (!beltClone.cloneBodies({1, 2}, 0.3f, 0.2f, clonedBelts) || clonedBelts.size() != 2) {
    return fail("clone belt bodies");
  }
  SceneCapture clonedBeltScene;
  beltClone.captureScene(clonedBeltScene);
  int clonedInternal = 0;
  int clonedExternal = 0;
  for (const JointRecord& joint : clonedBeltScene.joints) {
    if (joint.kind != JointKind::Belt) {
      continue;
    }
    const bool aCloned = joint.bodyA == clonedBelts[0] || joint.bodyA == clonedBelts[1];
    const bool bCloned = joint.bodyB == clonedBelts[0] || joint.bodyB == clonedBelts[1];
    if (aCloned && bCloned) {
      clonedInternal += 1;
    } else if (aCloned || bCloned) {
      clonedExternal += 1;
    }
  }
  if (clonedInternal != 1 || clonedExternal != 0) {
    return fail("clone copied an external belt");
  }

  PhysicsWorld chain;
  chain.createEmpty(params);
  chain.setGravity(0.0f);
  spawnCircle(chain, 1, -3.0f, 3.0f, 0.4f, BodyKind::Dynamic);
  spawnCircle(chain, 2, 0.0f, 3.0f, 0.4f, BodyKind::Dynamic);
  spawnCircle(chain, 3, 3.0f, 3.0f, 0.4f, BodyKind::Dynamic);
  JointCreateDesc chainA = belt;
  JointCreateDesc chainB = belt;
  chainB.bodyA = 2;
  chainB.bodyB = 3;
  const std::uint32_t chainPin = pinCenter(chain, 1, -3.0f, 3.0f);
  pinCenter(chain, 2, 0.0f, 3.0f);
  pinCenter(chain, 3, 3.0f, 3.0f);
  if (chain.createJoint(chainA) == 0 || chain.createJoint(chainB) == 0 || !enableMotor(chain, chainPin, 3.5f, 60.0f)) {
    return fail("belt chain setup");
  }
  for (int i = 0; i < 320; ++i) {
    chain.step(1.0f / 320.0f, 4);
  }
  SceneCapture chained;
  chain.captureScene(chained);
  float chainOmega = 0.0f;
  for (const SceneBodyRecord& body : chained.bodies) {
    if (body.desc.id == 3) {
      chainOmega = body.omega;
    }
    if (!std::isfinite(body.omega) || !std::isfinite(body.x)) {
      return fail("belt chain produced NaN");
    }
  }
  if (std::fabs(chainOmega) < 0.5f) {
    return fail("belt chain did not transmit");
  }

  const auto timed = [](PhysicsWorld& target, int steps) {
    const auto started = std::chrono::steady_clock::now();
    for (int i = 0; i < steps; ++i) {
      target.step(1.0f / 320.0f, 4);
    }
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
  };
  PhysicsWorld emptyHot;
  emptyHot.createEmpty(params);
  spawnCircle(emptyHot, 1, 0.0f, 2.0f, 0.4f, BodyKind::Dynamic);
  PhysicsWorld manyBelts;
  manyBelts.createEmpty(params);
  manyBelts.setGravity(0.0f);
  for (int i = 0; i < 40; ++i) {
    spawnCircle(manyBelts, static_cast<std::uint32_t>(i + 1), static_cast<float>(i) * 0.9f - 8.0f, 2.0f, 0.3f, BodyKind::Dynamic);
  }
  for (int i = 0; i < 39; ++i) {
    JointCreateDesc link = belt;
    link.bodyA = static_cast<std::uint32_t>(i + 1);
    link.bodyB = static_cast<std::uint32_t>(i + 2);
    if (manyBelts.createJoint(link) == 0) {
      return fail("many belt create");
    }
  }
  const double emptyMs = timed(emptyHot, 400);
  const double beltMs = timed(manyBelts, 400);
  std::cout << "transmission timing: empty_ms=" << emptyMs << " belts39_ms=" << beltMs << "\n";

  {
    PhysicsWorld headingWorld;
    headingWorld.createEmpty(params);
    headingWorld.setGravity(0.0f);
    if (spawnCircle(headingWorld, 1, 0.0f, 4.0f, 0.4f, BodyKind::Dynamic) != 1) {
      return fail("heading spawn");
    }
    headingWorld.setLinearVelocity(1, 3.0f, 4.0f);
    if (!headingWorld.setBodyVelocity(1, false, 0.0f, false, 0.0f, false, 0.0f, true, 10.0f, false, 0.0f)) {
      return fail("speed patch");
    }
    std::vector<BodyKinematics> headed;
    headingWorld.captureKinematics(headed);
    if (headed.empty() || std::fabs(headed[0].vx - 6.0f) > 1.0e-3f || std::fabs(headed[0].vy - 8.0f) > 1.0e-3f) {
      return fail("speed patch used a stale heading");
    }
    if (!headingWorld.setBodyVelocity(1, false, 0.0f, false, 0.0f, false, 0.0f, false, 0.0f, true, 0.0f)) {
      return fail("heading patch");
    }
    headingWorld.captureKinematics(headed);
    if (std::fabs(headed[0].vx - 10.0f) > 1.0e-3f || std::fabs(headed[0].vy) > 1.0e-3f) {
      return fail("heading patch used a stale speed");
    }
  }

  struct SpinSample {
    float inertia = 0.0f;
    float mass = 0.0f;
    float omega2 = 0.0f;
    float omega6 = 0.0f;
    float omega10 = 0.0f;
    float torque = 0.0f;
    float reach = 0.0f;
  };
  auto spinMotor = [&](float density, float torque, SpinSample& sample) -> bool {
    PhysicsWorld spin;
    spin.createEmpty(params);
    spin.configureWorld({-30.0f, -20.0f, 30.0f, 40.0f}, {});
    spin.setGravity(0.0f);
    spin.setSleeping(false);
    SceneBodyRecord disk;
    disk.desc.id = 1;
    disk.desc.shape = ShapeKind::Circle;
    disk.desc.kind = BodyKind::Dynamic;
    disk.desc.radius = 6.067f;
    disk.x = 0.0f;
    disk.y = 10.0f;
    disk.density = density;
    if (spin.spawnBody(disk) == 0) {
      return false;
    }
    const std::uint32_t hinge = pinCenter(spin, 1, 0.0f, 10.0f);
    const float target = 240.0f * 2.0f * 3.14159265358979323846f / 60.0f;
    if (hinge == 0 || !enableMotor(spin, hinge, target, torque)) {
      return false;
    }
    std::vector<BodyKinematics> start;
    spin.captureKinematics(start);
    const BodyKinematics* diskState = nullptr;
    for (const BodyKinematics& body : start) {
      if (body.id == 1) {
        diskState = &body;
      }
    }
    if (!diskState || !(diskState->inertia > 1.0f) || !(diskState->mass > 1.0f)) {
      return false;
    }
    sample.inertia = diskState->inertia;
    sample.mass = diskState->mass;
    const float dt = 1.0f / 320.0f;
    const int marks[3] = {640, 1920, 3200};
    float* omegas[3] = {&sample.omega2, &sample.omega6, &sample.omega10};
    int step = 0;
    for (int mark = 0; mark < 3; ++mark) {
      while (step < marks[mark]) {
        spin.step(dt, 4);
        step += 1;
      }
      std::vector<BodyKinematics> now;
      spin.captureKinematics(now);
      const BodyKinematics* diskNow = nullptr;
      for (const BodyKinematics& body : now) {
        if (body.id == 1) {
          diskNow = &body;
        }
      }
      if (!diskNow) {
        return false;
      }
      *omegas[mark] = diskNow->omega;
      if (mark == 0) {
        sample.torque = spin.jointMotorTorque(hinge);
      }
    }
    sample.reach = 10.0f;
    while (step < 320 * 90) {
      std::vector<BodyKinematics> now;
      spin.captureKinematics(now);
      float omega = 0.0f;
      for (const BodyKinematics& body : now) {
        if (body.id == 1) {
          omega = body.omega;
        }
      }
      if (std::fabs(omega) >= target * 0.99f) {
        sample.reach = static_cast<float>(step) * dt;
        break;
      }
      spin.step(dt, 4);
      step += 1;
      sample.reach = static_cast<float>(step) * dt;
    }
    return std::isfinite(sample.omega10) && sample.reach < 89.0f;
  };

  SpinSample baseSpin;
  SpinSample hardSpin;
  SpinSample heavySpin;
  if (!spinMotor(0.23757f, 400.0f, baseSpin) || !spinMotor(0.23757f, 800.0f, hardSpin) || !spinMotor(0.47514f, 400.0f, heavySpin)) {
    return fail("motor spin setup");
  }
  const float targetOmega = 240.0f * 2.0f * 3.14159265358979323846f / 60.0f;
  const float alpha = 400.0f / baseSpin.inertia;
  const float expect2 = std::min(targetOmega, alpha * 2.0f);
  const float expect6 = std::min(targetOmega, alpha * 6.0f);
  const float expect10 = std::min(targetOmega, alpha * 10.0f);
  const float expectReach = targetOmega / alpha;
  std::cout << "motor spin: mass=" << baseSpin.mass << " inertia=" << baseSpin.inertia << " alpha=" << alpha
            << " omega2=" << baseSpin.omega2 << " omega6=" << baseSpin.omega6 << " omega10=" << baseSpin.omega10
            << " torque=" << baseSpin.torque << " reach=" << baseSpin.reach << " expectReach=" << expectReach << "\n";
  std::cout << "motor spin torque2: omega2=" << hardSpin.omega2 << " inertia=" << hardSpin.inertia
            << " density2: omega2=" << heavySpin.omega2 << " inertia=" << heavySpin.inertia << "\n";
  if (std::fabs(baseSpin.mass - 27.47f) > 0.4f) {
    return fail("motor disk mass");
  }
  if (std::fabs(baseSpin.omega2 - expect2) > 0.35f || std::fabs(baseSpin.omega6 - expect6) > 0.55f ||
      std::fabs(baseSpin.omega10 - expect10) > 0.75f) {
    return fail("motor spin does not match torque/inertia");
  }
  if (std::fabs(baseSpin.reach - expectReach) > std::max(2.5f, expectReach * 0.12f)) {
    return fail("motor reach time");
  }
  if (std::fabs(baseSpin.torque) < 280.0f) {
    return fail("motor torque below limit during spin-up");
  }
  if (!(hardSpin.omega2 > baseSpin.omega2 * 1.6f) || !(heavySpin.omega2 < baseSpin.omega2 * 0.7f)) {
    return fail("motor acceleration did not follow torque or inertia");
  }
  if (std::fabs(heavySpin.inertia - baseSpin.inertia * 2.0f) > baseSpin.inertia * 0.08f) {
    return fail("density did not rescale inertia");
  }

  {
    PhysicsWorld shape;
    shape.createEmpty(params);
    shape.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    shape.setGravity(0.0f);
    SceneBodyRecord disk;
    disk.desc.id = 1;
    disk.desc.shape = ShapeKind::Circle;
    disk.desc.kind = BodyKind::Dynamic;
    disk.desc.radius = 0.4f;
    disk.x = 0.0f;
    disk.y = 4.0f;
    disk.density = 2.0f;
    disk.vx = 1.25f;
    disk.vy = -0.5f;
    disk.omega = 0.75f;
    if (shape.spawnBody(disk) == 0) {
      return fail("shape disk spawn");
    }
    SceneBodyRecord other = disk;
    other.desc.id = 2;
    other.desc.radius = 0.8f;
    other.x = 3.0f;
    other.vx = 0.0f;
    other.vy = 0.0f;
    other.omega = 0.0f;
    if (shape.spawnBody(other) == 0) {
      return fail("shape second disk spawn");
    }
    JointCreateDesc hinge;
    hinge.kind = JointKind::Revolute;
    hinge.bodyA = 0;
    hinge.bodyB = 1;
    hinge.anchorAx = 0.0f;
    hinge.anchorAy = 4.0f;
    hinge.anchorBx = 0.0f;
    hinge.anchorBy = 4.0f;
    const std::uint32_t hingeId = shape.createJoint(hinge);
    JointCreateDesc belt;
    belt.kind = JointKind::Belt;
    belt.bodyA = 1;
    belt.bodyB = 2;
    const std::uint32_t beltId = shape.createJoint(belt);
    JointCreateDesc coupling;
    coupling.kind = JointKind::Coupling;
    coupling.bodyA = 1;
    coupling.bodyB = 2;
    const std::uint32_t couplingId = shape.createJoint(coupling);
    if (hingeId == 0 || beltId == 0 || couplingId == 0) {
      return fail("shape joints");
    }
    bool changed = false;
    CirclePatch bad;
    bad.hasRadius = true;
    bad.radius = -1.0f;
    if (shape.setBodyCircle(1, bad, changed) || changed) {
      return fail("invalid radius changed the circle");
    }
    CirclePatch radius;
    radius.hasRadius = true;
    radius.radius = 0.8f;
    if (!shape.setBodyCircle(1, radius, changed) || !changed) {
      return fail("radius edit");
    }
    SceneCapture captured;
    shape.captureScene(captured);
    const SceneBodyRecord* edited = nullptr;
    for (const SceneBodyRecord& body : captured.bodies) {
      if (body.desc.id == 1) {
        edited = &body;
      }
    }
    const float expectMass = 2.0f * 3.14159265358979323846f * 0.8f * 0.8f;
    if (!edited || edited->desc.id != 1 || std::fabs(edited->desc.radius - 0.8f) > 1.0e-5f || std::fabs(edited->density - 2.0f) > 1.0e-5f ||
        std::fabs(edited->x - 0.0f) > 1.0e-4f || std::fabs(edited->y - 4.0f) > 1.0e-4f || std::fabs(edited->vx - 1.25f) > 1.0e-4f ||
        std::fabs(edited->omega - 0.75f) > 1.0e-4f || std::fabs(edited->mass - expectMass) > expectMass * 0.02f) {
      return fail("radius edit lost body state");
    }
    const JointRecord* beltJoint = shape.findJoint(beltId);
    const JointRecord* couplingJoint = shape.findJoint(couplingId);
    const JointRecord* hingeJoint = shape.findJoint(hingeId);
    if (!beltJoint || !couplingJoint || !hingeJoint || beltJoint->id != beltId || couplingJoint->id != couplingId) {
      return fail("radius edit lost joints");
    }
    if (std::fabs(hingeJoint->localAnchorB.x) > 1.0e-4f || std::fabs(hingeJoint->localAnchorB.y) > 1.0e-4f) {
      return fail("central hinge moved after radius edit");
    }
    const float ratio = 0.8f / 0.8f;
    if (std::fabs(ratio - 1.0f) > 1.0e-5f || std::fabs(shape.findStaticBody(1)->radius / shape.findStaticBody(2)->radius - 1.0f) > 1.0e-5f) {
      return fail("belt radius ratio");
    }

    CirclePatch unlimited;
    unlimited.hasLimitRotation = true;
    unlimited.limitRotation = false;
    for (int i = 0; i < 4; ++i) {
      unlimited.limitRotation = i % 2 == 0 ? false : true;
      if (!shape.setBodyCircle(1, unlimited, changed)) {
        return fail("rotation limit toggle");
      }
    }
    unlimited.limitRotation = false;
    if (!shape.setBodyCircle(1, unlimited, changed) || shape.findStaticBody(1)->limitRotation || !shape.findJoint(hingeId) ||
        !shape.findJoint(beltId) || !shape.findJoint(couplingId)) {
      return fail("rotation limit lost joints");
    }
    shape.captureScene(captured);
    PhysicsWorld restored;
    restored.createEmpty(params);
    if (!restored.loadScene(captured) || restored.findStaticBody(1) == nullptr || restored.findStaticBody(1)->limitRotation ||
        restored.findJoint(hingeId) == nullptr || restored.findJoint(beltId) == nullptr) {
      return fail("rotation limit save roundtrip");
    }
    std::vector<std::uint32_t> cloned;
    if (!shape.cloneBodies({1}, 1.5f, 0.0f, cloned) || cloned.size() != 1 || shape.findStaticBody(cloned[0])->limitRotation) {
      return fail("rotation limit clone");
    }
    SceneBodyRecord loose = disk;
    loose.desc.id = 0;
    loose.x = 6.0f;
    loose.desc.limitRotation = false;
    const std::uint32_t looseId = shape.spawnBody(loose);
    if (looseId == 0 || !shape.convertBodiesShape({looseId}, ShapeKind::Box) || shape.findStaticBody(looseId) == nullptr ||
        !shape.findStaticBody(looseId)->limitRotation || shape.findStaticBody(looseId)->shape != ShapeKind::Box) {
      return fail("non-circle kept rotation bypass");
    }
  }

  {
    PhysicsWorld limited;
    limited.createEmpty(params);
    limited.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    limited.setGravity(0.0f);
    limited.setSleeping(false);
    SceneBodyRecord disk;
    disk.desc.id = 1;
    disk.desc.shape = ShapeKind::Circle;
    disk.desc.kind = BodyKind::Dynamic;
    disk.desc.radius = 0.25f;
    disk.x = 0.0f;
    disk.y = 4.0f;
    disk.density = 1.0f;
    if (limited.spawnBody(disk) == 0) {
      return fail("limit disk spawn");
    }
    JointCreateDesc hinge;
    hinge.kind = JointKind::Revolute;
    hinge.bodyA = 0;
    hinge.bodyB = 1;
    hinge.anchorAx = 0.0f;
    hinge.anchorAy = 4.0f;
    hinge.anchorBx = 0.0f;
    hinge.anchorBy = 4.0f;
    const std::uint32_t hingeId = limited.createJoint(hinge);
    JointPatch motor;
    motor.hasEnableMotor = true;
    motor.enableMotor = true;
    motor.hasMotorSpeed = true;
    motor.motorSpeed = 800.0f;
    motor.hasMaxMotorForce = true;
    motor.maxMotorForce = 4000.0f;
    bool motorChanged = false;
    if (hingeId == 0 || !limited.setJointProperties(hingeId, motor, motorChanged)) {
      return fail("limit motor");
    }
    const float dt = 1.0f / params.physicsHz;
    for (int i = 0; i < 80; ++i) {
      limited.step(dt, params.substeps);
    }
    std::vector<BodyKinematics> sample;
    limited.captureKinematics(sample);
    const float capped = sample.empty() ? 0.0f : std::fabs(sample[0].omega);
    const float nativeLimit = 0.25f * 3.14159265358979323846f * params.physicsHz;
    if (!(capped > nativeLimit * 0.7f) || capped > nativeLimit * 1.08f) {
      return fail("rotation limit did not clamp motor");
    }
    bool changed = false;
    CirclePatch unlock;
    unlock.hasLimitRotation = true;
    unlock.limitRotation = false;
    if (!limited.setBodyCircle(1, unlock, changed)) {
      return fail("unlock rotation");
    }
    for (int i = 0; i < 80; ++i) {
      limited.step(dt, params.substeps);
    }
    limited.captureKinematics(sample);
    const float freeOmega = sample.empty() ? 0.0f : std::fabs(sample[0].omega);
    if (!(freeOmega > nativeLimit * 1.15f)) {
      return fail("unlocked circle stayed under the native limit");
    }
  }

  {
    PhysicsWorld beltWorld;
    beltWorld.createEmpty(params);
    beltWorld.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    beltWorld.setGravity(0.0f);
    beltWorld.setSleeping(false);
    SceneBodyRecord left;
    left.desc.id = 1;
    left.desc.shape = ShapeKind::Circle;
    left.desc.kind = BodyKind::Dynamic;
    left.desc.radius = 0.5f;
    left.x = -1.0f;
    left.y = 4.0f;
    SceneBodyRecord right = left;
    right.desc.id = 2;
    right.desc.radius = 1.0f;
    right.x = 1.5f;
    if (beltWorld.spawnBody(left) == 0 || beltWorld.spawnBody(right) == 0) {
      return fail("belt radius disks");
    }
    JointCreateDesc belt;
    belt.kind = JointKind::Belt;
    belt.bodyA = 1;
    belt.bodyB = 2;
    if (beltWorld.createJoint(belt) == 0) {
      return fail("belt radius joint");
    }
    CirclePatch shrink;
    shrink.hasRadius = true;
    shrink.radius = 0.25f;
    bool beltChanged = false;
    if (!beltWorld.setBodyCircle(1, shrink, beltChanged) || !beltChanged) {
      return fail("belt radius edit");
    }
    const std::uint32_t leftPin = beltWorld.createJoint(JointCreateDesc{JointKind::Revolute, 0, 1, -1.0f, 4.0f, -1.0f, 4.0f});
    const std::uint32_t rightPin = beltWorld.createJoint(JointCreateDesc{JointKind::Revolute, 0, 2, 1.5f, 4.0f, 1.5f, 4.0f});
    JointPatch drive;
    drive.hasEnableMotor = true;
    drive.enableMotor = true;
    drive.hasMotorSpeed = true;
    drive.motorSpeed = 4.0f;
    drive.hasMaxMotorForce = true;
    drive.maxMotorForce = 80.0f;
    bool driveChanged = false;
    if (leftPin == 0 || rightPin == 0 || !beltWorld.setJointProperties(leftPin, drive, driveChanged)) {
      return fail("belt radius pins");
    }
    const float beltDt = 1.0f / params.physicsHz;
    for (int i = 0; i < 320; ++i) {
      beltWorld.step(beltDt, params.substeps);
    }
    std::vector<BodyKinematics> beltSample;
    beltWorld.captureKinematics(beltSample);
    const BodyKinematics* leftPose = nullptr;
    const BodyKinematics* rightPose = nullptr;
    for (const BodyKinematics& sample : beltSample) {
      if (sample.id == 1) {
        leftPose = &sample;
      }
      if (sample.id == 2) {
        rightPose = &sample;
      }
    }
    if (!leftPose || !rightPose || std::fabs(rightPose->omega) < 0.4f ||
        std::fabs(leftPose->omega / rightPose->omega - 4.0f) > 0.6f) {
      return fail("belt ignored the edited radius");
    }
  }

  {
    PhysicsWorld couple;
    couple.createEmpty(params);
    couple.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    couple.setGravity(0.0f);
    couple.setSleeping(false);
    SceneBodyRecord left;
    left.desc.id = 1;
    left.desc.shape = ShapeKind::Circle;
    left.desc.kind = BodyKind::Dynamic;
    left.desc.radius = 0.5f;
    left.x = -2.0f;
    left.y = 4.0f;
    SceneBodyRecord right = left;
    right.desc.id = 2;
    right.desc.radius = 0.8f;
    right.x = 2.0f;
    if (couple.spawnBody(left) == 0 || couple.spawnBody(right) == 0) {
      return fail("coupling radius disks");
    }
    JointCreateDesc coupling;
    coupling.kind = JointKind::Coupling;
    coupling.bodyA = 1;
    coupling.bodyB = 2;
    if (couple.createJoint(coupling) == 0) {
      return fail("coupling radius joint");
    }
    CirclePatch shrink;
    shrink.hasRadius = true;
    shrink.radius = 0.25f;
    bool couplingChanged = false;
    if (!couple.setBodyCircle(1, shrink, couplingChanged) || !couplingChanged || couple.findStaticBody(1) == nullptr ||
        std::fabs(couple.findStaticBody(1)->radius - 0.25f) > 1.0e-5f) {
      return fail("coupling radius edit");
    }
    const std::uint32_t leftPin = couple.createJoint(JointCreateDesc{JointKind::Revolute, 0, 1, -2.0f, 4.0f, -2.0f, 4.0f});
    const std::uint32_t rightPin = couple.createJoint(JointCreateDesc{JointKind::Revolute, 0, 2, 2.0f, 4.0f, 2.0f, 4.0f});
    JointPatch drive;
    drive.hasEnableMotor = true;
    drive.enableMotor = true;
    drive.hasMotorSpeed = true;
    drive.motorSpeed = 4.0f;
    drive.hasMaxMotorForce = true;
    drive.maxMotorForce = 80.0f;
    bool driveChanged = false;
    if (leftPin == 0 || rightPin == 0 || !couple.setJointProperties(leftPin, drive, driveChanged)) {
      return fail("coupling radius pins");
    }
    const float coupleDt = 1.0f / params.physicsHz;
    for (int i = 0; i < 240; ++i) {
      couple.step(coupleDt, params.substeps);
    }
    std::vector<BodyKinematics> coupleSample;
    couple.captureKinematics(coupleSample);
    const BodyKinematics* leftPose = nullptr;
    const BodyKinematics* rightPose = nullptr;
    for (const BodyKinematics& sample : coupleSample) {
      if (sample.id == 1) {
        leftPose = &sample;
      }
      if (sample.id == 2) {
        rightPose = &sample;
      }
    }
    if (!leftPose || !rightPose || std::fabs(rightPose->omega) < 1.0f || std::fabs(leftPose->omega - rightPose->omega) > 0.35f) {
      return fail("coupling ratio changed after radius edit");
    }
  }

  {
    PhysicsWorld edit;
    edit.createEmpty(params);
    edit.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    edit.setGravity(0.0f);
    SceneBodyRecord disk;
    disk.desc.id = 1;
    disk.desc.shape = ShapeKind::Circle;
    disk.desc.kind = BodyKind::Dynamic;
    disk.desc.radius = 0.5f;
    disk.x = 0.0f;
    disk.y = 4.0f;
    if (edit.spawnBody(disk) == 0) {
      return fail("world hinge disk");
    }
    JointCreateDesc hinge;
    hinge.kind = JointKind::Revolute;
    hinge.bodyA = 0;
    hinge.bodyB = 1;
    hinge.anchorAx = 0.0f;
    hinge.anchorAy = 4.0f;
    hinge.anchorBx = 0.0f;
    hinge.anchorBy = 4.0f;
    const std::uint32_t hingeId = edit.createJoint(hinge);
    JointCreateDesc weld = hinge;
    weld.kind = JointKind::Weld;
    weld.anchorAy = 4.0f;
    SceneBodyRecord welded = disk;
    welded.desc.id = 2;
    welded.x = 3.0f;
    if (edit.spawnBody(welded) == 0) {
      return fail("world weld disk");
    }
    weld.bodyB = 2;
    weld.anchorAx = 3.0f;
    weld.anchorBx = 3.0f;
    const std::uint32_t weldId = edit.createJoint(weld);
    JointCreateDesc spring;
    spring.kind = JointKind::Distance;
    spring.bodyA = 0;
    spring.bodyB = 1;
    spring.anchorAx = -2.0f;
    spring.anchorAy = 4.0f;
    spring.anchorBx = 0.0f;
    spring.anchorBy = 4.0f;
    const std::uint32_t springId = edit.createJoint(spring);
    if (hingeId == 0 || weldId == 0 || springId == 0) {
      return fail("world edit joints");
    }
    if (!edit.setBodyTransform(1, 1.5f, 5.0f, 0.4f) || !edit.setBodyTransform(2, 4.0f, 4.5f, 0.3f)) {
      return fail("paused world transform");
    }
    const JointRecord* hingeJoint = edit.findJoint(hingeId);
    const JointRecord* weldJoint = edit.findJoint(weldId);
    const JointRecord* springJoint = edit.findJoint(springId);
    if (!hingeJoint || std::fabs(hingeJoint->localAnchorA.x - 1.5f) > 1.0e-3f || std::fabs(hingeJoint->localAnchorA.y - 5.0f) > 1.0e-3f ||
        std::fabs(hingeJoint->localAnchorB.x) > 1.0e-3f || std::fabs(hingeJoint->localAnchorB.y) > 1.0e-3f) {
      return fail("world hinge did not follow paused move");
    }
    if (!weldJoint || std::fabs(weldJoint->localAnchorA.x - 4.0f) > 1.0e-3f || std::fabs(weldJoint->localAnchorA.y - 4.5f) > 1.0e-3f ||
        std::fabs(weldJoint->localAngleA - 0.3f) > 0.01f) {
      return fail("world weld did not follow paused move");
    }
    if (!springJoint || std::fabs(springJoint->localAnchorA.x + 2.0f) > 1.0e-4f || std::fabs(springJoint->localAnchorA.y - 4.0f) > 1.0e-4f) {
      return fail("world spring moved with the body");
    }
    const float dt = 1.0f / params.physicsHz;
    for (int i = 0; i < 30; ++i) {
      edit.step(dt, params.substeps);
    }
    SceneCapture after;
    edit.captureScene(after);
    const SceneBodyRecord* moved = nullptr;
    for (const SceneBodyRecord& body : after.bodies) {
      if (body.desc.id == 1) {
        moved = &body;
      }
    }
    if (!moved || std::fabs(moved->x - 1.5f) > 0.05f || std::fabs(moved->y - 5.0f) > 0.05f) {
      return fail("world hinge snapped back after simulation");
    }
    const JointRecord* simulatedHinge = edit.findJoint(hingeId);
    if (!simulatedHinge || std::fabs(simulatedHinge->localAnchorA.x - 1.5f) > 0.05f || std::fabs(simulatedHinge->localAnchorA.y - 5.0f) > 0.05f) {
      return fail("simulation moved the world hinge");
    }
    const float hingeBeforeX = simulatedHinge->localAnchorA.x;
    const float hingeBeforeY = simulatedHinge->localAnchorA.y;
    const JointRecord* weldBefore = edit.findJoint(weldId);
    if (!weldBefore) {
      return fail("world weld missing before group move");
    }
    const float weldBeforeX = weldBefore->localAnchorA.x;
    const float weldBeforeY = weldBefore->localAnchorA.y;
    SceneCapture beforeGroup;
    edit.captureScene(beforeGroup);
    const SceneBodyRecord* bodyBefore1 = nullptr;
    const SceneBodyRecord* bodyBefore2 = nullptr;
    for (const SceneBodyRecord& body : beforeGroup.bodies) {
      if (body.desc.id == 1) {
        bodyBefore1 = &body;
      }
      if (body.desc.id == 2) {
        bodyBefore2 = &body;
      }
    }
    if (!bodyBefore1 || !bodyBefore2 || !edit.transformBodies({1, 2}, {2.0f, 4.5f}, {5.2f, 4.7f}, {bodyBefore1->angle, bodyBefore2->angle})) {
      return fail("group world transform");
    }
    hingeJoint = edit.findJoint(hingeId);
    weldJoint = edit.findJoint(weldId);
    if (!hingeJoint || std::fabs(hingeJoint->localAnchorA.x - (hingeBeforeX + 2.0f - bodyBefore1->x)) > 1.0e-3f ||
        std::fabs(hingeJoint->localAnchorA.y - (hingeBeforeY + 5.2f - bodyBefore1->y)) > 1.0e-3f) {
      return fail("group move skipped the world hinge");
    }
    if (!weldJoint || std::fabs(weldJoint->localAnchorA.x - (weldBeforeX + 4.5f - bodyBefore2->x)) > 1.0e-3f ||
        std::fabs(weldJoint->localAnchorA.y - (weldBeforeY + 4.7f - bodyBefore2->y)) > 1.0e-3f) {
      return fail("group move skipped the world weld");
    }
    if (!edit.setBodyTransform(1, 1.5f, 5.0f, 0.4f)) {
      return fail("repeat world transform");
    }
    SceneCapture saved;
    edit.captureScene(saved);
    PhysicsWorld loaded;
    loaded.createEmpty(params);
    const JointRecord* savedHinge = edit.findJoint(hingeId);
    if (!loaded.loadScene(saved) || loaded.findJoint(hingeId) == nullptr || savedHinge == nullptr ||
        std::fabs(loaded.findJoint(hingeId)->localAnchorA.x - savedHinge->localAnchorA.x) > 1.0e-4f ||
        std::fabs(loaded.findJoint(hingeId)->localAnchorA.y - savedHinge->localAnchorA.y) > 1.0e-4f) {
      return fail("moved world hinge was not saved");
    }
  }

  {
    PhysicsWorld layers;
    layers.createEmpty(params);
    layers.configureWorld({-8.0f, 0.0f, 8.0f, 12.0f}, {false, false, true, false});
    auto makeBox = [](std::uint32_t id, float x, float y, std::uint16_t mask) {
      SceneBodyRecord body;
      body.desc.id = id;
      body.desc.shape = ShapeKind::Box;
      body.desc.kind = BodyKind::Dynamic;
      body.desc.halfWidth = 0.4f;
      body.desc.halfHeight = 0.4f;
      body.desc.collisionLayers = mask;
      body.x = x;
      body.y = y;
      body.density = 1.0f;
      return body;
    };
    if (layers.spawnBody(makeBox(1, -2.0f, 3.0f, 1)) != 1 || layers.spawnBody(makeBox(2, -1.3f, 3.0f, 1)) != 2 ||
        layers.spawnBody(makeBox(3, 2.0f, 3.0f, 2)) != 3 || layers.spawnBody(makeBox(4, 2.7f, 3.0f, 3)) != 4 ||
        layers.spawnBody(makeBox(5, 0.0f, 3.0f, 0)) != 5) {
      return fail("collision layer spawn");
    }
    if (layers.findStaticBody(1)->collisionLayers != 1 || layers.findStaticBody(5)->collisionLayers != 0) {
      return fail("default or empty collision layers");
    }
    for (int i = 0; i < 320; ++i) {
      layers.step(1.0f / 320.0f, 4);
    }
    SceneCapture after;
    layers.captureScene(after);
    auto bodyY = [&](std::uint32_t id) {
      for (const SceneBodyRecord& body : after.bodies) {
        if (body.desc.id == id) {
          return body.y;
        }
      }
      return 0.0f;
    };
    if (!(bodyY(1) > 0.35f) || !(bodyY(2) > 0.35f)) {
      return fail("same-layer bodies missed the floor");
    }
    if (!(std::fabs(bodyY(1) - bodyY(2)) < 1.2f)) {
      return fail("same-layer bodies did not interact");
    }
    if (!(bodyY(5) < -0.2f)) {
      return fail("empty-layer body collided with the floor");
    }
    CollisionPatch toShared;
    toShared.hasMask = true;
    toShared.mask = 3;
    bool changed = false;
    SceneCapture beforeChange;
    layers.captureScene(beforeChange);
    const SceneBodyRecord* body3Before = nullptr;
    for (const SceneBodyRecord& body : beforeChange.bodies) {
      if (body.desc.id == 3) {
        body3Before = &body;
      }
    }
    if (!body3Before) {
      return fail("collision layer body 3 missing before change");
    }
    const float massBefore = body3Before->mass;
    if (!layers.setBodyCollisionLayers(3, toShared, changed) || !changed) {
      return fail("collision layer change");
    }
    CollisionPatch same;
    same.hasMask = true;
    same.mask = 3;
    changed = true;
    if (!layers.setBodyCollisionLayers(3, same, changed) || changed) {
      return fail("repeated collision layer patch was not a noop");
    }
    SceneCapture afterChange;
    layers.captureScene(afterChange);
    const SceneBodyRecord* body3After = nullptr;
    for (const SceneBodyRecord& body : afterChange.bodies) {
      if (body.desc.id == 3) {
        body3After = &body;
      }
    }
    if (!body3After || layers.findStaticBody(3) == nullptr || layers.findStaticBody(3)->id != 3 ||
        std::fabs(body3After->mass - massBefore) > 1.0e-4f * std::max(1.0f, std::fabs(massBefore))) {
      return fail("collision layer change lost body identity");
    }
    JointCreateDesc spring;
    spring.kind = JointKind::Distance;
    spring.bodyA = 1;
    spring.bodyB = 2;
    spring.anchorAx = -2.0f;
    spring.anchorAy = bodyY(1);
    spring.anchorBx = -1.3f;
    spring.anchorBy = bodyY(2);
    spring.collideConnected = false;
    const std::uint32_t springId = layers.createJoint(spring);
    if (springId == 0) {
      return fail("layer spring create");
    }
    bool anchorChanged = false;
    const JointRecord* beforeAnchor = layers.findJoint(springId);
    const float rest = beforeAnchor ? beforeAnchor->restLength : 0.0f;
    const Vec2 other = beforeAnchor ? beforeAnchor->localAnchorB : Vec2{};
    if (!layers.setJointWorldAnchor(springId, true, -2.15f, bodyY(1) + 0.1f, anchorChanged) || !anchorChanged) {
      return fail("spring anchor update");
    }
    const JointRecord* moved = layers.findJoint(springId);
    if (!moved || moved->id != springId || std::fabs(moved->restLength - rest) > 1.0e-5f ||
        std::fabs(moved->localAnchorB.x - other.x) > 1.0e-5f || std::fabs(moved->localAnchorB.y - other.y) > 1.0e-5f) {
      return fail("spring anchor update changed the other end or rest length");
    }
    SceneCapture saved;
    layers.captureScene(saved);
    PhysicsWorld restored;
    restored.createEmpty(params);
    if (!restored.loadScene(saved) || restored.findStaticBody(5) == nullptr || restored.findStaticBody(5)->collisionLayers != 0 ||
        restored.findJoint(springId) == nullptr ||
        std::fabs(restored.findJoint(springId)->localAnchorA.x - moved->localAnchorA.x) > 1.0e-4f) {
      return fail("collision layers or spring anchors were not restored");
    }
    std::uint32_t hitId = 0;
    float hitX = 0.0f;
    float hitY = 0.0f;
    layers.captureScene(after);
    float emptyX = 0.0f;
    float emptyY = 0.0f;
    for (const SceneBodyRecord& body : after.bodies) {
      if (body.desc.id == 5) {
        emptyX = body.x;
        emptyY = body.y;
      }
    }
    if (!layers.findDynamicBody(emptyX, emptyY, hitId, hitX, hitY) || hitId != 5) {
      return fail("empty-layer body was not pickable");
    }
    if (!layers.pointerDown(emptyX, emptyY) || !layers.dragState().active || layers.dragState().bodyId != 5) {
      return fail("empty-layer body was not draggable");
    }
    layers.pointerUp();
    std::vector<std::uint32_t> cloned;
    if (!layers.cloneBodies({5}, 0.4f, 0.2f, cloned) || cloned.size() != 1 || layers.findStaticBody(cloned[0])->collisionLayers != 0) {
      return fail("clone lost empty collision layers");
    }
    CirclePatch unlock;
    unlock.hasLimitRotation = true;
    unlock.limitRotation = false;
    SceneBodyRecord circle;
    circle.desc.id = 0;
    circle.desc.shape = ShapeKind::Circle;
    circle.desc.kind = BodyKind::Dynamic;
    circle.desc.radius = 0.3f;
    circle.desc.collisionLayers = 4;
    circle.x = -4.0f;
    circle.y = 4.0f;
    const std::uint32_t circleId = layers.spawnBody(circle);
    bool circleChanged = false;
    if (circleId == 0 || !layers.setBodyCircle(circleId, unlock, circleChanged) || layers.findStaticBody(circleId)->collisionLayers != 4) {
      return fail("limitRotation recreate lost collision layers");
    }

    PhysicsWorld masks;
    masks.createEmpty(params);
    masks.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    masks.setGravity(0.0f);
    auto flyer = [](std::uint32_t id, float x, float y, float vx, std::uint16_t mask) {
      SceneBodyRecord body;
      body.desc.id = id;
      body.desc.shape = ShapeKind::Box;
      body.desc.kind = BodyKind::Dynamic;
      body.desc.halfWidth = 0.4f;
      body.desc.halfHeight = 0.4f;
      body.desc.collisionLayers = mask;
      body.x = x;
      body.y = y;
      body.vx = vx;
      body.density = 1.0f;
      return body;
    };
    if (masks.spawnBody(flyer(1, -0.6f, 2.0f, 2.0f, 1)) != 1 || masks.spawnBody(flyer(2, 0.6f, 2.0f, -2.0f, 1)) != 2 ||
        masks.spawnBody(flyer(3, -0.6f, 4.0f, 2.0f, 1)) != 3 || masks.spawnBody(flyer(4, 0.6f, 4.0f, -2.0f, 2)) != 4 ||
        masks.spawnBody(flyer(5, -0.6f, 6.0f, 2.0f, 1)) != 5 || masks.spawnBody(flyer(6, 0.6f, 6.0f, -2.0f, 3)) != 6 ||
        masks.spawnBody(flyer(7, -0.6f, 8.0f, 2.0f, 0)) != 7 || masks.spawnBody(flyer(8, 0.6f, 8.0f, -2.0f, 1)) != 8) {
      return fail("mask collision spawn");
    }
    for (int i = 0; i < 80; ++i) {
      masks.step(1.0f / 320.0f, 4);
    }
    SceneCapture maskScene;
    masks.captureScene(maskScene);
    auto speed = [&](std::uint32_t id) {
      for (const SceneBodyRecord& body : maskScene.bodies) {
        if (body.desc.id == id) {
          return body.vx;
        }
      }
      return 0.0f;
    };
    if (!(speed(1) < 1.2f) || !(speed(2) > -1.2f) || !(speed(5) < 1.2f) || !(speed(6) > -1.2f)) {
      return fail("same or overlapping layer bodies did not collide");
    }
    if (!(speed(3) > 1.5f) || !(speed(4) < -1.5f) || !(speed(7) > 1.5f) || !(speed(8) < -1.5f)) {
      return fail("different or empty masks collided");
    }
  }

  {
    Simulation layersSim;
    layersSim.start();
    layersSim.newEmptyScene();
    SceneBodyRecord left;
    left.desc.id = 1;
    left.desc.shape = ShapeKind::Box;
    left.desc.kind = BodyKind::Dynamic;
    left.desc.halfWidth = 0.3f;
    left.desc.halfHeight = 0.3f;
    left.desc.collisionLayers = 1;
    left.x = -1.0f;
    left.y = 3.0f;
    SceneBodyRecord right = left;
    right.desc.id = 2;
    right.desc.collisionLayers = 4;
    right.x = 1.0f;
    if (layersSim.spawnBody(left) != 1 || layersSim.spawnBody(right) != 2) {
      layersSim.stop();
      return fail("group layer spawn");
    }
    EditorOp reject;
    reject.kind = EditorOpKind::CollisionLayers;
    reject.bodyIds = {1, 99};
    reject.collision.hasMask = true;
    reject.collision.mask = 8;
    const EditorOpResult rejected = layersSim.editorOp(reject);
    SceneCapture rejectedScene = layersSim.captureScene();
    std::uint16_t kept = 0;
    for (const SceneBodyRecord& body : rejectedScene.bodies) {
      if (body.desc.id == 1) {
        kept = body.desc.collisionLayers;
      }
    }
    if (rejected.ok || kept != 1) {
      layersSim.stop();
      return fail("rejected group layer change mutated a valid body");
    }
    EditorOp accept;
    accept.kind = EditorOpKind::CollisionLayers;
    accept.bodyIds = {1, 2};
    accept.collision.hasMask = true;
    accept.collision.mask = 5;
    const EditorOpResult accepted = layersSim.editorOp(accept);
    SceneCapture acceptedScene = layersSim.captureScene();
    bool mixedOk = accepted.ok && accepted.changed;
    for (const SceneBodyRecord& body : acceptedScene.bodies) {
      if ((body.desc.id == 1 || body.desc.id == 2) && body.desc.collisionLayers != 5) {
        mixedOk = false;
      }
    }
    layersSim.stop();
    if (!mixedOk) {
      return fail("successful mixed group layer change");
    }
  }

  {
    auto spinScene = [&](PhysicsWorld& target) {
      target.createEmpty(params);
      target.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
      target.setGravity(0.0f);
    };
    auto addDisk = [](PhysicsWorld& target, std::uint32_t id, float x, float radius, float density) {
      SceneBodyRecord body;
      body.desc.id = id;
      body.desc.shape = ShapeKind::Circle;
      body.desc.kind = BodyKind::Dynamic;
      body.desc.radius = radius;
      body.x = x;
      body.y = 4.0f;
      body.density = density;
      return target.spawnBody(body);
    };
    auto hingeAt = [](PhysicsWorld& target, std::uint32_t bodyId, float x) {
      JointCreateDesc hinge;
      hinge.kind = JointKind::Revolute;
      hinge.bodyA = 0;
      hinge.bodyB = bodyId;
      hinge.anchorAx = x;
      hinge.anchorAy = 4.0f;
      hinge.anchorBx = x;
      hinge.anchorBy = 4.0f;
      return target.createJoint(hinge);
    };
    auto driveHinge = [](PhysicsWorld& target, std::uint32_t jointId, float speed, float torque) {
      JointPatch patch;
      patch.hasEnableMotor = true;
      patch.enableMotor = true;
      patch.hasMotorSpeed = true;
      patch.motorSpeed = speed;
      patch.hasMaxMotorForce = true;
      patch.maxMotorForce = torque;
      bool changed = false;
      return target.setJointProperties(jointId, patch, changed);
    };
    auto makeRigid = [](PhysicsWorld& target, std::uint32_t jointId) {
      JointPatch patch;
      patch.hasRigidSync = true;
      patch.rigidSync = true;
      bool changed = false;
      return target.setJointProperties(jointId, patch, changed);
    };
    auto phaseOf = [](PhysicsWorld& target, std::uint32_t id, float& previous, double& phase, bool& ready) {
      SceneCapture scene;
      target.captureScene(scene);
      for (const SceneBodyRecord& body : scene.bodies) {
        if (body.desc.id != id) {
          continue;
        }
        if (ready) {
          float delta = body.angle - previous;
          while (delta > 3.14159265f) {
            delta -= 6.2831853f;
          }
          while (delta < -3.14159265f) {
            delta += 6.2831853f;
          }
          phase += delta;
        }
        previous = body.angle;
        ready = true;
        return body.omega;
      }
      return 0.0f;
    };

    PhysicsWorld rigidCouple;
    spinScene(rigidCouple);
    addDisk(rigidCouple, 1, -2.0f, 0.45f, 1.0f);
    addDisk(rigidCouple, 2, 2.0f, 0.45f, 1.0f);
    rigidCouple.setBodyTransform(2, 2.0f, 4.0f, 0.7f);
    JointCreateDesc couple;
    couple.kind = JointKind::Coupling;
    couple.bodyA = 1;
    couple.bodyB = 2;
    const std::uint32_t coupleId = rigidCouple.createJoint(couple);
    if (coupleId == 0 || !makeRigid(rigidCouple, coupleId)) {
      return fail("rigid coupling create");
    }
    const std::uint32_t couplePin = hingeAt(rigidCouple, 1, -2.0f);
    hingeAt(rigidCouple, 2, 2.0f);
    driveHinge(rigidCouple, couplePin, 5.0f, 40.0f);
    float prevA = 0.0f;
    float prevB = 0.0f;
    double phaseA = 0.0;
    double phaseB = 0.0;
    bool readyA = false;
    bool readyB = false;
    phaseOf(rigidCouple, 1, prevA, phaseA, readyA);
    phaseOf(rigidCouple, 2, prevB, phaseB, readyB);
    const double startDiff = phaseA - phaseB;
    for (int i = 0; i < 480; ++i) {
      if (i == 160) {
        driveHinge(rigidCouple, couplePin, -4.0f, 40.0f);
      }
      if (i == 320) {
        driveHinge(rigidCouple, couplePin, 0.0f, 40.0f);
      }
      rigidCouple.step(1.0f / 320.0f, 4);
      phaseOf(rigidCouple, 1, prevA, phaseA, readyA);
      phaseOf(rigidCouple, 2, prevB, phaseB, readyB);
    }
    if (std::fabs((phaseA - phaseB) - startDiff) > 0.1 * 3.14159265 / 180.0) {
      return fail("rigid coupling phase drifted");
    }

    PhysicsWorld rigidBelt;
    spinScene(rigidBelt);
    addDisk(rigidBelt, 1, -2.0f, 0.4f, 1.0f);
    addDisk(rigidBelt, 2, 2.0f, 0.8f, 4.0f);
    JointCreateDesc beltJoint;
    beltJoint.kind = JointKind::Belt;
    beltJoint.bodyA = 1;
    beltJoint.bodyB = 2;
    const std::uint32_t rigidBeltId = rigidBelt.createJoint(beltJoint);
    if (rigidBeltId == 0 || !makeRigid(rigidBelt, rigidBeltId)) {
      return fail("rigid belt create");
    }
    const std::uint32_t beltDrive = hingeAt(rigidBelt, 1, -2.0f);
    hingeAt(rigidBelt, 2, 2.0f);
    driveHinge(rigidBelt, beltDrive, 8.0f, 30.0f);
    prevA = prevB = 0.0f;
    phaseA = phaseB = 0.0;
    readyA = readyB = false;
    phaseOf(rigidBelt, 1, prevA, phaseA, readyA);
    phaseOf(rigidBelt, 2, prevB, phaseB, readyB);
    for (int i = 0; i < 640; ++i) {
      if (i == 200) {
        rigidBelt.applyForceToCenter(2, 0.0f, -25.0f);
      }
      rigidBelt.step(1.0f / 320.0f, 4);
      phaseOf(rigidBelt, 1, prevA, phaseA, readyA);
      phaseOf(rigidBelt, 2, prevB, phaseB, readyB);
    }
    const double beltPhase = std::fabs(phaseA - 2.0 * phaseB);
    SceneCapture beltNow;
    rigidBelt.captureScene(beltNow);
    float omegaSmall = 0.0f;
    float omegaLarge = 0.0f;
    for (const SceneBodyRecord& body : beltNow.bodies) {
      if (body.desc.id == 1) {
        omegaSmall = body.omega;
      }
      if (body.desc.id == 2) {
        omegaLarge = body.omega;
      }
    }
    if (beltPhase > 0.1 * 3.14159265 / 180.0 || omegaSmall * omegaLarge < 0.0f || std::fabs(omegaSmall / omegaLarge - 2.0f) > 0.05f) {
      return fail("rigid belt lost ratio or phase");
    }

    PhysicsWorld chain;
    spinScene(chain);
    addDisk(chain, 1, -3.0f, 0.4f, 1.0f);
    addDisk(chain, 2, 0.0f, 0.4f, 1.0f);
    addDisk(chain, 3, 3.0f, 0.8f, 1.0f);
    JointCreateDesc chainCouple = couple;
    chainCouple.bodyA = 1;
    chainCouple.bodyB = 2;
    JointCreateDesc chainBelt = beltJoint;
    chainBelt.bodyA = 2;
    chainBelt.bodyB = 3;
    const std::uint32_t chainCoupleId = chain.createJoint(chainCouple);
    const std::uint32_t chainBeltId = chain.createJoint(chainBelt);
    if (!makeRigid(chain, chainCoupleId) || !makeRigid(chain, chainBeltId)) {
      return fail("rigid chain create");
    }
    const std::uint32_t chainPin = hingeAt(chain, 1, -3.0f);
    hingeAt(chain, 2, 0.0f);
    const std::uint32_t blockPin = hingeAt(chain, 3, 3.0f);
    driveHinge(chain, chainPin, 6.0f, 12.0f);
    driveHinge(chain, blockPin, 0.0f, 80.0f);
    for (int i = 0; i < 320; ++i) {
      chain.step(1.0f / 320.0f, 4);
    }
    SceneCapture blocked;
    chain.captureScene(blocked);
    float blockedOmega = 0.0f;
    for (const SceneBodyRecord& body : blocked.bodies) {
      if (body.desc.id == 1) {
        blockedOmega = body.omega;
      }
      if (!std::isfinite(body.omega)) {
        return fail("blocked rigid chain produced NaN");
      }
    }
    if (std::fabs(blockedOmega) > 1.0f) {
      return fail("blocked rigid chain kept spinning");
    }

    PhysicsWorld loop;
    spinScene(loop);
    addDisk(loop, 1, -2.0f, 0.4f, 1.0f);
    addDisk(loop, 2, 0.0f, 0.4f, 1.0f);
    addDisk(loop, 3, 2.0f, 0.4f, 1.0f);
    JointCreateDesc loopBelt = beltJoint;
    loopBelt.bodyA = 1;
    loopBelt.bodyB = 2;
    const std::uint32_t loopAB = loop.createJoint(loopBelt);
    loopBelt.bodyA = 2;
    loopBelt.bodyB = 3;
    const std::uint32_t loopBC = loop.createJoint(loopBelt);
    loopBelt.bodyA = 3;
    loopBelt.bodyB = 1;
    if (!makeRigid(loop, loopAB) || !makeRigid(loop, loopBC) || loop.createJoint(loopBelt) == 0) {
      return fail("compatible rigid loop rejected");
    }
    const std::uint32_t loopClose = loop.findJoint(3) ? 3 : 0;
    if (loopClose == 0 || !makeRigid(loop, loopClose)) {
      return fail("compatible rigid loop was not accepted");
    }
    for (int i = 0; i < 160; ++i) {
      loop.step(1.0f / 320.0f, 4);
    }

    PhysicsWorld conflict;
    spinScene(conflict);
    addDisk(conflict, 1, -2.0f, 0.4f, 1.0f);
    addDisk(conflict, 2, 0.0f, 0.4f, 1.0f);
    addDisk(conflict, 3, 2.0f, 0.8f, 1.0f);
    JointCreateDesc badCouple = couple;
    badCouple.bodyA = 1;
    badCouple.bodyB = 2;
    const std::uint32_t badAB = conflict.createJoint(badCouple);
    JointCreateDesc badBelt = beltJoint;
    badBelt.bodyA = 2;
    badBelt.bodyB = 3;
    const std::uint32_t badBC = conflict.createJoint(badBelt);
    badCouple.bodyA = 3;
    badCouple.bodyB = 1;
    const std::uint32_t badCA = conflict.createJoint(badCouple);
    if (!makeRigid(conflict, badAB) || !makeRigid(conflict, badBC) || badCA == 0 || makeRigid(conflict, badCA)) {
      return fail("incompatible rigid loop was not rejected");
    }

    PhysicsWorld persist;
    spinScene(persist);
    addDisk(persist, 1, -1.5f, 0.4f, 1.0f);
    addDisk(persist, 2, 1.5f, 0.4f, 1.0f);
    JointCreateDesc persistCouple = couple;
    persistCouple.bodyA = 1;
    persistCouple.bodyB = 2;
    const std::uint32_t persistId = persist.createJoint(persistCouple);
    if (!makeRigid(persist, persistId)) {
      return fail("persist rigid enable");
    }
    persist.setBodyVelocity(1, false, 0.0f, false, 0.0f, true, 3.0f);
    persist.setBodyVelocity(2, false, 0.0f, false, 0.0f, true, 3.0f);
    for (int i = 0; i < 200; ++i) {
      persist.step(1.0f / 320.0f, 4);
    }
    SceneCapture persisted;
    persist.captureScene(persisted);
    const JointRecord* savedJoint = persist.findJoint(persistId);
    if (!savedJoint || !savedJoint->rigidSync || !savedJoint->phaseStored) {
      return fail("rigid phase was not stored");
    }
    const double savedTarget = savedJoint->phaseTarget;
    PhysicsWorld loaded;
    loaded.createEmpty(params);
    if (!loaded.loadScene(persisted) || loaded.findJoint(persistId) == nullptr || !loaded.findJoint(persistId)->rigidSync ||
        std::fabs(loaded.findJoint(persistId)->phaseTarget - savedTarget) > 1.0e-6) {
      return fail("rigid phase restore changed the target");
    }
    persist.setBodyTransform(1, -1.5f, 4.0f, 1.1f);
    if (std::fabs(persist.findJoint(persistId)->phaseTarget - savedTarget) < 1.0e-4) {
      return fail("paused rotation did not redefine rigid phase");
    }
    JointPatch ordinary;
    ordinary.hasRigidSync = true;
    ordinary.rigidSync = false;
    bool ordinaryChanged = false;
    if (!persist.setJointProperties(persistId, ordinary, ordinaryChanged) || persist.findJoint(persistId)->rigidSync) {
      return fail("rigid mode did not switch off");
    }

    PhysicsWorld longRun;
    spinScene(longRun);
    addDisk(longRun, 1, -1.2f, 0.35f, 1.0f);
    addDisk(longRun, 2, 1.2f, 0.35f, 1.0f);
    JointCreateDesc longCouple = couple;
    longCouple.bodyA = 1;
    longCouple.bodyB = 2;
    const std::uint32_t longId = longRun.createJoint(longCouple);
    if (!makeRigid(longRun, longId)) {
      return fail("long rigid coupling");
    }
    hingeAt(longRun, 1, -1.2f);
    hingeAt(longRun, 2, 1.2f);
    longRun.setBodyVelocity(1, false, 0.0f, false, 0.0f, true, 20.0f);
    longRun.setBodyVelocity(2, false, 0.0f, false, 0.0f, true, 20.0f);
    prevA = prevB = 0.0f;
    phaseA = phaseB = 0.0;
    readyA = readyB = false;
    phaseOf(longRun, 1, prevA, phaseA, readyA);
    phaseOf(longRun, 2, prevB, phaseB, readyB);
    const int longSteps = static_cast<int>(std::ceil(1000.0 * 6.283185307179586 / 20.0 * 320.0));
    for (int i = 0; i < longSteps; ++i) {
      longRun.step(1.0f / 320.0f, 4);
      if ((i % 40) == 0) {
        phaseOf(longRun, 1, prevA, phaseA, readyA);
        phaseOf(longRun, 2, prevB, phaseB, readyB);
      }
    }
    phaseOf(longRun, 1, prevA, phaseA, readyA);
    phaseOf(longRun, 2, prevB, phaseB, readyB);
    if (!std::isfinite(phaseA) || !std::isfinite(phaseB) || std::fabs(phaseA) < 1000.0 * 6.283185307179586 * 0.9 ||
        std::fabs(phaseA - phaseB) > 0.1 * 3.14159265 / 180.0) {
      return fail("long rigid run lost phase or revolutions");
    }

    auto bodyAwake = [](PhysicsWorld& target, std::uint32_t id) {
      SceneCapture scene;
      target.captureScene(scene);
      for (const SceneBodyRecord& body : scene.bodies) {
        if (body.desc.id == id) {
          return body.awake;
        }
      }
      return false;
    };
    auto bodyOmega = [](PhysicsWorld& target, std::uint32_t id) {
      SceneCapture scene;
      target.captureScene(scene);
      for (const SceneBodyRecord& body : scene.bodies) {
        if (body.desc.id == id) {
          return body.omega;
        }
      }
      return 0.0f;
    };
    auto finiteScene = [](PhysicsWorld& target) {
      SceneCapture scene;
      target.captureScene(scene);
      for (const SceneBodyRecord& body : scene.bodies) {
        if (!std::isfinite(body.x) || !std::isfinite(body.y) || !std::isfinite(body.angle) || !std::isfinite(body.omega)) {
          return false;
        }
      }
      return true;
    };

    for (int workers : {1, 4}) {
      for (int repeat = 0; repeat < 3; ++repeat) {
        PhysicsWorld sleepWorld;
        SimulationParams sleepParams = params;
        sleepParams.workerAuto = false;
        sleepParams.workerCount = workers;
        sleepParams.sleeping = true;
        sleepWorld.createEmpty(sleepParams);
        sleepWorld.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
        sleepWorld.setGravity(0.0f);
        sleepWorld.setSleeping(true);
        addDisk(sleepWorld, 1, -2.0f, 0.4f, 1.0f);
        addDisk(sleepWorld, 2, 2.0f, 0.4f, 1.0f);
        addDisk(sleepWorld, 3, 6.0f, 0.4f, 1.0f);
        JointCreateDesc sleepCouple = couple;
        sleepCouple.bodyA = 1;
        sleepCouple.bodyB = 2;
        const std::uint32_t sleepCoupleId = sleepWorld.createJoint(sleepCouple);
        JointCreateDesc sleepBelt = beltJoint;
        sleepBelt.bodyA = 2;
        sleepBelt.bodyB = 3;
        const std::uint32_t sleepBeltId = sleepWorld.createJoint(sleepBelt);
        if (sleepCoupleId == 0 || sleepBeltId == 0 || !makeRigid(sleepWorld, sleepCoupleId) || !makeRigid(sleepWorld, sleepBeltId)) {
          return fail("sleep transmission create");
        }
        for (int i = 0; i < 480; ++i) {
          sleepWorld.step(1.0f / 320.0f, 4);
        }
        if (bodyAwake(sleepWorld, 1) || bodyAwake(sleepWorld, 2) || bodyAwake(sleepWorld, 3)) {
          return fail("transmission island did not sleep");
        }
        sleepWorld.setBodyVelocity(1, false, 0.0f, false, 0.0f, true, 5.0f);
        for (int i = 0; i < 80; ++i) {
          sleepWorld.step(1.0f / 320.0f, 4);
        }
        if (!finiteScene(sleepWorld) || !bodyAwake(sleepWorld, 2) || !bodyAwake(sleepWorld, 3) || std::fabs(bodyOmega(sleepWorld, 3)) < 0.4f) {
          return fail("sleeping transmission partner did not wake");
        }
      }
    }

    PhysicsWorld contactWake;
    spinScene(contactWake);
    contactWake.setSleeping(true);
    addDisk(contactWake, 1, -2.0f, 0.4f, 1.0f);
    addDisk(contactWake, 2, 2.0f, 0.4f, 1.0f);
    JointCreateDesc contactCouple = couple;
    contactCouple.bodyA = 1;
    contactCouple.bodyB = 2;
    const std::uint32_t contactCoupleId = contactWake.createJoint(contactCouple);
    if (!makeRigid(contactWake, contactCoupleId)) {
      return fail("contact wake coupling");
    }
    for (int i = 0; i < 480; ++i) {
      contactWake.step(1.0f / 320.0f, 4);
    }
    SceneBodyRecord hit;
    hit.desc.id = 3;
    hit.desc.shape = ShapeKind::Circle;
    hit.desc.kind = BodyKind::Dynamic;
    hit.desc.radius = 0.3f;
    hit.x = 2.0f;
    hit.y = 5.2f;
    hit.density = 1.0f;
    hit.vy = -8.0f;
    if (contactWake.spawnBody(hit) != 3) {
      return fail("contact wake projectile");
    }
    contactWake.setGravity(-9.81f);
    for (int i = 0; i < 160; ++i) {
      contactWake.step(1.0f / 320.0f, 4);
    }
    if (!finiteScene(contactWake) || !bodyAwake(contactWake, 1)) {
      return fail("contact wake did not reach sleeping transmission partner");
    }

    PhysicsWorld fast;
    spinScene(fast);
    addDisk(fast, 1, -1.2f, 0.35f, 1.0f);
    addDisk(fast, 2, 1.2f, 0.7f, 1.0f);
    CirclePatch unlock;
    unlock.hasLimitRotation = true;
    unlock.limitRotation = false;
    bool unlocked = false;
    if (!fast.setBodyCircle(1, unlock, unlocked) || !fast.setBodyCircle(2, unlock, unlocked)) {
      return fail("fast rotation unlock");
    }
    JointCreateDesc fastBelt = beltJoint;
    fastBelt.bodyA = 1;
    fastBelt.bodyB = 2;
    const std::uint32_t fastId = fast.createJoint(fastBelt);
    if (!makeRigid(fast, fastId)) {
      return fail("fast rigid belt");
    }
    fast.setBodyVelocity(1, false, 0.0f, false, 0.0f, true, 40.0f);
    fast.setBodyVelocity(2, false, 0.0f, false, 0.0f, true, 20.0f);
    prevA = prevB = 0.0f;
    phaseA = phaseB = 0.0;
    readyA = readyB = false;
    phaseOf(fast, 1, prevA, phaseA, readyA);
    phaseOf(fast, 2, prevB, phaseB, readyB);
    for (int i = 0; i < 320; ++i) {
      if (i == 160) {
        fast.setBodyVelocity(1, false, 0.0f, false, 0.0f, true, -30.0f);
        fast.setBodyVelocity(2, false, 0.0f, false, 0.0f, true, -15.0f);
      }
      fast.step(1.0f / 320.0f, 4);
      phaseOf(fast, 1, prevA, phaseA, readyA);
      phaseOf(fast, 2, prevB, phaseB, readyB);
    }
    if (!std::isfinite(phaseA) || std::fabs(phaseA - 2.0 * phaseB) > 0.1 * 3.14159265 / 180.0) {
      return fail("fast reverse belt lost phase");
    }
    CirclePatch relock = unlock;
    relock.limitRotation = true;
    if (!fast.setBodyCircle(1, relock, unlocked) || !fast.findJoint(fastId) || !fast.findJoint(fastId)->phaseStored) {
      return fail("limitRotation recreate lost belt phase");
    }
    const double fastTarget = fast.findJoint(fastId)->phaseTarget;
    for (int i = 0; i < 80; ++i) {
      fast.step(1.0f / 320.0f, 4);
      phaseOf(fast, 1, prevA, phaseA, readyA);
      phaseOf(fast, 2, prevB, phaseB, readyB);
    }
    if (std::fabs(fast.findJoint(fastId)->phaseTarget - fastTarget) > 1.0e-6 || std::fabs(phaseA - 2.0 * phaseB) > 1.0) {
      return fail("limitRotation recreate jumped belt phase");
    }

    PhysicsWorld savedSpin;
    spinScene(savedSpin);
    addDisk(savedSpin, 1, -1.5f, 0.4f, 1.0f);
    addDisk(savedSpin, 2, 1.5f, 0.8f, 1.0f);
    JointCreateDesc savedBelt = beltJoint;
    savedBelt.bodyA = 1;
    savedBelt.bodyB = 2;
    const std::uint32_t savedBeltId = savedSpin.createJoint(savedBelt);
    savedSpin.setBodyVelocity(1, false, 0.0f, false, 0.0f, true, 12.0f);
    savedSpin.setBodyVelocity(2, false, 0.0f, false, 0.0f, true, 4.0f);
    for (int i = 0; i < 640; ++i) {
      savedSpin.step(1.0f / 320.0f, 4);
    }
    SceneCapture spunSave;
    savedSpin.captureScene(spunSave);
    const JointRecord* spunJoint = savedSpin.findJoint(savedBeltId);
    if (!spunJoint || !spunJoint->phaseStored) {
      return fail("ordinary belt phase missing before save");
    }
    const double savedError = spunJoint->phaseA - 2.0 * spunJoint->phaseB - spunJoint->phaseTarget;
    PhysicsWorld spunLoaded;
    spunLoaded.createEmpty(params);
    if (!spunLoaded.loadScene(spunSave)) {
      return fail("phase error scene restore");
    }
    SceneCapture loadedNow;
    spunLoaded.captureScene(loadedNow);
    for (const SceneBodyRecord& savedBody : spunSave.bodies) {
      const SceneBodyRecord* loadedBody = nullptr;
      for (const SceneBodyRecord& body : loadedNow.bodies) {
        if (body.desc.id == savedBody.desc.id) {
          loadedBody = &body;
        }
      }
      // Box2D restores rotation through an approximate MakeRot/GetAngle roundtrip.
      if (!loadedBody || std::fabs(loadedBody->angle - savedBody.angle) > 0.005f) {
        return fail("load changed physical belt phase");
      }
    }
    const JointRecord* loadedJoint = spunLoaded.findJoint(savedBeltId);
    if (!loadedJoint || std::fabs(loadedJoint->phaseTarget - spunJoint->phaseTarget) > 1.0e-6) {
      return fail("load changed stored belt phase target");
    }
    float loadPrevA = 0.0f;
    float loadPrevB = 0.0f;
    double loadPhaseA = 0.0;
    double loadPhaseB = 0.0;
    bool loadReadyA = false;
    bool loadReadyB = false;
    float loadedPrevA = 0.0f;
    float loadedPrevB = 0.0f;
    double loadedPhaseA = 0.0;
    double loadedPhaseB = 0.0;
    bool loadedReadyA = false;
    bool loadedReadyB = false;
    phaseOf(savedSpin, 1, loadPrevA, loadPhaseA, loadReadyA);
    phaseOf(savedSpin, 2, loadPrevB, loadPhaseB, loadReadyB);
    phaseOf(spunLoaded, 1, loadedPrevA, loadedPhaseA, loadedReadyA);
    phaseOf(spunLoaded, 2, loadedPrevB, loadedPhaseB, loadedReadyB);
    for (int i = 0; i < 40; ++i) {
      savedSpin.step(1.0f / 320.0f, 4);
      spunLoaded.step(1.0f / 320.0f, 4);
      phaseOf(savedSpin, 1, loadPrevA, loadPhaseA, loadReadyA);
      phaseOf(savedSpin, 2, loadPrevB, loadPhaseB, loadReadyB);
      phaseOf(spunLoaded, 1, loadedPrevA, loadedPhaseA, loadedReadyA);
      phaseOf(spunLoaded, 2, loadedPrevB, loadedPhaseB, loadedReadyB);
    }
    if (std::fabs((loadPhaseA - 2.0 * loadPhaseB) - (loadedPhaseA - 2.0 * loadedPhaseB)) > 0.05) {
      return fail("load created a false belt phase jump");
    }
    if (!std::isfinite(savedError)) {
      return fail("saved belt phase error was not finite");
    }

    PhysicsWorld linked;
    spinScene(linked);
    addDisk(linked, 1, -3.0f, 0.4f, 1.0f);
    addDisk(linked, 2, 0.0f, 0.4f, 1.0f);
    addDisk(linked, 3, 3.0f, 0.8f, 1.0f);
    JointCreateDesc linkedCouple = couple;
    linkedCouple.bodyA = 1;
    linkedCouple.bodyB = 2;
    JointCreateDesc linkedBelt = beltJoint;
    linkedBelt.bodyA = 2;
    linkedBelt.bodyB = 3;
    const std::uint32_t linkedCoupleId = linked.createJoint(linkedCouple);
    const std::uint32_t linkedBeltId = linked.createJoint(linkedBelt);
    if (!makeRigid(linked, linkedCoupleId) || !makeRigid(linked, linkedBeltId)) {
      return fail("linked transmission create");
    }
    linked.setBodyVelocity(1, false, 0.0f, false, 0.0f, true, 8.0f);
    linked.setBodyVelocity(2, false, 0.0f, false, 0.0f, true, 8.0f);
    linked.setBodyVelocity(3, false, 0.0f, false, 0.0f, true, 4.0f);
    for (int i = 0; i < 960; ++i) {
      linked.step(1.0f / 320.0f, 4);
    }
    const double beltTarget = linked.findJoint(linkedBeltId)->phaseTarget;
    const double coupleTarget = linked.findJoint(linkedCoupleId)->phaseTarget;
    SceneCapture beforeMove;
    linked.captureScene(beforeMove);
    float angleA = 0.0f;
    float angleB = 0.0f;
    float angleC = 0.0f;
    for (const SceneBodyRecord& body : beforeMove.bodies) {
      if (body.desc.id == 1) {
        angleA = body.angle;
      }
      if (body.desc.id == 2) {
        angleB = body.angle;
      }
      if (body.desc.id == 3) {
        angleC = body.angle;
      }
    }
    if (!linked.setBodyTransform(1, -3.2f, 4.0f, angleA)) {
      return fail("linked translate");
    }
    if (std::fabs(linked.findJoint(linkedBeltId)->phaseTarget - beltTarget) > 1.0e-9 ||
        std::fabs(linked.findJoint(linkedCoupleId)->phaseTarget - coupleTarget) > 1.0e-9) {
      return fail("translation redefined a transmission phase");
    }
    if (!linked.setBodyTransform(1, -3.2f, 4.0f, angleA + 0.4f)) {
      return fail("linked rotate A");
    }
    if (std::fabs(linked.findJoint(linkedBeltId)->phaseTarget - beltTarget) > 1.0e-6) {
      return fail("editing A changed neighboring belt phase");
    }
    if (std::fabs(linked.findJoint(linkedCoupleId)->phaseTarget - coupleTarget) < 1.0e-4) {
      return fail("rotating A did not redefine the coupling phase");
    }
    prevA = prevB = 0.0f;
    phaseA = phaseB = 0.0;
    readyA = readyB = false;
    float prevC = 0.0f;
    double phaseC = 0.0;
    bool readyC = false;
    phaseOf(linked, 2, prevB, phaseB, readyB);
    phaseOf(linked, 3, prevC, phaseC, readyC);
    const double neighborBefore = phaseB - 2.0 * phaseC;
    linked.setBodyVelocity(2, false, 0.0f, false, 0.0f, true, 6.0f);
    linked.setBodyVelocity(3, false, 0.0f, false, 0.0f, true, 3.0f);
    for (int i = 0; i < 160; ++i) {
      linked.step(1.0f / 320.0f, 4);
      phaseOf(linked, 2, prevB, phaseB, readyB);
      phaseOf(linked, 3, prevC, phaseC, readyC);
    }
    if (std::fabs((phaseB - 2.0 * phaseC) - neighborBefore) > 0.05) {
      return fail("neighbor belt unwound after editing A");
    }
    CirclePatch radius = unlock;
    radius.hasRadius = true;
    radius.radius = 0.6f;
    radius.hasLimitRotation = false;
    const double coupleAfterEdit = linked.findJoint(linkedCoupleId)->phaseTarget;
    if (!linked.setBodyCircle(3, radius, unlocked)) {
      return fail("linked radius change");
    }
    if (std::fabs(linked.findJoint(linkedCoupleId)->phaseTarget - coupleAfterEdit) > 1.0e-6) {
      return fail("radius change redefined unrelated coupling");
    }
    if (!linked.transformBodies({1, 2}, {-3.2f, 0.0f}, {4.2f, 4.2f}, {angleA + 0.7f, angleB + 0.2f})) {
      return fail("group rotate");
    }
    SceneCapture clonedLinked;
    std::vector<std::uint32_t> clonedIds;
    if (!linked.cloneBodies({1, 2, 3}, 0.0f, 3.0f, clonedIds) || clonedIds.size() != 3) {
      return fail("linked clone");
    }
    linked.captureScene(clonedLinked);
    const JointRecord* clonedBelt = nullptr;
    for (const JointRecord& joint : clonedLinked.joints) {
      if (joint.kind == JointKind::Belt && joint.bodyA == clonedIds[1] && joint.bodyB == clonedIds[2]) {
        clonedBelt = &joint;
      }
    }
    if (!clonedBelt || !clonedBelt->phaseStored) {
      return fail("cloned belt lost phase");
    }
    (void)angleC;
  }

  {
    auto makeWorld = [](PhysicsWorld& world) {
      SimulationParams params;
      params.workerAuto = false;
      params.workerCount = 1;
      params.sleeping = false;
      world.createEmpty(params);
      world.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
      world.setGravity(0.0f);
    };
    auto spawnPolygon = [](PhysicsWorld& world, const std::vector<Vec2>& vertices, float x, float y, float density, std::uint16_t layers) {
      SceneBodyRecord record;
      record.desc.shape = ShapeKind::Polygon;
      record.desc.kind = BodyKind::Dynamic;
      record.desc.vertices = vertices;
      record.desc.collisionLayers = layers;
      record.x = x;
      record.y = y;
      record.density = density;
      record.friction = 0.2f;
      record.restitution = 0.0f;
      return world.spawnBody(record);
    };

    PhysicsWorld shapes;
    makeWorld(shapes);
    const std::uint32_t convexId = spawnPolygon(shapes, {{0.0f, 0.0f}, {1.2f, 0.0f}, {1.0f, 0.8f}, {0.1f, 0.9f}}, 0.0f, 2.0f, 1.0f, 1);
    std::vector<Vec2> many;
    for (int i = 0; i < 12; ++i) {
      const float a = static_cast<float>(i) * 6.2831853f / 12.0f;
      many.push_back({0.6f * std::cos(a), 0.6f * std::sin(a)});
    }
    const std::uint32_t manyId = spawnPolygon(shapes, many, 3.0f, 2.0f, 1.0f, 1);
    const std::vector<Vec2> ell = {{0.0f, 0.0f}, {2.0f, 0.0f}, {2.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 2.0f}, {0.0f, 2.0f}};
    std::vector<Vec2> clockwise = ell;
    std::reverse(clockwise.begin(), clockwise.end());
    const std::uint32_t ellId = spawnPolygon(shapes, ell, -4.0f, 2.0f, 2.0f, 1);
    const std::uint32_t cwId = spawnPolygon(shapes, clockwise, -4.0f, 6.0f, 2.0f, 1);
    const std::vector<Vec2> uShape = {{0.0f, 0.0f}, {3.0f, 0.0f}, {3.0f, 2.0f}, {2.0f, 2.0f}, {2.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 2.0f}, {0.0f, 2.0f}};
    const std::uint32_t uId = spawnPolygon(shapes, uShape, 6.0f, 2.0f, 1.0f, 1);
    if (convexId == 0 || manyId == 0 || ellId == 0 || cwId == 0 || uId == 0) {
      return fail("polygon spawn");
    }
    {
      const std::vector<Vec2> nearSquare = {{0.0f, 0.0f}, {0.25f, 0.0f}, {0.25f, 0.25f}, {0.0f, 0.25f}};
      const std::vector<Vec2> farSquare = {{4000.0f, 4000.0f}, {4000.25f, 4000.0f}, {4000.25f, 4000.25f}, {4000.0f, 4000.25f}};
      PolygonBuild nearBuild;
      PolygonBuild farBuild;
      if (!buildPolygonCollision(nearSquare, nearBuild) || !buildPolygonCollision(farSquare, farBuild)) {
        return fail("far polygon build");
      }
      if (std::fabs(nearBuild.area - farBuild.area) > 1.0e-5f || std::fabs(nearBuild.area - 0.0625f) > 1.0e-5f) {
        return fail("far polygon area drifted");
      }
      const Vec2 nearCentroid = polygonAreaCentroid(nearSquare);
      const Vec2 farCentroid = polygonAreaCentroid(farSquare);
      if (std::fabs((farCentroid.x - 4000.0f) - nearCentroid.x) > 2.0e-4f ||
          std::fabs((farCentroid.y - 4000.0f) - nearCentroid.y) > 2.0e-4f) {
        return fail("far polygon centroid drifted");
      }
      PhysicsWorld farWorld;
      makeWorld(farWorld);
      farWorld.configureWorld({-5000.0f, -10.0f, 5000.0f, 5000.0f}, {});
      SceneBodyRecord nearRecord;
      nearRecord.desc.shape = ShapeKind::Polygon;
      nearRecord.desc.kind = BodyKind::Dynamic;
      nearRecord.desc.vertices = nearSquare;
      nearRecord.desc.collisionLayers = 1;
      nearRecord.x = 0.0f;
      nearRecord.y = 2.0f;
      nearRecord.density = 2.0f;
      nearRecord.polygonWorldVertices = true;
      SceneBodyRecord farRecord = nearRecord;
      farRecord.desc.vertices = farSquare;
      const std::uint32_t nearId = farWorld.spawnBody(nearRecord);
      const std::uint32_t farId = farWorld.spawnBody(farRecord);
      if (nearId == 0 || farId == 0) {
        return fail("far polygon spawn");
      }
      SceneCapture farCapture;
      farWorld.captureScene(farCapture);
      const SceneBodyRecord* nearBody = nullptr;
      const SceneBodyRecord* farBody = nullptr;
      for (const SceneBodyRecord& body : farCapture.bodies) {
        if (body.desc.id == nearId) {
          nearBody = &body;
        }
        if (body.desc.id == farId) {
          farBody = &body;
        }
      }
      if (!nearBody || !farBody || std::fabs(nearBody->mass - farBody->mass) > 1.0e-4f ||
          std::fabs(nearBody->inertia - farBody->inertia) > 1.0e-4f) {
        return fail("far polygon mass or inertia drifted");
      }
      if (nearBody->desc.vertices.size() != farBody->desc.vertices.size()) {
        return fail("far polygon contour size drifted");
      }
      for (std::size_t i = 0; i < nearBody->desc.vertices.size(); ++i) {
        if (std::fabs(nearBody->desc.vertices[i].x - farBody->desc.vertices[i].x) > 2.0e-4f ||
            std::fabs(nearBody->desc.vertices[i].y - farBody->desc.vertices[i].y) > 2.0e-4f) {
          return fail("far polygon local contour drifted");
        }
      }
    }
    if (shapes.collisionShapeCount(convexId) != 1 || shapes.collisionShapeCount(manyId) < 2 || shapes.collisionShapeCount(ellId) < 2 ||
        shapes.collisionShapeCount(cwId) < 2 || shapes.collisionShapeCount(uId) < 2) {
      return fail("polygon decomposition shape count");
    }
    if (shapes.staticBodies().size() != 5) {
      return fail("polygon created extra bodies");
    }

    SceneCapture massCapture;
    shapes.captureScene(massCapture);
    const SceneBodyRecord* ellBody = nullptr;
    for (const SceneBodyRecord& body : massCapture.bodies) {
      if (body.desc.id == ellId) {
        ellBody = &body;
      }
    }
    float comX = 0.0f;
    float comY = 0.0f;
    if (!ellBody || std::fabs(ellBody->mass - 6.0f) > 0.05f || std::fabs(ellBody->inertia - 11.0f / 3.0f) > 0.08f ||
        !shapes.bodyCenterOfMass(ellId, comX, comY) || std::fabs(comX - (-4.0f + 5.0f / 6.0f)) > 0.05f ||
        std::fabs(comY - (2.0f + 5.0f / 6.0f)) > 0.05f) {
      return fail("concave polygon mass, inertia or center of mass");
    }

    const std::vector<Vec2> comb = {{0.0f, 0.0f}, {4.0f, 0.0f}, {4.0f, 2.0f}, {3.0f, 2.0f}, {3.0f, 1.0f},
                                    {2.4f, 1.0f}, {2.4f, 2.0f}, {1.6f, 2.0f}, {1.6f, 1.0f}, {1.0f, 1.0f},
                                    {1.0f, 2.0f}, {0.0f, 2.0f}};
    const std::uint32_t combId = spawnPolygon(shapes, comb, 10.0f, 2.0f, 1.0f, 1);
    if (combId == 0 || shapes.collisionShapeCount(combId) < 2 || shapes.staticBodies().size() != 6) {
      return fail("multi-notch polygon spawn");
    }

    SceneBodyRecord worldSpawn;
    worldSpawn.desc.shape = ShapeKind::Polygon;
    worldSpawn.desc.kind = BodyKind::Dynamic;
    worldSpawn.desc.vertices = {{10.0f, 4.0f}, {12.0f, 4.0f}, {12.0f, 5.0f}, {11.0f, 5.0f}, {11.0f, 6.0f}, {10.0f, 6.0f}};
    worldSpawn.polygonWorldVertices = true;
    worldSpawn.density = 1.0f;
    const std::uint32_t worldId = shapes.spawnBody(worldSpawn);
    SceneCapture worldCapture;
    shapes.captureScene(worldCapture);
    const SceneBodyRecord* worldBody = nullptr;
    for (const SceneBodyRecord& body : worldCapture.bodies) {
      if (body.desc.id == worldId) {
        worldBody = &body;
      }
    }
    if (worldId == 0 || !worldBody || std::fabs(worldBody->x - (10.0f + 5.0f / 6.0f)) > 0.05f ||
        std::fabs(worldBody->y - (4.0f + 5.0f / 6.0f)) > 0.05f || worldBody->desc.vertices.size() != 6) {
      return fail("world polygon spawn did not recenter");
    }

    SceneBodyRecord contourPoly;
    contourPoly.desc.shape = ShapeKind::Polygon;
    contourPoly.desc.kind = BodyKind::Dynamic;
    contourPoly.desc.vertices = {{0.0f, 0.0f}, {1.4f, 0.0f}, {1.4f, 0.4f}, {0.3f, 0.2f}, {0.0f, 0.8f}};
    contourPoly.x = 14.0f;
    contourPoly.y = 2.0f;
    contourPoly.density = 1.0f;
    const std::uint32_t contourId = shapes.spawnBody(contourPoly);
    if (contourId == 0 || shapes.collisionShapeCount(contourId) < 1) {
      return fail("polygon contour spawn");
    }

    const std::uint32_t beforeInvalid = shapes.staticBodies().size();
    if (spawnPolygon(shapes, {{0.0f, 0.0f}, {1.0f, 0.0f}, {2.0f, 0.0f}}, 0.0f, 0.0f, 1.0f, 1) != 0 ||
        spawnPolygon(shapes, {{0.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}, {1.0f, 0.0f}}, 0.0f, 0.0f, 1.0f, 1) != 0 ||
        spawnPolygon(shapes, {{0.0f, 0.0f}, {1.0f, 0.0f}, {std::numeric_limits<float>::quiet_NaN(), 1.0f}}, 0.0f, 0.0f, 1.0f, 1) != 0 ||
        spawnPolygon(shapes, {{0.0f, 0.0f}, {1.0f, 0.0f}, {std::numeric_limits<float>::infinity(), 1.0f}}, 0.0f, 0.0f, 1.0f, 1) != 0 ||
        spawnPolygon(shapes, {{0.0f, 0.0f}, {0.001f, 0.0f}, {0.0f, 1.0f}}, 0.0f, 0.0f, 1.0f, 1) != 0) {
      return fail("invalid polygon was accepted");
    }
    std::vector<Vec2> tooMany(129, {0.0f, 0.0f});
    for (int i = 0; i < 129; ++i) {
      const float a = static_cast<float>(i) * 6.2831853f / 129.0f;
      tooMany[static_cast<std::size_t>(i)] = {std::cos(a), std::sin(a)};
    }
    if (spawnPolygon(shapes, tooMany, 0.0f, 0.0f, 1.0f, 1) != 0 || shapes.staticBodies().size() != beforeInvalid) {
      return fail("invalid polygon mutated the scene");
    }

    PhysicsWorld collide;
    makeWorld(collide);
    collide.setGravity(-9.81f);
    const std::uint32_t pickId = spawnPolygon(collide, uShape, 0.0f, 0.0f, 1.0f, 1);
    std::uint32_t hitId = 0;
    float hitX = 0.0f;
    float hitY = 0.0f;
    if (pickId == 0 || collide.findDynamicBody(1.5f, 1.55f, hitId, hitX, hitY) || !collide.findDynamicBody(0.5f, 0.5f, hitId, hitX, hitY) ||
        hitId != pickId || collide.pointerDown(1.5f, 1.55f) || !collide.pointerDown(0.5f, 0.5f) ||
        !collide.pointerDown(2.5f, 1.5f)) {
      return fail("concave polygon hit test or drag");
    }
    collide.pointerUp();
    collide.destroyBody(pickId);
    SceneBodyRecord ground;
    ground.desc.shape = ShapeKind::Polygon;
    ground.desc.kind = BodyKind::Static;
    ground.desc.vertices = uShape;
    ground.x = 0.0f;
    ground.y = 0.0f;
    const std::uint32_t groundId = collide.spawnBody(ground);
    SceneBodyRecord notch;
    notch.desc.shape = ShapeKind::Circle;
    notch.desc.kind = BodyKind::Dynamic;
    notch.desc.radius = 0.25f;
    notch.x = 1.5f;
    notch.y = 1.55f;
    const std::uint32_t notchId = collide.spawnBody(notch);
    SceneBodyRecord arm;
    arm.desc.shape = ShapeKind::Circle;
    arm.desc.kind = BodyKind::Dynamic;
    arm.desc.radius = 0.25f;
    arm.x = 0.5f;
    arm.y = 2.4f;
    const std::uint32_t armId = collide.spawnBody(arm);
    SceneBodyRecord rightArm = arm;
    rightArm.x = 2.5f;
    const std::uint32_t rightArmId = collide.spawnBody(rightArm);
    if (groundId == 0 || notchId == 0 || armId == 0 || rightArmId == 0) {
      return fail("concave collision spawn");
    }
    if (!collide.findDynamicBody(0.5f, 2.4f, hitId, hitX, hitY) || hitId != armId) {
      return fail("hit test missed polygon arm body");
    }
    for (int i = 0; i < 180; ++i) {
      collide.step(1.0f / 320.0f, 4);
    }
    SceneCapture fallen;
    collide.captureScene(fallen);
    float notchY = 0.0f;
    float armY = 0.0f;
    float rightArmY = 0.0f;
    for (const SceneBodyRecord& body : fallen.bodies) {
      if (body.desc.id == notchId) {
        notchY = body.y;
      }
      if (body.desc.id == armId) {
        armY = body.y;
      }
      if (body.desc.id == rightArmId) {
        rightArmY = body.y;
      }
    }
    if (!(notchY > 1.05f) || !(notchY < 1.6f) || !(armY > 1.9f) || !(rightArmY > 1.9f)) {
      return fail("concave collision filled the notch or missed the arm");
    }

    PhysicsWorld slide;
    makeWorld(slide);
    slide.setGravity(-9.81f);
    SceneBodyRecord rail;
    rail.desc.shape = ShapeKind::Polygon;
    rail.desc.kind = BodyKind::Static;
    rail.desc.vertices = {{0.0f, 0.0f}, {4.0f, 0.0f}, {4.0f, 0.4f}, {0.0f, 0.4f}};
    rail.x = 0.0f;
    rail.y = 1.0f;
    rail.friction = 0.0f;
    const std::uint32_t railId = slide.spawnBody(rail);
    SceneBodyRecord slider;
    slider.desc.shape = ShapeKind::Circle;
    slider.desc.kind = BodyKind::Dynamic;
    slider.desc.radius = 0.2f;
    slider.x = 0.6f;
    slider.y = 1.61f;
    slider.vx = 2.0f;
    slider.friction = 0.0f;
    const std::uint32_t sliderId = slide.spawnBody(slider);
    if (railId == 0 || sliderId == 0 || slide.collisionShapeCount(railId) != 1) {
      return fail("slide rail spawn");
    }
    for (int i = 0; i < 160; ++i) {
      slide.step(1.0f / 320.0f, 4);
    }
    SceneCapture slid;
    slide.captureScene(slid);
    float sliderX = 0.0f;
    for (const SceneBodyRecord& body : slid.bodies) {
      if (body.desc.id == sliderId) {
        sliderX = body.x;
      }
    }
    if (!(sliderX > 1.2f)) {
      return fail("circle did not slide along polygon edge");
    }

    PhysicsWorld layers;
    makeWorld(layers);
    const std::uint32_t layered = spawnPolygon(layers, ell, 0.0f, 3.0f, 1.5f, 1);
    bool changed = false;
    MaterialPatch density;
    density.hasDensity = true;
    density.density = 3.0f;
    density.hasFriction = true;
    density.friction = 0.8f;
    density.hasRestitution = true;
    density.restitution = 0.25f;
    if (layered == 0 || !layers.setBodyMaterial(layered, density, changed) || !changed) {
      return fail("polygon material");
    }
    CollisionPatch mask;
    mask.hasMask = true;
    mask.mask = 0;
    if (!layers.setBodyCollisionLayers(layered, mask, changed)) {
      return fail("polygon layers");
    }
    SceneCapture layeredCapture;
    layers.captureScene(layeredCapture);
    if (layeredCapture.bodies.size() != 1 || std::fabs(layeredCapture.bodies[0].mass - 9.0f) > 0.08f ||
        std::fabs(layeredCapture.bodies[0].friction - 0.8f) > 1.0e-4f || layeredCapture.bodies[0].desc.collisionLayers != 0) {
      return fail("polygon material or mask not applied");
    }

    PhysicsWorld ops;
    makeWorld(ops);
    const std::uint32_t opsId = spawnPolygon(ops, uShape, 1.0f, 2.0f, 1.0f, 1);
    JointCreateDesc hinge;
    hinge.kind = JointKind::Revolute;
    hinge.bodyA = 0;
    hinge.bodyB = opsId;
    hinge.anchorAx = 1.2f;
    hinge.anchorAy = 2.3f;
    hinge.anchorBx = 1.2f;
    hinge.anchorBy = 2.3f;
    const std::uint32_t hingeId = ops.createJoint(hinge);
    if (opsId == 0 || hingeId == 0 || !ops.setBodyTransform(opsId, 1.4f, 2.5f, 0.4f)) {
      return fail("polygon transform or hinge");
    }
    if (!ops.flipBodies({opsId}, true)) {
      return fail("polygon mirror");
    }
    std::vector<std::uint32_t> cloned;
    if (!ops.cloneBodies({opsId}, 2.0f, 0.0f, cloned) || cloned.size() != 1 || ops.collisionShapeCount(cloned[0]) < 2) {
      return fail("polygon clone");
    }
    SceneCapture saved;
    ops.captureScene(saved);
    PhysicsWorld loaded;
    makeWorld(loaded);
    if (!ops.destroyMany({opsId, cloned[0]}, {hingeId}) || !loaded.loadScene(saved) || loaded.staticBodies().size() != saved.bodies.size()) {
      return fail("polygon save load");
    }
    SceneCapture bad = saved;
    bad.bodies[0].desc.vertices = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.5f, 0.0f}};
    if (!bad.bodies[0].figures.empty()) {
      bad.bodies[0].figures[0].vertices = bad.bodies[0].desc.vertices;
    }
    if (loaded.loadScene(bad) || loaded.staticBodies().size() != saved.bodies.size()) {
      return fail("bad polygon load mutated scene");
    }

    PhysicsWorld polyMasks;
    makeWorld(polyMasks);
    auto polyFlyer = [&](std::uint32_t id, float x, float vx, std::uint16_t mask) {
      SceneBodyRecord body;
      body.desc.id = id;
      body.desc.shape = ShapeKind::Polygon;
      body.desc.kind = BodyKind::Dynamic;
      body.desc.vertices = ell;
      body.desc.collisionLayers = mask;
      body.x = x;
      body.y = 2.0f;
      body.vx = vx;
      body.density = 1.0f;
      return body;
    };
    if (polyMasks.spawnBody(polyFlyer(1, -0.8f, 2.0f, 1)) != 1 || polyMasks.spawnBody(polyFlyer(2, 0.8f, -2.0f, 1)) != 2 ||
        polyMasks.spawnBody(polyFlyer(3, -0.8f, 2.0f, 1)) != 3 || polyMasks.spawnBody(polyFlyer(4, 0.8f, -2.0f, 2)) != 4 ||
        polyMasks.spawnBody(polyFlyer(5, -0.8f, 2.0f, 0)) != 5 || polyMasks.spawnBody(polyFlyer(6, 0.8f, -2.0f, 1)) != 6) {
      return fail("polygon mask spawn");
    }
    // Separate pairs vertically so they do not interact with each other.
    polyMasks.setBodyTransform(3, -0.8f, 5.0f, 0.0f);
    polyMasks.setBodyTransform(4, 0.8f, 5.0f, 0.0f);
    polyMasks.setBodyTransform(5, -0.8f, 8.0f, 0.0f);
    polyMasks.setBodyTransform(6, 0.8f, 8.0f, 0.0f);
    for (int i = 0; i < 80; ++i) {
      polyMasks.step(1.0f / 320.0f, 4);
    }
    SceneCapture polyMaskScene;
    polyMasks.captureScene(polyMaskScene);
    auto polySpeed = [&](std::uint32_t id) {
      for (const SceneBodyRecord& body : polyMaskScene.bodies) {
        if (body.desc.id == id) {
          return body.vx;
        }
      }
      return 0.0f;
    };
    if (!(polySpeed(1) < 1.2f) || !(polySpeed(2) > -1.2f)) {
      return fail("same-layer polygons did not collide");
    }
    if (!(polySpeed(3) > 1.5f) || !(polySpeed(4) < -1.5f) || !(polySpeed(5) > 1.5f) || !(polySpeed(6) < -1.5f)) {
      return fail("different or empty polygon masks collided");
    }

    PhysicsWorld demo;
    SimulationParams demoParams;
    demoParams.workerAuto = true;
    demoParams.physicsHz = 320.0f;
    demoParams.substeps = 4;
    demoParams.ccd = true;
    demo.create(demoParams);
    int demoShapes = 0;
    for (const BodyStaticDesc& body : demo.staticBodies()) {
      demoShapes += demo.collisionShapeCount(body.id);
    }
    const auto demoStart = std::chrono::steady_clock::now();
    for (int i = 0; i < 160; ++i) {
      demo.step(1.0f / 320.0f, 4);
    }
    const auto demoEnd = std::chrono::steady_clock::now();
    const double demoMs = std::chrono::duration<double, std::milli>(demoEnd - demoStart).count() / 160.0;

    PhysicsWorld heavy;
    makeWorld(heavy);
    heavy.configureWorld({-40.0f, -8.0f, 40.0f, 40.0f}, {});
    heavy.setGravity(-9.81f);
    int heavyShapes = 0;
    for (int i = 0; i < 200; ++i) {
      const float x = static_cast<float>(i % 20) * 3.4f - 32.0f;
      const float y = static_cast<float>(i / 20) * 2.6f + 1.0f;
      const std::uint32_t id = spawnPolygon(heavy, uShape, x, y, 1.0f, 1);
      if (id == 0) {
        return fail("polygon-heavy spawn");
      }
      heavyShapes += heavy.collisionShapeCount(id);
    }
    const auto heavyStart = std::chrono::steady_clock::now();
    for (int i = 0; i < 160; ++i) {
      heavy.step(1.0f / 320.0f, 4);
    }
    const auto heavyEnd = std::chrono::steady_clock::now();
    const double heavyMs = std::chrono::duration<double, std::milli>(heavyEnd - heavyStart).count() / 160.0;
    std::cout << "polygon measure: demo_bodies=" << demo.staticBodies().size() << " demo_shapes=" << demoShapes
              << " demo_step_ms=" << demoMs << " concave_bodies=" << heavy.staticBodies().size()
              << " concave_shapes=" << heavyShapes << " concave_step_ms=" << heavyMs << "\n";
  }

  {
    PhysicsWorld compound;
    compound.createEmpty(params);
    compound.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    compound.setGravity(0.0f);
    SceneBodyRecord circle;
    circle.desc.id = 1;
    circle.desc.shape = ShapeKind::Circle;
    circle.desc.kind = BodyKind::Dynamic;
    circle.desc.radius = 0.4f;
    circle.x = -1.0f;
    circle.y = 4.0f;
    circle.density = 1.0f;
    circle.vx = 1.0f;
    SceneBodyRecord box = circle;
    box.desc.id = 2;
    box.desc.shape = ShapeKind::Box;
    box.desc.radius = 0.0f;
    box.desc.halfWidth = 0.3f;
    box.desc.halfHeight = 0.2f;
    box.x = 1.0f;
    box.vx = -0.5f;
    box.density = 2.0f;
    SceneBodyRecord poly = circle;
    poly.desc.id = 3;
    poly.desc.shape = ShapeKind::Polygon;
    poly.desc.radius = 0.0f;
    poly.desc.vertices = {{-0.6f, -0.3f}, {0.6f, -0.3f}, {0.6f, 0.3f}, {0.1f, 0.3f}, {0.1f, 0.0f}, {-0.1f, 0.0f}, {-0.1f, 0.3f}, {-0.6f, 0.3f}};
    poly.x = 0.0f;
    poly.y = 5.2f;
    poly.vx = 0.0f;
    if (compound.spawnBody(circle) != 1 || compound.spawnBody(box) != 2 || compound.spawnBody(poly) != 3) {
      return fail("compound spawn");
    }
    CollisionPatch maskA;
    maskA.hasMask = true;
    maskA.mask = 1;
    CollisionPatch maskB = maskA;
    maskB.mask = 2;
    CollisionPatch maskC = maskA;
    maskC.mask = 0;
    bool maskChanged = false;
    if (!compound.setBodyCollisionLayers(1, maskA, maskChanged) || !compound.setBodyCollisionLayers(2, maskB, maskChanged) ||
        !compound.setBodyCollisionLayers(3, maskC, maskChanged)) {
      return fail("compound independent masks before merge");
    }
    const std::uint32_t circleFigure = compound.staticFigures()[0].id;
    const std::uint32_t boxFigure = compound.staticFigures()[1].id;
    const std::uint32_t polyFigure = compound.staticFigures()[2].id;
    if (circleFigure == 0 || boxFigure == 0 || polyFigure == 0 || circleFigure == boxFigure) {
      return fail("compound figure ids");
    }
    JointCreateDesc hinge;
    hinge.kind = JointKind::Revolute;
    hinge.bodyA = 0;
    hinge.bodyB = 1;
    hinge.anchorAx = -1.0f;
    hinge.anchorAy = 4.0f;
    hinge.anchorBx = -1.0f;
    hinge.anchorBy = 4.0f;
    const std::uint32_t hingeId = compound.createJoint(hinge);
    std::uint32_t mergedId = 0;
    std::string mergeError;
    if (hingeId == 0 || !compound.mergeBodies({1, 2, 3}, 1, mergedId, mergeError) || mergedId != 1 || compound.staticBodies().size() != 1 ||
        compound.figureCount(1) != 3 || compound.collisionShapeCount(1) < 3 || compound.findJoint(hingeId) == nullptr) {
      return fail("compound merge circle box concave");
    }
    const FigureStaticDesc* mergedCircle = compound.findFigure(circleFigure);
    const FigureStaticDesc* mergedBox = compound.findFigure(boxFigure);
    const FigureStaticDesc* mergedPoly = compound.findFigure(polyFigure);
    if (!mergedCircle || !mergedBox || !mergedPoly || mergedCircle->bodyId != 1 || mergedBox->bodyId != 1 || mergedPoly->bodyId != 1 ||
        mergedCircle->collisionLayers != 1 || mergedBox->collisionLayers != 2 || mergedPoly->collisionLayers != 0) {
      return fail("compound merge kept figure identity and masks");
    }
    SceneCapture afterMerge;
    compound.captureScene(afterMerge);
    PhysicsWorld reloaded;
    reloaded.createEmpty(params);
    if (!reloaded.loadScene(afterMerge) || reloaded.figureCount(1) != 3 || reloaded.findJoint(hingeId) == nullptr) {
      return fail("compound save load");
    }
    std::vector<std::uint32_t> splitIds;
    std::string splitError;
    if (!compound.splitBody(1, splitIds, splitError) || splitIds.size() != 3 || compound.staticBodies().size() != 3 ||
        compound.findFigure(circleFigure) == nullptr || compound.findFigure(boxFigure) == nullptr ||
        compound.findFigure(polyFigure) == nullptr || compound.findJoint(hingeId) == nullptr) {
      return fail("compound split restored figures and hinge");
    }
    SceneBodyRecord other = circle;
    other.desc.id = 0;
    other.x = 4.0f;
    other.vx = 0.0f;
    const std::uint32_t otherId = compound.spawnBody(other);
    JointCreateDesc weld;
    weld.kind = JointKind::Weld;
    weld.bodyA = splitIds[0];
    weld.bodyB = otherId;
    weld.anchorAx = compound.findStaticBody(splitIds[0]) ? 0.0f : 0.0f;
    SceneCapture splitCapture;
    compound.captureScene(splitCapture);
    float ax = 0.0f;
    float ay = 0.0f;
    for (const SceneBodyRecord& body : splitCapture.bodies) {
      if (body.desc.id == splitIds[0]) {
        ax = body.x;
        ay = body.y;
      }
    }
    weld.anchorAx = ax;
    weld.anchorAy = ay;
    weld.anchorBx = 4.0f;
    weld.anchorBy = 4.0f;
    if (otherId == 0 || compound.createJoint(weld) == 0) {
      return fail("compound split weld");
    }
    std::uint32_t weldMerged = 0;
    std::string weldError;
    if (!compound.mergeBodies({splitIds[0], otherId}, splitIds[0], weldMerged, weldError) || weldError.find("склейк") == std::string::npos) {
      return fail("internal weld removed with message");
    }
    SceneBodyRecord dyn = circle;
    dyn.desc.id = 0;
    dyn.x = -6.0f;
    SceneBodyRecord stat = dyn;
    stat.desc.kind = BodyKind::Static;
    stat.x = -4.0f;
    const std::uint32_t dynId = compound.spawnBody(dyn);
    const std::uint32_t statId = compound.spawnBody(stat);
    std::uint32_t mixedId = 0;
    std::string mixedError;
    const std::size_t beforeMixed = compound.staticBodies().size();
    if (dynId == 0 || statId == 0 || compound.mergeBodies({dynId, statId}, dynId, mixedId, mixedError) ||
        compound.staticBodies().size() != beforeMixed) {
      return fail("mixed type merge rejected");
    }

    PhysicsWorld massWorld;
    massWorld.createEmpty(params);
    massWorld.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    massWorld.setGravity(0.0f);
    SceneBodyRecord left = circle;
    left.desc.id = 1;
    left.desc.shape = ShapeKind::Box;
    left.desc.radius = 0.0f;
    left.desc.halfWidth = 0.5f;
    left.desc.halfHeight = 0.5f;
    left.x = -1.0f;
    left.y = 4.0f;
    left.vx = 2.0f;
    left.vy = 0.0f;
    left.density = 1.0f;
    SceneBodyRecord right = left;
    right.desc.id = 2;
    right.x = 1.0f;
    right.vx = 0.0f;
    right.density = 3.0f;
    if (massWorld.spawnBody(left) != 1 || massWorld.spawnBody(right) != 2) {
      return fail("mass spawn");
    }
    std::vector<BodyKinematics> beforeMass;
    massWorld.captureKinematics(beforeMass);
    float massA = 0.0f;
    float massB = 0.0f;
    for (const BodyKinematics& item : beforeMass) {
      if (item.id == 1) {
        massA = item.mass;
      }
      if (item.id == 2) {
        massB = item.mass;
      }
    }
    std::uint32_t massMerged = 0;
    std::string massError;
    if (!massWorld.mergeBodies({1, 2}, 1, massMerged, massError) || massMerged != 1) {
      return fail("asymmetric mass merge");
    }
    std::vector<BodyKinematics> afterMass;
    massWorld.captureKinematics(afterMass);
    float comX = 0.0f;
    float comY = 0.0f;
    if (afterMass.size() != 1 || !massWorld.bodyCenterOfMass(1, comX, comY) || std::fabs(afterMass[0].mass - (massA + massB)) > 1.0e-3f ||
        std::fabs(comX - ((-1.0f) * massA + 1.0f * massB) / (massA + massB)) > 2.0e-3f || std::fabs(afterMass[0].vx - (2.0f * massA) / (massA + massB)) > 2.0e-3f) {
      return fail("merged mass com momentum");
    }
    const std::uint32_t rightFigure = massWorld.staticFigures().size() > 1 ? massWorld.staticFigures()[1].id : 0;
    MaterialPatch denser;
    denser.hasDensity = true;
    denser.density = 6.0f;
    bool denserChanged = false;
    if (rightFigure == 0 || !massWorld.setFigureMaterial(rightFigure, denser, denserChanged) || !denserChanged) {
      return fail("figure density patch");
    }
    massWorld.captureKinematics(afterMass);
    if (afterMass.size() != 1 || afterMass[0].mass + 1.0e-3f < massA + massB) {
      return fail("figure density did not change body mass");
    }
  }

  {
    PhysicsWorld collide;
    collide.createEmpty(params);
    collide.configureWorld({-8.0f, 0.0f, 8.0f, 12.0f}, {false, false, true, false});
    collide.setGravity(9.81f);
    SceneBodyRecord floorA;
    floorA.desc.id = 1;
    floorA.desc.shape = ShapeKind::Box;
    floorA.desc.kind = BodyKind::Static;
    floorA.desc.halfWidth = 0.6f;
    floorA.desc.halfHeight = 0.2f;
    floorA.x = -2.0f;
    floorA.y = 2.0f;
    floorA.density = 1.0f;
    SceneBodyRecord floorB = floorA;
    floorB.desc.id = 2;
    floorB.x = 2.0f;
    SceneBodyRecord floorC = floorA;
    floorC.desc.id = 3;
    floorC.x = 0.0f;
    floorC.y = 2.0f;
    if (collide.spawnBody(floorA) != 1 || collide.spawnBody(floorB) != 2 || collide.spawnBody(floorC) != 3) {
      return fail("compound collision spawn");
    }
    CollisionPatch layer1;
    layer1.hasMask = true;
    layer1.mask = 1;
    CollisionPatch layer2 = layer1;
    layer2.mask = 2;
    CollisionPatch layer0 = layer1;
    layer0.mask = 0;
    bool maskChanged = false;
    if (!collide.setBodyCollisionLayers(1, layer1, maskChanged) || !collide.setBodyCollisionLayers(2, layer2, maskChanged) ||
        !collide.setBodyCollisionLayers(3, layer0, maskChanged)) {
      return fail("compound collision masks");
    }
    std::uint32_t merged = 0;
    std::string mergeError;
    if (!collide.mergeBodies({1, 2, 3}, 1, merged, mergeError)) {
      return fail("compound collision merge");
    }
    SceneBodyRecord ball;
    ball.desc.id = 0;
    ball.desc.shape = ShapeKind::Circle;
    ball.desc.kind = BodyKind::Dynamic;
    ball.desc.radius = 0.25f;
    ball.x = -2.0f;
    ball.y = 4.0f;
    ball.density = 1.0f;
    ball.desc.collisionLayers = 1;
    const std::uint32_t ballId = collide.spawnBody(ball);
    SceneBodyRecord other = ball;
    other.x = 2.0f;
    other.desc.collisionLayers = 1;
    const std::uint32_t otherId = collide.spawnBody(other);
    SceneBodyRecord ghost = ball;
    ghost.x = 0.0f;
    ghost.desc.collisionLayers = 1;
    const std::uint32_t ghostId = collide.spawnBody(ghost);
    SceneBodyRecord wallGhost = ball;
    wallGhost.x = 6.0f;
    wallGhost.desc.collisionLayers = 0;
    const std::uint32_t wallGhostId = collide.spawnBody(wallGhost);
    if (ballId == 0 || otherId == 0 || ghostId == 0 || wallGhostId == 0) {
      return fail("compound collision balls");
    }
    for (int i = 0; i < 480; ++i) {
      collide.step(1.0f / 320.0f, 4);
    }
    SceneCapture settled;
    collide.captureScene(settled);
    float yBall = 0.0f;
    float yOther = 0.0f;
    float yGhost = 0.0f;
    float yWallGhost = 0.0f;
    for (const SceneBodyRecord& body : settled.bodies) {
      if (body.desc.id == ballId) {
        yBall = body.y;
      }
      if (body.desc.id == otherId) {
        yOther = body.y;
      }
      if (body.desc.id == ghostId) {
        yGhost = body.y;
      }
      if (body.desc.id == wallGhostId) {
        yWallGhost = body.y;
      }
    }
    if (!(yBall > 2.0f) || !(yOther < 1.0f) || !(yGhost < 1.0f) || !(yWallGhost < 0.0f)) {
      return fail("independent compound collision masks");
    }
  }

  {
    PhysicsWorld jointsWorld;
    jointsWorld.createEmpty(params);
    jointsWorld.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    SceneBodyRecord a;
    a.desc.id = 1;
    a.desc.shape = ShapeKind::Circle;
    a.desc.radius = 0.4f;
    a.x = -2.0f;
    a.y = 4.0f;
    SceneBodyRecord b = a;
    b.desc.id = 2;
    b.x = 2.0f;
    if (jointsWorld.spawnBody(a) != 1 || jointsWorld.spawnBody(b) != 2) {
      return fail("internal joint spawn");
    }
    JointCreateDesc hinge;
    hinge.kind = JointKind::Revolute;
    hinge.bodyA = 1;
    hinge.bodyB = 2;
    hinge.anchorAx = 0.0f;
    hinge.anchorAy = 4.0f;
    hinge.anchorBx = 0.0f;
    hinge.anchorBy = 4.0f;
    std::uint32_t merged = 0;
    std::string mergeError;
    if (jointsWorld.createJoint(hinge) == 0 || jointsWorld.mergeBodies({1, 2}, 1, merged, mergeError) || jointsWorld.staticBodies().size() != 2) {
      return fail("internal hinge merge rejected");
    }

    PhysicsWorld belts;
    belts.createEmpty(params);
    belts.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    belts.setGravity(0.0f);
    SceneBodyRecord pulleyA = a;
    SceneBodyRecord pulleyB = b;
    SceneBodyRecord extra = a;
    extra.desc.id = 3;
    extra.desc.shape = ShapeKind::Box;
    extra.desc.radius = 0.0f;
    extra.desc.halfWidth = 0.25f;
    extra.desc.halfHeight = 0.2f;
    extra.x = -2.0f;
    extra.y = 5.2f;
    if (belts.spawnBody(pulleyA) != 1 || belts.spawnBody(pulleyB) != 2 || belts.spawnBody(extra) != 3) {
      return fail("belt compound spawn");
    }
    JointCreateDesc belt;
    belt.kind = JointKind::Belt;
    belt.bodyA = 1;
    belt.bodyB = 2;
    const std::uint32_t beltId = belts.createJoint(belt);
    std::uint32_t beltMerged = 0;
    std::string beltError;
    if (beltId == 0 || !belts.mergeBodies({1, 3}, 1, beltMerged, beltError) || belts.findJoint(beltId) == nullptr) {
      return fail("belt survived pulley merge");
    }
    const FigureStaticDesc* pulleyFigure = nullptr;
    for (const FigureStaticDesc& figure : belts.staticFigures()) {
      if (figure.bodyId == 1 && figure.shape == ShapeKind::Circle) {
        pulleyFigure = &figure;
      }
    }
    if (!pulleyFigure || std::hypot(pulleyFigure->localX, pulleyFigure->localY) > 1.0e-3f) {
      return fail("merged pulley left the body origin");
    }
    SceneCapture beltCapture;
    belts.captureScene(beltCapture);
    PhysicsWorld beltReload;
    beltReload.createEmpty(params);
    if (!beltReload.loadScene(beltCapture) || beltReload.findJoint(beltId) == nullptr) {
      return fail("belt compound save load");
    }
    std::vector<std::uint32_t> splitIds;
    std::string splitError;
    if (!belts.splitBody(1, splitIds, splitError) || belts.findJoint(beltId) == nullptr || splitIds.size() != 2) {
      return fail("belt survived split");
    }
  }

  {
    auto makeWorld = [](PhysicsWorld& world) {
      SimulationParams local;
      world.createEmpty(local);
      world.configureWorld({-30.0f, -10.0f, 30.0f, 30.0f}, {});
      world.setGravity(0.0f);
    };
    auto spawnCircle = [](PhysicsWorld& world, std::uint32_t id, float x, float y, float radius, bool limitRotation) {
      SceneBodyRecord body;
      body.desc.id = id;
      body.desc.shape = ShapeKind::Circle;
      body.desc.kind = BodyKind::Dynamic;
      body.desc.radius = radius;
      body.desc.limitRotation = limitRotation;
      body.x = x;
      body.y = y;
      body.density = 1.0f;
      return world.spawnBody(body);
    };
    auto spawnBox = [](PhysicsWorld& world, std::uint32_t id, float x, float y) {
      SceneBodyRecord body;
      body.desc.id = id;
      body.desc.shape = ShapeKind::Box;
      body.desc.kind = BodyKind::Dynamic;
      body.desc.halfWidth = 0.25f;
      body.desc.halfHeight = 0.2f;
      body.x = x;
      body.y = y;
      body.density = 1.0f;
      return world.spawnBody(body);
    };
    auto pin = [](PhysicsWorld& world, std::uint32_t bodyId, float x, float y) {
      JointCreateDesc hinge;
      hinge.kind = JointKind::Revolute;
      hinge.bodyA = 0;
      hinge.bodyB = bodyId;
      hinge.anchorAx = x;
      hinge.anchorAy = y;
      hinge.anchorBx = x;
      hinge.anchorBy = y;
      return world.createJoint(hinge);
    };
    auto motor = [](PhysicsWorld& world, std::uint32_t jointId, float speed) {
      JointPatch patch;
      patch.hasEnableMotor = true;
      patch.enableMotor = true;
      patch.hasMotorSpeed = true;
      patch.motorSpeed = speed;
      patch.hasMaxMotorForce = true;
      patch.maxMotorForce = 80.0f;
      bool changed = false;
      return world.setJointProperties(jointId, patch, changed);
    };
    auto bodyAngle = [](PhysicsWorld& world, std::uint32_t id) {
      SceneCapture scene;
      world.captureScene(scene);
      for (const SceneBodyRecord& body : scene.bodies) {
        if (body.desc.id == id) {
          return body.angle;
        }
      }
      return 0.0f;
    };
    auto bodyOmega = [](PhysicsWorld& world, std::uint32_t id) {
      SceneCapture scene;
      world.captureScene(scene);
      for (const SceneBodyRecord& body : scene.bodies) {
        if (body.desc.id == id) {
          return body.omega;
        }
      }
      return 0.0f;
    };
    auto unwrap = [](float previous, float current, double& phase) {
      float delta = current - previous;
      while (delta > 3.14159265f) {
        delta -= 6.2831853f;
      }
      while (delta < -3.14159265f) {
        delta += 6.2831853f;
      }
      phase += delta;
    };
    auto stepMany = [](PhysicsWorld& world, int steps) {
      for (int i = 0; i < steps; ++i) {
        world.step(1.0f / 320.0f, 4);
      }
    };

    PhysicsWorld beltWorld;
    makeWorld(beltWorld);
    if (spawnCircle(beltWorld, 1, -2.0f, 4.0f, 0.4f, true) != 1 || spawnCircle(beltWorld, 2, 2.0f, 4.0f, 0.8f, true) != 2 ||
        spawnBox(beltWorld, 3, -2.0f, 5.1f) != 3) {
      return fail("phase merge spawn");
    }
    JointCreateDesc belt;
    belt.kind = JointKind::Belt;
    belt.bodyA = 1;
    belt.bodyB = 2;
    const std::uint32_t beltId = beltWorld.createJoint(belt);
    JointPatch rigidBelt;
    rigidBelt.hasRigidSync = true;
    rigidBelt.rigidSync = true;
    bool rigidChanged = false;
    if (beltId == 0 || !beltWorld.setJointProperties(beltId, rigidBelt, rigidChanged)) {
      return fail("phase merge rigid belt");
    }
    const std::uint32_t pinA = pin(beltWorld, 1, -2.0f, 4.0f);
    pin(beltWorld, 2, 2.0f, 4.0f);
    if (beltId == 0 || pinA == 0 || !motor(beltWorld, pinA, 10.0f)) {
      return fail("phase merge drive");
    }
    beltWorld.setBodyTransform(2, 2.0f, 4.0f, 0.25f);
    stepMany(beltWorld, 1600);
    motor(beltWorld, pinA, -10.0f);
    stepMany(beltWorld, 1600);
    motor(beltWorld, pinA, 10.0f);
    double phaseA = 0.0;
    double phaseB = 0.0;
    float prevA = bodyAngle(beltWorld, 1);
    float prevB = bodyAngle(beltWorld, 2);
    unwrap(prevA, prevA, phaseA);
    unwrap(prevB, prevB, phaseB);
    std::uint32_t merged = 0;
    std::string mergeError;
    if (!beltWorld.mergeBodies({1, 3}, 1, merged, mergeError) || merged != 1) {
      return fail("phase merge keep primary");
    }
    for (int i = 0; i < 800; ++i) {
      beltWorld.step(1.0f / 320.0f, 4);
      const float nowA = bodyAngle(beltWorld, 1);
      const float nowB = bodyAngle(beltWorld, 2);
      unwrap(prevA, nowA, phaseA);
      unwrap(prevB, nowB, phaseB);
      prevA = nowA;
      prevB = nowB;
    }
    const float omegaA = bodyOmega(beltWorld, 1);
    const float omegaB = bodyOmega(beltWorld, 2);
    if (!(std::fabs(phaseA) > 20.0) || std::fabs(0.4f * omegaA - 0.8f * omegaB) > 1.5f) {
      return fail("belt phase lost after merge");
    }
    SceneCapture mid;
    beltWorld.captureScene(mid);
    PhysicsWorld reloaded;
    makeWorld(reloaded);
    if (!reloaded.loadScene(mid) || reloaded.findJoint(beltId) == nullptr) {
      return fail("phase save load between merge and split");
    }
    std::vector<std::uint32_t> splitIds;
    std::string splitError;
    if (!beltWorld.splitBody(1, splitIds, splitError) || splitIds.size() != 2 || beltWorld.findJoint(beltId) == nullptr) {
      return fail("phase split");
    }
    prevA = bodyAngle(beltWorld, 1);
    prevB = bodyAngle(beltWorld, 2);
    for (int i = 0; i < 800; ++i) {
      beltWorld.step(1.0f / 320.0f, 4);
      const float nowA = bodyAngle(beltWorld, 1);
      const float nowB = bodyAngle(beltWorld, 2);
      unwrap(prevA, nowA, phaseA);
      unwrap(prevB, nowB, phaseB);
      prevA = nowA;
      prevB = nowB;
    }
    if (std::fabs(0.4f * bodyOmega(beltWorld, 1) - 0.8f * bodyOmega(beltWorld, 2)) > 1.5f) {
      return fail("belt ratio lost after split");
    }

    PhysicsWorld newIdWorld;
    makeWorld(newIdWorld);
    SceneBodyRecord compound;
    compound.desc.id = 1;
    compound.desc.kind = BodyKind::Dynamic;
    compound.desc.shape = ShapeKind::Box;
    compound.x = -2.0f;
    compound.y = 4.0f;
    compound.density = 1.0f;
    FigureStaticDesc boxFigure;
    boxFigure.id = 11;
    boxFigure.bodyId = 1;
    boxFigure.shape = ShapeKind::Box;
    boxFigure.halfWidth = 0.25f;
    boxFigure.halfHeight = 0.2f;
    boxFigure.density = 1.0f;
    boxFigure.localX = 0.7f;
    FigureStaticDesc pulleyFigure;
    pulleyFigure.id = 12;
    pulleyFigure.bodyId = 1;
    pulleyFigure.shape = ShapeKind::Circle;
    pulleyFigure.radius = 0.4f;
    pulleyFigure.density = 1.0f;
    compound.figures = {boxFigure, pulleyFigure};
    if (newIdWorld.spawnBody(compound) != 1 || spawnCircle(newIdWorld, 2, 2.0f, 4.0f, 0.4f, true) != 2) {
      return fail("phase new id spawn");
    }
    JointCreateDesc beltNew = belt;
    beltNew.figureA = 12;
    beltNew.figureB = 0;
    const std::uint32_t newBelt = newIdWorld.createJoint(beltNew);
    bool newRigidChanged = false;
    if (newBelt == 0 || !newIdWorld.setJointProperties(newBelt, rigidBelt, newRigidChanged)) {
      return fail("phase new id rigid belt");
    }
    const std::uint32_t newPin = pin(newIdWorld, 1, -2.0f, 4.0f);
    pin(newIdWorld, 2, 2.0f, 4.0f);
    if (newBelt == 0 || newPin == 0 || !motor(newIdWorld, newPin, 9.0f)) {
      return fail("phase new id drive");
    }
    stepMany(newIdWorld, 2000);
    std::vector<std::uint32_t> newSplit;
    std::string newSplitError;
    if (!newIdWorld.splitBody(1, newSplit, newSplitError) || newSplit.size() != 2) {
      return fail("phase split new id");
    }
    const JointRecord* splitBelt = newIdWorld.findJoint(newBelt);
    if (!splitBelt || splitBelt->bodyA == 1) {
      return fail("split pulley did not receive a new body id");
    }
    stepMany(newIdWorld, 800);
    if (std::fabs(bodyOmega(newIdWorld, splitBelt->bodyA) - bodyOmega(newIdWorld, splitBelt->bodyB)) > 1.5f) {
      return fail("belt phase lost after split to a new body id");
    }

    PhysicsWorld coupleWorld;
    makeWorld(coupleWorld);
    if (spawnCircle(coupleWorld, 1, -2.0f, 4.0f, 0.35f, true) != 1 || spawnBox(coupleWorld, 2, 2.0f, 4.0f) != 2 ||
        spawnBox(coupleWorld, 3, -2.0f, 5.0f) != 3) {
      return fail("coupling merge spawn");
    }
    JointCreateDesc coupling;
    coupling.kind = JointKind::Coupling;
    coupling.bodyA = 1;
    coupling.bodyB = 2;
    const std::uint32_t couplingId = coupleWorld.createJoint(coupling);
    bool coupleRigidChanged = false;
    if (couplingId == 0 || !coupleWorld.setJointProperties(couplingId, rigidBelt, coupleRigidChanged)) {
      return fail("coupling merge rigid");
    }
    const std::uint32_t couplePin = pin(coupleWorld, 1, -2.0f, 4.0f);
    pin(coupleWorld, 2, 2.0f, 4.0f);
    if (couplingId == 0 || couplePin == 0 || !motor(coupleWorld, couplePin, 8.0f)) {
      return fail("coupling merge drive");
    }
    stepMany(coupleWorld, 2400);
    std::uint32_t coupleMerged = 0;
    std::string coupleError;
    if (!coupleWorld.mergeBodies({1, 3}, 1, coupleMerged, coupleError)) {
      return fail("coupling merge");
    }
    stepMany(coupleWorld, 800);
    if (std::fabs(bodyOmega(coupleWorld, 1) - bodyOmega(coupleWorld, 2)) > 1.2f) {
      return fail("coupling phase lost after merge");
    }

    PhysicsWorld pulleyWorld;
    makeWorld(pulleyWorld);
    SceneBodyRecord dual;
    dual.desc.id = 1;
    dual.desc.kind = BodyKind::Dynamic;
    dual.desc.shape = ShapeKind::Circle;
    dual.x = -2.0f;
    dual.y = 4.0f;
    dual.density = 1.0f;
    FigureStaticDesc pulleySmall;
    pulleySmall.id = 21;
    pulleySmall.bodyId = 1;
    pulleySmall.shape = ShapeKind::Circle;
    pulleySmall.radius = 0.35f;
    pulleySmall.density = 1.0f;
    FigureStaticDesc pulleyLarge = pulleySmall;
    pulleyLarge.id = 22;
    pulleyLarge.radius = 0.7f;
    dual.figures = {pulleySmall, pulleyLarge};
    if (pulleyWorld.spawnBody(dual) != 1 || spawnCircle(pulleyWorld, 2, 2.0f, 4.0f, 0.35f, true) != 2 ||
        spawnCircle(pulleyWorld, 3, 2.0f, 7.0f, 0.7f, true) != 3) {
      return fail("concentric pulley spawn");
    }
    JointCreateDesc beltSmall;
    beltSmall.kind = JointKind::Belt;
    beltSmall.bodyA = 1;
    beltSmall.bodyB = 2;
    beltSmall.figureA = 21;
    JointCreateDesc beltLarge = beltSmall;
    beltLarge.bodyB = 3;
    beltLarge.figureA = 22;
    const std::uint32_t smallBelt = pulleyWorld.createJoint(beltSmall);
    const std::uint32_t largeBelt = pulleyWorld.createJoint(beltLarge);
    const JointRecord* largeBefore = pulleyWorld.findJoint(largeBelt);
    const double largeTarget = largeBefore ? largeBefore->phaseTarget : 0.0;
    CirclePatch radiusPatch;
    radiusPatch.hasRadius = true;
    radiusPatch.radius = 0.5f;
    bool radiusChanged = false;
    if (smallBelt == 0 || largeBelt == 0 || !pulleyWorld.setFigureCircle(21, radiusPatch, radiusChanged) || !radiusChanged) {
      return fail("concentric radius edit");
    }
    const JointRecord* largeAfter = pulleyWorld.findJoint(largeBelt);
    const JointRecord* smallAfter = pulleyWorld.findJoint(smallBelt);
    if (!largeAfter || !smallAfter || std::fabs(largeAfter->phaseTarget - largeTarget) > 1.0e-9) {
      return fail("independent pulley radius changed the other belt target");
    }

    PhysicsWorld dupWorld;
    makeWorld(dupWorld);
    if (spawnCircle(dupWorld, 1, -3.0f, 4.0f, 0.4f, true) != 1 || spawnCircle(dupWorld, 2, -1.0f, 4.0f, 0.4f, true) != 2 ||
        spawnCircle(dupWorld, 3, 2.0f, 4.0f, 0.4f, true) != 3) {
      return fail("duplicate merge spawn");
    }
    JointCreateDesc belt13 = belt;
    belt13.bodyA = 1;
    belt13.bodyB = 3;
    JointCreateDesc belt23 = belt;
    belt23.bodyA = 2;
    belt23.bodyB = 3;
    if (dupWorld.createJoint(belt13) == 0 || dupWorld.createJoint(belt23) == 0) {
      return fail("duplicate merge belts");
    }
    std::uint32_t dupMerged = 0;
    std::string dupError;
    if (dupWorld.mergeBodies({1, 2}, 1, dupMerged, dupError) || dupWorld.staticBodies().size() != 3 || dupWorld.joints().size() != 2) {
      return fail("duplicate transmission merge was not rejected");
    }

    PhysicsWorld limitWorld;
    makeWorld(limitWorld);
    if (spawnCircle(limitWorld, 1, 0.0f, 4.0f, 0.4f, false) != 1 || spawnBox(limitWorld, 2, 0.0f, 5.1f) != 2) {
      return fail("limit merge spawn");
    }
    if (!limitWorld.setBodyVelocity(1, false, 0.0f, false, 0.0f, true, 2000.0f)) {
      return fail("limit spin");
    }
    stepMany(limitWorld, 8);
    const float fastOmega = std::fabs(bodyOmega(limitWorld, 1));
    std::uint32_t limitMerged = 0;
    std::string limitError;
    if (!(fastOmega > 400.0f) || !limitWorld.mergeBodies({1, 2}, 1, limitMerged, limitError)) {
      return fail("unlocked circle merge");
    }
    std::uint32_t keptCircleId = 0;
    bool keptCircleLimited = true;
    for (const FigureStaticDesc& figure : limitWorld.staticFigures()) {
      if (figure.bodyId == 1 && figure.shape == ShapeKind::Circle) {
        keptCircleId = figure.id;
        keptCircleLimited = figure.limitRotation;
      }
    }
    const BodyStaticDesc* compoundBody = limitWorld.findStaticBody(1);
    if (keptCircleId == 0 || keptCircleLimited || !compoundBody || !compoundBody->limitRotation) {
      return fail("compound limit flags");
    }
    stepMany(limitWorld, 8);
    const float limitedOmega = std::fabs(bodyOmega(limitWorld, 1));
    if (!(limitedOmega < fastOmega * 0.7f) || !(limitedOmega < 1200.0f)) {
      return fail("compound rotation was not limited");
    }
    std::vector<std::uint32_t> limitSplit;
    std::string limitSplitError;
    if (!limitWorld.splitBody(1, limitSplit, limitSplitError)) {
      return fail("limit split");
    }
    const FigureStaticDesc* restored = limitWorld.findFigure(keptCircleId);
    if (!restored || restored->limitRotation) {
      return fail("split did not restore circle limit flag");
    }
    const std::uint32_t restoredBodyId = restored->bodyId;
    if (!limitWorld.setBodyVelocity(restoredBodyId, false, 0.0f, false, 0.0f, true, 2000.0f)) {
      return fail("split spin");
    }
    stepMany(limitWorld, 8);
    if (!(std::fabs(bodyOmega(limitWorld, restoredBodyId)) > 400.0f)) {
      return fail("split circle stayed limited");
    }

    PhysicsWorld mapWorld;
    makeWorld(mapWorld);
    if (spawnCircle(mapWorld, 1, -2.0f, 3.0f, 0.3f, true) != 1 || spawnBox(mapWorld, 2, 0.0f, 3.0f) != 2 ||
        spawnCircle(mapWorld, 3, 2.0f, 3.0f, 0.3f, true) != 3) {
      return fail("mapping spawn");
    }
    if (mapWorld.figureCount(1) != 1 || mapWorld.figureCount(2) != 1 || mapWorld.bodyFigureIds(3).size() != 1) {
      return fail("mapping after spawn");
    }
    const std::uint32_t doomedFigure = mapWorld.bodyFigureIds(2).front();
    if (!mapWorld.destroyBody(2) || mapWorld.findFigure(doomedFigure) != nullptr || mapWorld.figureCount(1) != 1) {
      return fail("mapping after destroy");
    }
    std::vector<std::uint32_t> cloned;
    if (!mapWorld.cloneBodies({1}, 0.4f, 0.2f, cloned) || cloned.size() != 1 || mapWorld.figureCount(cloned.front()) != 1) {
      return fail("mapping after clone");
    }
    if (spawnBox(mapWorld, 5, -2.0f, 4.2f) != 5) {
      return fail("mapping merge box");
    }
    std::uint32_t mapMerged = 0;
    std::string mapError;
    if (!mapWorld.mergeBodies({1, 5}, 1, mapMerged, mapError) || mapWorld.figureCount(1) != 2) {
      return fail("mapping after merge");
    }
    std::vector<std::uint32_t> mapSplit;
    std::string mapSplitError;
    if (!mapWorld.splitBody(1, mapSplit, mapSplitError) || mapSplit.size() != 2 || mapWorld.figureCount(mapSplit[0]) != 1 ||
        mapWorld.figureCount(mapSplit[1]) != 1) {
      return fail("mapping after split");
    }
    SceneCapture mapCapture;
    mapWorld.captureScene(mapCapture);
    PhysicsWorld mapLoaded;
    makeWorld(mapLoaded);
    if (!mapLoaded.loadScene(mapCapture) || mapLoaded.staticFigures().size() != mapWorld.staticFigures().size()) {
      return fail("mapping after load");
    }
    SceneCapture broken = mapCapture;
    if (!broken.bodies.empty()) {
      broken.bodies.front().figures.clear();
    }
    const std::size_t beforeFail = mapLoaded.staticBodies().size();
    if (mapLoaded.loadScene(broken) || mapLoaded.staticBodies().size() != beforeFail) {
      return fail("invalid load mutated mapping");
    }
  }

  {
    auto makeWorld = [](PhysicsWorld& target) {
      SimulationParams local;
      local.workerAuto = false;
      local.workerCount = 1;
      local.sleeping = false;
      target.createEmpty(local);
      target.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
    };
    auto spawnCircleAt = [](PhysicsWorld& target, float x, float y, float radius, BodyKind kind, float vx = 0.0f, float vy = 0.0f) {
      SceneBodyRecord body;
      body.desc.shape = ShapeKind::Circle;
      body.desc.kind = kind;
      body.desc.radius = radius;
      body.x = x;
      body.y = y;
      body.vx = vx;
      body.vy = vy;
      body.density = 1.0f;
      return target.spawnBody(body);
    };
    auto spawnBoxAt = [](PhysicsWorld& target, float x, float y, float half, BodyKind kind) {
      SceneBodyRecord body;
      body.desc.shape = ShapeKind::Box;
      body.desc.kind = kind;
      body.desc.halfWidth = half;
      body.desc.halfHeight = half;
      body.x = x;
      body.y = y;
      body.density = 1.0f;
      return target.spawnBody(body);
    };
    auto countKind = [](const PhysicsWorld& target, FigureEventKind kind) {
      int count = 0;
      for (const FigureEvent& event : target.recentEvents()) {
        if (event.kind == kind) {
          count += 1;
        }
      }
      return count;
    };
    auto bodyMass = [](PhysicsWorld& target, std::uint32_t id) {
      std::vector<BodyKinematics> items;
      target.captureKinematics(items);
      for (const BodyKinematics& item : items) {
        if (item.id == id) {
          return item.mass;
        }
      }
      return 0.0f;
    };
    auto bodyY = [](PhysicsWorld& target, std::uint32_t id) {
      std::vector<BodyKinematics> items;
      target.captureKinematics(items);
      for (const BodyKinematics& item : items) {
        if (item.id == id) {
          return item.y;
        }
      }
      return 0.0f;
    };
    auto bodyOmega = [](PhysicsWorld& target, std::uint32_t id) {
      std::vector<BodyKinematics> items;
      target.captureKinematics(items);
      for (const BodyKinematics& item : items) {
        if (item.id == id) {
          return item.omega;
        }
      }
      return 0.0f;
    };

    PhysicsWorld sizes;
    makeWorld(sizes);
    sizes.setGravity(0.0f);
    if (spawnBoxAt(sizes, 0.0f, 2.0f, 0.03125f, BodyKind::Dynamic) == 0) {
      return fail("0.0625 box rejected");
    }
    if (spawnBoxAt(sizes, 1.0f, 2.0f, 0.0078125f, BodyKind::Dynamic) == 0) {
      return fail("0.015625 box rejected");
    }
    if (spawnCircleAt(sizes, 2.0f, 2.0f, 0.02f, BodyKind::Dynamic) == 0) {
      return fail("min circle spawn");
    }
    if (spawnCircleAt(sizes, 2.5f, 2.0f, 0.0078125f, BodyKind::Dynamic) == 0) {
      return fail("min circle rejected");
    }
    if (spawnCircleAt(sizes, 3.0f, 2.0f, 0.007f, BodyKind::Dynamic) != 0) {
      return fail("undersize circle accepted");
    }
    if (spawnBoxAt(sizes, 4.0f, 2.0f, 0.007f, BodyKind::Static) != 0) {
      return fail("undersize box accepted");
    }
    CirclePatch shrink;
    shrink.hasRadius = true;
    shrink.radius = 0.0078125f;
    bool sizeChanged = false;
    if (!sizes.setFigureCircle(sizes.staticFigures().front().id, shrink, sizeChanged) || sizes.staticFigures().front().radius != 0.03125f) {
      // first figure is the 0.0625 box, circle patch must fail
    }
    const std::uint32_t circleId = sizes.staticFigures()[2].id;
    if (sizes.findFigure(circleId) == nullptr || sizes.findFigure(circleId)->radius != 0.02f) {
      return fail("radius edit target");
    }
    if (!sizes.setFigureCircle(circleId, shrink, sizeChanged) || !sizeChanged) {
      return fail("min circle radius edit");
    }
    shrink.radius = 0.007f;
    sizeChanged = false;
    if (sizes.setFigureCircle(circleId, shrink, sizeChanged) || sizeChanged || sizes.findFigure(circleId)->radius != 0.0078125f) {
      return fail("undersize radius edit accepted");
    }
    SceneCapture sizeCapture;
    sizes.captureScene(sizeCapture);
    PhysicsWorld sizeLoaded;
    makeWorld(sizeLoaded);
    if (!sizeLoaded.loadScene(sizeCapture) || sizeLoaded.staticFigures().size() != 4) {
      return fail("min size save/load");
    }
    SceneCapture tooSmall = sizeCapture;
    tooSmall.bodies.back().figures.front().radius = 0.007f;
    const std::size_t beforeSmall = sizeLoaded.staticBodies().size();
    if (sizeLoaded.loadScene(tooSmall) || sizeLoaded.staticBodies().size() != beforeSmall) {
      return fail("undersize load mutated scene");
    }
    PhysicsWorld collideSmall;
    makeWorld(collideSmall);
    collideSmall.setGravity(-9.81f);
    if (spawnBoxAt(collideSmall, 0.0f, 0.2f, 0.4f, BodyKind::Static) == 0 ||
        spawnBoxAt(collideSmall, 0.0f, 1.2f, 0.03125f, BodyKind::Dynamic) == 0) {
      return fail("small collision spawn");
    }
    for (int i = 0; i < 240; ++i) {
      collideSmall.step(1.0f / 320.0f, 4);
    }
    if (!(bodyY(collideSmall, 2) > 0.2f)) {
      return fail("small box fell through floor");
    }

    PhysicsWorld sensors;
    makeWorld(sensors);
    sensors.setGravity(-9.81f);
    SceneBodyRecord sensorBody;
    sensorBody.desc.shape = ShapeKind::Box;
    sensorBody.desc.kind = BodyKind::Static;
    sensorBody.desc.halfWidth = 0.6f;
    sensorBody.desc.halfHeight = 0.2f;
    sensorBody.x = 0.0f;
    sensorBody.y = 2.0f;
    sensorBody.density = 1.0f;
    const std::uint32_t sensorId = sensors.spawnBody(sensorBody);
    const std::uint32_t visitorId = spawnCircleAt(sensors, 0.0f, 4.0f, 0.15f, BodyKind::Dynamic);
    if (sensorId == 0 || visitorId == 0) {
      return fail("sensor spawn");
    }
    const float massBefore = bodyMass(sensors, visitorId);
    SensorPatch enableSensor;
    enableSensor.hasSensor = true;
    enableSensor.sensor = true;
    bool sensorChanged = false;
    if (!sensors.setFigureSensor(sensors.findFigure(sensors.bodyFigureIds(sensorId).front())->id, enableSensor, sensorChanged) || !sensorChanged) {
      return fail("enable sensor");
    }
    if (std::fabs(bodyMass(sensors, visitorId) - massBefore) > 1.0e-5f) {
      return fail("sensor changed visitor mass");
    }
    int enterCount = 0;
    int exitCount = 0;
    bool sawInside = false;
    for (int i = 0; i < 480; ++i) {
      sensors.step(1.0f / 320.0f, 4);
      enterCount = countKind(sensors, FigureEventKind::SensorEnter);
      exitCount = countKind(sensors, FigureEventKind::SensorExit);
      if (sensors.sensorVisitorCount(sensors.bodyFigureIds(sensorId).front()) > 0) {
        sawInside = true;
      }
    }
    if (enterCount != 1 || exitCount != 1 || !sawInside) {
      return fail("static sensor enter/inside/exit");
    }
    if (!(bodyY(sensors, visitorId) < 1.0f)) {
      return fail("sensor blocked visitor");
    }
    if (countKind(sensors, FigureEventKind::ContactBegin) != 0) {
      return fail("sensor produced contact events");
    }

    PhysicsWorld dynamicSensor;
    makeWorld(dynamicSensor);
    dynamicSensor.setGravity(0.0f);
    const std::uint32_t dynSensor = spawnCircleAt(dynamicSensor, 0.0f, 2.0f, 0.4f, BodyKind::Dynamic);
    const std::uint32_t dynVisitor = spawnCircleAt(dynamicSensor, 2.0f, 2.0f, 0.2f, BodyKind::Dynamic, -4.0f, 0.0f);
    SensorPatch dynPatch;
    dynPatch.hasSensor = true;
    dynPatch.sensor = true;
    bool dynChanged = false;
    if (dynSensor == 0 || dynVisitor == 0 ||
        !dynamicSensor.setFigureSensor(dynamicSensor.bodyFigureIds(dynSensor).front(), dynPatch, dynChanged)) {
      return fail("dynamic sensor setup");
    }
    int dynEnter = 0;
    int dynExit = 0;
    for (int i = 0; i < 320; ++i) {
      dynamicSensor.step(1.0f / 320.0f, 4);
      dynEnter = countKind(dynamicSensor, FigureEventKind::SensorEnter);
      dynExit = countKind(dynamicSensor, FigureEventKind::SensorExit);
    }
    if (dynEnter != 1 || dynExit != 1) {
      return fail("dynamic sensor enter/exit");
    }

    PhysicsWorld masks;
    makeWorld(masks);
    masks.setGravity(0.0f);
    const std::uint32_t maskSensor = spawnBoxAt(masks, 0.0f, 2.0f, 0.5f, BodyKind::Static);
    const std::uint32_t maskVisitor = spawnCircleAt(masks, 0.0f, 2.0f, 0.2f, BodyKind::Dynamic);
    SensorPatch maskPatch;
    maskPatch.hasSensor = true;
    maskPatch.sensor = true;
    bool maskChanged = false;
    if (!masks.setFigureSensor(masks.bodyFigureIds(maskSensor).front(), maskPatch, maskChanged)) {
      return fail("mask sensor enable");
    }
    masks.step(1.0f / 320.0f, 4);
    if (countKind(masks, FigureEventKind::SensorEnter) != 1) {
      return fail("shared layers missed sensor enter");
    }
    CollisionPatch otherLayer;
    otherLayer.hasMask = true;
    otherLayer.mask = 2;
    bool layerChanged = false;
    if (!masks.setFigureCollisionLayers(masks.bodyFigureIds(maskVisitor).front(), otherLayer, layerChanged)) {
      return fail("mask change");
    }
    if (masks.sensorVisitorCount(masks.bodyFigureIds(maskSensor).front()) != 1) {
      return fail("mask change dropped last confirmed overlap before the next step");
    }
    masks.step(1.0f / 320.0f, 4);
    if (masks.sensorVisitorCount(masks.bodyFigureIds(maskSensor).front()) != 0 || countKind(masks, FigureEventKind::SensorEnter) != 1) {
      return fail("different layers produced sensor overlap");
    }
    CollisionPatch zeroMask;
    zeroMask.hasMask = true;
    zeroMask.mask = 0;
    if (!masks.setFigureCollisionLayers(masks.bodyFigureIds(maskVisitor).front(), zeroMask, layerChanged)) {
      return fail("zero mask");
    }
    masks.step(1.0f / 320.0f, 4);
    if (masks.sensorVisitorCount(masks.bodyFigureIds(maskSensor).front()) != 0) {
      return fail("zero mask produced sensor overlap");
    }

    PhysicsWorld compound;
    makeWorld(compound);
    compound.setGravity(-9.81f);
    const std::uint32_t solidPart = spawnBoxAt(compound, -0.4f, 3.0f, 0.25f, BodyKind::Dynamic);
    const std::uint32_t sensorPart = spawnBoxAt(compound, 0.4f, 3.0f, 0.25f, BodyKind::Dynamic);
    std::uint32_t merged = 0;
    std::string mergeError;
    if (solidPart == 0 || sensorPart == 0 || !compound.mergeBodies({solidPart, sensorPart}, solidPart, merged, mergeError)) {
      return fail("compound sensor merge");
    }
    SensorPatch partPatch;
    partPatch.hasSensor = true;
    partPatch.sensor = true;
    bool partChanged = false;
    if (compound.bodyFigureIds(solidPart).size() != 2) {
      return fail("compound figure count");
    }
    const std::uint32_t sensorFigure = compound.bodyFigureIds(solidPart)[1];
    if (!compound.setFigureSensor(sensorFigure, partPatch, partChanged) || compound.findFigure(compound.bodyFigureIds(solidPart)[0])->sensor) {
      return fail("compound sensor flag leaked");
    }
    const std::uint32_t floorId = spawnBoxAt(compound, -0.4f, 1.6f, 0.3f, BodyKind::Static);
    const std::uint32_t passerFloor = spawnBoxAt(compound, 0.4f, 1.6f, 0.3f, BodyKind::Static);
    const std::uint32_t passer = spawnCircleAt(compound, 0.4f, 4.5f, 0.12f, BodyKind::Dynamic);
    if (floorId == 0 || passerFloor == 0 || passer == 0) {
      return fail("compound visitor spawn");
    }
    bool compoundInside = false;
    for (int i = 0; i < 240; ++i) {
      compound.step(1.0f / 320.0f, 4);
      if (compound.sensorVisitorCount(sensorFigure) > 0) {
        compoundInside = true;
      }
    }
    if (!compoundInside || !(bodyY(compound, solidPart) > 1.7f) || !(bodyY(compound, passer) < 2.05f)) {
      return fail("compound solid/sensor split behavior");
    }
    if (countKind(compound, FigureEventKind::SensorEnter) < 1) {
      return fail("compound sensor missed enter");
    }

    PhysicsWorld concave;
    makeWorld(concave);
    concave.setGravity(0.0f);
    SceneBodyRecord concaveSensor;
    concaveSensor.desc.shape = ShapeKind::Polygon;
    concaveSensor.desc.kind = BodyKind::Static;
    concaveSensor.desc.vertices = {{0.0f, 0.0f}, {3.0f, 0.0f}, {3.0f, 2.0f}, {2.0f, 2.0f}, {2.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 2.0f}, {0.0f, 2.0f}};
    concaveSensor.x = 0.0f;
    concaveSensor.y = 2.0f;
    concaveSensor.density = 1.0f;
    const std::uint32_t concaveId = concave.spawnBody(concaveSensor);
    float concaveX = 0.0f;
    float concaveY = 0.0f;
    {
      std::vector<BodyKinematics> items;
      concave.captureKinematics(items);
      for (const BodyKinematics& item : items) {
        if (item.id == concaveId) {
          concaveX = item.x;
          concaveY = item.y;
        }
      }
    }
    const std::uint32_t concaveVisitor = spawnCircleAt(concave, concaveX, concaveY, 1.15f, BodyKind::Dynamic);
    SensorPatch concavePatch;
    concavePatch.hasSensor = true;
    concavePatch.sensor = true;
    bool concaveChanged = false;
    if (concaveId == 0 || concaveVisitor == 0 || !concave.setFigureSensor(concave.bodyFigureIds(concaveId).front(), concavePatch, concaveChanged)) {
      return fail("concave sensor setup");
    }
    concave.step(1.0f / 320.0f, 4);
    if (countKind(concave, FigureEventKind::SensorEnter) != 1 || concave.sensorVisitorCount(concave.bodyFigureIds(concaveId).front()) != 1) {
      return fail("concave sensor did not aggregate overlap");
    }
    if (!concave.setBodyVelocity(concaveVisitor, true, 0.35f, true, 0.0f, false, 0.0f)) {
      return fail("concave visitor slide");
    }
    for (int i = 0; i < 24; ++i) {
      concave.step(1.0f / 320.0f, 4);
    }
    if (countKind(concave, FigureEventKind::SensorEnter) != 1 || countKind(concave, FigureEventKind::SensorExit) != 0 ||
        concave.sensorVisitorCount(concave.bodyFigureIds(concaveId).front()) != 1) {
      return fail("concave sensor emitted extra enter/exit");
    }
    if (!concave.setBodyTransform(concaveVisitor, concaveX + 8.0f, concaveY, 0.0f)) {
      return fail("concave visitor leave");
    }
    if (concave.sensorVisitorCount(concave.bodyFigureIds(concaveId).front()) != 1) {
      return fail("pause leave dropped last confirmed concave overlap");
    }
    concave.step(1.0f / 320.0f, 4);
    if (countKind(concave, FigureEventKind::SensorExit) != 1 || concave.sensorVisitorCount(concave.bodyFigureIds(concaveId).front()) != 0) {
      return fail("concave sensor missed exit");
    }

    PhysicsWorld contacts;
    makeWorld(contacts);
    contacts.setGravity(-9.81f);
    const std::uint32_t watch = spawnCircleAt(contacts, 0.0f, 3.0f, 0.25f, BodyKind::Dynamic);
    const std::uint32_t ground = spawnBoxAt(contacts, 0.0f, 1.5f, 0.8f, BodyKind::Static);
    if (watch == 0 || ground == 0) {
      return fail("contact spawn");
    }
    for (int i = 0; i < 200; ++i) {
      contacts.step(1.0f / 320.0f, 4);
    }
    if (!contacts.recentEvents().empty()) {
      return fail("disabled contact reporting produced events");
    }
    SensorPatch contactPatch;
    contactPatch.hasContactEvents = true;
    contactPatch.contactEvents = true;
    bool contactChanged = false;
    if (!contacts.setFigureSensor(contacts.bodyFigureIds(watch).front(), contactPatch, contactChanged) || !contactChanged) {
      return fail("enable contact events");
    }
    contacts.setBodyTransform(watch, 0.0f, 3.0f, 0.0f);
    bool sawBegin = false;
    bool sawEnd = false;
    for (int i = 0; i < 240; ++i) {
      contacts.step(1.0f / 320.0f, 4);
      sawBegin = sawBegin || countKind(contacts, FigureEventKind::ContactBegin) > 0;
    }
    contacts.setBodyTransform(watch, 0.0f, 4.5f, 0.0f);
    contacts.step(1.0f / 320.0f, 4);
    sawEnd = countKind(contacts, FigureEventKind::ContactEnd) > 0;
    if (!sawBegin || !sawEnd || countKind(contacts, FigureEventKind::SensorEnter) != 0) {
      return fail("solid contact begin/end");
    }
    if (!(bodyY(contacts, watch) > 1.5f)) {
      return fail("contact reporting changed collision");
    }

    PhysicsWorld life;
    makeWorld(life);
    life.setGravity(0.0f);
    const std::uint32_t lifeSensor = spawnBoxAt(life, 0.0f, 2.0f, 0.5f, BodyKind::Static);
    const std::uint32_t lifeVisitor = spawnCircleAt(life, 0.0f, 2.0f, 0.2f, BodyKind::Dynamic);
    SensorPatch lifePatch;
    lifePatch.hasSensor = true;
    lifePatch.sensor = true;
    bool lifeChanged = false;
    if (!life.setFigureSensor(life.bodyFigureIds(lifeSensor).front(), lifePatch, lifeChanged)) {
      return fail("lifecycle sensor");
    }
    life.step(1.0f / 320.0f, 4);
    if (life.sensorVisitorCount(life.bodyFigureIds(lifeSensor).front()) != 1) {
      return fail("lifecycle overlap missing");
    }
    const float lifeMass = bodyMass(life, lifeSensor);
    SensorPatch offPatch;
    offPatch.hasSensor = true;
    offPatch.sensor = false;
    if (!life.setFigureSensor(life.bodyFigureIds(lifeSensor).front(), offPatch, lifeChanged) || life.findFigure(life.bodyFigureIds(lifeSensor).front())->sensor) {
      return fail("disable sensor");
    }
    if (std::fabs(bodyMass(life, lifeSensor) - lifeMass) > 1.0e-4f) {
      return fail("sensor toggle changed mass");
    }
    if (!life.setFigureSensor(life.bodyFigureIds(lifeSensor).front(), lifePatch, lifeChanged)) {
      return fail("reenable sensor");
    }
    life.step(1.0f / 320.0f, 4);
    std::vector<std::uint32_t> clones;
    if (!life.cloneBodies({lifeVisitor}, 3.0f, 0.0f, clones) || clones.size() != 1) {
      return fail("sensor clone");
    }
    if (!life.destroyBody(lifeVisitor) || life.sensorVisitorCount(life.bodyFigureIds(lifeSensor).front()) != 0) {
      return fail("destroy visitor left overlap");
    }
    SceneCapture lifeCapture;
    life.captureScene(lifeCapture);
    if (lifeCapture.bodies.empty() || lifeCapture.bodies.front().figures.empty() || !lifeCapture.bodies.front().figures.front().sensor) {
      return fail("sensor flag missing from capture");
    }
    PhysicsWorld lifeLoaded;
    makeWorld(lifeLoaded);
    if (!lifeLoaded.loadScene(lifeCapture) || !lifeLoaded.staticFigures().front().sensor) {
      return fail("sensor load");
    }
    lifeLoaded.loadEmptyScene();
    if (!lifeLoaded.recentEvents().empty() || lifeLoaded.sensorVisitorCount(lifeLoaded.staticFigures().empty() ? 0 : lifeLoaded.staticFigures().front().id) != 0) {
      return fail("new scene kept old events");
    }

    PhysicsWorld fast;
    makeWorld(fast);
    fast.setGravity(0.0f);
    const std::uint32_t fastSensor = spawnBoxAt(fast, 0.0f, 2.0f, 0.15f, BodyKind::Static);
    const std::uint32_t fastVisitor = spawnCircleAt(fast, -1.2f, 2.0f, 0.08f, BodyKind::Dynamic, 18.0f, 0.0f);
    SensorPatch fastPatch;
    fastPatch.hasSensor = true;
    fastPatch.sensor = true;
    bool fastChanged = false;
    if (!fast.setFigureSensor(fast.bodyFigureIds(fastSensor).front(), fastPatch, fastChanged) || fastVisitor == 0) {
      return fail("fast sensor setup");
    }
    int fastEnter = 0;
    int fastExit = 0;
    for (int i = 0; i < 80; ++i) {
      fast.step(1.0f / 320.0f, 4);
      fastEnter = countKind(fast, FigureEventKind::SensorEnter);
      fastExit = countKind(fast, FigureEventKind::SensorExit);
    }
    if (fastEnter < 1 || fastExit < 1 || fast.sensorVisitorCount(fast.bodyFigureIds(fastSensor).front()) != 0) {
      return fail("short sensor crossing lost native events");
    }

    PhysicsWorld phase;
    makeWorld(phase);
    phase.setGravity(0.0f);
    auto spawnPhaseCircle = [](PhysicsWorld& target, std::uint32_t id, float x, float angle) {
      SceneBodyRecord body;
      body.desc.id = id;
      body.desc.shape = ShapeKind::Circle;
      body.desc.kind = BodyKind::Dynamic;
      body.desc.radius = 0.4f;
      body.x = x;
      body.y = 4.0f;
      body.angle = angle;
      body.density = 1.0f;
      return target.spawnBody(body);
    };
    if (spawnPhaseCircle(phase, 1, -1.0f, 0.0f) != 1 || spawnPhaseCircle(phase, 2, 1.0f, 0.7f) != 2 || spawnPhaseCircle(phase, 3, 3.0f, 0.0f) != 3) {
      return fail("phase spawn");
    }
    JointCreateDesc hingeA;
    hingeA.kind = JointKind::Revolute;
    hingeA.bodyA = 0;
    hingeA.bodyB = 1;
    hingeA.anchorAx = -1.0f;
    hingeA.anchorAy = 4.0f;
    hingeA.anchorBx = -1.0f;
    hingeA.anchorBy = 4.0f;
    JointCreateDesc hingeB = hingeA;
    hingeB.bodyB = 2;
    hingeB.anchorAx = 1.0f;
    hingeB.anchorBx = 1.0f;
    JointCreateDesc hingeC = hingeA;
    hingeC.bodyB = 3;
    hingeC.anchorAx = 3.0f;
    hingeC.anchorBx = 3.0f;
    if (phase.createJoint(hingeA) == 0 || phase.createJoint(hingeB) == 0 || phase.createJoint(hingeC) == 0) {
      return fail("phase pins");
    }
    std::uint32_t phaseMerged = 0;
    std::string phaseError;
    if (!phase.mergeBodies({1, 2}, 1, phaseMerged, phaseError) || phase.figureCount(1) != 2) {
      return fail("phase merge");
    }
    JointCreateDesc phaseCoupling;
    phaseCoupling.kind = JointKind::Coupling;
    phaseCoupling.bodyA = 1;
    phaseCoupling.bodyB = 3;
    const std::uint32_t phaseJoint = phase.createJoint(phaseCoupling);
    if (phaseJoint == 0) {
      return fail("phase coupling");
    }
    if (!phase.setBodyVelocity(3, false, 0.0f, false, 0.0f, true, 6.0f)) {
      return fail("phase spin");
    }
    for (int i = 0; i < 80; ++i) {
      phase.step(1.0f / 320.0f, 4);
    }
    std::vector<std::uint32_t> phaseSplit;
    std::string splitError;
    if (!phase.splitBody(1, phaseSplit, splitError) || phaseSplit.size() != 2) {
      return fail("phase split");
    }
    const float omegaAfterSplit = bodyOmega(phase, 3);
    for (int i = 0; i < 40; ++i) {
      phase.step(1.0f / 320.0f, 4);
    }
    if (std::fabs(bodyOmega(phase, 3) - omegaAfterSplit) > 2.5f) {
      return fail("split localAngle produced false phase impulse");
    }

    PhysicsWorld late;
    makeWorld(late);
    late.setGravity(0.0f);
    if (spawnPhaseCircle(late, 1, -1.5f, 0.0f) != 1 || spawnPhaseCircle(late, 2, 1.5f, 0.0f) != 2) {
      return fail("late transmission spawn");
    }
    JointCreateDesc latePinA = hingeA;
    latePinA.anchorAx = -1.5f;
    latePinA.anchorBx = -1.5f;
    JointCreateDesc latePinB = hingeA;
    latePinB.bodyB = 2;
    latePinB.anchorAx = 1.5f;
    latePinB.anchorBx = 1.5f;
    if (late.createJoint(latePinA) == 0 || late.createJoint(latePinB) == 0) {
      return fail("late pins");
    }
    if (!late.setBodyVelocity(1, false, 0.0f, false, 0.0f, true, 8.0f)) {
      return fail("late spin");
    }
    for (int i = 0; i < 200; ++i) {
      late.step(1.0f / 320.0f, 4);
    }
    JointCreateDesc lateCoupling;
    lateCoupling.kind = JointKind::Coupling;
    lateCoupling.bodyA = 1;
    lateCoupling.bodyB = 2;
    const std::uint32_t lateId = late.createJoint(lateCoupling);
    JointPatch rigid;
    rigid.hasRigidSync = true;
    rigid.rigidSync = true;
    bool rigidChanged = false;
    if (lateId == 0 || !late.setJointProperties(lateId, rigid, rigidChanged)) {
      return fail("late rigid sync");
    }
    const JointRecord* lateJoint = late.findJoint(lateId);
    if (lateJoint == nullptr || std::fabs(lateJoint->phaseA - lateJoint->phaseB - lateJoint->phaseTarget) > 0.05) {
      return fail("late transmission captured a stale phase");
    }
    late.step(1.0f / 320.0f, 4);
    lateJoint = late.findJoint(lateId);
    const float omegaLateA = bodyOmega(late, 1);
    const float omegaLateB = bodyOmega(late, 2);
    if (lateJoint == nullptr || std::fabs(lateJoint->phaseA - lateJoint->phaseB - lateJoint->phaseTarget) > 0.25 ||
        !std::isfinite(omegaLateA) || !std::isfinite(omegaLateB) || omegaLateA <= 0.0f || omegaLateB <= 0.0f) {
      return fail("late transmission used stale angle track");
    }
    if (!late.destroyJoint(lateId)) {
      return fail("late destroy coupling");
    }
    if (!late.setBodyVelocity(1, false, 0.0f, false, 0.0f, true, 8.0f)) {
      return fail("late respin");
    }
    for (int i = 0; i < 200; ++i) {
      late.step(1.0f / 320.0f, 4);
    }
    const std::uint32_t againId = late.createJoint(lateCoupling);
    JointPatch againRigid;
    againRigid.hasRigidSync = true;
    againRigid.rigidSync = true;
    bool againChanged = false;
    if (againId == 0 || !late.setJointProperties(againId, againRigid, againChanged)) {
      return fail("reconnect rigid sync");
    }
    const JointRecord* againJoint = late.findJoint(againId);
    if (againJoint == nullptr || std::fabs(againJoint->phaseA - againJoint->phaseB - againJoint->phaseTarget) > 0.05) {
      return fail("reconnect captured a stale phase");
    }
    late.step(1.0f / 320.0f, 4);
    againJoint = late.findJoint(againId);
    const float omegaAgainA = bodyOmega(late, 1);
    const float omegaAgainB = bodyOmega(late, 2);
    if (againJoint == nullptr || std::fabs(againJoint->phaseA - againJoint->phaseB - againJoint->phaseTarget) > 0.25 ||
        !std::isfinite(omegaAgainA) || !std::isfinite(omegaAgainB) || omegaAgainA <= 0.0f || omegaAgainB <= 0.0f) {
      return fail("reconnect after last transmission used stale track");
    }
  }

  {
    auto makeWorld = [](PhysicsWorld& target) {
      SimulationParams local;
      local.workerAuto = false;
      local.workerCount = 1;
      local.sleeping = false;
      target.createEmpty(local);
      target.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
      target.setGravity(0.0f);
    };
    auto spawnCircleAt = [](PhysicsWorld& target, float x, float y, float radius, BodyKind kind) {
      SceneBodyRecord body;
      body.desc.shape = ShapeKind::Circle;
      body.desc.kind = kind;
      body.desc.radius = radius;
      body.x = x;
      body.y = y;
      body.density = 1.0f;
      return target.spawnBody(body);
    };
    auto spawnBoxAt = [](PhysicsWorld& target, float x, float y, float half, BodyKind kind) {
      SceneBodyRecord body;
      body.desc.shape = ShapeKind::Box;
      body.desc.kind = kind;
      body.desc.halfWidth = half;
      body.desc.halfHeight = half;
      body.x = x;
      body.y = y;
      body.density = 1.0f;
      return target.spawnBody(body);
    };
    auto countKind = [](const PhysicsWorld& target, FigureEventKind kind) {
      int count = 0;
      for (const FigureEvent& event : target.recentEvents()) {
        if (event.kind == kind) {
          count += 1;
        }
      }
      return count;
    };
    auto enableSensor = [](PhysicsWorld& target, std::uint32_t bodyId) {
      SensorPatch patch;
      patch.hasSensor = true;
      patch.sensor = true;
      bool changed = false;
      return target.setFigureSensor(target.bodyFigureIds(bodyId).front(), patch, changed);
    };

    b2ShapeId shapeA{};
    b2ShapeId shapeB{};
    b2ShapeId shapeC{};
    b2ShapeId shapeD{};
    shapeA.index1 = 1;
    shapeA.generation = 1;
    shapeB.index1 = 267;
    shapeB.generation = 1;
    shapeC.index1 = 5;
    shapeC.generation = 1;
    shapeD.index1 = 6;
    shapeD.generation = 1;
    const auto keyAB = makeNativePairKey(shapeA, shapeB, true);
    const auto keyCD = makeNativePairKey(shapeC, shapeD, true);
    if (keyAB == keyCD) {
      return fail("native pair keys collided");
    }
    std::unordered_map<PhysicsWorld::Impl::NativePairKey, int, PhysicsWorld::Impl::NativePairKeyHash> keys;
    keys[keyAB] = 1;
    keys[keyCD] = 2;
    keys.erase(keyAB);
    if (keys.size() != 1 || keys[keyCD] != 2) {
      return fail("native pair container lost the independent pair");
    }
    b2ShapeId reused = shapeA;
    reused.generation = 2;
    if (makeNativePairKey(reused, shapeB, true) == keyAB) {
      return fail("reused shape index kept the old generation key");
    }
    if (makeNativePairKey(shapeA, shapeB, false) == makeNativePairKey(shapeB, shapeA, false)) {
      // contacts are canonical, so swapped order must match
    } else {
      return fail("contact pair key was not canonical");
    }
    if (makeNativePairKey(shapeA, shapeB, true) == makeNativePairKey(shapeB, shapeA, true)) {
      return fail("sensor pair key lost direction");
    }

    PhysicsWorld stay;
    makeWorld(stay);
    const std::uint32_t staySensor = spawnBoxAt(stay, 0.0f, 2.0f, 0.5f, BodyKind::Static);
    const std::uint32_t stayVisitor = spawnCircleAt(stay, 0.0f, 2.0f, 0.2f, BodyKind::Dynamic);
    if (staySensor == 0 || stayVisitor == 0 || !enableSensor(stay, staySensor)) {
      return fail("stay sensor setup");
    }
    stay.step(1.0f / 320.0f, 4);
    const std::uint32_t stayFigure = stay.bodyFigureIds(staySensor).front();
    if (stay.sensorVisitorCount(stayFigure) != 1 || countKind(stay, FigureEventKind::SensorEnter) != 1) {
      return fail("stay sensor missed enter");
    }
    if (!stay.setBodyTransform(stayVisitor, 0.05f, 2.0f, 0.2f) || stay.sensorVisitorCount(stayFigure) != 1) {
      return fail("pause move inside dropped overlap");
    }
    stay.step(1.0f / 320.0f, 4);
    if (stay.sensorVisitorCount(stayFigure) != 1 || countKind(stay, FigureEventKind::SensorEnter) != 1 ||
        countKind(stay, FigureEventKind::SensorExit) != 0) {
      return fail("move inside emitted extra sensor events");
    }
    if (!stay.setBodyTransform(staySensor, 0.02f, 2.0f, 0.1f) || stay.sensorVisitorCount(stayFigure) != 1) {
      return fail("pause sensor move dropped overlap");
    }
    stay.step(1.0f / 320.0f, 4);
    if (stay.sensorVisitorCount(stayFigure) != 1 || countKind(stay, FigureEventKind::SensorExit) != 0) {
      return fail("sensor move emitted extra events");
    }
    CirclePatch radiusPatch;
    radiusPatch.hasRadius = true;
    radiusPatch.radius = 0.18f;
    bool radiusChanged = false;
    if (!stay.setFigureCircle(stay.bodyFigureIds(stayVisitor).front(), radiusPatch, radiusChanged) ||
        stay.sensorVisitorCount(stayFigure) != 1) {
      return fail("radius edit dropped overlap");
    }
    stay.step(1.0f / 320.0f, 4);
    if (stay.sensorVisitorCount(stayFigure) != 1 || countKind(stay, FigureEventKind::SensorEnter) != 1) {
      return fail("radius edit emitted extra enter");
    }
    if (!stay.setBodyTransform(stayVisitor, 4.0f, 2.0f, 0.0f) || stay.sensorVisitorCount(stayFigure) != 1) {
      return fail("pause leave dropped last confirmed overlap");
    }
    stay.step(1.0f / 320.0f, 4);
    if (stay.sensorVisitorCount(stayFigure) != 0 || countKind(stay, FigureEventKind::SensorExit) != 1) {
      return fail("leave after pause missed exit");
    }
    if (!stay.setBodyTransform(stayVisitor, 0.0f, 2.0f, 0.0f)) {
      return fail("reenter transform");
    }
    stay.step(1.0f / 320.0f, 4);
    if (stay.sensorVisitorCount(stayFigure) != 1 || countKind(stay, FigureEventKind::SensorEnter) != 2) {
      return fail("reenter missed enter");
    }
    CollisionPatch keepLayer;
    keepLayer.hasMask = true;
    keepLayer.mask = 1 | 2;
    bool keepLayerChanged = false;
    if (!stay.setFigureCollisionLayers(stay.bodyFigureIds(stayVisitor).front(), keepLayer, keepLayerChanged) ||
        stay.sensorVisitorCount(stayFigure) != 1) {
      return fail("shared-layer mask edit dropped last confirmed overlap");
    }
    stay.step(1.0f / 320.0f, 4);
    if (stay.sensorVisitorCount(stayFigure) != 1 || countKind(stay, FigureEventKind::SensorEnter) != 2 ||
        countKind(stay, FigureEventKind::SensorExit) != 1) {
      return fail("shared-layer mask edit emitted extra sensor events");
    }

    PhysicsWorld many;
    makeWorld(many);
    const std::uint32_t manySensor = spawnBoxAt(many, 0.0f, 2.0f, 0.8f, BodyKind::Static);
    const std::uint32_t visitorA = spawnCircleAt(many, -0.2f, 2.0f, 0.15f, BodyKind::Dynamic);
    const std::uint32_t visitorB = spawnCircleAt(many, 0.2f, 2.0f, 0.15f, BodyKind::Dynamic);
    const std::uint32_t otherSensor = spawnBoxAt(many, 4.0f, 2.0f, 0.4f, BodyKind::Static);
    if (manySensor == 0 || visitorA == 0 || visitorB == 0 || otherSensor == 0 || !enableSensor(many, manySensor) ||
        !enableSensor(many, otherSensor)) {
      return fail("multi visitor setup");
    }
    many.step(1.0f / 320.0f, 4);
    if (many.sensorVisitorCount(many.bodyFigureIds(manySensor).front()) != 2) {
      return fail("two visitors were not tracked independently");
    }
    if (many.sensorVisitorCount(many.bodyFigureIds(otherSensor).front()) != 0) {
      return fail("independent sensor borrowed another sensor overlap");
    }
    if (!many.destroyBody(visitorA) || many.sensorVisitorCount(many.bodyFigureIds(manySensor).front()) != 1) {
      return fail("destroy visitor left overlap");
    }
    many.step(1.0f / 320.0f, 4);
    if (many.sensorVisitorCount(many.bodyFigureIds(manySensor).front()) != 1) {
      return fail("remaining visitor lost after destroy");
    }

    PhysicsWorld contacts;
    makeWorld(contacts);
    const std::uint32_t watch = spawnCircleAt(contacts, 0.0f, 2.0f, 0.25f, BodyKind::Dynamic);
    const std::uint32_t other = spawnCircleAt(contacts, 0.3f, 2.0f, 0.25f, BodyKind::Dynamic);
    if (watch == 0 || other == 0) {
      return fail("contact enable spawn");
    }
    contacts.step(1.0f / 320.0f, 4);
    SensorPatch contactPatch;
    contactPatch.hasContactEvents = true;
    contactPatch.contactEvents = true;
    bool contactChanged = false;
    if (!contacts.setFigureSensor(contacts.bodyFigureIds(watch).front(), contactPatch, contactChanged)) {
      return fail("enable contact during overlap");
    }
    if (countKind(contacts, FigureEventKind::ContactBegin) != 0 || countKind(contacts, FigureEventKind::ContactEnd) != 0) {
      return fail("paused contact enable emitted events");
    }
    contacts.step(1.0f / 320.0f, 4);
    if (countKind(contacts, FigureEventKind::ContactBegin) != 1) {
      return fail("existing contact was not reported after enable");
    }
    contactPatch.contactEvents = false;
    if (!contacts.setFigureSensor(contacts.bodyFigureIds(watch).front(), contactPatch, contactChanged)) {
      return fail("disable contact reporting");
    }
    contacts.step(1.0f / 320.0f, 4);
    if (countKind(contacts, FigureEventKind::ContactEnd) != 0 || countKind(contacts, FigureEventKind::ContactBegin) != 1) {
      return fail("disabled reporting invented contact transitions");
    }
    if (!contacts.setBodyTransform(other, 3.0f, 2.0f, 0.0f)) {
      return fail("contact leave");
    }
    contacts.step(1.0f / 320.0f, 4);
    contactPatch.contactEvents = true;
    if (!contacts.setFigureSensor(contacts.bodyFigureIds(watch).front(), contactPatch, contactChanged)) {
      return fail("reenable contact reporting");
    }
    if (!contacts.setBodyTransform(other, 0.3f, 2.0f, 0.0f)) {
      return fail("contact reenter");
    }
    contacts.step(1.0f / 320.0f, 4);
    if (countKind(contacts, FigureEventKind::ContactBegin) < 2) {
      return fail("later contact begin was lost");
    }

    PhysicsWorld reporting;
    makeWorld(reporting);
    if (reporting.reportingSensorCount() != 0 || reporting.reportingRefreshCount() != 0) {
      return fail("empty world reporting counts");
    }
    for (int i = 0; i < 40; ++i) {
      if (spawnCircleAt(reporting, static_cast<float>(i) * 0.3f - 6.0f, 4.0f, 0.1f, BodyKind::Dynamic) == 0) {
        return fail("ordinary reporting spawn");
      }
    }
    if (reporting.reportingSensorCount() != 0 || reporting.reportingRefreshCount() != 0) {
      return fail("ordinary spawn refreshed reporting");
    }
    const std::uint32_t firstSensor = spawnBoxAt(reporting, 0.0f, 2.0f, 0.3f, BodyKind::Static);
    if (firstSensor == 0 || !enableSensor(reporting, firstSensor) || reporting.reportingSensorCount() != 1) {
      return fail("first sensor count");
    }
    const int refreshAfterFirst = reporting.reportingRefreshCount();
    if (refreshAfterFirst < 1) {
      return fail("first sensor did not refresh flags");
    }
    const std::uint32_t secondSensor = spawnBoxAt(reporting, 2.0f, 2.0f, 0.3f, BodyKind::Static);
    if (secondSensor == 0 || !enableSensor(reporting, secondSensor) || reporting.reportingSensorCount() != 2) {
      return fail("second sensor count");
    }
    if (reporting.reportingRefreshCount() != refreshAfterFirst) {
      return fail("second sensor refreshed every figure");
    }
    for (int i = 0; i < 10; ++i) {
      if (spawnCircleAt(reporting, static_cast<float>(i) * 0.3f, 6.0f, 0.1f, BodyKind::Dynamic) == 0) {
        return fail("spawn while reporting");
      }
    }
    if (reporting.reportingRefreshCount() != refreshAfterFirst || reporting.reportingSensorCount() != 2) {
      return fail("spawn while reporting walked all figures");
    }
    SensorPatch off;
    off.hasSensor = true;
    off.sensor = false;
    bool offChanged = false;
    if (!reporting.setFigureSensor(reporting.bodyFigureIds(firstSensor).front(), off, offChanged) ||
        reporting.reportingSensorCount() != 1) {
      return fail("disable one sensor");
    }
    if (!reporting.setFigureSensor(reporting.bodyFigureIds(secondSensor).front(), off, offChanged) ||
        reporting.reportingSensorCount() != 0) {
      return fail("disable last sensor");
    }

    PhysicsWorld flags;
    makeWorld(flags);
    const std::uint32_t flagSensor = spawnBoxAt(flags, 0.0f, 2.0f, 0.4f, BodyKind::Static);
    const std::uint32_t flagVisitor = spawnCircleAt(flags, 0.0f, 2.0f, 0.2f, BodyKind::Dynamic);
    const std::uint32_t flagOther = spawnBoxAt(flags, 3.0f, 2.0f, 0.3f, BodyKind::Dynamic);
    if (flagSensor == 0 || flagVisitor == 0 || flagOther == 0 || !enableSensor(flags, flagSensor)) {
      return fail("reporting flags setup");
    }
    flags.step(1.0f / 320.0f, 4);
    CirclePatch badRadius;
    badRadius.hasRadius = true;
    badRadius.radius = 0.0f;
    bool badRadiusChanged = false;
    if (flags.setFigureCircle(flags.bodyFigureIds(flagVisitor).front(), badRadius, badRadiusChanged) || badRadiusChanged ||
        flags.sensorVisitorCount(flags.bodyFigureIds(flagSensor).front()) != 1 || flags.reportingSensorCount() != 1) {
      return fail("failed radius edit changed overlap or reporting");
    }
    std::vector<std::uint32_t> clonedSensors;
    if (!flags.cloneBodies({flagSensor}, 6.0f, 0.0f, clonedSensors) || clonedSensors.size() != 1 ||
        flags.reportingSensorCount() != 2) {
      return fail("clone sensor reporting count");
    }
    std::uint32_t mergedFlags = 0;
    std::string mergeFlagsError;
    if (!flags.mergeBodies({flagVisitor, flagOther}, flagVisitor, mergedFlags, mergeFlagsError) ||
        flags.reportingSensorCount() != 2) {
      return fail("merge reporting count");
    }
    std::vector<std::uint32_t> splitFlags;
    std::string splitFlagsError;
    if (!flags.splitBody(flagVisitor, splitFlags, splitFlagsError) || splitFlags.size() != 2 || flags.reportingSensorCount() != 2) {
      return fail("split reporting count");
    }
    std::uint32_t mixedFlags = 0;
    std::string mixedFlagsError;
    if (flags.mergeBodies({flagSensor, flagVisitor}, flagSensor, mixedFlags, mixedFlagsError) || flags.reportingSensorCount() != 2) {
      return fail("failed merge changed reporting count");
    }
    SensorPatch contactOn;
    contactOn.hasContactEvents = true;
    contactOn.contactEvents = true;
    bool contactOnChanged = false;
    if (!flags.setFigureSensor(flags.bodyFigureIds(flagVisitor).front(), contactOn, contactOnChanged) ||
        flags.reportingContactCount() != 1) {
      return fail("dynamic contact reporting count");
    }
    if (!flags.setBodyKind(flagVisitor, BodyKind::Static) || flags.reportingContactCount() != 1) {
      return fail("static contact reporting count");
    }

    SceneCapture captured;
    flags.captureScene(captured);
    PhysicsWorld loaded;
    makeWorld(loaded);
    if (!loaded.loadScene(captured) || loaded.reportingSensorCount() != 2 || loaded.reportingContactCount() != 1) {
      return fail("load reporting counts");
    }
    loaded.loadEmptyScene();
    if (loaded.reportingSensorCount() != 0 || loaded.reportingContactCount() != 0) {
      return fail("reset reporting counts");
    }
  }

  {
    auto makeWorld = [](PhysicsWorld& target) {
      SimulationParams local;
      local.workerAuto = false;
      local.workerCount = 1;
      local.sleeping = false;
      target.createEmpty(local);
      target.configureWorld({-20.0f, -10.0f, 20.0f, 20.0f}, {});
      target.setGravity(0.0f);
    };
    auto spawnCircleAt = [](PhysicsWorld& target, float x, float y, float radius, BodyKind kind) {
      SceneBodyRecord body;
      body.desc.shape = ShapeKind::Circle;
      body.desc.kind = kind;
      body.desc.radius = radius;
      body.x = x;
      body.y = y;
      body.density = 1.0f;
      return target.spawnBody(body);
    };
    auto spawnBoxAt = [](PhysicsWorld& target, float x, float y, float half, BodyKind kind) {
      SceneBodyRecord body;
      body.desc.shape = ShapeKind::Box;
      body.desc.kind = kind;
      body.desc.halfWidth = half;
      body.desc.halfHeight = half;
      body.x = x;
      body.y = y;
      body.density = 1.0f;
      return target.spawnBody(body);
    };
    auto enableContact = [](PhysicsWorld& target, std::uint32_t bodyId) {
      SensorPatch patch;
      patch.hasContactEvents = true;
      patch.contactEvents = true;
      bool changed = false;
      return target.setFigureSensor(target.bodyFigureIds(bodyId).front(), patch, changed);
    };
    auto enableSensor = [](PhysicsWorld& target, std::uint32_t bodyId) {
      SensorPatch patch;
      patch.hasSensor = true;
      patch.sensor = true;
      bool changed = false;
      return target.setFigureSensor(target.bodyFigureIds(bodyId).front(), patch, changed);
    };

    PhysicsWorld order;
    makeWorld(order);
    const std::uint32_t staticWatch = spawnBoxAt(order, -2.0f, 2.0f, 0.3f, BodyKind::Static);
    const std::uint32_t dynamicWatch = spawnBoxAt(order, 2.0f, 2.0f, 0.3f, BodyKind::Dynamic);
    if (staticWatch == 0 || dynamicWatch == 0 || !enableContact(order, staticWatch) || !enableContact(order, dynamicWatch)) {
      return fail("observer order setup");
    }
    if (order.reportingContactCount() != 2 || order.reportingStaticContactCount() != 1) {
      return fail("observer counts before destroy");
    }
    if (!order.destroyBody(staticWatch) || order.reportingContactCount() != 1 || order.reportingStaticContactCount() != 0) {
      return fail("static-first destroy left static contact observer");
    }
    if (!order.destroyBody(dynamicWatch) || order.reportingContactCount() != 0 || order.reportingStaticContactCount() != 0) {
      return fail("last contact observer was not removed");
    }

    PhysicsWorld reverse;
    makeWorld(reverse);
    const std::uint32_t dynFirst = spawnBoxAt(reverse, 2.0f, 2.0f, 0.3f, BodyKind::Dynamic);
    const std::uint32_t statSecond = spawnBoxAt(reverse, -2.0f, 2.0f, 0.3f, BodyKind::Static);
    if (dynFirst == 0 || statSecond == 0 || !enableContact(reverse, dynFirst) || !enableContact(reverse, statSecond)) {
      return fail("reverse observer setup");
    }
    if (!reverse.destroyBody(dynFirst) || reverse.reportingContactCount() != 1 || reverse.reportingStaticContactCount() != 1) {
      return fail("dynamic-first destroy changed static observer");
    }
    if (!reverse.destroyBody(statSecond) || reverse.reportingContactCount() != 0 || reverse.reportingStaticContactCount() != 0) {
      return fail("static observer remained after last destroy");
    }

    PhysicsWorld gone;
    makeWorld(gone);
    const std::uint32_t sensorId = spawnBoxAt(gone, 0.0f, 2.0f, 0.4f, BodyKind::Static);
    const std::uint32_t visitorId = spawnCircleAt(gone, 0.0f, 2.0f, 0.15f, BodyKind::Dynamic);
    if (sensorId == 0 || visitorId == 0 || !enableSensor(gone, sensorId)) {
      return fail("gone sensor setup");
    }
    gone.step(1.0f / 320.0f, 4);
    if (gone.sensorVisitorCount(gone.bodyFigureIds(sensorId).front()) != 1) {
      return fail("visitor missing before radius edit");
    }
    CirclePatch radius;
    radius.hasRadius = true;
    radius.radius = 0.18f;
    bool radiusChanged = false;
    if (!gone.setFigureCircle(gone.bodyFigureIds(visitorId).front(), radius, radiusChanged) ||
        gone.sensorVisitorCount(gone.bodyFigureIds(sensorId).front()) != 1) {
      return fail("paused radius edit lost last confirmed overlap");
    }
    if (!gone.destroyBody(visitorId) || gone.sensorVisitorCount(gone.bodyFigureIds(sensorId).front()) != 0) {
      return fail("destroyed visitor remained after radius invalidation");
    }

    PhysicsWorld ttl;
    makeWorld(ttl);
    const std::uint32_t timed = spawnCircleAt(ttl, 0.0f, 2.0f, 0.2f, BodyKind::Dynamic);
    const std::uint32_t immortal = spawnCircleAt(ttl, 2.0f, 2.0f, 0.2f, BodyKind::Dynamic);
    if (timed == 0 || immortal == 0 || !ttl.setBodyLifetime(timed, true, 0.005f, true)) {
      return fail("ttl setup");
    }
    ttl.step(1.0f / 320.0f, 4);
    if (ttl.findStaticBody(timed) == nullptr) {
      return fail("ttl 0.005 expired after first step");
    }
    ttl.step(1.0f / 320.0f, 4);
    if (ttl.findStaticBody(timed) != nullptr || ttl.findStaticBody(immortal) == nullptr) {
      return fail("ttl 0.005 did not expire after two steps");
    }
    if (!ttl.setBodyLifetime(immortal, true, 0.02f, true)) {
      return fail("ttl enable");
    }
    BodyLifetime beforeSame;
    ttl.bodyLifetime(immortal, beforeSame);
    ttl.step(1.0f / 320.0f, 4);
    if (!ttl.setBodyLifetime(immortal, true, 0.02f, false)) {
      return fail("same ttl apply");
    }
    BodyLifetime afterSame;
    ttl.bodyLifetime(immortal, afterSame);
    if (!(afterSame.remaining < beforeSame.remaining)) {
      return fail("same ttl value reset the timer");
    }
    SceneCapture saved;
    ttl.captureScene(saved);
    PhysicsWorld restored;
    makeWorld(restored);
    if (!restored.loadScene(saved) || restored.findStaticBody(immortal) == nullptr) {
      return fail("ttl load");
    }
    BodyLifetime loadedLife;
    restored.bodyLifetime(immortal, loadedLife);
    if (!loadedLife.enabled || !(loadedLife.remaining > 0.0f) || loadedLife.remaining > afterSame.remaining + 1.0e-4f) {
      return fail("ttl remaining was not restored");
    }

    PhysicsWorld emit;
    makeWorld(emit);
    EmitterRecord generator;
    generator.x = 0.0f;
    generator.y = 3.0f;
    generator.rate = 1.0f;
    generator.burst = 1;
    generator.speed = 1.5f;
    generator.ttlEnabled = true;
    generator.ttlSeconds = 0.005f;
    const std::uint32_t emitterId = emit.spawnEmitter(generator);
    if (emitterId == 0) {
      return fail("emitter spawn");
    }
    emit.step(1.0f / 320.0f, 4);
    if (!emit.staticBodies().empty()) {
      return fail("emitter fired before first interval");
    }
    for (int i = 0; i < 319; ++i) {
      emit.step(1.0f / 320.0f, 4);
    }
    if (emit.staticBodies().size() != 1) {
      return fail("emitter did not fire after interval");
    }
    const std::uint32_t spawned = emit.staticBodies().front().id;
    BodyLifetime spawnedLife;
    emit.bodyLifetime(spawned, spawnedLife);
    if (!spawnedLife.enabled) {
      return fail("spawned body missed ttl");
    }
    emit.step(1.0f / 320.0f, 4);
    if (emit.findStaticBody(spawned) == nullptr) {
      return fail("spawned ttl expired too early");
    }
    emit.step(1.0f / 320.0f, 4);
    if (emit.findStaticBody(spawned) != nullptr) {
      return fail("spawned ttl did not expire");
    }

    PhysicsWorld batch;
    makeWorld(batch);
    std::vector<std::uint32_t> ids;
    for (int i = 0; i < 200; ++i) {
      const std::uint32_t id = spawnCircleAt(batch, static_cast<float>(i) * 0.05f - 5.0f, 2.0f, 0.02f, BodyKind::Dynamic);
      if (id == 0) {
        return fail("batch spawn");
      }
      ids.push_back(id);
    }
    if (!batch.destroyBodies(ids) || !batch.staticBodies().empty() || !batch.staticFigures().empty()) {
      return fail("batch destroy left bodies");
    }

    PhysicsWorld mergeTtl;
    makeWorld(mergeTtl);
    const std::uint32_t left = spawnCircleAt(mergeTtl, -0.4f, 2.0f, 0.2f, BodyKind::Dynamic);
    const std::uint32_t right = spawnCircleAt(mergeTtl, 0.4f, 2.0f, 0.2f, BodyKind::Dynamic);
    if (left == 0 || right == 0 || !mergeTtl.setBodyLifetime(left, true, 1.0f, true)) {
      return fail("merge ttl setup");
    }
    std::uint32_t merged = 0;
    std::string mergeError;
    if (mergeTtl.mergeBodies({left, right}, left, merged, mergeError) || mergeTtl.staticBodies().size() != 2) {
      return fail("merge accepted different ttl");
    }
    if (!mergeTtl.setBodyLifetime(right, true, 1.0f, true) || !mergeTtl.mergeBodies({left, right}, left, merged, mergeError) || merged != left) {
      return fail("merge identical ttl failed");
    }
    BodyLifetime mergedLife;
    mergeTtl.bodyLifetime(left, mergedLife);
    if (!mergedLife.enabled) {
      return fail("merged body lost ttl");
    }
    std::vector<std::uint32_t> splitIds;
    std::string splitError;
    if (!mergeTtl.splitBody(left, splitIds, splitError) || splitIds.size() != 2) {
      return fail("split ttl");
    }
    for (std::uint32_t id : splitIds) {
      BodyLifetime part;
      mergeTtl.bodyLifetime(id, part);
      if (!part.enabled) {
        return fail("split part lost ttl");
      }
    }

    PhysicsWorld pauseTtl;
    makeWorld(pauseTtl);
    const std::uint32_t pausedBody = spawnCircleAt(pauseTtl, 0.0f, 2.0f, 0.2f, BodyKind::Dynamic);
    if (pausedBody == 0 || !pauseTtl.setBodyLifetime(pausedBody, true, 0.05f, true)) {
      return fail("pause ttl setup");
    }
    BodyLifetime pauseBefore;
    pauseTtl.bodyLifetime(pausedBody, pauseBefore);
    pauseTtl.step(1.0f / 320.0f, 4);
    BodyLifetime pauseAfterStep;
    pauseTtl.bodyLifetime(pausedBody, pauseAfterStep);
    if (!(pauseAfterStep.remaining < pauseBefore.remaining)) {
      return fail("ttl did not decrease after a step");
    }
    BodyLifetime pauseIdle;
    pauseTtl.bodyLifetime(pausedBody, pauseIdle);
    if (std::fabs(pauseIdle.remaining - pauseAfterStep.remaining) > 1.0e-6f || pauseTtl.findStaticBody(pausedBody) == nullptr) {
      return fail("ttl changed without a physics step");
    }
    if (!pauseTtl.setBodyLifetime(pausedBody, false, 0.05f, false)) {
      return fail("ttl disable");
    }
    for (int i = 0; i < 20; ++i) {
      pauseTtl.step(1.0f / 320.0f, 4);
    }
    if (pauseTtl.findStaticBody(pausedBody) == nullptr) {
      return fail("disabled ttl still destroyed the body");
    }

    PhysicsWorld cloneTtl;
    makeWorld(cloneTtl);
    const std::uint32_t cloneSrc = spawnCircleAt(cloneTtl, 0.0f, 2.0f, 0.2f, BodyKind::Dynamic);
    if (cloneSrc == 0 || !cloneTtl.setBodyLifetime(cloneSrc, true, 0.05f, true)) {
      return fail("clone ttl setup");
    }
    cloneTtl.step(1.0f / 320.0f, 4);
    BodyLifetime cloneSrcLife;
    cloneTtl.bodyLifetime(cloneSrc, cloneSrcLife);
    std::vector<std::uint32_t> clonedIds;
    if (!cloneTtl.cloneBodies({cloneSrc}, 0.5f, 0.0f, clonedIds) || clonedIds.size() != 1) {
      return fail("clone ttl");
    }
    BodyLifetime clonedLife;
    cloneTtl.bodyLifetime(clonedIds.front(), clonedLife);
    if (!clonedLife.enabled || !(clonedLife.remaining > cloneSrcLife.remaining + 1.0e-4f)) {
      return fail("clone did not start a new ttl term");
    }

    PhysicsWorld radiusTtl;
    makeWorld(radiusTtl);
    const std::uint32_t radiusBody = spawnCircleAt(radiusTtl, 0.0f, 2.0f, 0.2f, BodyKind::Dynamic);
    if (radiusBody == 0 || !radiusTtl.setBodyLifetime(radiusBody, true, 0.05f, true)) {
      return fail("radius ttl setup");
    }
    radiusTtl.step(1.0f / 320.0f, 4);
    BodyLifetime radiusBefore;
    radiusTtl.bodyLifetime(radiusBody, radiusBefore);
    CirclePatch radiusPatch;
    radiusPatch.hasRadius = true;
    radiusPatch.radius = 0.25f;
    bool radiusChangedTtl = false;
    if (!radiusTtl.setBodyCircle(radiusBody, radiusPatch, radiusChangedTtl)) {
      return fail("radius change");
    }
    BodyLifetime radiusAfter;
    radiusTtl.bodyLifetime(radiusBody, radiusAfter);
    if (!radiusAfter.enabled || std::fabs(radiusAfter.remaining - radiusBefore.remaining) > 1.0e-5f) {
      return fail("radius change reset ttl");
    }

    PhysicsWorld limits;
    makeWorld(limits);
    EmitterRecord limited;
    limited.x = 0.0f;
    limited.y = 4.0f;
    limited.rate = 320.0f;
    limited.burst = 1;
    limited.maxAlive = 2;
    const std::uint32_t limitedId = limits.spawnEmitter(limited);
    if (limitedId == 0) {
      return fail("max alive emitter spawn");
    }
    for (int i = 0; i < 8; ++i) {
      limits.step(1.0f / 320.0f, 4);
    }
    if (limits.staticBodies().size() != 2) {
      return fail("max alive did not cap emission");
    }
    const std::uint32_t liveOne = limits.staticBodies().front().id;
    if (!limits.destroyBody(liveOne)) {
      return fail("max alive destroy");
    }
    limits.step(1.0f / 320.0f, 4);
    if (limits.staticBodies().size() != 2) {
      return fail("max alive budget did not restore");
    }
    std::vector<std::uint32_t> fired;
    std::string fireError;
    if (limits.fireEmitterOnce(limitedId, fired, fireError) || limits.staticBodies().size() != 2) {
      return fail("manual fire ignored max alive");
    }
    if (!limits.destroyEmitter(limitedId) || limits.staticBodies().size() != 2) {
      return fail("destroy emitter removed spawned bodies");
    }
    const std::size_t afterDestroy = limits.staticBodies().size();
    limits.step(1.0f / 320.0f, 4);
    if (limits.staticBodies().size() != afterDestroy) {
      return fail("destroyed emitter kept spawning");
    }

    PhysicsWorld fractional;
    makeWorld(fractional);
    EmitterRecord frac;
    frac.x = 0.0f;
    frac.y = 4.0f;
    frac.rate = 2.5f;
    frac.burst = 1;
    if (fractional.spawnEmitter(frac) == 0) {
      return fail("fractional emitter spawn");
    }
    for (int i = 0; i < 320; ++i) {
      fractional.step(1.0f / 320.0f, 4);
    }
    if (fractional.staticBodies().size() != 2) {
      return fail("fractional emitter count");
    }

    PhysicsWorld loadedEmit;
    makeWorld(loadedEmit);
    EmitterRecord savedGen;
    savedGen.x = 1.0f;
    savedGen.y = 3.0f;
    savedGen.rate = 10.0f;
    savedGen.maxAlive = 8;
    const std::uint32_t savedEmitter = loadedEmit.spawnEmitter(savedGen);
    if (savedEmitter == 0) {
      return fail("load emitter spawn");
    }
    loadedEmit.step(1.0f / 320.0f, 4);
    const EmitterRecord* beforeLoadGen = loadedEmit.findEmitter(savedEmitter);
    if (!beforeLoadGen) {
      return fail("emitter missing before load");
    }
    const float savedInterval = beforeLoadGen->emitIntervalRemaining;
    SceneCapture emitSaved;
    loadedEmit.captureScene(emitSaved);
    PhysicsWorld emitRestored;
    makeWorld(emitRestored);
    if (!emitRestored.loadScene(emitSaved) || emitRestored.emitters().size() != 1) {
      return fail("emitter load");
    }
    const EmitterRecord* afterLoadGen = emitRestored.findEmitter(savedEmitter);
    if (!afterLoadGen || std::fabs(afterLoadGen->emitIntervalRemaining - savedInterval) > 1.0e-5f) {
      return fail("emitter interval was not restored");
    }
    std::vector<std::uint32_t> manual;
    std::string manualError;
    if (!emitRestored.fireEmitterOnce(savedEmitter, manual, manualError) || manual.size() != 1) {
      return fail("manual emitter fire");
    }
    SceneCapture owned;
    emitRestored.captureScene(owned);
    if (owned.bodies.empty() || owned.bodies.front().emitterId != savedEmitter) {
      return fail("spawned body lost emitter origin");
    }

    PhysicsWorld smallDelete;
    makeWorld(smallDelete);
    std::vector<std::uint32_t> stacked;
    for (int i = 0; i < 4; ++i) {
      stacked.push_back(spawnCircleAt(smallDelete, 0.0f, 3.0f, 0.4f, BodyKind::Dynamic));
    }
    if (stacked[0] == 0 || stacked[3] == 0 || !smallDelete.destroyBody(stacked[0]) || smallDelete.staticBodies().size() != 3) {
      return fail("small delete setup");
    }
    if (smallDelete.staticBodies()[0].id != stacked[1] || smallDelete.staticBodies()[2].id != stacked[3]) {
      return fail("small delete changed remaining body order");
    }
    std::uint32_t picked = 0;
    float pickedX = 0.0f;
    float pickedY = 0.0f;
    if (!smallDelete.findDynamicBody(0.0f, 3.0f, picked, pickedX, pickedY) || picked != stacked[3]) {
      return fail("small delete changed overlap picking");
    }
    for (int i = 0; i < 8; ++i) {
      const std::uint32_t extra = spawnCircleAt(smallDelete, 2.0f + static_cast<float>(i) * 0.3f, 2.0f, 0.12f, BodyKind::Dynamic);
      if (extra == 0 || !smallDelete.setBodyLifetime(extra, true, 0.01f, true)) {
        return fail("ttl churn spawn");
      }
    }
    for (int i = 0; i < 8; ++i) {
      smallDelete.step(1.0f / 320.0f, 4);
    }
    if (smallDelete.staticBodies().size() != 3) {
      return fail("ttl churn left expired bodies");
    }

    PhysicsWorld saturated;
    makeWorld(saturated);
    EmitterRecord first;
    first.x = -2.0f;
    first.y = 4.0f;
    first.rate = 1000.0f;
    first.burst = 32;
    first.maxAlive = 10000;
    EmitterRecord second = first;
    second.x = 0.0f;
    second.rate = 1000.0f;
    second.burst = 32;
    EmitterRecord third = first;
    third.x = 2.0f;
    third.rate = 160.0f;
    third.burst = 1;
    const std::uint32_t firstId = saturated.spawnEmitter(first);
    const std::uint32_t secondId = saturated.spawnEmitter(second);
    const std::uint32_t thirdId = saturated.spawnEmitter(third);
    if (firstId == 0 || secondId == 0 || thirdId == 0) {
      return fail("saturated emitters spawn");
    }
    saturated.step(1.0f / 320.0f, 4);
    const EmitterRecord* thirdAfterFirst = saturated.findEmitter(thirdId);
    if (!thirdAfterFirst || !(thirdAfterFirst->emitIntervalRemaining < 1.0f / 160.0f - 1.0e-6f) ||
        saturated.staticBodies().size() > 128) {
      return fail("saturated budget froze later emitter schedule");
    }
    const float thirdRemain = thirdAfterFirst->emitIntervalRemaining;
    const std::size_t afterFirst = saturated.staticBodies().size();
    saturated.step(1.0f / 320.0f, 4);
    const EmitterRecord* thirdAfter = saturated.findEmitter(thirdId);
    if (!thirdAfter || std::fabs(thirdAfter->emitIntervalRemaining - thirdRemain) <= 1.0e-8f ||
        saturated.staticBodies().size() > afterFirst + 128) {
      return fail("later emitter phase stalled under saturated budget");
    }

    PhysicsWorld unsaturated;
    makeWorld(unsaturated);
    EmitterRecord even;
    even.x = -1.0f;
    even.y = 4.0f;
    even.rate = 320.0f;
    even.burst = 1;
    even.maxAlive = 10000;
    EmitterRecord odd = even;
    odd.x = 1.0f;
    if (unsaturated.spawnEmitter(even) == 0 || unsaturated.spawnEmitter(odd) == 0) {
      return fail("unsaturated emitters spawn");
    }
    for (int i = 0; i < 10; ++i) {
      unsaturated.step(1.0f / 320.0f, 4);
    }
    if (unsaturated.staticBodies().size() != 20) {
      return fail("unsaturated emitters missed exact spawn count");
    }

    PhysicsWorld jointed;
    makeWorld(jointed);
    const std::uint32_t jointA = spawnCircleAt(jointed, -1.0f, 3.0f, 0.2f, BodyKind::Dynamic);
    const std::uint32_t jointB = spawnCircleAt(jointed, 1.0f, 3.0f, 0.2f, BodyKind::Dynamic);
    JointCreateDesc smallHinge;
    smallHinge.kind = JointKind::Revolute;
    smallHinge.bodyA = jointA;
    smallHinge.bodyB = jointB;
    smallHinge.anchorAx = -0.8f;
    smallHinge.anchorAy = 3.0f;
    smallHinge.anchorBx = 0.8f;
    smallHinge.anchorBy = 3.0f;
    const std::uint32_t smallHingeId = jointed.createJoint(smallHinge);
    if (jointA == 0 || jointB == 0 || smallHingeId == 0 || !jointed.destroyBody(jointA) || jointed.findJoint(smallHingeId) != nullptr ||
        jointed.findStaticBody(jointB) == nullptr || jointed.staticBodies().size() != 1) {
      return fail("small delete left a joint or broke remaining body");
    }

    PhysicsWorld invalid;
    makeWorld(invalid);
    EmitterRecord badRadius;
    badRadius.templ.radius = 0.001f;
    if (invalid.spawnEmitter(badRadius) != 0 || !invalid.emitters().empty()) {
      return fail("invalid emitter radius accepted");
    }
    EmitterRecord badRate;
    badRate.rate = 1.0e-40f;
    if (invalid.spawnEmitter(badRate) != 0) {
      return fail("non-finite emitter period accepted");
    }
    EmitterRecord sensorContact;
    sensorContact.templ.sensor = true;
    sensorContact.templ.contactEvents = true;
    if (invalid.spawnEmitter(sensorContact) != 0) {
      return fail("sensor contact template accepted");
    }
    EmitterRecord validGen;
    validGen.y = 3.0f;
    const std::uint32_t validId = invalid.spawnEmitter(validGen);
    SceneCapture liveBefore;
    invalid.captureScene(liveBefore);
    SceneCapture broken = liveBefore;
    broken.emitters.front().templ.radius = -1.0f;
    if (validId == 0 || invalid.loadScene(broken) || invalid.emitters().size() != 1 || invalid.findEmitter(validId) == nullptr) {
      return fail("invalid emitter load damaged live scene");
    }
  }

  {
    PhysicsWorld scriptWorld;
    scriptWorld.createEmpty(params);
    scriptWorld.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
    scriptWorld.loadEmptyScene();
    SceneBodyRecord bodyA;
    bodyA.x = -1.0f;
    bodyA.y = 2.0f;
    bodyA.desc.shape = ShapeKind::Circle;
    bodyA.desc.radius = 0.25f;
    SceneBodyRecord bodyB = bodyA;
    bodyB.x = 1.0f;
    const std::uint32_t idA = scriptWorld.spawnBody(bodyA);
    const std::uint32_t idB = scriptWorld.spawnBody(bodyB);
    if (idA == 0 || idB == 0) {
      return fail("script bodies were not spawned");
    }
    ScriptCatalog catalog;
    ScriptResource bodyScript;
    bodyScript.id = 1;
    bodyScript.name = "mover";
    bodyScript.ownerKind = ScriptOwnerKind::Body;
    bodyScript.source =
        "function onStart(body, state) { state.n = 0; }\n"
        "function onStep(body, state) { state.n += 1; global.hits = (global.hits || 0) + 1; body.vx = 1; }\n";
    catalog.scripts.push_back(bodyScript);
    catalog.bindings.push_back({ScriptOwnerKind::Body, idA, 1, true});
    catalog.bindings.push_back({ScriptOwnerKind::Body, idB, 1, true});
    catalog.nextScriptId = 2;
    std::string scriptError;
    if (!scriptWorld.setScriptCatalog(catalog, scriptError)) {
      return fail("script catalog rejected");
    }
    ScriptCatalog incompatible = catalog;
    incompatible.bindings.front().ownerKind = ScriptOwnerKind::Figure;
    if (scriptWorld.validateScriptCatalog(incompatible, scriptError)) {
      return fail("incompatible script binding accepted");
    }
    ScriptRuntime runtime;
    runtime.setWorld(&scriptWorld);
    if (!runtime.applyCatalog(catalog, scriptError)) {
      return fail("script runtime catalog failed");
    }
    ScriptStepClock clock;
    clock.dt = 1.0f / 320.0f;
    clock.hz = 320.0f;
    runtime.beforeStep(clock);
    scriptWorld.step(clock.dt, 4);
    runtime.afterEvents(clock);
    if (runtime.stats().dispatchCount != 0) {
      return fail("scripts ran before permission");
    }
    runtime.setPermitted(true);
    for (int i = 0; i < 3; ++i) {
      clock.tick = static_cast<std::uint64_t>(i + 1);
      clock.time = static_cast<double>(i) * clock.dt;
      runtime.beforeStep(clock);
      scriptWorld.step(clock.dt, 4);
      runtime.afterEvents(clock);
    }
    if (runtime.stats().compileCount != 1) {
      return fail("script compiled more than once for one revision");
    }
    if (runtime.stats().dispatchCount < 6) {
      return fail("onStep was not dispatched for both bindings");
    }
    BodyDynamicState dynA;
    BodyDynamicState dynB;
    float mass = 0.0f;
    float inertia = 0.0f;
    if (!scriptWorld.readBodyDynamic(idA, dynA, mass, inertia) || !scriptWorld.readBodyDynamic(idB, dynB, mass, inertia) ||
        dynA.vx < 0.5f || dynB.vx < 0.5f) {
      return fail("script velocity write failed");
    }
    bool sawHits = false;
    for (const ScriptGlobalField& field : runtime.globalFields()) {
      if (field.name == "hits") {
        sawHits = true;
      }
      if (field.name == "tick" && !field.builtin) {
        return fail("builtin global lost read-only mark");
      }
    }
    if (!sawHits) {
      return fail("shared global field missing");
    }

    ScriptCatalog many = catalog;
    many.bindings.clear();
    for (int i = 0; i < 100; ++i) {
      SceneBodyRecord extra = bodyA;
      extra.x = -8.0f + static_cast<float>(i) * 0.15f;
      extra.y = 6.0f;
      const std::uint32_t id = scriptWorld.spawnBody(extra);
      many.bindings.push_back({ScriptOwnerKind::Body, id, 1, i != 0});
    }
    if (!runtime.applyCatalog(many, scriptError)) {
      return fail("100 bindings catalog failed");
    }
    const auto compilesBefore = runtime.stats().compileCount;
    runtime.beforeStep(clock);
    scriptWorld.step(clock.dt, 4);
    runtime.afterEvents(clock);
    if (runtime.stats().compileCount != compilesBefore) {
      return fail("rebinding recompiled an unchanged script");
    }

    ScriptCatalog broken = many;
    broken.scripts.front().source = "function onStep( {";
    if (!runtime.applyCatalog(broken, scriptError) || runtime.problems().empty()) {
      return fail("syntax error was not reported");
    }
    runtime.beforeStep(clock);
    scriptWorld.step(clock.dt, 4);
    runtime.afterEvents(clock);

    ScriptCatalog looping = many;
    looping.scripts.front().source = "function onStep(body, state) { while (true) {} }\n";
    if (!runtime.applyCatalog(looping, scriptError)) {
      return fail("loop script catalog failed");
    }
    const auto loopBegin = std::chrono::steady_clock::now();
    runtime.beforeStep(clock);
    scriptWorld.step(clock.dt, 4);
    runtime.afterEvents(clock);
    const double loopMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - loopBegin).count();
    if (loopMs > 250.0) {
      return fail("infinite loop hung the simulation");
    }

    SceneCapture saved;
    scriptWorld.captureScene(saved);
    if (saved.scripts.scripts.empty() || saved.scripts.bindings.empty()) {
      return fail("script catalog was not captured");
    }
    PhysicsWorld loaded;
    loaded.createEmpty(params);
    if (!loaded.loadScene(saved) || loaded.scriptCatalog().scripts.size() != saved.scripts.scripts.size()) {
      return fail("script catalog was not restored");
    }
    SceneCapture damaged = saved;
    damaged.scripts.bindings.front().scriptId = 999;
    PhysicsWorld reject;
    reject.createEmpty(params);
    reject.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
    reject.loadEmptyScene();
    const std::uint32_t keepId = reject.spawnBody(bodyA);
    if (keepId == 0 || reject.loadScene(damaged) || reject.findStaticBody(keepId) == nullptr) {
      return fail("damaged script load mutated the live scene");
    }

    const std::uint32_t boundCloneSource = many.bindings.front().ownerId;
    std::vector<std::uint32_t> cloned;
    if (scriptWorld.findBinding(ScriptOwnerKind::Body, boundCloneSource) == nullptr ||
        !scriptWorld.cloneBodies({boundCloneSource}, 0.5f, 0.0f, cloned) || cloned.empty() ||
        scriptWorld.findBinding(ScriptOwnerKind::Body, cloned.front()) == nullptr) {
      return fail("clone did not copy script binding");
    }
  }

  {
    PhysicsWorld extra;
    extra.createEmpty(params);
    extra.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
    extra.loadEmptyScene();
    extra.setGravity(0.0f);
    SceneBodyRecord left;
    left.x = -0.4f;
    left.y = 2.0f;
    left.desc.shape = ShapeKind::Circle;
    left.desc.radius = 0.25f;
    SceneBodyRecord right = left;
    right.x = 0.4f;
    const std::uint32_t leftId = extra.spawnBody(left);
    const std::uint32_t rightId = extra.spawnBody(right);
    ScriptCatalog catalog;
    ScriptResource bodyScript;
    bodyScript.id = 1;
    bodyScript.name = "api";
    bodyScript.ownerKind = ScriptOwnerKind::Body;
    bodyScript.source =
        "function onStart(body, state) { state.starts = (state.starts || 0) + 1; }\n"
        "function onStep(body, state) {\n"
        "  state.steps = (state.steps || 0) + 1;\n"
        "  if (typeof eval !== 'undefined' || typeof Promise !== 'undefined' || typeof Date !== 'undefined' || typeof setTimeout !== 'undefined') {\n"
        "    throw new Error('unsafe api');\n"
        "  }\n"
        "  try { global.tick = 0; global.failedReadonly = 1; } catch (e) { global.readonlyOk = 1; }\n"
        "  if (body.id === " +
        std::to_string(leftId) +
        ") { body.applyImpulse(2, 0, body.x, body.y); body.applyTorque(4); }\n"
        "}\n";
    catalog.scripts.push_back(bodyScript);
    catalog.bindings.push_back({ScriptOwnerKind::Body, leftId, 1, true});
    catalog.bindings.push_back({ScriptOwnerKind::Body, rightId, 1, false});
    catalog.nextScriptId = 2;
    std::string scriptError;
    ScriptRuntime runtime;
    runtime.setWorld(&extra);
    if (leftId == 0 || rightId == 0 || !runtime.applyCatalog(catalog, scriptError)) {
      return fail("extended script scene failed");
    }
    runtime.setPermitted(true);
    ScriptStepClock clock;
    clock.dt = 1.0f / 320.0f;
    clock.hz = 320.0f;
    clock.timeScale = 0.5f;
    clock.tick = 1;
    runtime.beforeStep(clock);
    extra.step(clock.dt, 4);
    runtime.afterEvents(clock);
    BodyDynamicState leftDyn;
    BodyDynamicState rightDyn;
    float mass = 0.0f;
    float inertia = 0.0f;
    if (!extra.readBodyDynamic(leftId, leftDyn, mass, inertia) || !extra.readBodyDynamic(rightId, rightDyn, mass, inertia) ||
        leftDyn.vx < 0.5f || std::fabs(rightDyn.vx) > 0.05f) {
      return fail("impulse or disabled binding failed");
    }
    bool sawReadonly = false;
    bool sawTimeScale = false;
    for (const ScriptGlobalField& field : runtime.globalFields()) {
      if (field.name == "readonlyOk") {
        sawReadonly = true;
      }
      if (field.name == "timeScale" && field.builtin && std::fabs(std::strtod(field.value.c_str(), nullptr) - 0.5) < 1.0e-5) {
        sawTimeScale = true;
      }
    }
    if (!sawReadonly || !sawTimeScale || runtime.stats().compileCount != 1) {
      return fail("readonly global, timeScale or compile-once failed");
    }

    ScriptCatalog thousand = catalog;
    thousand.bindings.clear();
    thousand.bindings.push_back({ScriptOwnerKind::Body, leftId, 1, true});
    for (int i = 0; i < 999; ++i) {
      SceneBodyRecord extraBody = left;
      extraBody.x = -18.0f + static_cast<float>(i % 40) * 0.9f;
      extraBody.y = 4.0f + static_cast<float>(i / 40) * 0.5f;
      const std::uint32_t id = extra.spawnBody(extraBody);
      thousand.bindings.push_back({ScriptOwnerKind::Body, id, 1, true});
    }
    if (!runtime.applyCatalog(thousand, scriptError) || runtime.stats().compileCount != 1) {
      return fail("1000 bindings recompiled the source");
    }

    PhysicsWorld sensors;
    sensors.createEmpty(params);
    sensors.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
    sensors.loadEmptyScene();
    SceneBodyRecord sensorBody;
    sensorBody.x = 0.0f;
    sensorBody.y = 2.0f;
    sensorBody.desc.shape = ShapeKind::Circle;
    sensorBody.desc.kind = BodyKind::Static;
    sensorBody.desc.radius = 0.6f;
    const std::uint32_t sensorId = sensors.spawnBody(sensorBody);
    const std::uint32_t sensorFigure = sensors.bodyFigureIds(sensorId).front();
    SensorPatch sensorPatch;
    sensorPatch.hasSensor = true;
    sensorPatch.sensor = true;
    bool sensorChanged = false;
    SceneBodyRecord visitor = sensorBody;
    visitor.desc.kind = BodyKind::Dynamic;
    visitor.desc.radius = 0.2f;
    visitor.y = 2.0f;
    const std::uint32_t visitorId = sensors.spawnBody(visitor);
    ScriptCatalog figureCatalog;
    ScriptResource figureScript;
    figureScript.id = 1;
    figureScript.name = "sensor";
    figureScript.ownerKind = ScriptOwnerKind::Figure;
    figureScript.source =
        "function onSensorEnter(figure, event, state) { global.enters = (global.enters || 0) + 1; if (event.otherBody) event.otherBody.ttl = 0.5; }\n"
        "function onSensorExit(figure, event, state) { global.exits = (global.exits || 0) + 1; }\n";
    figureCatalog.scripts.push_back(figureScript);
    figureCatalog.bindings.push_back({ScriptOwnerKind::Figure, sensorFigure, 1, true});
    figureCatalog.nextScriptId = 2;
    ScriptRuntime sensorRuntime;
    sensorRuntime.setWorld(&sensors);
    if (sensorId == 0 || visitorId == 0 || !sensors.setFigureSensor(sensorFigure, sensorPatch, sensorChanged) ||
        !sensorRuntime.applyCatalog(figureCatalog, scriptError)) {
      return fail("sensor script setup failed");
    }
    sensorRuntime.setPermitted(true);
    clock.timeScale = 1.0f;
    clock.tick = 1;
    sensorRuntime.beforeStep(clock);
    sensors.step(clock.dt, 4);
    sensorRuntime.afterEvents(clock);
    bool sawEnter = false;
    for (const ScriptGlobalField& field : sensorRuntime.globalFields()) {
      if (field.name == "enters") {
        sawEnter = true;
      }
    }
    BodyLifetime visitorLife;
    if (!sawEnter || !sensors.bodyLifetime(visitorId, visitorLife) || !visitorLife.enabled) {
      return fail("sensor enter script or ttl write failed");
    }

    PhysicsWorld joints;
    joints.createEmpty(params);
    joints.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
    joints.loadEmptyScene();
    joints.setGravity(0.0f);
    SceneBodyRecord pivot = left;
    pivot.desc.kind = BodyKind::Static;
    pivot.x = 0.0f;
    pivot.y = 4.0f;
    SceneBodyRecord bob = left;
    bob.x = 1.2f;
    bob.y = 4.0f;
    const std::uint32_t pivotId = joints.spawnBody(pivot);
    const std::uint32_t bobId = joints.spawnBody(bob);
    JointCreateDesc hinge;
    hinge.kind = JointKind::Revolute;
    hinge.bodyA = pivotId;
    hinge.bodyB = bobId;
    hinge.anchorAx = 0.0f;
    hinge.anchorAy = 4.0f;
    hinge.anchorBx = 0.0f;
    hinge.anchorBy = 4.0f;
    const std::uint32_t hingeId = joints.createJoint(hinge);
    ScriptCatalog jointCatalog;
    ScriptResource jointScript;
    jointScript.id = 1;
    jointScript.name = "motor";
    jointScript.ownerKind = ScriptOwnerKind::Revolute;
    jointScript.source =
        "function onStep(joint, state) { joint.enableMotor = true; joint.motorSpeed = 8; joint.maxMotorForce = 200; }\n";
    jointCatalog.scripts.push_back(jointScript);
    jointCatalog.bindings.push_back({ScriptOwnerKind::Revolute, hingeId, 1, true});
    jointCatalog.nextScriptId = 2;
    ScriptRuntime jointRuntime;
    jointRuntime.setWorld(&joints);
    if (hingeId == 0 || !jointRuntime.applyCatalog(jointCatalog, scriptError)) {
      return fail("joint script setup failed");
    }
    jointRuntime.setPermitted(true);
    for (int i = 0; i < 80; ++i) {
      clock.tick = static_cast<std::uint64_t>(i + 1);
      jointRuntime.beforeStep(clock);
      joints.step(clock.dt, 4);
      jointRuntime.afterEvents(clock);
    }
    BodyDynamicState bobDyn;
    if (!joints.readBodyDynamic(bobId, bobDyn, mass, inertia) || std::fabs(bobDyn.omega) < 0.2f) {
      return fail("script motor did not spin the hinge");
    }

    PhysicsWorld mergeWorld;
    mergeWorld.createEmpty(params);
    mergeWorld.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
    mergeWorld.loadEmptyScene();
    const std::uint32_t mergeA = mergeWorld.spawnBody(left);
    const std::uint32_t mergeB = mergeWorld.spawnBody(right);
    ScriptCatalog mergeCatalog;
    ScriptResource mergeScriptA = bodyScript;
    mergeScriptA.source = "function onStep(body, state) {}\n";
    ScriptResource mergeScriptB = mergeScriptA;
    mergeScriptB.id = 2;
    mergeScriptB.name = "other";
    mergeCatalog.scripts.push_back(mergeScriptA);
    mergeCatalog.scripts.push_back(mergeScriptB);
    mergeCatalog.bindings.push_back({ScriptOwnerKind::Body, mergeA, 1, true});
    mergeCatalog.bindings.push_back({ScriptOwnerKind::Body, mergeB, 1, true});
    mergeCatalog.nextScriptId = 3;
    if (mergeA == 0 || mergeB == 0 || !mergeWorld.setScriptCatalog(mergeCatalog, scriptError)) {
      return fail("merge script catalog failed");
    }
    std::uint32_t mergedId = 0;
    if (!mergeWorld.mergeBodies({mergeA, mergeB}, mergeA, mergedId, scriptError) ||
        mergeWorld.findBinding(ScriptOwnerKind::Body, mergedId) == nullptr) {
      return fail("compatible merge lost body script");
    }
    std::vector<std::uint32_t> splitIds;
    if (!mergeWorld.splitBody(mergedId, splitIds, scriptError) || splitIds.empty()) {
      return fail("split after scripted merge failed");
    }
    for (std::uint32_t id : splitIds) {
      if (mergeWorld.findBinding(ScriptOwnerKind::Body, id) == nullptr) {
        return fail("split did not inherit body script");
      }
    }
    const std::uint32_t conflictA = mergeWorld.spawnBody(left);
    const std::uint32_t conflictB = mergeWorld.spawnBody(right);
    mergeCatalog = mergeWorld.scriptCatalog();
    mergeCatalog.bindings.push_back({ScriptOwnerKind::Body, conflictA, 1, true});
    mergeCatalog.bindings.push_back({ScriptOwnerKind::Body, conflictB, 2, true});
    if (!mergeWorld.setScriptCatalog(mergeCatalog, scriptError)) {
      return fail("conflict catalog failed");
    }
    mergedId = 0;
    if (mergeWorld.mergeBodies({conflictA, conflictB}, conflictA, mergedId, scriptError) ||
        mergeWorld.findStaticBody(conflictA) == nullptr || mergeWorld.findStaticBody(conflictB) == nullptr) {
      return fail("conflicting body scripts were merged");
    }

    PhysicsWorld emitWorld;
    emitWorld.createEmpty(params);
    emitWorld.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
    emitWorld.loadEmptyScene();
    const std::uint32_t templateBody = emitWorld.spawnBody(left);
    ScriptCatalog emitCatalog;
    emitCatalog.scripts.push_back(mergeScriptA);
    emitCatalog.bindings.push_back({ScriptOwnerKind::Body, templateBody, 1, true});
    emitCatalog.nextScriptId = 2;
    EmitterRecord emitter;
    emitter.y = 8.0f;
    const std::uint32_t emitterId = emitWorld.spawnEmitter(emitter);
    if (templateBody == 0 || emitterId == 0 || !emitWorld.setScriptCatalog(emitCatalog, scriptError) ||
        !emitWorld.setEmitterTemplateFromBody(emitterId, templateBody, scriptError)) {
      return fail("emitter template script setup failed");
    }
    std::vector<std::uint32_t> spawned;
    if (!emitWorld.fireEmitterOnce(emitterId, spawned, scriptError) || spawned.empty() ||
        emitWorld.findBinding(ScriptOwnerKind::Body, spawned.front()) == nullptr) {
      return fail("emitter spawn did not copy script binding");
    }

    PhysicsWorld boom;
    boom.createEmpty(params);
    boom.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
    boom.loadEmptyScene();
    const std::uint32_t boomId = boom.spawnBody(left);
    ScriptCatalog boomCatalog;
    ScriptResource boomScript;
    boomScript.id = 1;
    boomScript.name = "boom";
    boomScript.ownerKind = ScriptOwnerKind::Body;
    boomScript.source = "function onStep(body, state) { throw new Error('boom'); }\n";
    boomCatalog.scripts.push_back(boomScript);
    boomCatalog.bindings.push_back({ScriptOwnerKind::Body, boomId, 1, true});
    boomCatalog.nextScriptId = 2;
    ScriptRuntime boomRuntime;
    boomRuntime.setWorld(&boom);
    if (boomId == 0 || !boomRuntime.applyCatalog(boomCatalog, scriptError)) {
      return fail("exception script setup failed");
    }
    boomRuntime.setPermitted(true);
    clock.tick = 1;
    boomRuntime.beforeStep(clock);
    boom.step(clock.dt, 4);
    boomRuntime.afterEvents(clock);
    if (boomRuntime.problems().empty() || boom.findStaticBody(boomId) == nullptr) {
      return fail("runtime exception was not isolated");
    }
  }

  {
    PhysicsWorld apiWorld;
    apiWorld.createEmpty(params);
    apiWorld.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
    apiWorld.loadEmptyScene();
    ScriptRuntime apiRuntime;
    apiRuntime.setWorld(&apiWorld);
    apiWorld.setScriptRuntime(&apiRuntime);
    ScriptCatalog apiCatalog;
    ScriptResource apiScript;
    apiScript.id = 1;
    apiScript.name = "api";
    apiScript.ownerKind = ScriptOwnerKind::Scene;
    apiScript.source =
        "function onStart(scene, state) {\n"
        "  const body = scene.createBody({ kind: 'dynamic', geometry: { kind: 'circle', radius: 0.2 }, position: { x: 1, y: 3 }, velocity: { x: 2, y: 0 }, density: 1.5, friction: 0.3, restitution: 0.4, collisionLayers: 1 | 4, ttl: 1.5 });\n"
        "  body.position = { x: 2, y: 4 };\n"
        "  body.angle = 0.5;\n"
        "  body.velocity = { x: 0, y: -1 };\n"
        "  global.ok = body.figure && Math.abs(body.figure.density - 1.5) < 1e-4 && body.figure.collisionLayers === 5 && body.x === 2 && body.y === 4;\n"
        "  body.figure.restitution = 0.8;\n"
        "  const keys = Object.keys(body).concat(Object.keys(body.figure)).concat(Object.keys(scene));\n"
        "  global.keys = keys.indexOf('createBody') >= 0 && keys.indexOf('linearDamping') >= 0 && keys.indexOf('collisionLayers') >= 0 && keys.indexOf('_gen') < 0;\n"
        "  try { scene.createBody({ geometry: { kind: 'circle', radius: 0.2 }, density: Number.NaN }); global.bad = false; } catch (e) { global.bad = true; }\n"
        "  try { scene.createBody({ geometry: { kind: 'box', width: 0.4, height: 0.3 }, collisionLayers: 0 }); global.box = true; } catch (e) { global.box = false; }\n"
        "}\n";
    apiCatalog.scripts.push_back(apiScript);
    apiCatalog.bindings.push_back({ScriptOwnerKind::Scene, 0, 1, true});
    apiCatalog.globals.push_back({"intakeOpen", "boolean", "false"});
    apiCatalog.nextScriptId = 2;
    std::string apiError;
    if (!apiRuntime.applyCatalog(apiCatalog, apiError)) {
      return fail("m54 api catalog rejected");
    }
    bool sawDecl = false;
    for (const ScriptGlobalField& field : apiRuntime.globalFields()) {
      if (field.name == "intakeOpen" && field.declared && field.value == "false") {
        sawDecl = true;
      }
    }
    if (!sawDecl) {
      return fail("declared global missing before run");
    }
    apiRuntime.setPermitted(true);
    ScriptStepClock apiClock;
    apiClock.dt = 1.0f / 320.0f;
    apiClock.hz = 320.0f;
    apiRuntime.beforeStep(apiClock);
    apiWorld.step(apiClock.dt, 4);
    apiRuntime.afterEvents(apiClock);
    bool apiOk = false;
    bool apiBad = false;
    bool apiKeys = false;
    bool apiBox = false;
    for (const ScriptGlobalField& field : apiRuntime.globalFields()) {
      if (field.name == "ok" && field.value == "true") {
        apiOk = true;
      }
      if (field.name == "bad" && field.value == "true") {
        apiBad = true;
      }
      if (field.name == "keys" && field.value == "true") {
        apiKeys = true;
      }
      if (field.name == "box" && field.value == "true") {
        apiBox = true;
      }
    }
    if (!apiOk || !apiBad || !apiKeys || !apiBox || apiWorld.staticBodies().size() != 2) {
      return fail("createBody/read-write API failed");
    }

    PhysicsWorld emitWorld2;
    emitWorld2.createEmpty(params);
    emitWorld2.configureWorld(boundsFromWorldSize(40.0f, 20.0f), allWallsEnabled());
    emitWorld2.loadEmptyScene();
    ScriptRuntime emitRuntime;
    emitRuntime.setWorld(&emitWorld2);
    emitWorld2.setScriptRuntime(&emitRuntime);
    EmitterRecord emitRec;
    emitRec.y = 6.0f;
    emitRec.ttlEnabled = true;
    emitRec.ttlSeconds = 0.5f;
    const std::uint32_t emitId = emitWorld2.spawnEmitter(emitRec);
    ScriptCatalog emitCatalog2;
    ScriptResource emitScript;
    emitScript.id = 1;
    emitScript.name = "emit";
    emitScript.ownerKind = ScriptOwnerKind::Emitter;
    emitScript.source =
        "function onEmit(emitter, draft, state) {\n"
        "  state.n = (state.n || 0) + 1;\n"
        "  if (state.n === 2) return null;\n"
        "  return { ...draft, geometry: { kind: 'circle', radius: 0.11 }, velocity: { x: 0, y: -2 }, ttl: 0.2 };\n"
        "}\n";
    emitCatalog2.scripts.push_back(emitScript);
    emitCatalog2.bindings.push_back({ScriptOwnerKind::Emitter, emitId, 1, true});
    emitCatalog2.nextScriptId = 2;
    if (emitId == 0 || !emitRuntime.applyCatalog(emitCatalog2, apiError)) {
      return fail("onEmit catalog failed");
    }
    emitRuntime.setPermitted(true);
    std::vector<std::uint32_t> firstFire;
    std::vector<std::uint32_t> secondFire;
    if (!emitWorld2.fireEmitterOnce(emitId, firstFire, apiError) || firstFire.size() != 1) {
      return fail("onEmit first fire failed");
    }
    const FigureStaticDesc* spawnedFigure = emitWorld2.findFigure(emitWorld2.bodyFigureIds(firstFire.front()).front());
    BodyDynamicState spawnedState;
    float spawnedMass = 0, spawnedInertia = 0;
    if (!spawnedFigure || std::fabs(spawnedFigure->radius - 0.11f) > 1e-4f ||
        !emitWorld2.readBodyDynamic(firstFire.front(), spawnedState, spawnedMass, spawnedInertia) || spawnedState.vy > -1.5f) {
      return fail("onEmit did not override radius/velocity");
    }
    if (!emitWorld2.fireEmitterOnce(emitId, secondFire, apiError) || !secondFire.empty() || emitWorld2.staticBodies().size() != 1) {
      return fail("onEmit null did not skip spawn");
    }
    const EmitterRecord* liveEmitter = emitWorld2.findEmitter(emitId);
    if (!liveEmitter || std::fabs(liveEmitter->templ.radius - 0.2f) > 1e-5f) {
      return fail("onEmit mutated emitter template");
    }
    bool propsChanged = true;
    EmitterRecord same = *liveEmitter;
    if (!emitWorld2.setEmitterProperties(emitId, same, propsChanged) || propsChanged) {
      return fail("emitter no-op raised change");
    }
  }

  {
    Simulation scriptSim;
    scriptSim.start();
    scriptSim.newEmptyScene(30.0f, 16.0f, allWallsEnabled());
    scriptSim.setPaused(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    SceneBodyRecord body;
    body.y = 3.0f;
    body.desc.shape = ShapeKind::Box;
    body.desc.halfWidth = 0.3f;
    body.desc.halfHeight = 0.3f;
    const std::uint32_t bodyId = scriptSim.spawnBody(body);
    ScriptCatalog catalog;
    ScriptResource script;
    script.id = 1;
    script.name = "stepper";
    script.ownerKind = ScriptOwnerKind::Body;
    script.source = "function onStep(body, state) { state.n = (state.n || 0) + 1; global.n = (global.n || 0) + 1; }\n";
    catalog.scripts.push_back(script);
    catalog.bindings.push_back({ScriptOwnerKind::Body, bodyId, 1, true});
    std::string scriptError;
    if (bodyId == 0 || !scriptSim.applyScriptCatalog(catalog, scriptError)) {
      scriptSim.stop();
      return fail("simulation script catalog failed");
    }
    scriptSim.requestSingleStep();
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    if (scriptSim.scriptState().stats.dispatchCount != 0) {
      scriptSim.stop();
      return fail("paused load executed scripts without permission");
    }
    scriptSim.setScriptsEnabled(true);
    scriptSim.requestSingleStep();
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    const auto afterOne = scriptSim.scriptState();
    if (afterOne.stats.dispatchCount == 0) {
      scriptSim.stop();
      return fail("single step did not run onStep");
    }
    const auto pausedDispatch = afterOne.stats.dispatchCount;
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    if (scriptSim.scriptState().stats.dispatchCount != pausedDispatch) {
      scriptSim.stop();
      return fail("pause executed hidden script steps");
    }
    scriptSim.stop();
  }

  std::cout << "physim_core_test ok: " << dynamicCount << " dynamic bodies, contacts=" << header->contactCount
            << ", workers_auto=" << hardwareWorkerHint() << "\n";
  return 0;
}
