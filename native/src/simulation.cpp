#include "physim/simulation.hpp"

#include "physim/benchmark.hpp"
#include "physim/physics_world.hpp"
#include "physim/scenario.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <sstream>
#include <thread>

namespace physim {
namespace {

using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point start, Clock::time_point end) {
  return std::chrono::duration<double>(end - start).count();
}

SimulationParams sanitized(SimulationParams params) {
  params.physicsHz = std::clamp(params.physicsHz, 30.0f, 1000.0f);
  params.timeScale = std::clamp(params.timeScale, 0.0f, 4.0f);
  params.substeps = std::clamp(params.substeps, 1, 16);
  params.gravity = std::clamp(params.gravity, 0.0f, 40.0f);
  params.workerCount = resolveWorkerCount(params.workerAuto, params.workerCount);
  return params;
}

std::string jsonEscape(const std::string& in) {
  std::string out;
  for (char c : in) {
    if (c == '"' || c == '\\') {
      out.push_back('\\');
    } else if (c == '\n') {
      out += "\\n";
    } else {
      out.push_back(c);
    }
  }
  return out;
}

}  // namespace

struct Simulation::VisualState {
  bool active = false;
  std::string suiteName;
  std::string outputRoot;
  std::string outputDir;
  std::vector<ScenarioConfig> configs;
  std::size_t index = 0;
  int step = 0;
  int totalSteps = 0;
  std::unique_ptr<Scenario> scenario;
  std::vector<TestResult> tests;
};

namespace {

std::vector<ScenarioConfig> visualConfigsFor(const std::string& suiteName) {
  const bool quick = suiteName != "full";
  std::vector<ScenarioConfig> configs;
  for (const std::string& name : scenarioNames()) {
    if (name == "scalability") {
      continue;
    }
    configs.push_back(defaultConfigFor(name, true));
    configs.back().repeats = 1;
  }
  ScenarioConfig scalability = defaultConfigFor("scalability", true);
  scalability.bodyCount = 600;
  scalability.repeats = 1;
  configs.push_back(scalability);
  if (!quick) {
    const std::vector<int> counts{10, 100, 500, 1000, 2500};
    for (int count : counts) {
      ScenarioConfig config = defaultConfigFor("scalability", true);
      config.bodyCount = count;
      config.repeats = 1;
      configs.push_back(config);
    }
  }
  return configs;
}

}  // namespace

Simulation::Simulation() : world_(std::make_unique<PhysicsWorld>()), visual_(std::make_unique<VisualState>()) {
  params_.workerAuto = true;
  params_.workerCount = hardwareWorkerHint();
  scripts_.setWorld(world_.get());
  world_->setScriptRuntime(&scripts_);
}

Simulation::~Simulation() {
  stop();
}

void Simulation::start() {
  if (running_.exchange(true)) {
    return;
  }
  paused_.store(false);
  thread_ = std::thread([this]() { threadMain(); });
}

void Simulation::stop() {
  if (!running_.exchange(false)) {
    return;
  }
  notifySimulation();
  if (thread_.joinable()) {
    thread_.join();
  }
}

bool Simulation::coalesceCommand(Command& pending, const Command& incoming) {
  if (pending.type != incoming.type || pending.sceneEpoch != incoming.sceneEpoch || pending.bodyRequest || incoming.bodyRequest) {
    return false;
  }
  if (pending.type == CommandType::SetBodyMaterial && pending.bodyId == incoming.bodyId) {
    if (incoming.material.hasDensity) {
      pending.material.hasDensity = true;
      pending.material.density = incoming.material.density;
    }
    if (incoming.material.hasFriction) {
      pending.material.hasFriction = true;
      pending.material.friction = incoming.material.friction;
    }
    if (incoming.material.hasRestitution) {
      pending.material.hasRestitution = true;
      pending.material.restitution = incoming.material.restitution;
    }
    return true;
  }
  if (pending.type == CommandType::SetBodyCircle && pending.bodyId == incoming.bodyId) {
    if (incoming.circle.hasRadius) {
      pending.circle.hasRadius = true;
      pending.circle.radius = incoming.circle.radius;
    }
    if (incoming.circle.hasLimitRotation) {
      pending.circle.hasLimitRotation = true;
      pending.circle.limitRotation = incoming.circle.limitRotation;
    }
    return true;
  }
  if (pending.type == CommandType::SetBodyAppearance && pending.bodyId == incoming.bodyId) {
    if (incoming.appearance.hasColor) {
      pending.appearance.hasColor = true;
      pending.appearance.color = incoming.appearance.color;
    }
    if (incoming.appearance.hasShowBorder) {
      pending.appearance.hasShowBorder = true;
      pending.appearance.showBorder = incoming.appearance.showBorder;
    }
    if (incoming.appearance.hasText) {
      pending.appearance.hasText = true;
      pending.appearance.text = incoming.appearance.text;
    }
    return true;
  }
  if (pending.type == CommandType::SetBodyTransform && pending.bodyId == incoming.bodyId) {
    pending.x = incoming.x;
    pending.y = incoming.y;
    pending.angle = incoming.angle;
    return true;
  }
  if (pending.type == CommandType::SetJointWorldAnchor && pending.jointId == incoming.jointId &&
      pending.jointAnchorFirst == incoming.jointAnchorFirst) {
    pending.x = incoming.x;
    pending.y = incoming.y;
    return true;
  }
  if (pending.type == CommandType::SetJointProperties && pending.jointId == incoming.jointId) {
    const JointPatch& src = incoming.jointPatch;
    JointPatch& dst = pending.jointPatch;
    if (src.hasCollideConnected) {
      dst.hasCollideConnected = true;
      dst.collideConnected = src.collideConnected;
    }
    if (src.hasEnableLimit) {
      dst.hasEnableLimit = true;
      dst.enableLimit = src.enableLimit;
    }
    if (src.hasEnableMotor) {
      dst.hasEnableMotor = true;
      dst.enableMotor = src.enableMotor;
    }
    if (src.hasEnableSpring) {
      dst.hasEnableSpring = true;
      dst.enableSpring = src.enableSpring;
    }
    if (src.hasRestLength) {
      dst.hasRestLength = true;
      dst.restLength = src.restLength;
    }
    if (src.hasLowerLimit) {
      dst.hasLowerLimit = true;
      dst.lowerLimit = src.lowerLimit;
    }
    if (src.hasUpperLimit) {
      dst.hasUpperLimit = true;
      dst.upperLimit = src.upperLimit;
    }
    if (src.hasMotorSpeed) {
      dst.hasMotorSpeed = true;
      dst.motorSpeed = src.motorSpeed;
    }
    if (src.hasMaxMotorForce) {
      dst.hasMaxMotorForce = true;
      dst.maxMotorForce = src.maxMotorForce;
    }
    if (src.hasHertz) {
      dst.hasHertz = true;
      dst.hertz = src.hertz;
    }
    if (src.hasDampingRatio) {
      dst.hasDampingRatio = true;
      dst.dampingRatio = src.dampingRatio;
    }
    if (src.hasLinearHertz) {
      dst.hasLinearHertz = true;
      dst.linearHertz = src.linearHertz;
    }
    if (src.hasLinearDampingRatio) {
      dst.hasLinearDampingRatio = true;
      dst.linearDampingRatio = src.linearDampingRatio;
    }
    if (src.hasAngularHertz) {
      dst.hasAngularHertz = true;
      dst.angularHertz = src.angularHertz;
    }
    if (src.hasAngularDampingRatio) {
      dst.hasAngularDampingRatio = true;
      dst.angularDampingRatio = src.angularDampingRatio;
    }
    if (src.hasTarget) {
      dst.hasTarget = true;
      dst.target = src.target;
    }
    if (src.hasBrake) {
      dst.hasBrake = true;
      dst.brake = src.brake;
    }
    if (src.hasLowerSpringForce) {
      dst.hasLowerSpringForce = true;
      dst.lowerSpringForce = src.lowerSpringForce;
    }
    if (src.hasUpperSpringForce) {
      dst.hasUpperSpringForce = true;
      dst.upperSpringForce = src.upperSpringForce;
    }
    if (src.hasStiffnessNm) {
      dst.hasStiffnessNm = true;
      dst.stiffnessNm = src.stiffnessNm;
    }
    if (src.hasColor) {
      dst.hasColor = true;
      dst.color = src.color;
    }
    if (src.hasDisplayWidth) {
      dst.hasDisplayWidth = true;
      dst.displayWidth = src.displayWidth;
    }
    return true;
  }
  return false;
}

void Simulation::enqueue(Command command) {
  std::lock_guard<std::mutex> lock(commandMutex_);
  if (!commands_.empty() && coalesceCommand(commands_.back(), command)) {
    commandsCoalesced_ += 1;
    commandsEnqueued_ += 1;
    maxQueueSize_ = std::max(maxQueueSize_, static_cast<std::uint32_t>(commands_.size()));
    wakeFlag_.store(true);
    notifySimulation();
    return;
  }
  commands_.push_back(std::move(command));
  commandsEnqueued_ += 1;
  maxQueueSize_ = std::max(maxQueueSize_, static_cast<std::uint32_t>(commands_.size()));
  wakeFlag_.store(true);
  notifySimulation();
}

void Simulation::notifySimulation() {
  {
    std::lock_guard<std::mutex> lock(waitMutex_);
  }
  waitCv_.notify_one();
}

void Simulation::waitForSimulation(double timeoutSec) {
  std::unique_lock<std::mutex> lock(waitMutex_);
  waitCv_.wait_for(lock, std::chrono::duration<double>(std::max(0.0, timeoutSec)), [this]() {
    return !running_.load() || singleStep_.load() || wakeFlag_.load();
  });
}

Simulation::CommandStats Simulation::commandStats() const {
  std::lock_guard<std::mutex> lock(commandMutex_);
  CommandStats stats;
  stats.enqueued = commandsEnqueued_;
  stats.executed = commandsExecuted_;
  stats.coalesced = commandsCoalesced_;
  stats.queueSize = static_cast<std::uint32_t>(commands_.size());
  stats.maxQueueSize = maxQueueSize_;
  stats.frameCopies = frameCopies_;
  stats.frameCopyMs = frameCopyMs_;
  return stats;
}

void Simulation::setPaused(bool paused) {
  Command command;
  command.type = paused ? CommandType::Pause : CommandType::Resume;
  enqueue(std::move(command));
}

bool Simulation::isPaused() const {
  return paused_.load();
}

void Simulation::requestSingleStep() {
  Command command;
  command.type = CommandType::SingleStep;
  enqueue(std::move(command));
}

void Simulation::resetScene() {
  Command command;
  command.type = CommandType::Reset;
  enqueue(std::move(command));
}

void Simulation::setParams(const SimulationParams& params) {
  Command command;
  command.type = CommandType::SetParams;
  command.params = params;
  enqueue(std::move(command));
}

void Simulation::finishSceneRequest(const std::shared_ptr<SceneRequest>& request, bool ok) {
  if (!request) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(request->mutex);
    request->ok = ok;
    request->done = true;
  }
  request->cv.notify_one();
}

void Simulation::finishBodyRequest(const std::shared_ptr<BodyEditRequest>& request, bool ok, std::uint32_t bodyId) {
  if (!request) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(request->mutex);
    request->ok = ok;
    request->bodyId = bodyId;
    request->done = true;
  }
  request->cv.notify_one();
}

void Simulation::finishJointRequest(const std::shared_ptr<JointEditRequest>& request, bool ok, std::uint32_t jointId) {
  if (!request) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(request->mutex);
    request->ok = ok;
    request->jointId = jointId;
    request->done = true;
  }
  request->cv.notify_one();
}

void Simulation::finishEditorRequest(const std::shared_ptr<EditorOpRequest>& request, bool ok) {
  if (!request) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(request->mutex);
    request->result.ok = ok && request->result.ok;
    request->done = true;
  }
  request->cv.notify_one();
}

void Simulation::finishScriptRequest(const std::shared_ptr<ScriptRequest>& request, bool ok) {
  if (!request) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(request->mutex);
    request->ok = ok && request->ok;
    request->done = true;
  }
  request->cv.notify_one();
}

void Simulation::fillScriptState(ScriptUiState& state) const {
  state.catalog = world_ ? world_->scriptCatalog() : ScriptCatalog{};
  state.logs = scripts_.logs();
  state.problems = scripts_.problems();
  state.globals = scripts_.globalFields();
  state.stats = scripts_.stats();
  state.sceneEpoch = sceneEpoch_;
  state.permitted = scriptsEnabled_.load();
}

void Simulation::rebindScripts(bool keepPermission) {
  scripts_.reset();
  scripts_.setWorld(world_.get());
  world_->setScriptRuntime(&scripts_);
  scripts_.setSceneEpoch(sceneEpoch_);
  if (!keepPermission) {
    scriptsEnabled_.store(false);
  }
  scripts_.setPermitted(scriptsEnabled_.load());
  scripts_.syncCatalog();
}

void Simulation::stepSimulation(float dt) {
  ScriptStepClock clock;
  clock.tick = stepIndex_ + 1;
  clock.dt = dt;
  clock.time = simTime_;
  clock.hz = params_.physicsHz;
  clock.timeScale = params_.timeScale;
  world_->resetEmitterSpawnBudget();
  if (scriptsEnabled_.load()) {
    scripts_.beforeStep(clock);
  }
  world_->step(dt, params_.substeps);
  if (scriptsEnabled_.load()) {
    scripts_.afterEvents(clock);
  } else {
    scripts_.pruneInstances();
  }
  simTime_ += dt;
  stepIndex_ += 1;
}

EditorOpResult Simulation::applyEditorOp(const EditorOp& op) {
  EditorOpResult result;
  switch (op.kind) {
    case EditorOpKind::Destroy:
      result.ok = world_->destroyMany(op.bodyIds, op.jointIds);
      break;
    case EditorOpKind::Clone:
      result.ok = world_->cloneBodies(op.bodyIds, op.dx, op.dy, result.createdIds);
      break;
    case EditorOpKind::Transform: {
      std::vector<std::uint32_t> ids;
      std::vector<float> xs;
      std::vector<float> ys;
      std::vector<float> angles;
      for (const BodyTransformEdit& edit : op.transforms) {
        ids.push_back(edit.id);
        xs.push_back(edit.x);
        ys.push_back(edit.y);
        angles.push_back(edit.angle);
      }
      result.ok = world_->transformBodies(ids, xs, ys, angles);
      break;
    }
    case EditorOpKind::Velocity:
      result.ok = true;
      for (const BodyVelocityEdit& edit : op.velocities) {
        if (!world_->setBodyVelocity(
                edit.id,
                edit.hasVx,
                edit.vx,
                edit.hasVy,
                edit.vy,
                edit.hasOmega,
                edit.omega,
                edit.hasSpeed,
                edit.speed,
                edit.hasHeading,
                edit.heading)) {
          result.ok = false;
          break;
        }
      }
      break;
    case EditorOpKind::Kind:
      result.ok = world_->setBodiesKind(op.bodyIds, op.bodyKind);
      break;
    case EditorOpKind::Convert:
      result.ok = world_->convertBodiesShape(op.bodyIds, op.shape);
      if (!result.ok) {
        result.error = "Преобразование отклонено: итоговый размер меньше допустимого минимума или есть соединения.";
      }
      break;
    case EditorOpKind::Flip:
      result.ok = world_->flipBodies(op.bodyIds, op.horizontal);
      break;
    case EditorOpKind::CreateJoints:
      result.ok = world_->createJoints(op.joints, result.createdIds);
      break;
    case EditorOpKind::Material:
      result.ok = true;
      if (!op.figureIds.empty()) {
        for (std::uint32_t id : op.figureIds) {
          bool changed = false;
          if (!world_->setFigureMaterial(id, op.material, changed)) {
            result.ok = false;
            break;
          }
        }
      } else {
        for (std::uint32_t id : op.bodyIds) {
          bool changed = false;
          if (!world_->setBodyMaterial(id, op.material, changed)) {
            result.ok = false;
            break;
          }
        }
      }
      break;
    case EditorOpKind::Appearance:
      result.ok = true;
      if (!op.figureIds.empty()) {
        for (std::uint32_t id : op.figureIds) {
          bool changed = false;
          if (!world_->setFigureAppearance(id, op.appearance, changed)) {
            result.ok = false;
            break;
          }
        }
      } else {
        for (std::uint32_t id : op.bodyIds) {
          bool changed = false;
          if (!world_->setBodyAppearance(id, op.appearance, changed)) {
            result.ok = false;
            break;
          }
        }
      }
      break;
    case EditorOpKind::Joints:
      result.ok = true;
      for (std::uint32_t id : op.jointPatchIds) {
        bool changed = false;
        if (!world_->setJointProperties(id, op.jointPatch, changed)) {
          result.ok = false;
          break;
        }
      }
      break;
    case EditorOpKind::Circle:
      result.ok = !op.bodyIds.empty() || !op.figureIds.empty();
      result.changed = false;
      if (!op.figureIds.empty()) {
        for (std::uint32_t id : op.figureIds) {
          bool changed = false;
          if (!world_->setFigureCircle(id, op.circle, changed)) {
            result.ok = false;
            break;
          }
          result.changed = result.changed || changed;
        }
      } else {
        for (std::uint32_t id : op.bodyIds) {
          bool changed = false;
          if (!world_->setBodyCircle(id, op.circle, changed)) {
            result.ok = false;
            break;
          }
          result.changed = result.changed || changed;
        }
      }
      break;
    case EditorOpKind::Merge: {
      std::uint32_t mergedId = 0;
      result.ok = world_->mergeBodies(op.bodyIds, op.primaryId, mergedId, result.error);
      if (result.ok && mergedId != 0) {
        result.createdIds = {mergedId};
      }
      break;
    }
    case EditorOpKind::Split:
      result.ok = !op.bodyIds.empty() && world_->splitBody(op.bodyIds.front(), result.createdIds, result.error);
      break;
    case EditorOpKind::Sensor:
      result.ok = !op.figureIds.empty() || !op.bodyIds.empty();
      result.changed = false;
      if (result.ok && !op.figureIds.empty()) {
        for (std::uint32_t id : op.figureIds) {
          bool changed = false;
          if (!world_->setFigureSensor(id, op.sensor, changed)) {
            result.ok = false;
            break;
          }
          result.changed = result.changed || changed;
        }
      } else if (result.ok) {
        for (std::uint32_t id : op.bodyIds) {
          for (std::uint32_t figureId : world_->bodyFigureIds(id)) {
            bool changed = false;
            if (!world_->setFigureSensor(figureId, op.sensor, changed)) {
              result.ok = false;
              break;
            }
            result.changed = result.changed || changed;
          }
          if (!result.ok) {
            break;
          }
        }
      }
      break;
    case EditorOpKind::CollisionLayers:
      result.ok = !op.bodyIds.empty() || !op.figureIds.empty();
      result.changed = false;
      if (result.ok && !op.figureIds.empty()) {
        for (std::uint32_t id : op.figureIds) {
          if (world_->findFigure(id) == nullptr) {
            result.ok = false;
            break;
          }
        }
      } else if (result.ok) {
        for (std::uint32_t id : op.bodyIds) {
          if (world_->findStaticBody(id) == nullptr) {
            result.ok = false;
            break;
          }
        }
      }
      if (result.ok && !op.collision.hasMask && !op.collision.hasLayer) {
        result.ok = false;
      }
      if (result.ok && op.collision.hasLayer && (op.collision.layer < 1 || op.collision.layer > 16)) {
        result.ok = false;
      }
      if (result.ok && !op.figureIds.empty()) {
        for (std::uint32_t id : op.figureIds) {
          bool changed = false;
          if (!world_->setFigureCollisionLayers(id, op.collision, changed)) {
            result.ok = false;
            break;
          }
          result.changed = result.changed || changed;
        }
      } else if (result.ok) {
        for (std::uint32_t id : op.bodyIds) {
          bool changed = false;
          if (!world_->setBodyCollisionLayers(id, op.collision, changed)) {
            result.ok = false;
            break;
          }
          result.changed = result.changed || changed;
        }
      }
      break;
    case EditorOpKind::Lifetime:
      result.ok = !op.bodyIds.empty();
      result.changed = false;
      if (result.ok) {
        for (std::uint32_t id : op.bodyIds) {
          if (!world_->setBodyLifetime(id, op.lifetimeEnabled, op.lifetimeDuration, op.lifetimeRestart)) {
            result.ok = false;
            result.error = "Некорректное время жизни.";
            break;
          }
          result.changed = true;
        }
      }
      break;
    case EditorOpKind::RestartLifetime:
      result.ok = !op.bodyIds.empty();
      if (result.ok) {
        for (std::uint32_t id : op.bodyIds) {
          if (!world_->restartBodyLifetime(id)) {
            result.ok = false;
            result.error = "Не удалось перезапустить таймер.";
            break;
          }
        }
      }
      break;
    case EditorOpKind::CreateEmitter: {
      const std::uint32_t created = world_->spawnEmitter(op.emitter);
      result.ok = created != 0;
      if (result.ok) {
        result.createdIds = {created};
      } else {
        result.error = "Не удалось создать генератор.";
      }
      break;
    }
    case EditorOpKind::DestroyEmitter:
      result.ok = !op.emitterIds.empty();
      if (result.ok) {
        for (std::uint32_t id : op.emitterIds) {
          if (!world_->destroyEmitter(id)) {
            result.ok = false;
            break;
          }
        }
      }
      break;
    case EditorOpKind::EmitterTransform:
      result.ok = !op.emitterIds.empty();
      if (result.ok) {
        for (std::uint32_t id : op.emitterIds) {
          if (!world_->setEmitterTransform(id, op.emitter.x, op.emitter.y, op.emitter.angle)) {
            result.ok = false;
            break;
          }
        }
      }
      break;
    case EditorOpKind::EmitterProps:
      result.ok = !op.emitterIds.empty();
      result.changed = false;
      if (result.ok) {
        for (std::uint32_t id : op.emitterIds) {
          bool changed = false;
          if (!world_->setEmitterProperties(id, op.emitter, changed)) {
            result.ok = false;
            result.error = "Некорректные параметры генератора.";
            break;
          }
          result.changed = result.changed || changed;
        }
      }
      break;
    case EditorOpKind::EmitterTemplate:
      if (op.emitterIds.empty()) {
        result.ok = false;
        result.error = "Генератор не указан.";
      } else if (op.templateBodyId != 0) {
        result.ok = world_->setEmitterTemplateFromBody(op.emitterIds.front(), op.templateBodyId, result.error);
      } else {
        result.ok = world_->setEmitterTemplate(op.emitterIds.front(), op.emitter.templ, result.error);
      }
      break;
    case EditorOpKind::FireEmitter:
      result.ok = !op.emitterIds.empty() && world_->fireEmitterOnce(op.emitterIds.front(), result.createdIds, result.error);
      break;
  }
  return result;
}

EditorOpResult Simulation::editorOp(const EditorOp& op, std::uint32_t sceneEpoch) {
  auto request = std::make_shared<EditorOpRequest>();
  request->op = op;
  request->sceneEpoch = sceneEpoch;
  if (!running_.load()) {
    if (!epochMatches(sceneEpoch)) {
      return {};
    }
    request->result = applyEditorOp(op);
    if (request->result.ok) {
      if (op.kind == EditorOpKind::Velocity || op.kind == EditorOpKind::Transform) {
        publishSnapshot(0.0f);
        if (op.kind == EditorOpKind::Transform) {
          publishMovedJointFrames();
        }
      } else if (op.kind == EditorOpKind::Material) {
        const bool asFigure = !op.figureIds.empty();
        for (std::uint32_t id : (asFigure ? op.figureIds : op.bodyIds)) {
          publishPropertyUpdate(id, &op.material, nullptr, nullptr, nullptr, asFigure);
        }
      } else if (op.kind == EditorOpKind::Appearance) {
        const bool asFigure = !op.figureIds.empty();
        for (std::uint32_t id : (asFigure ? op.figureIds : op.bodyIds)) {
          publishPropertyUpdate(id, nullptr, &op.appearance, nullptr, nullptr, asFigure);
        }
      } else if (op.kind == EditorOpKind::Circle) {
        if (request->result.changed) {
          const bool asFigure = !op.figureIds.empty();
          for (std::uint32_t id : (asFigure ? op.figureIds : op.bodyIds)) {
            publishPropertyUpdate(id, nullptr, nullptr, &op.circle, nullptr, asFigure);
          }
        }
      } else if (op.kind == EditorOpKind::Lifetime || op.kind == EditorOpKind::RestartLifetime) {
        publishSnapshot(0.0f);
      } else if (op.kind == EditorOpKind::Sensor) {
        publishStaticScene();
      } else if (op.kind == EditorOpKind::CollisionLayers) {
        if (request->result.changed) {
          const bool asFigure = !op.figureIds.empty();
          for (std::uint32_t id : (asFigure ? op.figureIds : op.bodyIds)) {
            publishPropertyUpdate(id, nullptr, nullptr, nullptr, &op.collision, asFigure);
          }
        }
      } else if (op.kind == EditorOpKind::Joints) {
        for (std::uint32_t id : op.jointPatchIds) {
          publishJointUpdate(id);
        }
      } else {
        publishStaticScene();
      }
    }
    return request->result;
  }
  Command command;
  command.type = CommandType::EditorOp;
  command.editorRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  return request->result;
}

bool Simulation::applyScriptCatalog(const ScriptCatalog& catalog, std::string& error, std::uint32_t sceneEpoch) {
  auto request = std::make_shared<ScriptRequest>();
  request->catalog = catalog;
  request->sceneEpoch = sceneEpoch;
  if (!running_.load()) {
    if (!epochMatches(sceneEpoch)) {
      error = "Сцена изменилась.";
      return false;
    }
    return scripts_.applyCatalog(catalog, error);
  }
  Command command;
  command.type = CommandType::ApplyScripts;
  command.scriptRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  error = request->error;
  return request->ok;
}

void Simulation::setScriptsEnabled(bool enabled, std::uint32_t sceneEpoch) {
  auto request = std::make_shared<ScriptRequest>();
  request->enabled = enabled;
  request->sceneEpoch = sceneEpoch;
  if (!running_.load()) {
    if (!epochMatches(sceneEpoch)) {
      return;
    }
    scriptsEnabled_.store(enabled);
    scripts_.setPermitted(enabled);
    if (enabled) {
      scripts_.syncCatalog();
    }
    return;
  }
  Command command;
  command.type = CommandType::SetScriptsEnabled;
  command.scriptRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
}

bool Simulation::scriptsEnabled() const {
  return scriptsEnabled_.load();
}

Simulation::ScriptUiState Simulation::scriptState() const {
  auto request = std::make_shared<ScriptRequest>();
  if (!running_.load()) {
    fillScriptState(request->state);
    return request->state;
  }
  Command command;
  command.type = CommandType::QueryScripts;
  command.scriptRequest = request;
  const_cast<Simulation*>(this)->enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  return request->state;
}

bool Simulation::setScriptGlobal(const std::string& name, const std::string& value, std::string& error) {
  auto request = std::make_shared<ScriptRequest>();
  request->name = name;
  request->value = value;
  if (!running_.load()) {
    return scripts_.setGlobalField(name, value, error);
  }
  Command command;
  command.type = CommandType::SetScriptGlobal;
  command.scriptRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  error = request->error;
  return request->ok;
}

void Simulation::clearScriptLogs() {
  auto request = std::make_shared<ScriptRequest>();
  if (!running_.load()) {
    scripts_.clearLogs();
    return;
  }
  Command command;
  command.type = CommandType::ClearScriptLogs;
  command.scriptRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
}

SceneCapture Simulation::captureScene() {
  auto request = std::make_shared<SceneRequest>();
  if (!running_.load()) {
    if (world_ && world_->hasWorld()) {
      world_->captureScene(request->capture);
      request->capture.params = params_;
      lastCapture_ = request->capture;
      return request->capture;
    }
    return lastCapture_;
  }
  Command command;
  command.type = CommandType::CaptureScene;
  command.sceneRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  lastCapture_ = request->capture;
  return request->capture;
}

bool Simulation::loadScene(const SceneCapture& scene) {
  auto request = std::make_shared<SceneRequest>();
  request->capture = scene;
  if (!running_.load()) {
    return applyLoadedScene(scene, true);
  }
  Command command;
  command.type = CommandType::LoadScene;
  command.sceneRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  return request->ok;
}

void Simulation::newEmptyScene() {
  newEmptyScene(kDefaultWorldWidth, kDefaultWorldHeight, allWallsEnabled());
}

void Simulation::newEmptyScene(float width, float height, const SceneWalls& walls) {
  if (!worldSizeValid(width, height)) {
    return;
  }
  auto request = std::make_shared<SceneRequest>();
  if (!running_.load()) {
    origin_ = SceneOrigin::Empty;
    openedScene_ = {};
    openedScene_.params = params_;
    world_->destroy();
    world_->createEmpty(params_);
    world_->configureWorld(boundsFromWorldSize(width, height), walls);
    world_->loadEmptyScene();
    world_->captureScene(openedScene_);
    openedScene_.params = params_;
    publishStaticScene(true);
    resetProfiler();
    paused_.store(true);
    return;
  }
  Command command;
  command.type = CommandType::NewEmpty;
  command.x = width;
  command.y = height;
  command.walls = walls;
  command.sceneRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
}

void Simulation::loadDemoScene() {
  auto request = std::make_shared<SceneRequest>();
  if (!running_.load()) {
    origin_ = SceneOrigin::Demo;
    world_->destroy();
    world_->create(params_);
    world_->captureScene(openedScene_);
    openedScene_.params = params_;
    publishStaticScene(true);
    resetProfiler();
    return;
  }
  Command command;
  command.type = CommandType::LoadDemo;
  command.sceneRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
}

bool Simulation::epochMatches(std::uint32_t sceneEpoch) const {
  if (sceneEpoch == 0) {
    return true;
  }
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  return sceneEpoch == sceneEpoch_;
}

void Simulation::pointerDown(float x, float y, std::uint32_t sceneEpoch) {
  if (!epochMatches(sceneEpoch)) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(pointerMutex_);
    pointerX_ = x;
    pointerY_ = y;
    pointerDirty_ = true;
  }
  Command command;
  command.type = CommandType::PointerDown;
  command.x = x;
  command.y = y;
  command.sceneEpoch = sceneEpoch;
  enqueue(std::move(command));
}

void Simulation::pointerMove(float x, float y, std::uint32_t sceneEpoch) {
  if (!epochMatches(sceneEpoch)) {
    return;
  }
  std::lock_guard<std::mutex> lock(pointerMutex_);
  pointerX_ = x;
  pointerY_ = y;
  pointerDirty_ = true;
  wakeFlag_.store(true);
  notifySimulation();
}

void Simulation::pointerUp(std::uint32_t sceneEpoch) {
  if (!epochMatches(sceneEpoch)) {
    return;
  }
  Command command;
  command.type = CommandType::PointerUp;
  command.sceneEpoch = sceneEpoch;
  enqueue(std::move(command));
}

void Simulation::cancelDrag(std::uint32_t sceneEpoch) {
  if (!epochMatches(sceneEpoch)) {
    return;
  }
  Command command;
  command.type = CommandType::CancelDrag;
  command.sceneEpoch = sceneEpoch;
  enqueue(std::move(command));
}

std::uint32_t Simulation::spawnBody(const SceneBodyRecord& record, std::uint32_t sceneEpoch) {
  auto request = std::make_shared<BodyEditRequest>();
  request->record = record;
  request->sceneEpoch = sceneEpoch;
  if (!running_.load()) {
    if (!epochMatches(sceneEpoch)) {
      return 0;
    }
    const std::uint32_t id = world_->spawnBody(record);
    if (id != 0) {
      publishStaticScene();
    }
    return id;
  }
  Command command;
  command.type = CommandType::SpawnBody;
  command.bodyRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  return request->ok ? request->bodyId : 0;
}

bool Simulation::destroyBody(std::uint32_t id, std::uint32_t sceneEpoch) {
  auto request = std::make_shared<BodyEditRequest>();
  request->bodyId = id;
  request->sceneEpoch = sceneEpoch;
  if (!running_.load()) {
    if (!epochMatches(sceneEpoch)) {
      return false;
    }
    const bool ok = world_->destroyBody(id);
    if (ok) {
      publishStaticScene();
    }
    return ok;
  }
  Command command;
  command.type = CommandType::DestroyBody;
  command.bodyRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  return request->ok;
}

bool Simulation::setBodyTransform(std::uint32_t id, float x, float y, float angle, std::uint32_t sceneEpoch) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(angle) || !epochMatches(sceneEpoch)) {
    return false;
  }
  if (!running_.load()) {
    const bool ok = world_->setBodyTransform(id, x, y, angle);
    if (ok) {
      publishSnapshot(0.0f);
      publishMovedJointFrames();
    }
    return ok;
  }
  Command command;
  command.type = CommandType::SetBodyTransform;
  command.bodyId = id;
  command.x = x;
  command.y = y;
  command.angle = angle;
  command.sceneEpoch = sceneEpoch;
  enqueue(std::move(command));
  return true;
}

bool Simulation::setBodyKind(std::uint32_t id, BodyKind kind, std::uint32_t sceneEpoch) {
  auto request = std::make_shared<BodyEditRequest>();
  request->bodyId = id;
  request->kind = kind;
  request->sceneEpoch = sceneEpoch;
  if (!running_.load()) {
    if (!epochMatches(sceneEpoch)) {
      return false;
    }
    const bool ok = world_->setBodyKind(id, kind);
    if (ok) {
      publishStaticScene();
    }
    return ok;
  }
  Command command;
  command.type = CommandType::SetBodyKind;
  command.bodyRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  return request->ok;
}

bool Simulation::setBodyCircle(std::uint32_t id, const CirclePatch& patch, std::uint32_t sceneEpoch) {
  if ((!patch.hasRadius && !patch.hasLimitRotation) || !epochMatches(sceneEpoch)) {
    return false;
  }
  if (!running_.load()) {
    bool changed = false;
    const bool ok = world_->setBodyCircle(id, patch, changed);
    if (ok && changed) {
      publishPropertyUpdate(id, nullptr, nullptr, &patch);
    }
    return ok;
  }
  Command command;
  command.type = CommandType::SetBodyCircle;
  command.bodyId = id;
  command.circle = patch;
  command.sceneEpoch = sceneEpoch;
  enqueue(std::move(command));
  return true;
}

bool Simulation::setBodyMaterial(std::uint32_t id, const MaterialPatch& patch, std::uint32_t sceneEpoch) {
  if ((!patch.hasDensity && !patch.hasFriction && !patch.hasRestitution) || !epochMatches(sceneEpoch)) {
    return false;
  }
  if (!running_.load()) {
    bool changed = false;
    const bool ok = world_->setBodyMaterial(id, patch, changed);
    if (ok && changed) {
      publishPropertyUpdate(id, &patch, nullptr);
    }
    return ok;
  }
  Command command;
  command.type = CommandType::SetBodyMaterial;
  command.bodyId = id;
  command.material = patch;
  command.sceneEpoch = sceneEpoch;
  enqueue(std::move(command));
  return true;
}

std::uint32_t Simulation::createJoint(const JointCreateDesc& desc, std::uint32_t sceneEpoch) {
  auto request = std::make_shared<JointEditRequest>();
  request->create = desc;
  request->sceneEpoch = sceneEpoch;
  if (!running_.load()) {
    if (!epochMatches(sceneEpoch)) {
      return 0;
    }
    const std::uint32_t id = world_->createJoint(desc);
    if (id != 0) {
      publishStaticScene();
    }
    return id;
  }
  Command command;
  command.type = CommandType::CreateJoint;
  command.jointRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  return request->ok ? request->jointId : 0;
}

bool Simulation::destroyJoint(std::uint32_t id, std::uint32_t sceneEpoch) {
  auto request = std::make_shared<JointEditRequest>();
  request->jointId = id;
  request->sceneEpoch = sceneEpoch;
  if (!running_.load()) {
    if (!epochMatches(sceneEpoch)) {
      return false;
    }
    const bool ok = world_->destroyJoint(id);
    if (ok) {
      publishStaticScene();
    }
    return ok;
  }
  Command command;
  command.type = CommandType::DestroyJoint;
  command.jointRequest = request;
  enqueue(std::move(command));
  std::unique_lock<std::mutex> lock(request->mutex);
  request->cv.wait(lock, [&]() { return request->done; });
  return request->ok;
}

bool Simulation::setBodyCollisionLayers(std::uint32_t id, const CollisionPatch& patch, std::uint32_t sceneEpoch) {
  if ((!patch.hasMask && !patch.hasLayer) || !epochMatches(sceneEpoch)) {
    return false;
  }
  if (!running_.load()) {
    bool changed = false;
    const bool ok = world_->setBodyCollisionLayers(id, patch, changed);
    if (ok && changed) {
      publishPropertyUpdate(id, nullptr, nullptr, nullptr, &patch);
    }
    return ok;
  }
  EditorOp op;
  op.kind = EditorOpKind::CollisionLayers;
  op.bodyIds = {id};
  op.collision = patch;
  return editorOp(op, sceneEpoch).ok;
}

bool Simulation::setJointWorldAnchor(std::uint32_t id, bool first, float worldX, float worldY, std::uint32_t sceneEpoch) {
  if (!epochMatches(sceneEpoch) || !std::isfinite(worldX) || !std::isfinite(worldY)) {
    return false;
  }
  if (!running_.load()) {
    bool changed = false;
    const bool ok = world_->setJointWorldAnchor(id, first, worldX, worldY, changed);
    if (ok && changed) {
      publishJointUpdate(id);
    }
    return ok;
  }
  Command command;
  command.type = CommandType::SetJointWorldAnchor;
  command.jointId = id;
  command.jointAnchorFirst = first;
  command.x = worldX;
  command.y = worldY;
  command.sceneEpoch = sceneEpoch;
  enqueue(std::move(command));
  return true;
}

bool Simulation::setJointProperties(std::uint32_t id, const JointPatch& patch, std::uint32_t sceneEpoch) {
  if (!epochMatches(sceneEpoch)) {
    return false;
  }
  if (!running_.load()) {
    bool changed = false;
    const bool ok = world_->setJointProperties(id, patch, changed);
    if (ok && changed) {
      publishJointUpdate(id);
    }
    return ok;
  }
  Command command;
  command.type = CommandType::SetJointProperties;
  command.jointId = id;
  command.jointPatch = patch;
  command.sceneEpoch = sceneEpoch;
  enqueue(std::move(command));
  return true;
}

bool Simulation::jointProperties(std::uint32_t id, JointRecord& out) const {
  const SceneCapture capture = const_cast<Simulation*>(this)->captureScene();
  for (const JointRecord& joint : capture.joints) {
    if (joint.id == id) {
      out = joint;
      return true;
    }
  }
  return false;
}

bool Simulation::setBodyAppearance(std::uint32_t id, const AppearancePatch& patch, std::uint32_t sceneEpoch) {
  if ((!patch.hasColor && !patch.hasShowBorder && !patch.hasText) || !epochMatches(sceneEpoch)) {
    return false;
  }
  if (!running_.load()) {
    bool changed = false;
    const bool ok = world_->setBodyAppearance(id, patch, changed);
    if (ok && changed) {
      publishPropertyUpdate(id, nullptr, &patch);
    }
    return ok;
  }
  Command command;
  command.type = CommandType::SetBodyAppearance;
  command.bodyId = id;
  command.appearance = patch;
  command.sceneEpoch = sceneEpoch;
  enqueue(std::move(command));
  return true;
}

void Simulation::startVisualSuite(const std::string& suiteName, const std::string& outputRoot) {
  Command command;
  command.type = CommandType::StartVisual;
  command.text = suiteName;
  command.extra = outputRoot;
  enqueue(std::move(command));
}

Snapshot Simulation::copySnapshot() const {
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  return latestSnapshot_;
}

std::vector<std::uint8_t> Simulation::copySnapshotBytes() const {
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  return latestSnapshotBytes_;
}

std::vector<std::uint8_t> Simulation::copyStaticBytes() const {
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  return latestStaticBytes_;
}

std::uint32_t Simulation::staticGeneration() const {
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  return staticGeneration_;
}

std::uint32_t Simulation::sceneEpoch() const {
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  return sceneEpoch_;
}

Simulation::FrameCopy Simulation::copyFrame(
    std::uint32_t knownGeneration,
    std::uint32_t knownPropertyRevision,
    std::uint64_t knownSequence) const {
  const auto started = Clock::now();
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  FrameCopy frame;
  frame.sceneEpoch = sceneEpoch_;
  frame.snapshotSequence = latestSnapshot_.header.sequence;
  const SnapshotHeader* header =
      latestSnapshotBytes_.size() >= sizeof(SnapshotHeader) ? reinterpret_cast<const SnapshotHeader*>(latestSnapshotBytes_.data())
                                                            : nullptr;
  const std::uint32_t snapshotGeneration = header ? header->staticGeneration : staticGeneration_;
  frame.propertyRevision = propertyRevision_;
  if (knownSequence != 0 && frame.snapshotSequence == knownSequence) {
    frame.hasSnapshot = false;
  } else {
    frame.snapshotBytes = latestSnapshotBytes_;
  }
  if (snapshotGeneration != knownGeneration && latestStaticBytes_.size() >= sizeof(StaticHeader)) {
    const auto* staticHeader = reinterpret_cast<const StaticHeader*>(latestStaticBytes_.data());
    if (staticHeader->generation == snapshotGeneration) {
      frame.staticBytes = latestStaticBytes_;
      frame.hasStatic = true;
    }
  }
  if (propertyRevision_ != knownPropertyRevision) {
    frame.propertyUpdates.reserve(propertyUpdates_.size());
    for (const auto& entry : propertyUpdates_) {
      frame.propertyUpdates.push_back(entry.second);
    }
    frame.jointUpdates.reserve(jointUpdates_.size());
    for (const auto& entry : jointUpdates_) {
      frame.jointUpdates.push_back(entry.second);
    }
  }
  frame.eventSequence = eventSequence_;
  frame.eventOverflow = eventOverflow_;
  frame.events = latestEvents_;
  frame.sensors = latestSensors_;
  frame.lifetimes = latestLifetimes_;
  frame.emitters = latestEmitters_;
  frameCopies_ += 1;
  frameCopyMs_ += secondsSince(started, Clock::now()) * 1000.0;
  return frame;
}

std::string Simulation::visualStatusJson() const {
  std::lock_guard<std::mutex> lock(visualMutex_);
  return visualStatusJson_;
}

void Simulation::setVisualStatus(const std::string& json) {
  std::lock_guard<std::mutex> lock(visualMutex_);
  visualStatusJson_ = json;
}

void Simulation::resetProfiler() {
  simTime_ = 0.0;
  stepIndex_ = 0;
  droppedSteps_ = 0;
  droppedStepsInterval_ = 0;
  droppedInWindow_ = 0;
  backlogSteps_ = 0;
  achievedHz_ = 0.0f;
  achievedSpeed_ = 0.0f;
  lagMs_ = 0.0f;
  clockPrime_ = true;
}

void Simulation::publishStaticScene(bool replaceScene) {
  world_->refreshStaticMaterials();
  const std::vector<BodyStaticDesc> bodies = world_->staticBodies();
  const std::vector<FigureStaticDesc> figures = world_->staticFigures();
  if (replaceScene) {
    world_->pointerUp();
    std::lock_guard<std::mutex> lock(pointerMutex_);
    pointerDirty_ = false;
  }
  Snapshot snapshot = buildSnapshot(0.0f);
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  if (replaceScene) {
    sceneEpoch_ += 1;
  }
  staticGeneration_ += 1;
  latestStaticBytes_ = encodeStaticScene(staticGeneration_, figures, bodies, world_->joints(), world_->emitters());
  propertyUpdates_.clear();
  jointUpdates_.clear();
  propertyRevision_ += 1;
  snapshot.header.sequence = latestSnapshot_.header.sequence + 1;
  snapshot.header.staticGeneration = staticGeneration_;
  latestSnapshot_ = std::move(snapshot);
  latestSnapshotBytes_ = encodeSnapshot(latestSnapshot_);
  eventSequence_ = world_->eventSequence();
  eventOverflow_ = world_->eventOverflow();
  latestEvents_ = world_->recentEvents();
  world_->copySensorRuntime(latestSensors_);
  world_->copyLifetimeRuntime(latestLifetimes_);
  world_->copyEmitterRuntime(latestEmitters_);
  snapshotDirty_ = false;
  topologyPending_ = false;
  lastTopologyPublish_ = std::chrono::steady_clock::now();
}

void Simulation::publishMovedJointFrames() {
  for (std::uint32_t id : world_->lastJointFrameUpdates()) {
    publishJointUpdate(id);
  }
}

void Simulation::publishPropertyUpdate(std::uint32_t id, const MaterialPatch* material, const AppearancePatch* appearance,
                                       const CirclePatch* circle, const CollisionPatch* collision, bool asFigure) {
  if (!asFigure) {
    if (world_->findStaticBody(id) != nullptr) {
      for (std::uint32_t figureId : world_->bodyFigureIds(id)) {
        publishPropertyUpdate(figureId, material, appearance, circle, collision, true);
      }
      return;
    }
  }
  const FigureStaticDesc* figure = world_->findFigure(id);
  if (!figure) {
    return;
  }
  const BodyStaticDesc bodyView{
      figure->id,
      figure->shape,
      BodyKind::Dynamic,
      false,
      figure->color,
      figure->radius,
      figure->halfWidth,
      figure->halfHeight,
      figure->vertices,
      figure->showBorder,
      figure->text,
      figure->density,
      figure->friction,
      figure->restitution,
      figure->limitRotation,
      figure->collisionLayers,
  };
  const BodyStaticDesc* body = &bodyView;
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  BodyPropertyUpdate& update = propertyUpdates_[id];
  update.id = id;
  if (material) {
    if (material->hasDensity) {
      update.material.hasDensity = true;
      update.material.density = body->density;
    }
    if (material->hasFriction) {
      update.material.hasFriction = true;
      update.material.friction = body->friction;
    }
    if (material->hasRestitution) {
      update.material.hasRestitution = true;
      update.material.restitution = body->restitution;
    }
  }
  if (appearance) {
    if (appearance->hasColor) {
      update.appearance.hasColor = true;
      update.appearance.color = body->color;
    }
    if (appearance->hasShowBorder) {
      update.appearance.hasShowBorder = true;
      update.appearance.showBorder = body->showBorder;
    }
    if (appearance->hasText) {
      update.appearance.hasText = true;
      update.appearance.text = body->text;
    }
  }
  if (circle) {
    if (circle->hasRadius) {
      update.circle.hasRadius = true;
      update.circle.radius = body->radius;
    }
    if (circle->hasLimitRotation) {
      update.circle.hasLimitRotation = true;
      update.circle.limitRotation = body->limitRotation;
    }
  }
  if (collision) {
    update.hasCollisionLayers = true;
    update.collisionLayers = body->collisionLayers;
  }
  propertyRevision_ += 1;
}

void Simulation::publishJointUpdate(std::uint32_t id) {
  const JointRecord* joint = world_->findJoint(id);
  if (!joint) {
    return;
  }
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  jointUpdates_[id] = *joint;
  propertyRevision_ += 1;
}

void Simulation::recreateWorld(bool restoreLive) {
  SceneCapture live;
  if (restoreLive) {
    world_->captureScene(live);
    live.params = params_;
  }
  world_->destroy();
  world_->createEmpty(params_);
  if (restoreLive) {
    world_->loadScene(live);
  } else if (origin_ == SceneOrigin::Demo) {
    world_->rebuildDemoScene();
    world_->captureScene(openedScene_);
    openedScene_.params = params_;
  } else if (origin_ == SceneOrigin::Empty) {
    world_->configureWorld(openedScene_.bounds, openedScene_.walls);
    world_->loadEmptyScene();
  } else {
    world_->loadScene(openedScene_);
  }
  publishStaticScene(true);
  rebindScripts(restoreLive);
  resetProfiler();
}

bool Simulation::loadedParamsValid(const SimulationParams& params) const {
  return std::isfinite(params.physicsHz) && params.physicsHz >= 30.0f && params.physicsHz <= 1000.0f &&
         std::isfinite(params.timeScale) && params.timeScale >= 0.0f && params.timeScale <= 4.0f && params.substeps >= 1 &&
         params.substeps <= 16 && std::isfinite(params.gravity) && params.gravity >= 0.0f && params.gravity <= 40.0f &&
         params.workerCount >= 0;
}

bool Simulation::applyLoadedScene(const SceneCapture& scene, bool asOpened) {
  if (!loadedParamsValid(scene.params)) {
    return false;
  }
  auto prepared = std::make_unique<PhysicsWorld>();
  prepared->createEmpty(scene.params);
  prepared->setGravity(scene.params.gravity);
  prepared->setCcd(scene.params.ccd);
  prepared->setSleeping(scene.params.sleeping);
  if (!prepared->loadScene(scene)) {
    prepared->destroy();
    return false;
  }

  params_ = scene.params;
  world_->destroy();
  world_ = std::move(prepared);
  if (asOpened) {
    origin_ = SceneOrigin::Document;
    openedScene_ = scene;
    openedScene_.params = params_;
  }
  publishStaticScene(true);
  rebindScripts(false);
  resetProfiler();
  paused_.store(true);
  return true;
}

void Simulation::applyParams(const SimulationParams& params, bool rebuildWorld) {
  const SimulationParams next = sanitized(params);
  const bool workersChanged =
      resolveWorkerCount(params_.workerAuto, params_.workerCount) != resolveWorkerCount(next.workerAuto, next.workerCount);
  params_ = next;
  if (rebuildWorld || workersChanged) {
    recreateWorld(true);
    return;
  }
  world_->setGravity(params_.gravity);
  world_->setCcd(params_.ccd);
  world_->setSleeping(params_.sleeping);
}

bool Simulation::visualActive() const {
  return visual_ && visual_->active;
}

void Simulation::beginVisualSuite(const std::string& suiteName, const std::string& outputRoot) {
  visual_->suiteName = suiteName.empty() ? "quick" : suiteName;
  visual_->outputRoot = outputRoot.empty() ? "benchmark-results" : outputRoot;
  visual_->configs = visualConfigsFor(visual_->suiteName);
  visual_->index = 0;
  visual_->tests.clear();
  visual_->active = true;
  visual_->scenario.reset();
  paused_.store(false);
  if (visual_->configs.empty()) {
    finishVisualSuite();
    return;
  }

  const ScenarioConfig& config = visual_->configs.front();
  SimulationParams params = params_;
  params.physicsHz = config.physicsHz;
  params.substeps = config.substeps;
  params.workerAuto = config.workerAuto;
  params.workerCount = config.workerCount;
  params.ccd = config.ccd;
  params.sleeping = config.sleeping;
  params.seed = config.seed;
  params.gravity = (config.name.rfind("conservation", 0) == 0) ? 0.0f : kDefaultGravity;
  params_ = sanitized(params);
  world_->destroy();
  world_->createEmpty(params_);
  visual_->scenario = createScenario(config.name);
  if (visual_->scenario) {
    visual_->scenario->setup(*world_, config);
  }
  publishStaticScene(true);
  resetProfiler();
  visual_->step = 0;
  visual_->totalSteps = std::max(1, config.warmupSteps + std::max(1, config.measureSteps));
  std::ostringstream status;
  status << "{\"active\":true,\"finished\":false,\"suite\":\"" << jsonEscape(visual_->suiteName) << "\",\"scenario\":\""
         << jsonEscape(config.name) << "\",\"index\":1,\"count\":" << visual_->configs.size() << ",\"step\":0,\"totalSteps\":"
         << visual_->totalSteps << "}";
  setVisualStatus(status.str());
}

void Simulation::advanceVisual(float dt) {
  if (!visualActive() || visual_->index >= visual_->configs.size()) {
    return;
  }
  const ScenarioConfig& config = visual_->configs[visual_->index];
  if (visual_->scenario) {
    visual_->scenario->beforeStep(*world_, visual_->step, dt);
  }
  world_->step(dt, config.substeps);
  if (visual_->scenario) {
    visual_->scenario->afterStep(*world_, visual_->step, dt);
  }
  simTime_ += dt;
  stepIndex_ += 1;
  visual_->step += 1;

  if (visual_->step < visual_->totalSteps) {
    return;
  }

  TestResult test;
  test.config = config;
  test.scenario = config.name;
  RepeatMetrics metrics;
  metrics.dynamicBodies = world_->dynamicBodyCount();
  metrics.awakeBodies = world_->awakeCount();
  metrics.contacts = world_->contactCount();
  metrics.workerCount = world_->workerCount();
  metrics.box2dBytes = world_->box2dBytes();
  if (visual_->scenario) {
    metrics.correctness = visual_->scenario->evaluate(*world_, config);
  }
  test.repeats.push_back(metrics);
  test.aggregated = metrics;
  test.correctnessPassed = metrics.correctness.passed;
  visual_->tests.push_back(test);

  visual_->index += 1;
  visual_->scenario.reset();
  if (visual_->index >= visual_->configs.size()) {
    finishVisualSuite();
    return;
  }

  const ScenarioConfig& next = visual_->configs[visual_->index];
  SimulationParams params = params_;
  params.physicsHz = next.physicsHz;
  params.substeps = next.substeps;
  params.workerAuto = next.workerAuto;
  params.workerCount = next.workerCount;
  params.ccd = next.ccd;
  params.sleeping = next.sleeping;
  params.seed = next.seed;
  params.gravity = (next.name.rfind("conservation", 0) == 0) ? 0.0f : kDefaultGravity;
  params_ = sanitized(params);
  world_->destroy();
  world_->createEmpty(params_);
  visual_->scenario = createScenario(next.name);
  if (visual_->scenario) {
    visual_->scenario->setup(*world_, next);
  }
  publishStaticScene(true);
  resetProfiler();
  visual_->step = 0;
  visual_->totalSteps = std::max(1, next.warmupSteps + std::max(1, next.measureSteps));
  std::ostringstream status;
  status << "{\"active\":true,\"finished\":false,\"suite\":\"" << jsonEscape(visual_->suiteName) << "\",\"scenario\":\""
         << jsonEscape(next.name) << "\",\"index\":" << (visual_->index + 1) << ",\"count\":" << visual_->configs.size()
         << ",\"step\":0,\"totalSteps\":" << visual_->totalSteps << "}";
  setVisualStatus(status.str());
}

void Simulation::finishVisualSuite() {
  SuiteResult suite;
  suite.suiteName = visual_->suiteName + "-visual";
  suite.tests = visual_->tests;
  suite.correctnessPassed = true;
  for (const TestResult& test : suite.tests) {
    if (!test.correctnessPassed) {
      suite.correctnessPassed = false;
    }
  }
  visual_->outputDir = makeRunDir(visual_->outputRoot, suite.suiteName);
  writeSuiteArtifacts(suite, visual_->outputDir);
  visual_->active = false;
  visual_->scenario.reset();
  origin_ = SceneOrigin::Demo;
  recreateWorld(false);
  std::ostringstream status;
  status << "{\"active\":false,\"finished\":true,\"correctness\":" << (suite.correctnessPassed ? "true" : "false")
         << ",\"outputDir\":\"" << jsonEscape(visual_->outputDir) << "\",\"tests\":" << suite.tests.size() << "}";
  setVisualStatus(status.str());
}

void Simulation::processCommands() {
  std::vector<Command> local;
  {
    std::lock_guard<std::mutex> lock(commandMutex_);
    local.swap(commands_);
  }

  for (const Command& command : local) {
    {
      std::lock_guard<std::mutex> lock(commandMutex_);
      commandsExecuted_ += 1;
    }
    switch (command.type) {
      case CommandType::Pause:
        paused_.store(true);
        snapshotDirty_ = true;
        break;
      case CommandType::Resume:
        paused_.store(false);
        clockPrime_ = true;
        snapshotDirty_ = true;
        break;
      case CommandType::SingleStep:
        singleStep_.store(true);
        break;
      case CommandType::Reset:
        if (visualActive()) {
          break;
        }
        if (origin_ == SceneOrigin::Demo) {
          world_->rebuildDemoScene();
        } else if (origin_ == SceneOrigin::Empty) {
          world_->configureWorld(openedScene_.bounds, openedScene_.walls);
          world_->loadEmptyScene();
        } else {
          world_->loadScene(openedScene_);
        }
        publishStaticScene(true);
        rebindScripts(false);
        resetProfiler();
        break;
      case CommandType::CaptureScene:
        if (command.sceneRequest) {
          world_->captureScene(command.sceneRequest->capture);
          command.sceneRequest->capture.params = params_;
        }
        finishSceneRequest(command.sceneRequest, true);
        break;
      case CommandType::LoadScene: {
        if (visualActive() || !command.sceneRequest) {
          finishSceneRequest(command.sceneRequest, false);
          break;
        }
        const bool loaded = applyLoadedScene(command.sceneRequest->capture, true);
        finishSceneRequest(command.sceneRequest, loaded);
        break;
      }
      case CommandType::NewEmpty:
        if (!visualActive()) {
          origin_ = SceneOrigin::Empty;
          openedScene_ = {};
          openedScene_.params = params_;
          world_->destroy();
          world_->createEmpty(params_);
          world_->configureWorld(boundsFromWorldSize(command.x, command.y), command.walls);
          world_->loadEmptyScene();
          world_->captureScene(openedScene_);
          openedScene_.params = params_;
          publishStaticScene(true);
          rebindScripts(false);
          resetProfiler();
          paused_.store(true);
        }
        finishSceneRequest(command.sceneRequest, !visualActive());
        break;
      case CommandType::LoadDemo:
        if (!visualActive()) {
          origin_ = SceneOrigin::Demo;
          world_->destroy();
          world_->createEmpty(params_);
          world_->rebuildDemoScene();
          world_->captureScene(openedScene_);
          openedScene_.params = params_;
          publishStaticScene(true);
          rebindScripts(false);
          resetProfiler();
        }
        finishSceneRequest(command.sceneRequest, !visualActive());
        break;
      case CommandType::SetParams:
        if (!visualActive()) {
          applyParams(command.params, false);
          snapshotDirty_ = true;
        }
        break;
      case CommandType::PointerDown:
        if (!visualActive() && epochMatches(command.sceneEpoch)) {
          world_->pointerDown(command.x, command.y);
          snapshotDirty_ = true;
        }
        break;
      case CommandType::PointerUp:
      case CommandType::CancelDrag:
        if (epochMatches(command.sceneEpoch)) {
          world_->pointerUp();
          snapshotDirty_ = true;
        }
        break;
      case CommandType::StartVisual:
        beginVisualSuite(command.text, command.extra);
        break;
      case CommandType::SpawnBody:
        if (visualActive() || !command.bodyRequest || !epochMatches(command.bodyRequest->sceneEpoch)) {
          finishBodyRequest(command.bodyRequest, false);
          break;
        }
        {
          const std::uint32_t id = world_->spawnBody(command.bodyRequest->record);
          if (id != 0) {
            publishStaticScene();
          }
          finishBodyRequest(command.bodyRequest, id != 0, id);
        }
        break;
      case CommandType::DestroyBody:
        if (visualActive() || !command.bodyRequest || !epochMatches(command.bodyRequest->sceneEpoch)) {
          finishBodyRequest(command.bodyRequest, false);
          break;
        }
        {
          const bool ok = world_->destroyBody(command.bodyRequest->bodyId);
          if (ok) {
            publishStaticScene();
          }
          finishBodyRequest(command.bodyRequest, ok, command.bodyRequest->bodyId);
        }
        break;
      case CommandType::SetBodyTransform:
        if (!visualActive() && epochMatches(command.sceneEpoch)) {
          world_->setBodyTransform(command.bodyId, command.x, command.y, command.angle);
          snapshotDirty_ = true;
          publishMovedJointFrames();
        }
        break;
      case CommandType::SetBodyKind:
        if (visualActive() || !command.bodyRequest || !epochMatches(command.bodyRequest->sceneEpoch)) {
          finishBodyRequest(command.bodyRequest, false);
          break;
        }
        {
          const bool ok = world_->setBodyKind(command.bodyRequest->bodyId, command.bodyRequest->kind);
          if (ok) {
            publishStaticScene();
          }
          finishBodyRequest(command.bodyRequest, ok, command.bodyRequest->bodyId);
        }
        break;
      case CommandType::SetBodyMaterial:
        if (!visualActive() && epochMatches(command.sceneEpoch)) {
          bool changed = false;
          if (world_->setBodyMaterial(command.bodyId, command.material, changed) && changed) {
            publishPropertyUpdate(command.bodyId, &command.material, nullptr);
          }
        }
        break;
      case CommandType::SetBodyCircle:
        if (!visualActive() && epochMatches(command.sceneEpoch)) {
          bool changed = false;
          if (world_->setBodyCircle(command.bodyId, command.circle, changed) && changed) {
            publishPropertyUpdate(command.bodyId, nullptr, nullptr, &command.circle);
          }
        }
        break;
      case CommandType::SetBodyAppearance:
        if (!visualActive() && epochMatches(command.sceneEpoch)) {
          bool changed = false;
          if (world_->setBodyAppearance(command.bodyId, command.appearance, changed) && changed) {
            publishPropertyUpdate(command.bodyId, nullptr, &command.appearance);
          }
        }
        break;
      case CommandType::CreateJoint:
        if (visualActive() || !command.jointRequest || !epochMatches(command.jointRequest->sceneEpoch)) {
          finishJointRequest(command.jointRequest, false);
          break;
        }
        {
          const std::uint32_t id = world_->createJoint(command.jointRequest->create);
          if (id != 0) {
            publishStaticScene();
          }
          finishJointRequest(command.jointRequest, id != 0, id);
        }
        break;
      case CommandType::DestroyJoint:
        if (visualActive() || !command.jointRequest || !epochMatches(command.jointRequest->sceneEpoch)) {
          finishJointRequest(command.jointRequest, false);
          break;
        }
        {
          const bool ok = world_->destroyJoint(command.jointRequest->jointId);
          if (ok) {
            publishStaticScene();
          }
          finishJointRequest(command.jointRequest, ok, command.jointRequest->jointId);
        }
        break;
      case CommandType::SetJointProperties:
        if (!visualActive() && epochMatches(command.sceneEpoch)) {
          bool changed = false;
          if (world_->setJointProperties(command.jointId, command.jointPatch, changed) && changed) {
            publishJointUpdate(command.jointId);
          }
        }
        break;
      case CommandType::SetJointWorldAnchor:
        if (!visualActive() && epochMatches(command.sceneEpoch)) {
          bool changed = false;
          if (world_->setJointWorldAnchor(command.jointId, command.jointAnchorFirst, command.x, command.y, changed) && changed) {
            publishJointUpdate(command.jointId);
          }
        }
        break;
      case CommandType::EditorOp:
        if (visualActive() || !command.editorRequest || !epochMatches(command.editorRequest->sceneEpoch)) {
          finishEditorRequest(command.editorRequest, false);
          break;
        }
        {
          command.editorRequest->result = applyEditorOp(command.editorRequest->op);
          if (command.editorRequest->result.ok) {
            if (command.editorRequest->op.kind == EditorOpKind::Velocity || command.editorRequest->op.kind == EditorOpKind::Transform) {
              publishSnapshot(0.0f);
              if (command.editorRequest->op.kind == EditorOpKind::Transform) {
                publishMovedJointFrames();
              }
            } else if (command.editorRequest->op.kind == EditorOpKind::Joints) {
              for (std::uint32_t id : command.editorRequest->op.jointPatchIds) {
                publishJointUpdate(id);
              }
            } else if (command.editorRequest->op.kind == EditorOpKind::Material) {
              const bool asFigure = !command.editorRequest->op.figureIds.empty();
              const auto& ids = asFigure ? command.editorRequest->op.figureIds : command.editorRequest->op.bodyIds;
              for (std::uint32_t id : ids) {
                publishPropertyUpdate(id, &command.editorRequest->op.material, nullptr, nullptr, nullptr, asFigure);
              }
            } else if (command.editorRequest->op.kind == EditorOpKind::Appearance) {
              const bool asFigure = !command.editorRequest->op.figureIds.empty();
              const auto& ids = asFigure ? command.editorRequest->op.figureIds : command.editorRequest->op.bodyIds;
              for (std::uint32_t id : ids) {
                publishPropertyUpdate(id, nullptr, &command.editorRequest->op.appearance, nullptr, nullptr, asFigure);
              }
            } else if (command.editorRequest->op.kind == EditorOpKind::Circle) {
              if (command.editorRequest->result.changed) {
                const bool asFigure = !command.editorRequest->op.figureIds.empty();
                const auto& ids = asFigure ? command.editorRequest->op.figureIds : command.editorRequest->op.bodyIds;
                for (std::uint32_t id : ids) {
                  publishPropertyUpdate(id, nullptr, nullptr, &command.editorRequest->op.circle, nullptr, asFigure);
                }
              }
            } else if (command.editorRequest->op.kind == EditorOpKind::Sensor) {
              publishStaticScene();
            } else if (command.editorRequest->op.kind == EditorOpKind::CollisionLayers) {
              if (command.editorRequest->result.changed) {
                const bool asFigure = !command.editorRequest->op.figureIds.empty();
                const auto& ids = asFigure ? command.editorRequest->op.figureIds : command.editorRequest->op.bodyIds;
                for (std::uint32_t id : ids) {
                  publishPropertyUpdate(id, nullptr, nullptr, nullptr, &command.editorRequest->op.collision, asFigure);
                }
              }
            } else {
              publishStaticScene();
            }
          }
          finishEditorRequest(command.editorRequest, command.editorRequest->result.ok);
        }
        break;
      case CommandType::ApplyScripts:
        if (visualActive() || !command.scriptRequest || !epochMatches(command.scriptRequest->sceneEpoch)) {
          if (command.scriptRequest) {
            command.scriptRequest->ok = false;
            command.scriptRequest->error = "Сцена изменилась.";
          }
          finishScriptRequest(command.scriptRequest, false);
          break;
        }
        command.scriptRequest->ok = scripts_.applyCatalog(command.scriptRequest->catalog, command.scriptRequest->error);
        finishScriptRequest(command.scriptRequest, command.scriptRequest->ok);
        break;
      case CommandType::SetScriptsEnabled:
        if (visualActive() || !command.scriptRequest || !epochMatches(command.scriptRequest->sceneEpoch)) {
          finishScriptRequest(command.scriptRequest, false);
          break;
        }
        scriptsEnabled_.store(command.scriptRequest->enabled);
        scripts_.setPermitted(command.scriptRequest->enabled);
        if (command.scriptRequest->enabled) {
          scripts_.syncCatalog();
        }
        finishScriptRequest(command.scriptRequest, true);
        break;
      case CommandType::QueryScripts:
        if (command.scriptRequest) {
          fillScriptState(command.scriptRequest->state);
        }
        finishScriptRequest(command.scriptRequest, true);
        break;
      case CommandType::SetScriptGlobal:
        if (!command.scriptRequest) {
          break;
        }
        command.scriptRequest->ok = scripts_.setGlobalField(command.scriptRequest->name, command.scriptRequest->value,
                                                            command.scriptRequest->error);
        finishScriptRequest(command.scriptRequest, command.scriptRequest->ok);
        break;
      case CommandType::ClearScriptLogs:
        scripts_.clearLogs();
        finishScriptRequest(command.scriptRequest, true);
        break;
    }
  }

  float x = 0.0f;
  float y = 0.0f;
  bool dirty = false;
  {
    std::lock_guard<std::mutex> lock(pointerMutex_);
    dirty = pointerDirty_;
    x = pointerX_;
    y = pointerY_;
    pointerDirty_ = false;
  }
  if (dirty && !visualActive()) {
    world_->pointerMove(x, y);
    snapshotDirty_ = true;
  }
  {
    std::lock_guard<std::mutex> lock(commandMutex_);
    std::lock_guard<std::mutex> pointerLock(pointerMutex_);
    if (commands_.empty() && !pointerDirty_) {
      wakeFlag_.store(false);
    }
  }
}

Snapshot Simulation::buildSnapshot(float stepMs) {
  Snapshot snapshot;
  std::vector<BodyDynamicState> states;
  world_->captureDynamicState(states);
  snapshot.bodies.resize(states.size());
  for (std::size_t i = 0; i < states.size(); ++i) {
    snapshot.bodies[i].id = states[i].id;
    snapshot.bodies[i].x = states[i].x;
    snapshot.bodies[i].y = states[i].y;
    snapshot.bodies[i].angle = states[i].angle;
    snapshot.bodies[i].flags = states[i].flags;
    snapshot.bodies[i].vx = states[i].vx;
    snapshot.bodies[i].vy = states[i].vy;
    snapshot.bodies[i].omega = states[i].omega;
  }

  const DragState drag = world_->dragState();
  const SceneBounds bounds = world_->bounds();
  snapshot.header.bodyCount = static_cast<std::uint32_t>(snapshot.bodies.size());
  snapshot.header.paused = paused_.load() ? 1u : 0u;
  snapshot.header.simTime = simTime_;
  snapshot.header.achievedSpeed = achievedSpeed_;
  snapshot.header.achievedHz = achievedHz_;
  snapshot.header.stepMs = stepMs;
  snapshot.header.lagMs = lagMs_;
  snapshot.header.droppedSteps = droppedSteps_;
  snapshot.header.contactCount = world_->contactCount();
  snapshot.header.awakeCount = world_->awakeCount();
  snapshot.header.physicsHz = params_.physicsHz;
  snapshot.header.timeScale = params_.timeScale;
  snapshot.header.substeps = params_.substeps;
  snapshot.header.workerCount = world_->workerCount();
  snapshot.header.dragActive = drag.active ? 1u : 0u;
  snapshot.header.dragBodyId = drag.bodyId;
  snapshot.header.grabX = drag.grabX;
  snapshot.header.grabY = drag.grabY;
  snapshot.header.cursorX = drag.cursorX;
  snapshot.header.cursorY = drag.cursorY;
  snapshot.header.boundsMinX = bounds.minX;
  snapshot.header.boundsMinY = bounds.minY;
  snapshot.header.boundsMaxX = bounds.maxX;
  snapshot.header.boundsMaxY = bounds.maxY;
  snapshot.header.flags = wallFlags(world_->walls());
  snapshot.header.droppedStepsInterval = droppedStepsInterval_;
  snapshot.header.backlogSteps = backlogSteps_;
  return snapshot;
}

void Simulation::publishSnapshot(float stepMs) {
  Snapshot snapshot = buildSnapshot(stepMs);
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  snapshot.header.sequence = latestSnapshot_.header.sequence + 1;
  snapshot.header.staticGeneration = staticGeneration_;
  latestSnapshot_ = std::move(snapshot);
  latestSnapshotBytes_ = encodeSnapshot(latestSnapshot_);
  eventSequence_ = world_->eventSequence();
  eventOverflow_ = world_->eventOverflow();
  latestEvents_ = world_->recentEvents();
  world_->copySensorRuntime(latestSensors_);
  world_->copyLifetimeRuntime(latestLifetimes_);
  world_->copyEmitterRuntime(latestEmitters_);
  snapshotDirty_ = false;
}

void Simulation::threadMain() {
  params_ = sanitized(params_);
  recreateWorld(false);
  publishSnapshot(0.0f);

  auto lastWall = Clock::now();
  auto windowStart = lastWall;
  double windowSim = 0.0;
  int windowSteps = 0;
  double accumulator = 0.0;
  float lastStepMs = 0.0f;

  while (running_.load()) {
    processCommands();

    const bool paused = paused_.load();
    const bool doSingle = singleStep_.exchange(false);
    const float dt = 1.0f / params_.physicsHz;

    if (clockPrime_) {
      lastWall = Clock::now();
      windowStart = lastWall;
      windowSim = 0.0;
      windowSteps = 0;
      accumulator = 0.0;
      droppedInWindow_ = 0;
      droppedStepsInterval_ = 0;
      clockPrime_ = false;
    }

    if (paused && !doSingle && !visualActive()) {
      const auto now = Clock::now();
      const double elapsed = secondsSince(lastWall, now);
      lastWall = now;
      if (elapsed > 0.0) {
        achievedHz_ *= std::pow(0.9f, static_cast<float>(elapsed / 0.004));
        if (achievedHz_ < 0.05f) {
          achievedHz_ = 0.0f;
        }
      }
      achievedSpeed_ = 0.0f;
      lagMs_ = 0.0f;
      backlogSteps_ = 0;
      if (world_->consumeTopologyChanged()) {
        topologyPending_ = true;
      }
      const double windowWall = secondsSince(windowStart, now);
      if (topologyPending_) {
        publishStaticScene();
      } else if (snapshotDirty_ || windowWall >= 0.25) {
        if (windowWall >= 0.25) {
          droppedStepsInterval_ = droppedInWindow_;
          droppedInWindow_ = 0;
          windowStart = now;
        }
        publishSnapshot(lastStepMs);
      }
      accumulator = 0.0;
      waitForSimulation(0.25);
      continue;
    }

    const auto now = Clock::now();
    const double wallDt = std::min(0.25, secondsSince(lastWall, now));
    lastWall = now;

    int steps = 0;
    if (visualActive()) {
      const auto stepBegin = Clock::now();
      advanceVisual(dt);
      lastStepMs = static_cast<float>(secondsSince(stepBegin, Clock::now()) * 1000.0);
      steps = 1;
      snapshotDirty_ = true;
      const double elapsed = secondsSince(stepBegin, Clock::now());
      const double remain = static_cast<double>(dt) - elapsed;
      if (remain > 0.0002) {
        std::this_thread::sleep_for(std::chrono::duration<double>(remain));
      }
    } else if (doSingle && paused) {
      const auto stepBegin = Clock::now();
      processCommands();
      stepSimulation(dt);
      lastStepMs = static_cast<float>(secondsSince(stepBegin, Clock::now()) * 1000.0);
      steps = 1;
      snapshotDirty_ = true;
    } else {
      accumulator += wallDt * static_cast<double>(params_.timeScale);
      const auto stepBegin = Clock::now();
      while (accumulator >= dt && steps < kMaxCatchUpSteps) {
        processCommands();
        stepSimulation(dt);
        accumulator -= dt;
        steps += 1;
      }
      if (steps > 0) {
        lastStepMs = static_cast<float>(secondsSince(stepBegin, Clock::now()) * 1000.0 / static_cast<double>(steps));
        snapshotDirty_ = true;
      }
      if (accumulator > static_cast<double>(kMaxCatchUpSteps) * dt) {
        const double extra = accumulator - static_cast<double>(kMaxCatchUpSteps) * dt;
        const auto dropped = static_cast<std::uint32_t>(extra / dt);
        droppedSteps_ += dropped;
        droppedInWindow_ += dropped;
        accumulator = static_cast<double>(kMaxCatchUpSteps) * dt;
      }
      lagMs_ = static_cast<float>(accumulator * 1000.0);
      backlogSteps_ = static_cast<std::uint32_t>(std::max(0.0, accumulator / dt));
    }

    windowSim += static_cast<double>(steps) * dt;
    windowSteps += steps;
    const double windowWall = secondsSince(windowStart, Clock::now());
    if (windowWall >= 0.25) {
      // Interval metrics: physics steps and simulated time over the last wall window.
      achievedHz_ = static_cast<float>(windowSteps / windowWall);
      achievedSpeed_ = windowWall > 0.0 ? static_cast<float>(windowSim / windowWall) : 0.0f;
      droppedStepsInterval_ = droppedInWindow_;
      droppedInWindow_ = 0;
      windowStart = Clock::now();
      windowSim = 0.0;
      windowSteps = 0;
      snapshotDirty_ = true;
    }

    // Running snapshots stay on the physics-loop cadence. Topology is grouped to
    // the renderer frame cadence so spawn/expire does not full-encode every step.
    if (world_->consumeTopologyChanged()) {
      topologyPending_ = true;
    }
    const auto publishNow = Clock::now();
    const bool topologyDue =
        topologyPending_ &&
        (doSingle || lastTopologyPublish_.time_since_epoch().count() == 0 ||
         secondsSince(lastTopologyPublish_, publishNow) >= 1.0 / 60.0);
    if (topologyDue) {
      publishStaticScene();
    } else if (!topologyPending_) {
      publishSnapshot(lastStepMs);
    }

    if (steps == 0) {
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
  }

  scripts_.reset();
  world_->destroy();
}

}  // namespace physim
