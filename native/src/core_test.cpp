#include "physim/joint.hpp"
#include "physim/physics_world.hpp"
#include "physim/scene_capture.hpp"
#include "physim/simulation.hpp"
#include "physim/snapshot.hpp"
#include "physim/types.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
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

  std::cout << "physim_core_test ok: " << dynamicCount << " dynamic bodies, contacts=" << header->contactCount
            << ", workers_auto=" << hardwareWorkerHint() << "\n";
  return 0;
}
