#include "physim/benchmark.hpp"

#include "physim/simulation.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <sstream>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace physim {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

double percentile(std::vector<float> values, float p) {
  if (values.empty()) {
    return 0.0;
  }
  std::sort(values.begin(), values.end());
  const float idx = p * static_cast<float>(values.size() - 1);
  const std::size_t lo = static_cast<std::size_t>(idx);
  const std::size_t hi = std::min(values.size() - 1, lo + 1);
  const float t = idx - static_cast<float>(lo);
  return values[lo] * (1.0f - t) + values[hi] * t;
}

std::uint64_t processMemoryBytes() {
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS counters{};
  counters.cb = sizeof(counters);
  if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
    return static_cast<std::uint64_t>(counters.WorkingSetSize);
  }
#endif
  return 0;
}

std::string isoNow() {
  const auto now = std::chrono::system_clock::now();
  const std::time_t t = std::chrono::system_clock::to_time_t(now);
  std::tm tm{};
#ifdef _WIN32
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

std::string runStamp() {
  const auto now = std::chrono::system_clock::now();
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
  return std::to_string(ms);
}

std::string trimCopy(std::string value) {
  while (!value.empty() && (value.back() == '\n' || value.back() == '\r' || value.back() == ' ' || value.back() == '\t')) {
    value.pop_back();
  }
  std::size_t start = 0;
  while (start < value.size() && (value[start] == ' ' || value[start] == '\t')) {
    ++start;
  }
  return value.substr(start);
}

std::string gitExecutable() {
#ifdef _WIN32
  const char* candidates[] = {
      "C:\\Program Files\\Git\\cmd\\git.exe",
      "C:\\Program Files (x86)\\Git\\cmd\\git.exe",
  };
  for (const char* candidate : candidates) {
    if (GetFileAttributesA(candidate) != INVALID_FILE_ATTRIBUTES) {
      return candidate;
    }
  }
#endif
  return "git";
}

FILE* openGitPipe(const char* args) {
  const std::string exe = gitExecutable();
  const std::string command = exe.find(' ') == std::string::npos ? exe + " " + args : "\"" + exe + "\" " + args;
#ifdef _WIN32
  return _popen(command.c_str(), "r");
#else
  return popen(command.c_str(), "r");
#endif
}

int closeGitPipe(FILE* pipe) {
#ifdef _WIN32
  return _pclose(pipe);
#else
  return pclose(pipe);
#endif
}

std::string runGit(const char* args) {
  FILE* pipe = openGitPipe(args);
  if (!pipe) {
    return {};
  }
  std::string out;
  char buf[256] = {};
  while (fgets(buf, sizeof(buf), pipe)) {
    out += buf;
  }
  if (closeGitPipe(pipe) != 0) {
    return {};
  }
  return trimCopy(out);
}

std::string gitCommit() {
  const std::string commit = runGit("rev-parse --verify HEAD");
  return commit.empty() ? "unknown" : commit;
}

bool gitDirty() {
  FILE* pipe = openGitPipe("status --porcelain");
  if (!pipe) {
    return true;
  }
  char buf[256] = {};
  const bool dirty = fgets(buf, sizeof(buf), pipe) != nullptr;
  if (closeGitPipe(pipe) != 0) {
    return true;
  }
  return dirty;
}

std::string cpuModel() {
#ifdef _WIN32
  HKEY key = nullptr;
  if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &key) ==
      ERROR_SUCCESS) {
    char buf[256] = {};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    const LONG rc = RegQueryValueExA(key, "ProcessorNameString", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
    RegCloseKey(key);
    if (rc == ERROR_SUCCESS) {
      std::string name(buf);
      while (!name.empty() && (name.front() == ' ' || name.front() == '\t')) {
        name.erase(name.begin());
      }
      while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) {
        name.pop_back();
      }
      return name;
    }
  }
#endif
  return "unknown";
}

std::string jsonEscape(const std::string& in) {
  std::string out;
  for (char c : in) {
    if (c == '"' || c == '\\') {
      out.push_back('\\');
    }
    out.push_back(c);
  }
  return out;
}

void writeText(const fs::path& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary);
  out << text;
}

double stddevOf(const std::vector<double>& values) {
  if (values.size() < 2) {
    return 0.0;
  }
  const double mean = std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
  double acc = 0.0;
  for (double v : values) {
    const double d = v - mean;
    acc += d * d;
  }
  return std::sqrt(acc / static_cast<double>(values.size() - 1));
}

RepeatMetrics aggregateRepeats(const std::vector<RepeatMetrics>& repeats) {
  RepeatMetrics agg;
  if (repeats.empty()) {
    return agg;
  }
  std::vector<double> means;
  std::vector<double> medians;
  std::vector<double> p95s;
  std::vector<double> p99s;
  std::vector<double> throughputs;
  std::vector<double> memories;
  for (const RepeatMetrics& r : repeats) {
    means.push_back(r.meanStepMs);
    medians.push_back(r.medianStepMs);
    p95s.push_back(r.p95StepMs);
    p99s.push_back(r.p99StepMs);
    throughputs.push_back(r.stepsPerSec);
    memories.push_back(static_cast<double>(r.processMemoryBytes));
    agg.maxStepMs = std::max(agg.maxStepMs, r.maxStepMs);
    agg.totalMs += r.totalMs;
    agg.droppedSteps += r.droppedSteps;
    if (!r.correctness.passed) {
      agg.correctness.passed = false;
    }
    for (const CorrectnessIssue& issue : r.correctness.issues) {
      agg.correctness.issues.push_back(issue);
    }
  }
  auto medianOf = [](std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
  };
  agg.meanStepMs = medianOf(means);
  agg.medianStepMs = medianOf(medians);
  agg.p95StepMs = medianOf(p95s);
  agg.p99StepMs = medianOf(p99s);
  agg.stepsPerSec = medianOf(throughputs);
  agg.processMemoryBytes = static_cast<std::uint64_t>(medianOf(memories));
  agg.meanStepMsStddev = stddevOf(means);
  agg.dynamicBodies = repeats.back().dynamicBodies;
  agg.awakeBodies = repeats.back().awakeBodies;
  agg.awakeMin = repeats.front().awakeMin;
  agg.awakeMax = repeats.front().awakeMax;
  agg.contacts = repeats.back().contacts;
  agg.workerCount = repeats.back().workerCount;
  agg.box2dBytes = repeats.back().box2dBytes;
  agg.realtimeRatio = repeats.back().realtimeRatio;
  agg.profileAvg = repeats.back().profileAvg;
  agg.correctness.maxSpeed = repeats.back().correctness.maxSpeed;
  agg.correctness.residualKinetic = repeats.back().correctness.residualKinetic;
  agg.correctness.maxEscape = repeats.back().correctness.maxEscape;
  agg.correctness.momentumError = repeats.back().correctness.momentumError;
  agg.correctness.energyError = repeats.back().correctness.energyError;
  agg.correctness.dragDistance = repeats.back().correctness.dragDistance;
  agg.correctness.tunneled = false;
  agg.correctness.hadContact = false;
  agg.correctness.maxPenetration = 0.0f;
  agg.correctness.minSeparation = repeats.front().correctness.minSeparation;
  for (const RepeatMetrics& r : repeats) {
    agg.correctness.tunneled = agg.correctness.tunneled || r.correctness.tunneled;
    agg.correctness.hadContact = agg.correctness.hadContact || r.correctness.hadContact;
    agg.correctness.maxPenetration = std::max(agg.correctness.maxPenetration, r.correctness.maxPenetration);
    agg.correctness.minSeparation = std::min(agg.correctness.minSeparation, r.correctness.minSeparation);
    agg.awakeMin = std::min(agg.awakeMin, r.awakeMin);
    agg.awakeMax = std::max(agg.awakeMax, r.awakeMax);
  }
  agg.timeline = repeats.back().timeline;
  return agg;
}

float rmsStateDelta(const std::vector<BodyKinematics>& a, const std::vector<BodyKinematics>& b) {
  const std::size_t n = std::min(a.size(), b.size());
  if (n == 0) {
    return 0.0f;
  }
  double acc = 0.0;
  int count = 0;
  for (std::size_t i = 0; i < n; ++i) {
    if (a[i].kind != BodyKind::Dynamic) {
      continue;
    }
    const double dx = a[i].x - b[i].x;
    const double dy = a[i].y - b[i].y;
    acc += dx * dx + dy * dy;
    count += 1;
  }
  return count > 0 ? static_cast<float>(std::sqrt(acc / count)) : 0.0f;
}

RepeatMetrics runOnce(const ScenarioConfig& config, bool recordTimeline) {
  RepeatMetrics metrics;
  auto scenario = createScenario(config.name);
  if (!scenario) {
    metrics.correctness.passed = false;
    metrics.correctness.issues.push_back({"unknown-scenario", config.name});
    return metrics;
  }

  SimulationParams params;
  params.physicsHz = config.physicsHz;
  params.substeps = config.substeps;
  params.workerAuto = config.workerAuto;
  params.workerCount = config.workerCount;
  params.ccd = config.ccd;
  params.sleeping = config.sleeping;
  params.seed = config.seed;
  params.gravity = (config.name.rfind("conservation", 0) == 0 || config.name.rfind("tunnel-", 0) == 0) ? 0.0f : kDefaultGravity;

  PhysicsWorld world;
  world.createEmpty(params);
  scenario->setup(world, config);

  const float dt = 1.0f / config.physicsHz;
  const int warmup = std::max(0, config.warmupSteps);
  const int measure = std::max(1, config.measureSteps > 0 ? config.measureSteps
                                                          : static_cast<int>(std::round(config.durationSec * config.physicsHz)));

  for (int i = 0; i < warmup; ++i) {
    scenario->beforeStep(world, i, dt);
    world.step(dt, config.substeps);
    scenario->afterStep(world, i, dt);
    if (recordTimeline && (i % 8 == 0 || i + 1 == warmup)) {
      StepSample sample;
      sample.step = i;
      sample.stepMs = 0.0f;
      sample.contacts = world.contactCount();
      sample.awake = world.awakeCount();
      metrics.timeline.push_back(sample);
    }
  }

  std::vector<float> stepTimes;
  stepTimes.reserve(static_cast<std::size_t>(measure));
  WorldProfile profileAcc{};
  const auto totalBegin = Clock::now();
  for (int i = 0; i < measure; ++i) {
    scenario->beforeStep(world, warmup + i, dt);
    const auto begin = Clock::now();
    world.step(dt, config.substeps);
    scenario->afterStep(world, warmup + i, dt);
    const auto end = Clock::now();
    const float ms = static_cast<float>(std::chrono::duration<double, std::milli>(end - begin).count());
    stepTimes.push_back(ms);
    const WorldProfile profile = world.profile();
    profileAcc.stepMs += profile.stepMs;
    profileAcc.pairsMs += profile.pairsMs;
    profileAcc.collideMs += profile.collideMs;
    profileAcc.solveMs += profile.solveMs;
    profileAcc.transformsMs += profile.transformsMs;
    if (recordTimeline && (i % 8 == 0 || i + 1 == measure)) {
      StepSample sample;
      sample.step = warmup + i;
      sample.stepMs = ms;
      sample.contacts = world.contactCount();
      sample.awake = world.awakeCount();
      sample.profileStepMs = profile.stepMs;
      sample.profileCollideMs = profile.collideMs;
      sample.profileSolveMs = profile.solveMs;
      metrics.timeline.push_back(sample);
    }
  }
  const auto totalEnd = Clock::now();

  metrics.totalMs = std::chrono::duration<double, std::milli>(totalEnd - totalBegin).count();
  metrics.meanStepMs = std::accumulate(stepTimes.begin(), stepTimes.end(), 0.0) / static_cast<double>(stepTimes.size());
  metrics.medianStepMs = percentile(stepTimes, 0.50f);
  metrics.p95StepMs = percentile(stepTimes, 0.95f);
  metrics.p99StepMs = percentile(stepTimes, 0.99f);
  metrics.maxStepMs = *std::max_element(stepTimes.begin(), stepTimes.end());
  metrics.stepsPerSec = metrics.totalMs > 0.0 ? (1000.0 * measure / metrics.totalMs) : 0.0;
  metrics.realtimeRatio = metrics.meanStepMs > 0.0 ? ((1000.0 / config.physicsHz) / metrics.meanStepMs) : 0.0;
  metrics.dynamicBodies = world.dynamicBodyCount();
  metrics.awakeBodies = world.awakeCount();
  metrics.awakeMin = metrics.awakeBodies;
  metrics.awakeMax = metrics.awakeBodies;
  for (const StepSample& sample : metrics.timeline) {
    metrics.awakeMin = std::min(metrics.awakeMin, sample.awake);
    metrics.awakeMax = std::max(metrics.awakeMax, sample.awake);
  }
  metrics.contacts = world.contactCount();
  metrics.workerCount = world.workerCount();
  metrics.processMemoryBytes = processMemoryBytes();
  metrics.box2dBytes = world.box2dBytes();
  const float inv = 1.0f / static_cast<float>(measure);
  metrics.profileAvg.stepMs = profileAcc.stepMs * inv;
  metrics.profileAvg.pairsMs = profileAcc.pairsMs * inv;
  metrics.profileAvg.collideMs = profileAcc.collideMs * inv;
  metrics.profileAvg.solveMs = profileAcc.solveMs * inv;
  metrics.profileAvg.transformsMs = profileAcc.transformsMs * inv;
  metrics.correctness = scenario->evaluate(world, config);
  world.destroy();
  return metrics;
}

RepeatMetrics runRealtime(const ScenarioConfig& config) {
  RepeatMetrics metrics;
  Simulation sim;
  SimulationParams params;
  params.physicsHz = config.physicsHz;
  params.substeps = config.substeps;
  params.workerAuto = config.workerAuto;
  params.workerCount = config.workerCount;
  params.ccd = config.ccd;
  params.sleeping = config.sleeping;
  params.seed = config.seed;
  sim.setParams(params);
  sim.start();
  const auto begin = Clock::now();
  std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int>(std::max(0.5f, config.durationSec) * 1000.0f)));
  const Snapshot snap = sim.copySnapshot();
  sim.stop();
  const auto end = Clock::now();
  metrics.totalMs = std::chrono::duration<double, std::milli>(end - begin).count();
  metrics.meanStepMs = snap.header.stepMs;
  metrics.medianStepMs = snap.header.stepMs;
  metrics.p95StepMs = snap.header.stepMs;
  metrics.p99StepMs = snap.header.stepMs;
  metrics.maxStepMs = snap.header.stepMs;
  metrics.stepsPerSec = snap.header.achievedHz;
  metrics.realtimeRatio = snap.header.achievedSpeed;
  metrics.dynamicBodies = snap.header.bodyCount;
  metrics.awakeBodies = snap.header.awakeCount;
  metrics.contacts = snap.header.contactCount;
  metrics.workerCount = snap.header.workerCount;
  metrics.processMemoryBytes = processMemoryBytes();
  metrics.droppedSteps = snap.header.droppedSteps;
  metrics.correctness.passed = snap.header.bodyCount > 0;
  if (!metrics.correctness.passed) {
    metrics.correctness.issues.push_back({"realtime-empty", "realtime simulation produced no bodies"});
  }
  return metrics;
}

std::string summaryJson(const SuiteResult& suite) {
  std::ostringstream out;
  out << std::fixed << std::setprecision(5);
  out << "{\n  \"suite\": \"" << jsonEscape(suite.suiteName) << "\",\n";
  out << "  \"correctnessPassed\": " << (suite.correctnessPassed ? "true" : "false") << ",\n";
  out << "  \"tests\": [\n";
  for (std::size_t i = 0; i < suite.tests.size(); ++i) {
    const TestResult& test = suite.tests[i];
    const RepeatMetrics& m = test.aggregated;
    out << "    {\n";
    out << "      \"scenario\": \"" << jsonEscape(test.scenario) << "\",\n";
    out << "      \"group\": \"" << jsonEscape(test.config.group) << "\",\n";
    out << "      \"bodies\": " << test.config.bodyCount << ",\n";
    out << "      \"workerAuto\": " << (test.config.workerAuto ? "true" : "false") << ",\n";
    out << "      \"hz\": " << test.config.physicsHz << ",\n";
    out << "      \"substeps\": " << test.config.substeps << ",\n";
    out << "      \"workers\": " << m.workerCount << ",\n";
    out << "      \"repeats\": " << test.repeats.size() << ",\n";
    out << "      \"meanStepMs\": " << m.meanStepMs << ",\n";
    out << "      \"meanStepMsStddev\": " << m.meanStepMsStddev << ",\n";
    out << "      \"medianStepMs\": " << m.medianStepMs << ",\n";
    out << "      \"p95StepMs\": " << m.p95StepMs << ",\n";
    out << "      \"p99StepMs\": " << m.p99StepMs << ",\n";
    out << "      \"maxStepMs\": " << m.maxStepMs << ",\n";
    out << "      \"stepsPerSec\": " << m.stepsPerSec << ",\n";
    out << "      \"realtimeRatio\": " << m.realtimeRatio << ",\n";
    out << "      \"dynamicBodies\": " << m.dynamicBodies << ",\n";
    out << "      \"awakeBodies\": " << m.awakeBodies << ",\n";
    out << "      \"awakeMin\": " << m.awakeMin << ",\n";
    out << "      \"awakeMax\": " << m.awakeMax << ",\n";
    out << "      \"sleeping\": " << (test.config.sleeping ? "true" : "false") << ",\n";
    out << "      \"ccd\": " << (test.config.ccd ? "true" : "false") << ",\n";
    out << "      \"contacts\": " << m.contacts << ",\n";
    out << "      \"processMemoryBytes\": " << m.processMemoryBytes << ",\n";
    out << "      \"box2dBytes\": " << m.box2dBytes << ",\n";
    out << "      \"droppedSteps\": " << m.droppedSteps << ",\n";
    out << "      \"profileStepMs\": " << m.profileAvg.stepMs << ",\n";
    out << "      \"profileCollideMs\": " << m.profileAvg.collideMs << ",\n";
    out << "      \"profileSolveMs\": " << m.profileAvg.solveMs << ",\n";
    out << "      \"correctnessPassed\": " << (test.correctnessPassed ? "true" : "false") << ",\n";
    out << "      \"reproducibilityRms\": " << m.correctness.reproducibilityRms << ",\n";
    out << "      \"maxSpeed\": " << m.correctness.maxSpeed << ",\n";
    out << "      \"residualKinetic\": " << m.correctness.residualKinetic << ",\n";
    out << "      \"momentumError\": " << m.correctness.momentumError << ",\n";
    out << "      \"energyError\": " << m.correctness.energyError << ",\n";
    out << "      \"dragDistance\": " << m.correctness.dragDistance << ",\n";
    out << "      \"tunneled\": " << (m.correctness.tunneled ? "true" : "false") << ",\n";
    out << "      \"hadContact\": " << (m.correctness.hadContact ? "true" : "false") << ",\n";
    out << "      \"maxPenetration\": " << m.correctness.maxPenetration << ",\n";
    out << "      \"minSeparation\": " << m.correctness.minSeparation << ",\n";
    out << "      \"repeatMeans\": [";
    for (std::size_t r = 0; r < test.repeats.size(); ++r) {
      out << test.repeats[r].meanStepMs << (r + 1 < test.repeats.size() ? ", " : "");
    }
    out << "]\n";
    out << "    }" << (i + 1 < suite.tests.size() ? "," : "") << "\n";
  }
  out << "  ]\n}\n";
  return out.str();
}

std::string metadataJson(const SuiteResult& suite) {
  std::ostringstream out;
  out << "{\n";
  out << "  \"date\": \"" << isoNow() << "\",\n";
  out << "  \"gitCommit\": \"" << jsonEscape(gitCommit()) << "\",\n";
  out << "  \"gitDirty\": " << (gitDirty() ? "true" : "false") << ",\n";
  out << "  \"box2dVersion\": \"3.2.0\",\n";
  out << "  \"buildConfig\": \"Release\",\n";
  out << "  \"cpuModel\": \"" << jsonEscape(cpuModel()) << "\",\n";
  out << "  \"logicalProcessors\": " << std::thread::hardware_concurrency() << ",\n";
  out << "  \"suite\": \"" << jsonEscape(suite.suiteName) << "\",\n";
  out << "  \"tests\": [\n";
  for (std::size_t i = 0; i < suite.tests.size(); ++i) {
    const ScenarioConfig& c = suite.tests[i].config;
    out << "    {\"scenario\":\"" << jsonEscape(c.name) << "\",\"bodies\":" << c.bodyCount << ",\"hz\":" << c.physicsHz
        << ",\"substeps\":" << c.substeps << ",\"workers\":" << (c.workerAuto ? 0 : c.workerCount)
        << ",\"workerAuto\":" << (c.workerAuto ? "true" : "false") << ",\"seed\":" << c.seed << ",\"ccd\":"
        << (c.ccd ? "true" : "false") << ",\"sleeping\":" << (c.sleeping ? "true" : "false")
        << ",\"warmupSteps\":" << c.warmupSteps << ",\"measureSteps\":" << c.measureSteps << ",\"repeats\":" << c.repeats
        << ",\"realtime\":" << (c.realtime ? "true" : "false") << "}";
    out << (i + 1 < suite.tests.size() ? ",\n" : "\n");
  }
  out << "  ]\n}\n";
  return out.str();
}

std::string timelineCsv(const SuiteResult& suite) {
  std::ostringstream out;
  out << "scenario,bodies,repeat,step,stepMs,contacts,awake,profileStepMs,profileCollideMs,profileSolveMs\n";
  for (const TestResult& test : suite.tests) {
    for (std::size_t r = 0; r < test.repeats.size(); ++r) {
      for (const StepSample& sample : test.repeats[r].timeline) {
        out << test.scenario << "," << test.config.bodyCount << "," << r << "," << sample.step << "," << sample.stepMs << ","
            << sample.contacts << "," << sample.awake << "," << sample.profileStepMs << "," << sample.profileCollideMs << ","
            << sample.profileSolveMs << "\n";
      }
    }
  }
  return out.str();
}

std::string reportHtml(const SuiteResult& suite) {
  std::ostringstream out;
  out << "<!doctype html><html lang=\"ru\"><head><meta charset=\"utf-8\"><title>Physics benchmark</title>";
  out << "<style>body{font-family:Segoe UI,sans-serif;background:#12151c;color:#e8edf7;padding:24px}";
  out << "table{border-collapse:collapse;width:100%}td,th{border:1px solid #2a3142;padding:6px 8px;text-align:right}";
  out << "th{text-align:center;background:#1b2230} .bad{color:#ff8d8d} .ok{color:#8dffb0}</style></head><body>";
  out << "<h1>Physics Sandbox benchmark</h1><p>Suite: " << suite.suiteName << "</p>";
  out << "<p class=\"" << (suite.correctnessPassed ? "ok" : "bad") << "\">Correctness: "
      << (suite.correctnessPassed ? "PASS" : "FAIL") << "</p>";
  out << "<table><tr><th>Scenario</th><th>Bodies</th><th>Hz</th><th>Workers</th><th>Mean ms</th><th>Median</th><th>P95</th>"
         "<th>P99</th><th>Steps/s</th><th>Contacts</th><th>Memory MB</th><th>OK</th></tr>";
  for (const TestResult& test : suite.tests) {
    const RepeatMetrics& m = test.aggregated;
    out << "<tr><td>" << test.scenario << "</td><td>" << test.config.bodyCount << "</td><td>" << test.config.physicsHz
        << "</td><td>" << m.workerCount << "</td><td>" << m.meanStepMs << "</td><td>" << m.medianStepMs << "</td><td>"
        << m.p95StepMs << "</td><td>" << m.p99StepMs << "</td><td>" << m.stepsPerSec << "</td><td>" << m.contacts
        << "</td><td>" << (m.processMemoryBytes / (1024.0 * 1024.0)) << "</td><td>"
        << (test.correctnessPassed ? "PASS" : "FAIL") << "</td></tr>";
  }
  out << "</table></body></html>";
  return out.str();
}

double extractJsonNumber(const std::string& json, const std::string& key, std::size_t from = 0) {
  const std::string needle = "\"" + key + "\":";
  const std::size_t pos = json.find(needle, from);
  if (pos == std::string::npos) {
    return 0.0;
  }
  return std::atof(json.c_str() + pos + needle.size());
}

}  // namespace

ScenarioConfig parseScenarioConfigDefaults() {
  return defaultConfigFor("dense-contacts", true);
}

TestResult runTest(const ScenarioConfig& config) {
  TestResult result;
  result.config = config;
  result.scenario = config.name;
  const int repeats = std::max(1, config.repeats);
  std::vector<BodyKinematics> firstFinal;
  for (int i = 0; i < repeats; ++i) {
    RepeatMetrics metrics = config.realtime ? runRealtime(config) : runOnce(config, true);
    result.repeats.push_back(metrics);
    if (!metrics.correctness.passed) {
      result.correctnessPassed = false;
    }
  }

  if (config.checkReproducibility && !config.realtime && repeats >= 1 && config.name != "scripted-drag" &&
      config.name.rfind("tunnel-", 0) != 0) {
    ScenarioConfig again = config;
    again.repeats = 1;
    PhysicsWorld a;
    PhysicsWorld b;
    SimulationParams params;
    params.physicsHz = config.physicsHz;
    params.substeps = config.substeps;
    params.workerAuto = config.workerAuto;
    params.workerCount = config.workerCount;
    params.ccd = config.ccd;
    params.sleeping = config.sleeping;
    params.seed = config.seed;
    auto scenarioA = createScenario(config.name);
    auto scenarioB = createScenario(config.name);
    if (scenarioA && scenarioB) {
      a.createEmpty(params);
      b.createEmpty(params);
      scenarioA->setup(a, config);
      scenarioB->setup(b, config);
      const float dt = 1.0f / config.physicsHz;
      const int steps = std::max(1, config.warmupSteps + std::max(1, config.measureSteps));
      for (int i = 0; i < steps; ++i) {
        scenarioA->beforeStep(a, i, dt);
        scenarioB->beforeStep(b, i, dt);
        a.step(dt, config.substeps);
        b.step(dt, config.substeps);
      }
      std::vector<BodyKinematics> ka;
      std::vector<BodyKinematics> kb;
      a.captureKinematics(ka);
      b.captureKinematics(kb);
      const float rms = rmsStateDelta(ka, kb);
      for (RepeatMetrics& metrics : result.repeats) {
        metrics.correctness.reproducibilityRms = rms;
      }
      if (rms > 0.02f) {
        result.correctnessPassed = false;
        result.repeats.back().correctness.passed = false;
        result.repeats.back().correctness.issues.push_back({"reproducibility", "repeated run diverged beyond tolerance"});
      }
      a.destroy();
      b.destroy();
    }
  }

  result.aggregated = aggregateRepeats(result.repeats);
  if (result.aggregated.meanStepMs > 0.0 && config.physicsHz > 0.0f) {
    result.aggregated.realtimeRatio = (1000.0 / static_cast<double>(config.physicsHz)) / result.aggregated.meanStepMs;
  }
  result.aggregated.correctness.reproducibilityRms =
      result.repeats.empty() ? 0.0f : result.repeats.back().correctness.reproducibilityRms;
  return result;
}

std::string makeRunDir(const std::string& root, const std::string& suiteName) {
  fs::create_directories(root);
  const fs::path dir = fs::path(root) / ("run-" + suiteName + "-" + runStamp());
  fs::create_directories(dir);
  return dir.string();
}

std::string findLatestRunDir(const std::string& root) {
  if (!fs::exists(root)) {
    return {};
  }
  fs::path latest;
  fs::file_time_type best{};
  for (const auto& entry : fs::directory_iterator(root)) {
    if (!entry.is_directory()) {
      continue;
    }
    const auto name = entry.path().filename().string();
    if (name.rfind("run-", 0) != 0) {
      continue;
    }
    const auto time = entry.last_write_time();
    if (latest.empty() || time > best) {
      latest = entry.path();
      best = time;
    }
  }
  return latest.string();
}

std::string repeatsJson(const SuiteResult& suite) {
  std::ostringstream out;
  out << std::fixed << std::setprecision(5);
  out << "{\n  \"suite\": \"" << jsonEscape(suite.suiteName) << "\",\n  \"tests\": [\n";
  for (std::size_t i = 0; i < suite.tests.size(); ++i) {
    const TestResult& test = suite.tests[i];
    out << "    {\"scenario\":\"" << jsonEscape(test.scenario) << "\",\"bodies\":" << test.config.bodyCount
        << ",\"hz\":" << test.config.physicsHz << ",\"substeps\":" << test.config.substeps << ",\"workers\":"
        << test.aggregated.workerCount << ",\"sleeping\":" << (test.config.sleeping ? "true" : "false")
        << ",\"ccd\":" << (test.config.ccd ? "true" : "false") << ",\"repeats\":[";
    for (std::size_t r = 0; r < test.repeats.size(); ++r) {
      const RepeatMetrics& m = test.repeats[r];
      out << "{\"meanStepMs\":" << m.meanStepMs << ",\"medianStepMs\":" << m.medianStepMs << ",\"p95StepMs\":" << m.p95StepMs
          << ",\"p99StepMs\":" << m.p99StepMs << ",\"stepsPerSec\":" << m.stepsPerSec << ",\"realtimeRatio\":" << m.realtimeRatio
          << ",\"awakeBodies\":" << m.awakeBodies << ",\"awakeMin\":" << m.awakeMin << ",\"awakeMax\":" << m.awakeMax
          << ",\"contacts\":" << m.contacts << ",\"correctnessPassed\":" << (m.correctness.passed ? "true" : "false")
          << ",\"tunneled\":" << (m.correctness.tunneled ? "true" : "false") << "}";
      out << (r + 1 < test.repeats.size() ? "," : "");
    }
    out << "]}" << (i + 1 < suite.tests.size() ? "," : "") << "\n";
  }
  out << "  ]\n}\n";
  return out.str();
}

void writeSuiteArtifacts(const SuiteResult& suite, const std::string& outputDir) {
  fs::create_directories(outputDir);
  writeText(fs::path(outputDir) / "summary.json", summaryJson(suite));
  writeText(fs::path(outputDir) / "repeats.json", repeatsJson(suite));
  writeText(fs::path(outputDir) / "timeline.csv", timelineCsv(suite));
  writeText(fs::path(outputDir) / "metadata.json", metadataJson(suite));
  writeText(fs::path(outputDir) / "report.html", reportHtml(suite));
}

SuiteResult runSuite(const std::string& suiteName, const ScenarioConfig& overrides, const std::string& outputRoot) {
  SuiteResult suite;
  suite.suiteName = suiteName;
  const bool quick = suiteName != "full" && suiteName != "research";
  const bool research = suiteName == "research" || suiteName == "research-quick";

  std::vector<ScenarioConfig> configs;
  auto add = [&](ScenarioConfig config) {
    if (suiteName == "single") {
      config = overrides;
      if (!config.realtime && config.measureSteps <= 0) {
        config.measureSteps = std::max(1, static_cast<int>(std::round(config.durationSec * config.physicsHz)));
      }
    } else if (research) {
      configs.push_back(config);
      return;
    } else {
      if (overrides.physicsHz > 0.0f && overrides.physicsHz != kDefaultPhysicsHz) {
        config.physicsHz = overrides.physicsHz;
      }
      if (overrides.substeps > 0 && overrides.substeps != kDefaultSubsteps) {
        config.substeps = overrides.substeps;
      }
      if (!overrides.workerAuto) {
        config.workerAuto = false;
        config.workerCount = overrides.workerCount;
      }
      if (overrides.seed != 0 && overrides.seed != kDemoSeed) {
        config.seed = overrides.seed;
      }
      if (overrides.repeats > 0 && suiteName == "full") {
        config.repeats = overrides.repeats;
      }
    }
    configs.push_back(config);
  };

  if (suiteName == "single") {
    add(overrides);
  } else if (research) {
    const bool detailed = suiteName == "research";
    const int repeats = detailed ? 5 : 2;
    const std::vector<int> bodyCounts =
        detailed ? std::vector<int>{600, 1000, 2500, 5000, 10000} : std::vector<int>{600, 2500, 10000};
    const std::vector<int> workers{1, 2, 4, 8};
    const std::vector<std::string> threadScenarios{"dense-contacts", "continuous-motion", "scripted-drag"};
    for (const std::string& name : threadScenarios) {
      for (int bodies : bodyCounts) {
        for (int worker : workers) {
          ScenarioConfig config = defaultConfigFor(name, true);
          config.name = name;
          config.bodyCount = bodies;
          config.workerAuto = false;
          config.workerCount = worker;
          config.physicsHz = 320.0f;
          config.substeps = 4;
          config.repeats = repeats;
          config.checkReproducibility = false;
          config.warmupSteps = bodies >= 5000 ? 24 : 48;
          config.measureSteps = bodies >= 5000 ? 80 : 160;
          if (name == "scripted-drag") {
            config.warmupSteps = 0;
            config.measureSteps = 480;
          }
          config.group = "threads";
          add(config);
        }
      }
    }

    const std::vector<float> frequencies{60.0f, 120.0f, 320.0f, 640.0f, 1200.0f, 1600.0f, 3200.0f, 6400.0f};
    const std::vector<int> substepsList{1, 2, 4, 8};
    for (float hz : frequencies) {
      for (int substeps : substepsList) {
        ScenarioConfig config = defaultConfigFor("dense-contacts", true);
        config.bodyCount = 600;
        config.physicsHz = hz;
        config.substeps = substeps;
        config.workerAuto = true;
        config.repeats = detailed ? 5 : 2;
        config.checkReproducibility = false;
        config.warmupSteps = 24;
        config.measureSteps = 160;
        config.group = "frequency";
        add(config);
      }
    }

    for (bool sleeping : {true, false}) {
      ScenarioConfig stack = defaultConfigFor("stack-stability", true);
      stack.sleeping = sleeping;
      stack.repeats = detailed ? 5 : 2;
      stack.checkReproducibility = false;
      stack.warmupSteps = 0;
      stack.measureSteps = 720;
      stack.group = "sleeping";
      add(stack);
      ScenarioConfig dense = defaultConfigFor("dense-contacts", true);
      dense.bodyCount = 600;
      dense.sleeping = sleeping;
      dense.repeats = detailed ? 5 : 2;
      dense.checkReproducibility = false;
      dense.group = "sleeping";
      add(dense);
    }

    const std::vector<std::string> tunnels{"tunnel-circle-wall", "tunnel-circle-circle", "tunnel-box-obstacle",
                                           "tunnel-spin-obstacle"};
    const std::vector<float> tunnelHz =
        detailed ? std::vector<float>{60.0f, 120.0f, 320.0f, 640.0f, 1200.0f, 1600.0f, 3200.0f, 6400.0f}
                 : std::vector<float>{60.0f, 320.0f, 1200.0f, 6400.0f};
    for (const std::string& name : tunnels) {
      for (float hz : tunnelHz) {
        for (bool ccd : {false, true}) {
          ScenarioConfig config = defaultConfigFor(name, !detailed);
          config.physicsHz = hz;
          config.ccd = ccd;
          config.repeats = detailed ? 5 : 2;
          config.checkReproducibility = false;
          const float tunnelDuration = name == "tunnel-spin-obstacle" ? 0.50f : 0.12f;
          config.measureSteps = std::max(48, static_cast<int>(std::ceil(tunnelDuration * hz)));
          config.group = "tunnel";
          add(config);
        }
      }
    }
  } else {
    for (const std::string& name : scenarioNames()) {
      if (name == "scalability") {
        continue;
      }
      add(defaultConfigFor(name, quick));
    }
    const std::vector<int> counts = quick ? std::vector<int>{600} : std::vector<int>{10, 100, 500, 600, 1000, 2500, 5000, 10000};
    for (int count : counts) {
      ScenarioConfig config = defaultConfigFor("scalability", quick);
      config.bodyCount = count;
      if (!quick && count >= 5000) {
        config.measureSteps = 160;
        config.warmupSteps = 40;
        config.repeats = 2;
      }
      add(config);
    }
    ScenarioConfig realtime = defaultConfigFor("dense-contacts", true);
    realtime.name = "realtime-loop";
    realtime.realtime = true;
    realtime.durationSec = quick ? 1.0f : 2.0f;
    realtime.repeats = 1;
    add(realtime);

    if (!quick) {
      for (float hz : {160.0f, 320.0f, 640.0f}) {
        ScenarioConfig config = defaultConfigFor("dense-contacts", false);
        config.physicsHz = hz;
        config.measureSteps = static_cast<int>(hz);  // 1 simulated second
        add(config);
      }
      for (int workers : {1, 2, 4, 8}) {
        ScenarioConfig config = defaultConfigFor("dense-contacts", false);
        config.workerAuto = false;
        config.workerCount = workers;
        add(config);
      }
    }
  }

  for (const ScenarioConfig& config : configs) {
    TestResult test = runTest(config);
    if (!test.correctnessPassed) {
      suite.correctnessPassed = false;
    }
    suite.tests.push_back(std::move(test));
  }

  if (suiteName == "full") {
    ScenarioConfig a = defaultConfigFor("dense-contacts", true);
    ScenarioConfig b = a;
    a.workerAuto = false;
    a.workerCount = 1;
    a.repeats = 1;
    b.workerAuto = false;
    b.workerCount = 8;
    b.repeats = 1;
    PhysicsWorld wa;
    PhysicsWorld wb;
    SimulationParams pa;
    pa.physicsHz = a.physicsHz;
    pa.substeps = a.substeps;
    pa.workerAuto = false;
    pa.workerCount = 1;
    pa.ccd = a.ccd;
    pa.sleeping = a.sleeping;
    pa.seed = a.seed;
    SimulationParams pb = pa;
    pb.workerCount = 8;
    auto sa = createScenario(a.name);
    auto sb = createScenario(b.name);
    if (sa && sb) {
      wa.createEmpty(pa);
      wb.createEmpty(pb);
      sa->setup(wa, a);
      sb->setup(wb, b);
      const float dt = 1.0f / a.physicsHz;
      const int steps = a.warmupSteps + a.measureSteps;
      for (int i = 0; i < steps; ++i) {
        sa->beforeStep(wa, i, dt);
        sb->beforeStep(wb, i, dt);
        wa.step(dt, a.substeps);
        wb.step(dt, b.substeps);
      }
      std::vector<BodyKinematics> ka;
      std::vector<BodyKinematics> kb;
      wa.captureKinematics(ka);
      wb.captureKinematics(kb);
      TestResult divergence;
      divergence.config = b;
      divergence.scenario = "worker-divergence";
      divergence.aggregated.workerCount = 8;
      divergence.aggregated.correctness.reproducibilityRms = rmsStateDelta(ka, kb);
      divergence.aggregated.dynamicBodies = wa.dynamicBodyCount();
      divergence.correctnessPassed = true;
      suite.tests.push_back(divergence);
      wa.destroy();
      wb.destroy();
    }
  }

  suite.outputDir = makeRunDir(outputRoot, suiteName);
  writeSuiteArtifacts(suite, suite.outputDir);
  writeText(fs::path(outputRoot) / "latest.txt", suite.outputDir);
  return suite;
}

CompareReport compareSummaries(const std::string& baselineDir, const std::string& currentDir, double thresholdPct) {
  CompareReport report;
  report.thresholdPct = thresholdPct;
  std::ifstream baseFile(fs::path(baselineDir) / "summary.json");
  std::ifstream curFile(fs::path(currentDir) / "summary.json");
  if (!baseFile || !curFile) {
    report.correctnessPassed = false;
    report.notes.push_back("summary.json is missing in baseline or current run");
    return report;
  }
  std::stringstream baseBuf;
  std::stringstream curBuf;
  baseBuf << baseFile.rdbuf();
  curBuf << curFile.rdbuf();
  const std::string base = baseBuf.str();
  const std::string cur = curBuf.str();
  if (cur.find("\"correctnessPassed\": false") != std::string::npos) {
    report.correctnessPassed = false;
  }

  const std::vector<std::string> keys = {"meanStepMs", "medianStepMs", "p95StepMs", "p99StepMs", "stepsPerSec",
                                         "processMemoryBytes"};
  for (const std::string& key : keys) {
    std::size_t basePos = 0;
    std::size_t curPos = 0;
    int index = 0;
    while (true) {
      const std::string needle = "\"" + key + "\":";
      const std::size_t b = base.find(needle, basePos);
      const std::size_t c = cur.find(needle, curPos);
      if (b == std::string::npos || c == std::string::npos) {
        break;
      }
      CompareMetric metric;
      metric.name = key + "#" + std::to_string(index);
      metric.baseline = extractJsonNumber(base, key, basePos);
      metric.current = extractJsonNumber(cur, key, curPos);
      if (metric.baseline != 0.0) {
        metric.deltaPct = 100.0 * (metric.current - metric.baseline) / metric.baseline;
      }
      const bool higherIsWorse = key != "stepsPerSec";
      const double signedDelta = higherIsWorse ? metric.deltaPct : -metric.deltaPct;
      const double stddev = extractJsonNumber(cur, "meanStepMsStddev", curPos > 0 ? curPos - 80 : 0);
      const double noisePct =
          (key.find("StepMs") != std::string::npos && metric.baseline > 0.0) ? (100.0 * stddev / metric.baseline) : 0.0;
      const double effective = std::max(thresholdPct, noisePct);
      if (signedDelta > effective && (key == "meanStepMs" || key == "medianStepMs" || key == "stepsPerSec")) {
        report.performanceRegression = true;
      }
      report.metrics.push_back(metric);
      basePos = b + needle.size();
      curPos = c + needle.size();
      index += 1;
    }
  }
  report.notes.push_back("Small deltas inside the regression threshold are treated as noise, not as improvements.");
  return report;
}

}  // namespace physim
