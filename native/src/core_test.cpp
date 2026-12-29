#include "physim/physics_world.hpp"
#include "physim/scene_capture.hpp"
#include "physim/simulation.hpp"
#include "physim/snapshot.hpp"
#include "physim/types.hpp"

#include <algorithm>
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

  std::cout << "physim_core_test ok: " << dynamicCount << " dynamic bodies, contacts=" << header->contactCount
            << ", workers_auto=" << hardwareWorkerHint() << "\n";
  return 0;
}
