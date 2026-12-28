#include "physim/benchmark.hpp"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

bool hasFlag(int argc, char** argv, const char* name) {
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], name) == 0) {
      return true;
    }
  }
  return false;
}

const char* argValue(int argc, char** argv, const char* name, const char* fallback = "") {
  for (int i = 1; i < argc - 1; ++i) {
    if (std::strcmp(argv[i], name) == 0) {
      return argv[i + 1];
    }
  }
  return fallback;
}

void printSuite(const physim::SuiteResult& suite) {
  std::cout << "PHYSIM_BENCHMARK suite=" << suite.suiteName << " correctness=" << (suite.correctnessPassed ? "PASS" : "FAIL")
            << " out=" << suite.outputDir << "\n";
  for (const physim::TestResult& test : suite.tests) {
    const physim::RepeatMetrics& m = test.aggregated;
    std::cout << "TEST scenario=" << test.scenario << " bodies=" << test.config.bodyCount << " hz=" << test.config.physicsHz
              << " workers=" << m.workerCount << " mean_ms=" << m.meanStepMs << " median_ms=" << m.medianStepMs
              << " p95_ms=" << m.p95StepMs << " p99_ms=" << m.p99StepMs << " steps_per_sec=" << m.stepsPerSec
              << " contacts=" << m.contacts << " mem_bytes=" << m.processMemoryBytes
              << " correctness=" << (test.correctnessPassed ? "PASS" : "FAIL") << "\n";
    if (!test.correctnessPassed) {
      for (const physim::RepeatMetrics& repeat : test.repeats) {
        for (const physim::CorrectnessIssue& issue : repeat.correctness.issues) {
          std::cout << "  ISSUE " << issue.code << ": " << issue.message << "\n";
        }
      }
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  const std::string outRoot = argValue(argc, argv, "--out", "benchmark-results");
  const double threshold = std::atof(argValue(argc, argv, "--threshold", "10"));

  if (hasFlag(argc, argv, "--compare")) {
    std::string baseline = argValue(argc, argv, "--baseline", (std::filesystem::path(outRoot) / "baseline").string().c_str());
    std::string current = argValue(argc, argv, "--current", "");
    if (current.empty()) {
      std::ifstream latest(std::filesystem::path(outRoot) / "latest.txt");
      std::getline(latest, current);
      if (current.empty()) {
        current = physim::findLatestRunDir(outRoot);
      }
    }
    const physim::CompareReport report = physim::compareSummaries(baseline, current, threshold);
    std::cout << "PHYSIM_COMPARE baseline=" << baseline << " current=" << current
              << " correctness=" << (report.correctnessPassed ? "PASS" : "FAIL")
              << " regression=" << (report.performanceRegression ? "YES" : "NO") << "\n";
    for (const physim::CompareMetric& metric : report.metrics) {
      std::cout << "METRIC " << metric.name << " baseline=" << metric.baseline << " current=" << metric.current
                << " delta_pct=" << metric.deltaPct << "\n";
    }
    for (const std::string& note : report.notes) {
      std::cout << "NOTE " << note << "\n";
    }
    if (!report.correctnessPassed) {
      return 1;
    }
    if (report.performanceRegression && hasFlag(argc, argv, "--fail-on-regression")) {
      return 2;
    }
    return 0;
  }

  const bool single = hasFlag(argc, argv, "--scenario") || hasFlag(argc, argv, "--bodies") || hasFlag(argc, argv, "--realtime");
  const std::string scenarioName = argValue(argc, argv, "--scenario", hasFlag(argc, argv, "--realtime") ? "realtime-loop" : "dense-contacts");
  physim::ScenarioConfig overrides = physim::defaultConfigFor(scenarioName, true);
  overrides.name = scenarioName;
  if (hasFlag(argc, argv, "--bodies")) {
    overrides.bodyCount = std::atoi(argValue(argc, argv, "--bodies", "600"));
  }
  if (hasFlag(argc, argv, "--hz")) {
    overrides.physicsHz = static_cast<float>(std::atof(argValue(argc, argv, "--hz", "320")));
  }
  if (hasFlag(argc, argv, "--substeps")) {
    overrides.substeps = std::atoi(argValue(argc, argv, "--substeps", "4"));
  }
  if (hasFlag(argc, argv, "--workers")) {
    const std::string workers = argValue(argc, argv, "--workers", "auto");
    overrides.workerAuto = workers == "auto";
    overrides.workerCount = overrides.workerAuto ? 1 : std::atoi(workers.c_str());
  }
  if (hasFlag(argc, argv, "--seed")) {
    overrides.seed = static_cast<std::uint32_t>(std::strtoul(argValue(argc, argv, "--seed", "169217024"), nullptr, 10));
  }
  if (hasFlag(argc, argv, "--ccd")) {
    overrides.ccd = std::strcmp(argValue(argc, argv, "--ccd", "1"), "0") != 0;
  }
  if (hasFlag(argc, argv, "--sleep")) {
    overrides.sleeping = std::strcmp(argValue(argc, argv, "--sleep", "1"), "0") != 0;
  }
  if (hasFlag(argc, argv, "--repeats")) {
    overrides.repeats = std::atoi(argValue(argc, argv, "--repeats", "2"));
  }
  if (hasFlag(argc, argv, "--duration")) {
    overrides.durationSec = static_cast<float>(std::atof(argValue(argc, argv, "--duration", "2")));
    overrides.measureSteps = static_cast<int>(overrides.durationSec * overrides.physicsHz);
  }
  overrides.realtime = hasFlag(argc, argv, "--realtime") || scenarioName == "realtime-loop";

  std::string suite = "quick";
  if (hasFlag(argc, argv, "--research")) {
    suite = "research";
  } else if (hasFlag(argc, argv, "--research-quick")) {
    suite = "research-quick";
  } else if (hasFlag(argc, argv, "--full")) {
    suite = "full";
  } else if (single) {
    suite = "single";
  }

  const physim::SuiteResult result = physim::runSuite(suite, overrides, outRoot);
  printSuite(result);

  if (hasFlag(argc, argv, "--save-baseline")) {
    const std::filesystem::path baseline = std::filesystem::path(outRoot) / "baseline";
    std::filesystem::remove_all(baseline);
    std::filesystem::create_directories(baseline);
    for (const char* file : {"summary.json", "repeats.json", "timeline.csv", "metadata.json", "report.html"}) {
      std::filesystem::copy_file(std::filesystem::path(result.outputDir) / file, baseline / file,
                                 std::filesystem::copy_options::overwrite_existing);
    }
    std::cout << "BASELINE " << baseline.string() << "\n";
  }

  if (suite == "research" || suite == "research-quick") {
    return 0;
  }
  return result.correctnessPassed ? 0 : 1;
}
