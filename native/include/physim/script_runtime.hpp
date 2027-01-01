#pragma once

#include "physim/scene_capture.hpp"
#include "physim/script_types.hpp"
#include "physim/types.hpp"

#include <quickjs.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace physim {

class PhysicsWorld;

struct ScriptStepClock {
  std::uint64_t tick = 0;
  float dt = 1.0f / 320.0f;
  double time = 0.0;
  float hz = 320.0f;
  float timeScale = 1.0f;
};

class ScriptRuntime {
 public:
  ScriptRuntime();
  ~ScriptRuntime();

  ScriptRuntime(const ScriptRuntime&) = delete;
  ScriptRuntime& operator=(const ScriptRuntime&) = delete;

  void reset();
  void setWorld(PhysicsWorld* world);
  void setSceneEpoch(std::uint32_t epoch);
  void setPermitted(bool permitted);
  bool permitted() const { return permitted_; }

  void syncCatalog();
  bool applyCatalog(const ScriptCatalog& catalog, std::string& error);

  void beforeStep(const ScriptStepClock& clock);
  void afterEvents(const ScriptStepClock& clock);
  void pruneInstances();
  void beginPausedHostCall();
  enum class EmitPrepare { UseDraft, Skip, Failed };
  EmitPrepare prepareEmit(const EmitterRecord& emitter, SceneBodyRecord& record, std::uint32_t& bodyScriptId, bool& bodyScriptEnabled,
                          std::uint32_t& figureScriptId, bool& figureScriptEnabled, std::string& error);
  bool inOnEmit() const { return inOnEmit_; }

  bool hasActiveHandlers() const;
  ScriptRuntimeStats stats() const;
  const std::vector<ScriptLogEntry>& logs() const { return logs_; }
  const std::vector<ScriptProblem>& problems() const { return problems_; }
  void clearLogs();
  std::vector<ScriptGlobalField> globalFields() const;
  bool setGlobalField(const std::string& name, const std::string& value, std::string& error);

  std::uint64_t logSequence() const { return logSequence_; }
  std::uint64_t problemSequence() const { return problemSequence_; }
  void appendLog(ScriptLogLevel level, const std::string& message);

  struct Impl;

 private:
  void ensureEngine();
  void appendProblem(const ScriptProblem& problem);
  bool compileScript(Impl& impl, const ScriptResource& script);
  bool initializeScript(Impl& impl, std::uint32_t scriptId);
  void disableInstance(ScriptOwnerKind kind, std::uint32_t ownerId, const std::string& message, int line);
  bool invoke(std::uint32_t scriptId, ScriptOwnerKind kind, std::uint32_t ownerId, const char* handler, JSValue owner,
              JSValue event);
  void dispatchPhase(const char* startName, const char* stepName);
  void seedDeclaredGlobals(bool onlyMissing);
  void beginHostCall();

  Impl* impl_ = nullptr;
  PhysicsWorld* world_ = nullptr;
  bool permitted_ = false;
  bool inOnEmit_ = false;
  std::uint32_t sceneEpoch_ = 0;
  std::vector<ScriptLogEntry> logs_;
  std::vector<ScriptProblem> problems_;
  std::uint64_t logSequence_ = 0;
  std::uint64_t problemSequence_ = 0;
};

}  // namespace physim
