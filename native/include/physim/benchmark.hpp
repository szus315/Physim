#pragma once

#include "physim/scenario.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace physim {

struct StepSample {
  int step = 0;
  float stepMs = 0.0f;
  std::uint32_t contacts = 0;
  std::uint32_t awake = 0;
  float profileStepMs = 0.0f;
  float profileCollideMs = 0.0f;
  float profileSolveMs = 0.0f;
};

struct RepeatMetrics {
  double totalMs = 0.0;
  double meanStepMs = 0.0;
  double medianStepMs = 0.0;
  double p95StepMs = 0.0;
  double p99StepMs = 0.0;
  double maxStepMs = 0.0;
  double stepsPerSec = 0.0;
  double realtimeRatio = 0.0;
  std::uint32_t dynamicBodies = 0;
  std::uint32_t awakeBodies = 0;
  std::uint32_t awakeMin = 0;
  std::uint32_t awakeMax = 0;
  std::uint32_t contacts = 0;
  int workerCount = 1;
  std::uint64_t processMemoryBytes = 0;
  std::uint64_t box2dBytes = 0;
  std::uint32_t droppedSteps = 0;
  double meanStepMsStddev = 0.0;
  WorldProfile profileAvg{};
  CorrectnessReport correctness{};
  std::vector<StepSample> timeline;
};

struct TestResult {
  ScenarioConfig config;
  std::string scenario;
  std::vector<RepeatMetrics> repeats;
  RepeatMetrics aggregated;
  bool correctnessPassed = true;
};

struct SuiteResult {
  std::string suiteName;
  std::string outputDir;
  std::vector<TestResult> tests;
  bool correctnessPassed = true;
};

struct CompareMetric {
  std::string name;
  double baseline = 0.0;
  double current = 0.0;
  double deltaPct = 0.0;
};

struct CompareReport {
  bool correctnessPassed = true;
  bool performanceRegression = false;
  double thresholdPct = 8.0;
  std::vector<CompareMetric> metrics;
  std::vector<std::string> notes;
};

ScenarioConfig parseScenarioConfigDefaults();
SuiteResult runSuite(const std::string& suiteName, const ScenarioConfig& overrides, const std::string& outputRoot);
TestResult runTest(const ScenarioConfig& config);
void writeSuiteArtifacts(const SuiteResult& suite, const std::string& outputDir);
CompareReport compareSummaries(const std::string& baselineDir, const std::string& currentDir, double thresholdPct);
std::string findLatestRunDir(const std::string& root);
std::string makeRunDir(const std::string& root, const std::string& suiteName);

}  // namespace physim
