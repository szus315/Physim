#pragma once

#include "physim/editor_ops.hpp"
#include "physim/joint.hpp"
#include "physim/scene_capture.hpp"
#include "physim/script_runtime.hpp"
#include "physim/script_types.hpp"
#include "physim/snapshot.hpp"
#include "physim/types.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace physim {

class PhysicsWorld;

// Owns the physics world on a dedicated thread. External code mutates the world
// only through the command methods below and observes it through snapshots.
class Simulation {
 public:
  Simulation();
  ~Simulation();

  Simulation(const Simulation&) = delete;
  Simulation& operator=(const Simulation&) = delete;

  void start();
  void stop();

  void setPaused(bool paused);
  bool isPaused() const;
  void requestSingleStep();
  void resetScene();
  void setParams(const SimulationParams& params);
  SceneCapture captureScene();
  bool loadScene(const SceneCapture& scene);
  void newEmptyScene();
  void newEmptyScene(float width, float height, const SceneWalls& walls);
  void loadDemoScene();

  void pointerDown(float x, float y, std::uint32_t sceneEpoch = 0);
  void pointerMove(float x, float y, std::uint32_t sceneEpoch = 0);
  void pointerUp(std::uint32_t sceneEpoch = 0);
  void cancelDrag(std::uint32_t sceneEpoch = 0);
  std::uint32_t spawnBody(const SceneBodyRecord& record, std::uint32_t sceneEpoch = 0);
  bool destroyBody(std::uint32_t id, std::uint32_t sceneEpoch = 0);
  bool setBodyTransform(std::uint32_t id, float x, float y, float angle, std::uint32_t sceneEpoch = 0);
  bool setBodyKind(std::uint32_t id, BodyKind kind, std::uint32_t sceneEpoch = 0);
  bool setBodyMaterial(std::uint32_t id, const MaterialPatch& patch, std::uint32_t sceneEpoch = 0);
  bool setBodyAppearance(std::uint32_t id, const AppearancePatch& patch, std::uint32_t sceneEpoch = 0);
  bool setBodyCircle(std::uint32_t id, const CirclePatch& patch, std::uint32_t sceneEpoch = 0);
  bool setBodyCollisionLayers(std::uint32_t id, const CollisionPatch& patch, std::uint32_t sceneEpoch = 0);
  std::uint32_t createJoint(const JointCreateDesc& desc, std::uint32_t sceneEpoch = 0);
  bool destroyJoint(std::uint32_t id, std::uint32_t sceneEpoch = 0);
  bool setJointProperties(std::uint32_t id, const JointPatch& patch, std::uint32_t sceneEpoch = 0);
  bool setJointWorldAnchor(std::uint32_t id, bool first, float worldX, float worldY, std::uint32_t sceneEpoch = 0);
  bool jointProperties(std::uint32_t id, JointRecord& out) const;
  EditorOpResult editorOp(const EditorOp& op, std::uint32_t sceneEpoch = 0);
  bool applyScriptCatalog(const ScriptCatalog& catalog, std::string& error, std::uint32_t sceneEpoch = 0);
  void setScriptsEnabled(bool enabled, std::uint32_t sceneEpoch = 0);
  bool scriptsEnabled() const;
  struct ScriptUiState {
    ScriptCatalog catalog;
    std::vector<ScriptLogEntry> logs;
    std::vector<ScriptProblem> problems;
    std::vector<ScriptGlobalField> globals;
    ScriptRuntimeStats stats;
    std::uint32_t sceneEpoch = 0;
    bool permitted = false;
  };
  ScriptUiState scriptState() const;
  bool setScriptGlobal(const std::string& name, const std::string& value, std::string& error);
  void clearScriptLogs();

  Snapshot copySnapshot() const;
  std::vector<std::uint8_t> copySnapshotBytes() const;
  std::vector<std::uint8_t> copyStaticBytes() const;
  std::uint32_t staticGeneration() const;
  std::uint32_t sceneEpoch() const;
  struct FrameCopy {
    std::vector<std::uint8_t> snapshotBytes;
    std::vector<std::uint8_t> staticBytes;
    std::uint32_t sceneEpoch = 0;
    std::uint32_t propertyRevision = 0;
    std::uint64_t snapshotSequence = 0;
    bool hasSnapshot = true;
    bool hasStatic = false;
    std::vector<BodyPropertyUpdate> propertyUpdates;
    std::vector<JointRecord> jointUpdates;
    std::uint32_t eventSequence = 0;
    bool eventOverflow = false;
    std::vector<FigureEvent> events;
    std::vector<SensorRuntime> sensors;
    std::vector<LifetimeRuntime> lifetimes;
    std::vector<EmitterRuntime> emitters;
  };
  FrameCopy copyFrame(
      std::uint32_t knownGeneration,
      std::uint32_t knownPropertyRevision = 0,
      std::uint64_t knownSequence = 0) const;
  struct CommandStats {
    std::uint32_t enqueued = 0;
    std::uint32_t executed = 0;
    std::uint32_t coalesced = 0;
    std::uint32_t queueSize = 0;
    std::uint32_t maxQueueSize = 0;
    std::uint32_t frameCopies = 0;
    double frameCopyMs = 0.0;
  };
  CommandStats commandStats() const;

  void startVisualSuite(const std::string& suiteName, const std::string& outputRoot);
  std::string visualStatusJson() const;

 private:
  enum class CommandType {
    Pause,
    Resume,
    SingleStep,
    Reset,
    SetParams,
    PointerDown,
    PointerUp,
    CancelDrag,
    StartVisual,
    CaptureScene,
    LoadScene,
    NewEmpty,
    LoadDemo,
    SpawnBody,
    DestroyBody,
    SetBodyTransform,
    SetBodyKind,
    SetBodyMaterial,
    SetBodyAppearance,
    SetBodyCircle,
    CreateJoint,
    DestroyJoint,
    SetJointProperties,
    SetJointWorldAnchor,
    EditorOp,
    ApplyScripts,
    SetScriptsEnabled,
    QueryScripts,
    SetScriptGlobal,
    ClearScriptLogs,
  };

  struct SceneRequest {
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    bool ok = true;
    SceneCapture capture{};
  };

  struct BodyEditRequest {
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    bool ok = true;
    std::uint32_t bodyId = 0;
    SceneBodyRecord record{};
    float x = 0.0f;
    float y = 0.0f;
    float angle = 0.0f;
    BodyKind kind = BodyKind::Dynamic;
    MaterialPatch material{};
    AppearancePatch appearance{};
    CirclePatch circle{};
    std::uint32_t sceneEpoch = 0;
  };

  struct EditorOpRequest {
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    EditorOp op{};
    EditorOpResult result{};
    std::uint32_t sceneEpoch = 0;
  };

  struct JointEditRequest {
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    bool ok = true;
    std::uint32_t jointId = 0;
    JointCreateDesc create{};
    std::uint32_t sceneEpoch = 0;
  };

  struct ScriptRequest {
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    bool ok = true;
    bool enabled = false;
    ScriptCatalog catalog{};
    ScriptUiState state{};
    std::string name;
    std::string value;
    std::string error;
    std::uint32_t sceneEpoch = 0;
  };

  struct Command {
    CommandType type = CommandType::Pause;
    SimulationParams params{};
    float x = 0.0f;
    float y = 0.0f;
    float angle = 0.0f;
    SceneWalls walls{};
    std::uint32_t bodyId = 0;
    std::uint32_t sceneEpoch = 0;
    MaterialPatch material{};
    AppearancePatch appearance{};
    CirclePatch circle{};
    JointPatch jointPatch{};
    std::uint32_t jointId = 0;
    bool jointAnchorFirst = true;
    std::string text;
    std::string extra;
    std::shared_ptr<SceneRequest> sceneRequest;
    std::shared_ptr<BodyEditRequest> bodyRequest;
    std::shared_ptr<JointEditRequest> jointRequest;
    std::shared_ptr<EditorOpRequest> editorRequest;
    std::shared_ptr<ScriptRequest> scriptRequest;
  };

  struct VisualState;

  void threadMain();
  void enqueue(Command command);
  void notifySimulation();
  void waitForSimulation(double timeoutSec);
  void processCommands();
  void applyParams(const SimulationParams& params, bool rebuildWorld);
  Snapshot buildSnapshot(float stepMs);
  void publishSnapshot(float stepMs);
  void recreateWorld(bool restoreLive);
  bool applyLoadedScene(const SceneCapture& scene, bool asOpened);
  bool loadedParamsValid(const SimulationParams& params) const;
  void resetProfiler();
  void rebindScripts(bool keepPermission);
  void stepSimulation(float dt);
  void fillScriptState(ScriptUiState& state) const;
  void finishSceneRequest(const std::shared_ptr<SceneRequest>& request, bool ok);
  void finishBodyRequest(const std::shared_ptr<BodyEditRequest>& request, bool ok, std::uint32_t bodyId = 0);
  void finishJointRequest(const std::shared_ptr<JointEditRequest>& request, bool ok, std::uint32_t jointId = 0);
  void finishEditorRequest(const std::shared_ptr<EditorOpRequest>& request, bool ok);
  void finishScriptRequest(const std::shared_ptr<ScriptRequest>& request, bool ok);
  EditorOpResult applyEditorOp(const EditorOp& op);
  void publishStaticScene(bool replaceScene = false);
  void publishPropertyUpdate(std::uint32_t id, const MaterialPatch* material, const AppearancePatch* appearance,
                             const CirclePatch* circle = nullptr, const CollisionPatch* collision = nullptr,
                             bool asFigure = false);
  void publishMovedJointFrames();
  void publishJointUpdate(std::uint32_t id);
  bool coalesceCommand(Command& pending, const Command& incoming);
  bool epochMatches(std::uint32_t sceneEpoch) const;
  void beginVisualSuite(const std::string& suiteName, const std::string& outputRoot);
  void advanceVisual(float dt);
  void finishVisualSuite();
  void setVisualStatus(const std::string& json);
  bool visualActive() const;

  SceneCapture lastCapture_{};
  SimulationParams params_{};
  std::unique_ptr<PhysicsWorld> world_;
  ScriptRuntime scripts_;
  std::atomic<bool> scriptsEnabled_{false};
  std::unique_ptr<VisualState> visual_;
  enum class SceneOrigin { Demo, Empty, Document };
  SceneOrigin origin_ = SceneOrigin::Demo;
  SceneCapture openedScene_{};

  mutable std::mutex commandMutex_;
  std::vector<Command> commands_;
  std::uint32_t commandsEnqueued_ = 0;
  std::uint32_t commandsExecuted_ = 0;
  std::uint32_t commandsCoalesced_ = 0;
  std::uint32_t maxQueueSize_ = 0;
  mutable std::uint32_t frameCopies_ = 0;
  mutable double frameCopyMs_ = 0.0;

  mutable std::mutex pointerMutex_;
  float pointerX_ = 0.0f;
  float pointerY_ = 0.0f;
  bool pointerDirty_ = false;

  mutable std::mutex snapshotMutex_;
  Snapshot latestSnapshot_{};
  std::vector<std::uint8_t> latestSnapshotBytes_;
  std::vector<std::uint8_t> latestStaticBytes_;
  std::uint32_t staticGeneration_ = 0;
  std::uint32_t sceneEpoch_ = 0;
  std::uint32_t propertyRevision_ = 0;
  std::unordered_map<std::uint32_t, BodyPropertyUpdate> propertyUpdates_;
  std::unordered_map<std::uint32_t, JointRecord> jointUpdates_;
  std::uint32_t eventSequence_ = 0;
  bool eventOverflow_ = false;
  std::vector<FigureEvent> latestEvents_;
  std::vector<SensorRuntime> latestSensors_;
  std::vector<LifetimeRuntime> latestLifetimes_;
  std::vector<EmitterRuntime> latestEmitters_;

  std::thread thread_;
  std::atomic<bool> running_{false};
  std::atomic<bool> paused_{false};
  std::atomic<bool> singleStep_{false};
  std::mutex waitMutex_;
  std::condition_variable waitCv_;
  std::atomic<bool> wakeFlag_{false};
  bool snapshotDirty_ = true;
  bool topologyPending_ = false;
  std::chrono::steady_clock::time_point lastTopologyPublish_{};

  double simTime_ = 0.0;
  std::uint64_t stepIndex_ = 0;
  std::uint32_t droppedSteps_ = 0;
  std::uint32_t droppedStepsInterval_ = 0;
  std::uint32_t droppedInWindow_ = 0;
  std::uint32_t backlogSteps_ = 0;
  float achievedHz_ = 0.0f;
  float achievedSpeed_ = 0.0f;
  float lagMs_ = 0.0f;
  bool clockPrime_ = true;

  mutable std::mutex visualMutex_;
  std::string visualStatusJson_ = "{\"active\":false,\"finished\":false}";
};

}  // namespace physim
