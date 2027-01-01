#pragma once

#include "physim/demo_scene.hpp"
#include "physim/joint.hpp"
#include "physim/scene_capture.hpp"
#include "physim/script_types.hpp"
#include "physim/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace physim {

class ScriptRuntime;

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
  void destroyJoints(const std::vector<std::uint32_t>& jointIds);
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
  bool applyForce(std::uint32_t bodyId, float fx, float fy, float worldX, float worldY);
  bool applyLinearImpulse(std::uint32_t bodyId, float ix, float iy, float worldX, float worldY);
  bool applyTorque(std::uint32_t bodyId, float torque);
  bool applyAngularImpulse(std::uint32_t bodyId, float impulse);
  bool readBodyDynamic(std::uint32_t bodyId, BodyDynamicState& out, float& mass, float& inertia) const;
  bool readBodyDamping(std::uint32_t bodyId, float& linear, float& angular) const;
  bool setBodyDamping(std::uint32_t bodyId, bool hasLinear, float linear, bool hasAngular, float angular, bool& changed);
  void setLinearVelocity(std::uint32_t bodyId, float vx, float vy);

  void captureDynamicState(std::vector<BodyDynamicState>& out) const;
  void captureKinematics(std::vector<BodyKinematics>& out) const;
  const std::vector<BodyStaticDesc>& staticBodies() const;
  const std::vector<FigureStaticDesc>& staticFigures() const;
  const BodyStaticDesc* findStaticBody(std::uint32_t id) const;
  const FigureStaticDesc* findFigure(std::uint32_t id) const;
  std::uint32_t figureBodyId(std::uint32_t figureId) const;
  int figureCount(std::uint32_t bodyId) const;
  const std::vector<std::uint32_t>& bodyFigureIds(std::uint32_t bodyId) const;
  bool mergeBodies(const std::vector<std::uint32_t>& bodyIds, std::uint32_t primaryId, std::uint32_t& mergedId, std::string& error);
  bool splitBody(std::uint32_t bodyId, std::vector<std::uint32_t>& createdIds, std::string& error);
  bool setFigureMaterial(std::uint32_t figureId, const MaterialPatch& patch, bool& changed, bool updateMass = true);
  bool setFigureAppearance(std::uint32_t figureId, const AppearancePatch& patch, bool& changed);
  bool setFigureCircle(std::uint32_t figureId, const CirclePatch& patch, bool& changed);
  bool setFigureCollisionLayers(std::uint32_t figureId, const CollisionPatch& patch, bool& changed);
  bool setFigureSensor(std::uint32_t figureId, const SensorPatch& patch, bool& changed);
  void collectFigureEvents();
  const std::vector<FigureEvent>& recentEvents() const;
  const std::vector<FigureEvent>& stepFigureEvents() const;
  std::uint32_t eventSequence() const;
  bool eventOverflow() const;
  std::uint32_t sensorVisitorCount(std::uint32_t figureId) const;
  void copySensorRuntime(std::vector<SensorRuntime>& out) const;
  void clearEventRuntime();
  void clearLiveOverlaps();
  std::uint64_t stepIndex() const;
  int reportingSensorCount() const;
  int reportingContactCount() const;
  int reportingRefreshCount() const;
  int reportingStaticContactCount() const;
  bool consumeTopologyChanged();
  bool setBodyLifetime(std::uint32_t id, bool enabled, float duration, bool restart);
  bool restartBodyLifetime(std::uint32_t id);
  bool bodyLifetime(std::uint32_t id, BodyLifetime& out) const;
  void copyLifetimeRuntime(std::vector<LifetimeRuntime>& out) const;
  std::uint32_t spawnEmitter(const EmitterRecord& record);
  bool destroyEmitter(std::uint32_t id);
  bool setEmitterTransform(std::uint32_t id, float x, float y, float angle);
  bool setEmitterProperties(std::uint32_t id, const EmitterRecord& patch, bool& changed);
  bool setEmitterTemplateFromBody(std::uint32_t emitterId, std::uint32_t bodyId, std::string& error);
  bool fireEmitterOnce(std::uint32_t id, std::vector<std::uint32_t>& createdIds, std::string& error);
  const EmitterRecord* findEmitter(std::uint32_t id) const;
  std::vector<EmitterRecord> emitters() const;
  void copyEmitterRuntime(std::vector<EmitterRuntime>& out) const;
  int emitterLiveCount(std::uint32_t id) const;
  void resetEmitterSpawnBudget();
  int remainingEmitterSpawnBudget() const;
  bool destroyBodies(const std::vector<std::uint32_t>& bodyIds);
  bool scaleBodyMass(std::uint32_t bodyId, float mass, bool& changed);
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

  const ScriptCatalog& scriptCatalog() const { return scripts_; }
  ScriptCatalog& scriptCatalog() { return scripts_; }
  void setScriptRuntime(ScriptRuntime* runtime) { scriptRuntime_ = runtime; }
  ScriptRuntime* scriptRuntime() const { return scriptRuntime_; }
  bool setEmitterTemplate(std::uint32_t emitterId, const EmitterTemplate& templ, std::string& error);
  bool setScriptCatalog(const ScriptCatalog& catalog, std::string& error);
  bool bindScript(ScriptOwnerKind ownerKind, std::uint32_t ownerId, std::uint32_t scriptId, bool enabled, std::string& error);
  bool unbindScript(ScriptOwnerKind ownerKind, std::uint32_t ownerId);
  const ScriptBinding* findBinding(ScriptOwnerKind ownerKind, std::uint32_t ownerId) const;
  const ScriptResource* findScript(std::uint32_t scriptId) const;
  int scriptBindingCount(std::uint32_t scriptId) const;
  bool deleteScript(std::uint32_t scriptId, int& unbound, std::string& error);
  bool validateScriptCatalog(const ScriptCatalog& catalog, std::string& error) const;
  void pruneScriptBindings();
  void copyCloneScriptBindings(const std::vector<std::uint32_t>& sourceBodies, const std::vector<std::uint32_t>& createdBodies);
  bool prepareMergeScriptBindings(const std::vector<std::uint32_t>& bodyIds, std::uint32_t primaryId, std::string& error);
  void finishMergeScriptBindings(const std::vector<std::uint32_t>& bodyIds, std::uint32_t mergedId);
  void finishSplitScriptBindings(std::uint32_t sourceBodyId, const std::vector<std::uint32_t>& createdIds);
  void applyEmitterTemplateScripts(std::uint32_t bodyId);
  std::uint32_t bodyGeneration(std::uint32_t id) const;
  std::uint32_t figureGeneration(std::uint32_t id) const;
  std::uint32_t jointGeneration(std::uint32_t id) const;
  std::uint32_t emitterGeneration(std::uint32_t id) const;
  void noteEntityCreated(ScriptOwnerKind kind, std::uint32_t id);

 private:
  bool addBody(const SceneBodyRecord& record);
  void rebuildIdIndex();
  void rebuildDrawOrder();
  void swapRemoveBodyAt(std::size_t index, bool updateOrder = true);
  void swapRemoveFigureAt(std::size_t index, bool updateOrder = true);
  void eraseOrderedId(std::vector<std::uint32_t>& order, std::uint32_t id);
  void syncNextBodyId();
  void syncNextFigureId();
  std::uint32_t allocateBodyId();
  std::uint32_t allocateFigureId();
  void rebuildFigureIndex();
  void indexFigure(std::size_t figureIndex);
  void syncPrimaryBodyDesc(std::size_t bodyIndex);
  bool attachFigureShapes(std::size_t figureIndex, b2BodyId bodyId);
  bool figureGeometryValid(const FigureStaticDesc& figure) const;
  bool emitterRecordValid(const EmitterRecord& emitter) const;
  bool recreateFigureShapes(std::size_t figureIndex);
  void applyFigureEventFlags(std::size_t figureIndex);
  void noteFigureReporting(const FigureStaticDesc& figure, int delta);
  void noteFigureReporting(const FigureStaticDesc& figure, int delta, BodyKind kind, bool kindKnown);
  void syncEventReportingMode();
  void refreshEventReporting();
  void emitFigureGone(std::uint32_t figureId);
  void dropFigureNativePairs(std::uint32_t figureId);
  void reconcileLivePairs();
  void markReconcileDirty(std::uint32_t figureId);
  void expireLifetimes();
  void tickEmitters();
  void scheduleLifetime(std::uint32_t bodyId, const BodyLifetime& lifetime, bool restartClock);
  void dropLifetime(std::uint32_t bodyId);
  void dropEmitterOwnership(std::uint32_t bodyId);
  std::uint64_t lifetimeSteps(float seconds) const;
  bool spawnEmitterInstance(EmitterRecord& emitter, std::uint32_t& createdId);
  void pushFigureEvent(FigureEvent event);
  void removeFiguresOfBody(std::uint32_t bodyId);
  FigureStaticDesc makeFigureFromBody(const SceneBodyRecord& record, std::uint32_t figureId) const;
  bool bodyHasUnlockedCircle(std::uint32_t bodyId) const;
  bool bodyAllowsFastRotation(std::uint32_t bodyId) const;
  bool validateLoadedScene(const SceneCapture& scene) const;
  bool assignSpawnFigureIds(SceneBodyRecord& record);
  void restoreIdCounters(std::uint32_t nextBody, std::uint32_t nextFigure, std::uint32_t nextJoint);
  double continuousAngle(std::uint32_t bodyId);
  void restoreAngleTrack(std::uint32_t bodyId, double continuous);
  void retargetTransmission(JointRecord& joint, std::uint32_t oldBodyA, std::uint32_t oldBodyB, double oldQA, double oldQB);
  bool remappedTransmissionsValid(const std::vector<JointRecord>& joints, std::string& error) const;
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
  bool recreateBodyKeepingFigures(std::size_t index, bool limitRotation);
  void followWorldJoints(const std::vector<std::uint32_t>& ids, const std::vector<float>& oldX, const std::vector<float>& oldY,
                         const std::vector<float>& oldAngle);
  bool syncNativeJoint(const JointRecord& record);
  bool applyJointPatch(JointRecord& record, const JointPatch& patch, bool& changed);
  void solveTransmissions(float dt);
  void updateAngleTracks(bool solverPose);
  void reconcileAngleTracks();
  void ensureAngleTrack(std::uint32_t bodyId);
  bool bodyHasTransmission(std::uint32_t bodyId) const;
  void dropUnusedAngleTracks();
  void followAuthoredRotation(std::uint32_t bodyId, float oldAngle, float newAngle);
  void recaptureJointPhase(JointRecord& joint);
  void recaptureBodyTransmissions(std::uint32_t bodyId, bool beltsOnly);
  void recaptureFigureBelts(std::uint32_t figureId);
  void recaptureRotatedTransmissions(const std::vector<std::uint32_t>& ids, const std::vector<float>& oldAngles,
                                     const std::vector<float>& newAngles);
  void publishTransmissionPhases();
  void wakeTransmissionGraph();
  bool transmissionRadii(const JointRecord& record, float& radiusA, float& radiusB) const;
  std::uint32_t resolveJointFigure(std::uint32_t bodyId, std::uint32_t figureId, JointKind kind) const;
  const FigureStaticDesc* pulleyFigure(std::uint32_t bodyId, std::uint32_t figureId) const;
  bool rigidTransmissionCompatible(const JointRecord& candidate) const;
  bool transmissionBodiesValid(const JointRecord& record) const;
  bool hasTransmissionPair(JointKind kind, std::uint32_t bodyA, std::uint32_t bodyB) const;
  Vec2 bodyGeometricCenter(std::uint32_t id) const;

 public:
  struct Impl;

 private:
  Impl* impl_ = nullptr;
  std::vector<BodyStaticDesc> staticBodies_;
  std::vector<FigureStaticDesc> staticFigures_;
  mutable std::vector<BodyStaticDesc> orderedBodies_;
  mutable std::vector<FigureStaticDesc> orderedFigures_;
  std::uint32_t nextFigureId_ = 1;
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
  ScriptCatalog scripts_{};
  ScriptRuntime* scriptRuntime_ = nullptr;
};

}  // namespace physim
