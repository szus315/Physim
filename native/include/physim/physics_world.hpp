#pragma once

#include "physim/demo_scene.hpp"
#include "physim/joint.hpp"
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
  bool setBodyCircle(std::uint32_t id, const CirclePatch& patch, bool& changed);
  bool setBodyCollisionLayers(std::uint32_t id, const CollisionPatch& patch, bool& changed);
  const std::vector<std::uint32_t>& lastJointFrameUpdates() const { return lastJointFrameUpdates_; }
  std::uint32_t nextBodyId() const;
  std::uint32_t createJoint(const JointCreateDesc& desc);
  std::uint32_t restoreJoint(const JointRecord& record);
  bool destroyJoint(std::uint32_t id);
  bool setJointProperties(std::uint32_t id, const JointPatch& patch, bool& changed);
  bool setJointWorldAnchor(std::uint32_t id, bool first, float worldX, float worldY, bool& changed);
  const JointRecord* findJoint(std::uint32_t id) const;
  const std::vector<JointRecord>& joints() const { return joints_; }
  std::uint32_t nextJointId() const;
  bool destroyMany(const std::vector<std::uint32_t>& bodyIds, const std::vector<std::uint32_t>& jointIds);
  bool cloneBodies(const std::vector<std::uint32_t>& bodyIds, float dx, float dy, std::vector<std::uint32_t>& createdIds);
  bool transformBodies(const std::vector<std::uint32_t>& ids, const std::vector<float>& xs, const std::vector<float>& ys, const std::vector<float>& angles);
  bool setBodyVelocity(
      std::uint32_t id,
      bool hasVx,
      float vx,
      bool hasVy,
      float vy,
      bool hasOmega,
      float omega,
      bool hasSpeed = false,
      float speed = 0.0f,
      bool hasHeading = false,
      float heading = 0.0f);
  float jointMotorTorque(std::uint32_t id) const;
  bool setBodiesKind(const std::vector<std::uint32_t>& ids, BodyKind kind);
  bool convertBodiesShape(const std::vector<std::uint32_t>& ids, ShapeKind shape);
  bool flipBodies(const std::vector<std::uint32_t>& ids, bool horizontal);
  bool createJoints(const std::vector<JointCreateDesc>& descs, std::vector<std::uint32_t>& createdIds);
  float distanceEffectiveMass(const JointRecord& record) const;

  void setGravity(float gravityY);
  void setCcd(bool enabled);
  void setSleeping(bool enabled);
  void step(float dt, int substeps);
  static void onSubStep(float subStepDt, void* context);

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
  int collisionShapeCount(std::uint32_t id) const;
  bool bodyCenterOfMass(std::uint32_t id, float& x, float& y) const;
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
  void ensureGround();
  void clearJoints();
  void dropJointsForBody(std::uint32_t bodyId);
  void rebuildJointIndex();
  void syncNextJointId();
  std::uint32_t allocateJointId();
  bool createNativeJoint(const JointRecord& record);
  bool rebuildJointHandle(std::size_t index);
  bool recreateCircleBody(std::size_t index, bool limitRotation);
  void followWorldJoints(const std::vector<std::uint32_t>& ids, const std::vector<float>& oldX, const std::vector<float>& oldY,
                         const std::vector<float>& oldAngle);
  bool syncNativeJoint(const JointRecord& record);
  bool applyJointPatch(JointRecord& record, const JointPatch& patch, bool& changed);
  void solveTransmissions(float dt);
  void updateAngleTracks(bool solverPose);
  void reconcileAngleTracks();
  void ensureAngleTrack(std::uint32_t bodyId);
  void followAuthoredRotation(std::uint32_t bodyId, float oldAngle, float newAngle);
  void recaptureJointPhase(JointRecord& joint);
  void recaptureBodyTransmissions(std::uint32_t bodyId, bool beltsOnly);
  void recaptureRotatedTransmissions(const std::vector<std::uint32_t>& ids, const std::vector<float>& oldAngles,
                                     const std::vector<float>& newAngles);
  void publishTransmissionPhases();
  void wakeTransmissionGraph();
  bool transmissionRadii(const JointRecord& record, float& radiusA, float& radiusB) const;
  bool rigidTransmissionCompatible(const JointRecord& candidate) const;
  bool transmissionBodiesValid(const JointRecord& record) const;
  bool hasTransmissionPair(JointKind kind, std::uint32_t bodyA, std::uint32_t bodyB) const;
  Vec2 bodyGeometricCenter(std::uint32_t id) const;
  struct Impl;
  Impl* impl_ = nullptr;
  std::vector<BodyStaticDesc> staticBodies_;
  std::vector<JointRecord> joints_;
  DragState drag_{};
  SceneBounds bounds_ = boundsFromWorldSize(kDefaultWorldWidth, kDefaultWorldHeight);
  SceneWalls walls_ = allWallsEnabled();
  int workerCount_ = 1;
  std::uint32_t seed_ = kDemoSeed;
  std::uint32_t nextBodyId_ = 1;
  std::uint32_t nextJointId_ = 1;
  std::vector<std::uint32_t> lastJointFrameUpdates_;
  float pendingCursorX_ = 0.0f;
  float pendingCursorY_ = 0.0f;
};

}  // namespace physim
