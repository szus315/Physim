#pragma once

#include "physim/demo_scene.hpp"
#include "physim/scene_capture.hpp"
#include "physim/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace physim {

// Thin Box2D 3.2 wrapper. The world is owned by a single simulation thread.
class PhysicsWorld {
 public:
  PhysicsWorld();
  ~PhysicsWorld();

  PhysicsWorld(const PhysicsWorld&) = delete;
  PhysicsWorld& operator=(const PhysicsWorld&) = delete;

  void create(const SimulationParams& params);
  void createEmpty(const SimulationParams& params);
  void destroy();
  void rebuildDemoScene();
  void clearBodies();
  void adoptScene(const DemoSceneResult& scene);
  void captureScene(SceneCapture& out) const;
  bool loadScene(const SceneCapture& scene);
  void loadEmptyScene();
  void configureWorld(const SceneBounds& bounds, const SceneWalls& walls);
  std::uint32_t spawnBody(const SceneBodyRecord& record);
  bool destroyBody(std::uint32_t id);
  bool setBodyTransform(std::uint32_t id, float x, float y, float angle);
  bool setBodyKind(std::uint32_t id, BodyKind kind);
  bool setBodyMaterial(std::uint32_t id, const MaterialPatch& patch, bool& changed);
  bool setBodyAppearance(std::uint32_t id, const AppearancePatch& patch, bool& changed);
  std::uint32_t nextBodyId() const;

  void setGravity(float gravityY);
  void setCcd(bool enabled);
  void setSleeping(bool enabled);
  void step(float dt, int substeps);

  bool pointerDown(float worldX, float worldY);
  void pointerMove(float worldX, float worldY);
  void pointerUp();
  bool findDynamicBody(float worldX, float worldY, std::uint32_t& bodyId, float& bodyX, float& bodyY) const;

  void applyForceToCenter(std::uint32_t bodyId, float fx, float fy);
  void setLinearVelocity(std::uint32_t bodyId, float vx, float vy);

  void captureDynamicState(std::vector<BodyDynamicState>& out) const;
  void captureKinematics(std::vector<BodyKinematics>& out) const;
  const std::vector<BodyStaticDesc>& staticBodies() const { return staticBodies_; }
  const BodyStaticDesc* findStaticBody(std::uint32_t id) const;
  void refreshStaticMaterials();
  DragState dragState() const { return drag_; }
  SceneBounds bounds() const { return bounds_; }
  SceneWalls walls() const { return walls_; }
  std::uint32_t contactCount() const;
  std::uint32_t awakeCount() const;
  std::uint32_t dynamicBodyCount() const;
  int workerCount() const { return workerCount_; }
  std::uint32_t seed() const { return seed_; }
  WorldProfile profile() const;
  std::uint64_t box2dBytes() const;
  void* nativeWorldHandle() const;
  bool hasWorld() const;

 private:
  bool addBody(const SceneBodyRecord& record);
  void rebuildIdIndex();
  void syncNextBodyId();
  std::uint32_t allocateBodyId();
  void destroyWalls();
  void rebuildWalls();
  struct Impl;
  Impl* impl_ = nullptr;
  std::vector<BodyStaticDesc> staticBodies_;
  DragState drag_{};
  SceneBounds bounds_ = boundsFromWorldSize(kDefaultWorldWidth, kDefaultWorldHeight);
  SceneWalls walls_ = allWallsEnabled();
  int workerCount_ = 1;
  std::uint32_t seed_ = kDemoSeed;
  std::uint32_t nextBodyId_ = 1;
  float pendingCursorX_ = 0.0f;
  float pendingCursorY_ = 0.0f;
};

}  // namespace physim
