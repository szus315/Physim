#pragma once

#include "physim/physics_world.hpp"
#include "physim/types.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace physim {

struct ScenarioConfig {
  std::string name = "dense-contacts";
  int bodyCount = 600;
  float physicsHz = kDefaultPhysicsHz;
  int substeps = kDefaultSubsteps;
  int workerCount = 1;
  bool workerAuto = true;
  float durationSec = 2.0f;
  int measureSteps = 0;
  int warmupSteps = 0;
  std::uint32_t seed = kDemoSeed;
  bool ccd = true;
  bool sleeping = true;
  int repeats = 2;
  bool realtime = false;
  bool checkReproducibility = true;
  std::string group;
};

struct CorrectnessIssue {
  std::string code;
  std::string message;
};

struct CorrectnessReport {
  bool passed = true;
  std::vector<CorrectnessIssue> issues;
  float maxSpeed = 0.0f;
  float residualKinetic = 0.0f;
  float maxEscape = 0.0f;
  float momentumError = 0.0f;
  float energyError = 0.0f;
  float reproducibilityRms = 0.0f;
  float dragDistance = 0.0f;
  bool tunneled = false;
  bool hadContact = false;
  float maxPenetration = 0.0f;
  float minSeparation = 0.0f;
};

class Scenario {
 public:
  virtual ~Scenario() = default;
  virtual const char* name() const = 0;
  virtual void setup(PhysicsWorld& world, const ScenarioConfig& config) = 0;
  virtual void beforeStep(PhysicsWorld& world, int stepIndex, float dt) = 0;
  virtual void afterStep(PhysicsWorld& world, int stepIndex, float dt);
  virtual CorrectnessReport evaluate(PhysicsWorld& world, const ScenarioConfig& config) const;
};

std::vector<std::string> scenarioNames();
std::unique_ptr<Scenario> createScenario(const std::string& name);
ScenarioConfig defaultConfigFor(const std::string& name, bool quick);
void checkFiniteState(PhysicsWorld& world, CorrectnessReport& report);
void checkClosedBounds(PhysicsWorld& world, CorrectnessReport& report, float margin);

}  // namespace physim
