#pragma once

#include "physim/benchmark.hpp"
#include "physim/snapshot.hpp"
#include "physim/types.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace physim {

class Simulation {
 public:
  Simulation();
  ~Simulation();

  Simulation(const Simulation&) = delete;
  Simulation& operator=(const Simulation&) = delete;

  void start();
  void stop();

  void setPaused(bool paused);
  void requestSingleStep();
  void resetScene();
  void setParams(const SimulationParams& params);

  void pointerDown(float x, float y);
  void pointerMove(float x, float y);
  void pointerUp();
  void cancelDrag();

  Snapshot copySnapshot() const;
  std::vector<std::uint8_t> copySnapshotBytes() const;
  std::vector<std::uint8_t> copyStaticBytes() const;
  std::uint32_t staticGeneration() const;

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
  };

  struct Command {
    CommandType type = CommandType::Pause;
    SimulationParams params{};
    float x = 0.0f;
    float y = 0.0f;
    std::string text;
    std::string extra;
  };

  void threadMain();
  void enqueue(Command command);
  void processCommands();
  void applyParams(const SimulationParams& params, bool rebuildWorld);
  void publishSnapshot(float stepMs);
  void recreateWorld();
  void resetProfiler();
  void publishStaticScene();
  void beginVisualSuite(const std::string& suiteName, const std::string& outputRoot);
  void advanceVisual(float dt);
  void finishVisualSuite();
  void setVisualStatus(const std::string& json);

  SimulationParams params_{};
  class PhysicsWorld* world_ = nullptr;

  mutable std::mutex commandMutex_;
  std::vector<Command> commands_;

  mutable std::mutex pointerMutex_;
  float pointerX_ = 0.0f;
  float pointerY_ = 0.0f;
  bool pointerDirty_ = false;

  mutable std::mutex snapshotMutex_;
  Snapshot latestSnapshot_{};
  std::vector<std::uint8_t> latestSnapshotBytes_;
  std::vector<std::uint8_t> latestStaticBytes_;
  std::uint32_t staticGeneration_ = 0;

  std::thread thread_;
  std::atomic<bool> running_{false};
  std::atomic<bool> paused_{false};
  std::atomic<bool> singleStep_{false};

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

  bool visualActive_ = false;
  bool visualThenSandbox_ = true;
  std::string visualSuiteName_;
  std::string visualOutputRoot_;
  std::string visualOutputDir_;
  std::vector<ScenarioConfig> visualConfigs_;
  std::size_t visualIndex_ = 0;
  int visualStep_ = 0;
  int visualTotalSteps_ = 0;
  std::unique_ptr<Scenario> visualScenario_;
  std::vector<TestResult> visualTests_;
  RepeatMetrics visualCurrent_{};
  mutable std::mutex visualMutex_;
  std::string visualStatusJson_ = "{\"active\":false,\"finished\":false}";
};

}  // namespace physim
