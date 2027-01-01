#include "physim/joint.hpp"
#include "physim/polygon_geometry.hpp"
#include "physim/scene_capture.hpp"
#include "physim/simulation.hpp"

#include <napi.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace {

std::unique_ptr<physim::Simulation> g_sim;

physim::Simulation& sim() {
  if (!g_sim) {
    g_sim = std::make_unique<physim::Simulation>();
  }
  return *g_sim;
}

bool readFiniteFloat(const Napi::Value& value, float& out);
bool readInt(const Napi::Value& value, int& out);
bool readUint32(const Napi::Value& value, std::uint32_t& out);
bool numberField(const Napi::Object& obj, const char* name, float fallback, float& out);
bool boolField(const Napi::Object& obj, const char* name, bool fallback);

Napi::Value Start(const Napi::CallbackInfo& info) {
  sim().start();
  return info.Env().Undefined();
}

Napi::Value Stop(const Napi::CallbackInfo& info) {
  if (g_sim) {
    g_sim->stop();
  }
  return info.Env().Undefined();
}

Napi::Value SetPaused(const Napi::CallbackInfo& info) {
  sim().setPaused(info[0].As<Napi::Boolean>().Value());
  return info.Env().Undefined();
}

Napi::Value IsPaused(const Napi::CallbackInfo& info) {
  return Napi::Boolean::New(info.Env(), sim().isPaused());
}

Napi::Value StepOnce(const Napi::CallbackInfo& info) {
  sim().requestSingleStep();
  return info.Env().Undefined();
}

Napi::Value ResetScene(const Napi::CallbackInfo& info) {
  sim().resetScene();
  return info.Env().Undefined();
}

Napi::Value SetParams(const Napi::CallbackInfo& info) {
  const Napi::Object obj = info[0].As<Napi::Object>();
  physim::SimulationParams params;
  params.physicsHz = obj.Get("physicsHz").As<Napi::Number>().FloatValue();
  params.timeScale = obj.Get("timeScale").As<Napi::Number>().FloatValue();
  params.substeps = obj.Get("substeps").As<Napi::Number>().Int32Value();
  params.gravity = obj.Has("gravity") ? obj.Get("gravity").As<Napi::Number>().FloatValue() : physim::kDefaultGravity;
  params.ccd = obj.Has("ccd") ? obj.Get("ccd").As<Napi::Boolean>().Value() : true;
  params.sleeping = obj.Has("sleeping") ? obj.Get("sleeping").As<Napi::Boolean>().Value() : true;
  params.seed = obj.Has("seed") ? obj.Get("seed").As<Napi::Number>().Uint32Value() : physim::kDemoSeed;
  params.workerAuto = obj.Get("workerAuto").As<Napi::Boolean>().Value();
  params.workerCount = obj.Get("workerCount").As<Napi::Number>().Int32Value();
  sim().setParams(params);
  return info.Env().Undefined();
}

std::uint32_t epochArg(const Napi::CallbackInfo& info, std::size_t index) {
  if (info.Length() <= index || !info[index].IsNumber()) {
    return 0;
  }
  std::uint32_t epoch = 0;
  return readUint32(info[index], epoch) ? epoch : 0;
}

Napi::Value PointerDown(const Napi::CallbackInfo& info) {
  sim().pointerDown(info[0].As<Napi::Number>().FloatValue(), info[1].As<Napi::Number>().FloatValue(), epochArg(info, 2));
  return info.Env().Undefined();
}

Napi::Value PointerMove(const Napi::CallbackInfo& info) {
  sim().pointerMove(info[0].As<Napi::Number>().FloatValue(), info[1].As<Napi::Number>().FloatValue(), epochArg(info, 2));
  return info.Env().Undefined();
}

Napi::Value PointerUp(const Napi::CallbackInfo& info) {
  sim().pointerUp(epochArg(info, 0));
  return info.Env().Undefined();
}

Napi::Value CancelDrag(const Napi::CallbackInfo& info) {
  sim().cancelDrag(epochArg(info, 0));
  return info.Env().Undefined();
}

physim::SceneBodyRecord spawnRecordFromJs(const Napi::Object& item) {
  physim::SceneBodyRecord body;
  body.desc.shape = static_cast<physim::ShapeKind>(item.Get("shape").As<Napi::Number>().Uint32Value());
  body.desc.kind = static_cast<physim::BodyKind>(item.Get("kind").As<Napi::Number>().Uint32Value());
  body.x = item.Get("x").As<Napi::Number>().FloatValue();
  body.y = item.Get("y").As<Napi::Number>().FloatValue();
  body.angle = item.Has("angle") ? item.Get("angle").As<Napi::Number>().FloatValue() : 0.0f;
  body.desc.radius = item.Has("radius") ? item.Get("radius").As<Napi::Number>().FloatValue() : 0.0f;
  body.desc.halfWidth = item.Has("halfWidth") ? item.Get("halfWidth").As<Napi::Number>().FloatValue() : 0.0f;
  body.desc.halfHeight = item.Has("halfHeight") ? item.Get("halfHeight").As<Napi::Number>().FloatValue() : 0.0f;
  body.desc.showBorder = true;
  if (item.Has("color") && item.Get("color").IsObject()) {
    const Napi::Object color = item.Get("color").As<Napi::Object>();
    body.desc.color.r = static_cast<std::uint8_t>(color.Get("r").As<Napi::Number>().Uint32Value());
    body.desc.color.g = static_cast<std::uint8_t>(color.Get("g").As<Napi::Number>().Uint32Value());
    body.desc.color.b = static_cast<std::uint8_t>(color.Get("b").As<Napi::Number>().Uint32Value());
  } else if (body.desc.kind == physim::BodyKind::Static) {
    body.desc.color = {101, 116, 135};
  } else {
    body.desc.color = {121, 169, 189};
  }
  body.density = 1.0f;
  body.friction = body.desc.kind == physim::BodyKind::Static ? 0.7f : 0.4f;
  body.restitution = body.desc.kind == physim::BodyKind::Static ? 0.05f : 0.1f;
  body.awake = true;
  body.polygonWorldVertices = boolField(item, "worldVertices", false);
  if (item.Has("vertices") && item.Get("vertices").IsArray()) {
    const Napi::Array vertices = item.Get("vertices").As<Napi::Array>();
    if (vertices.Length() > static_cast<std::uint32_t>(physim::kMaxPolygonVertices)) {
      body.desc.vertices.clear();
      return body;
    }
    for (std::uint32_t v = 0; v < vertices.Length(); ++v) {
      if (!vertices.Get(v).IsObject()) {
        body.desc.vertices.clear();
        break;
      }
      const Napi::Object vertex = vertices.Get(v).As<Napi::Object>();
      physim::Vec2 point;
      if (!numberField(vertex, "x", 0.0f, point.x) || !numberField(vertex, "y", 0.0f, point.y)) {
        body.desc.vertices.clear();
        break;
      }
      body.desc.vertices.push_back(point);
    }
  }
  return body;
}

Napi::Value SpawnBody(const Napi::CallbackInfo& info) {
  const physim::SceneBodyRecord record = spawnRecordFromJs(info[0].As<Napi::Object>());
  return Napi::Number::New(info.Env(), sim().spawnBody(record, epochArg(info, 1)));
}

Napi::Value DestroyBody(const Napi::CallbackInfo& info) {
  std::uint32_t id = 0;
  if (!readUint32(info[0], id)) {
    return Napi::Boolean::New(info.Env(), false);
  }
  return Napi::Boolean::New(info.Env(), sim().destroyBody(id, epochArg(info, 1)));
}

Napi::Value SetBodyTransform(const Napi::CallbackInfo& info) {
  std::uint32_t id = 0;
  float x = 0.0f;
  float y = 0.0f;
  float angle = 0.0f;
  if (!readUint32(info[0], id) || !readFiniteFloat(info[1], x) || !readFiniteFloat(info[2], y) || !readFiniteFloat(info[3], angle)) {
    return Napi::Boolean::New(info.Env(), false);
  }
  return Napi::Boolean::New(info.Env(), sim().setBodyTransform(id, x, y, angle, epochArg(info, 4)));
}

Napi::Value SetBodyKind(const Napi::CallbackInfo& info) {
  std::uint32_t id = 0;
  std::uint32_t kind = 0;
  if (!readUint32(info[0], id) || !readUint32(info[1], kind) || kind > 1) {
    return Napi::Boolean::New(info.Env(), false);
  }
  return Napi::Boolean::New(info.Env(), sim().setBodyKind(id, static_cast<physim::BodyKind>(kind), epochArg(info, 2)));
}

bool materialPatchFromJs(const Napi::Value& value, physim::MaterialPatch& patch) {
  if (!value.IsObject()) {
    return false;
  }
  const Napi::Object obj = value.As<Napi::Object>();
  if (obj.Has("density")) {
    if (!readFiniteFloat(obj.Get("density"), patch.density) || !(patch.density > 0.0f)) {
      return false;
    }
    patch.hasDensity = true;
  }
  if (obj.Has("friction")) {
    if (!readFiniteFloat(obj.Get("friction"), patch.friction) || patch.friction < 0.0f) {
      return false;
    }
    patch.hasFriction = true;
  }
  if (obj.Has("restitution")) {
    if (!readFiniteFloat(obj.Get("restitution"), patch.restitution) || patch.restitution < 0.0f) {
      return false;
    }
    patch.hasRestitution = true;
  }
  return patch.hasDensity || patch.hasFriction || patch.hasRestitution;
}

bool appearancePatchFromJs(const Napi::Value& value, physim::AppearancePatch& patch) {
  if (!value.IsObject()) {
    return false;
  }
  const Napi::Object obj = value.As<Napi::Object>();
  if (obj.Has("color") && obj.Get("color").IsObject()) {
    const Napi::Object color = obj.Get("color").As<Napi::Object>();
    int r = 0;
    int g = 0;
    int b = 0;
    if (!readInt(color.Get("r"), r) || !readInt(color.Get("g"), g) || !readInt(color.Get("b"), b) || r < 0 || r > 255 || g < 0 ||
        g > 255 || b < 0 || b > 255) {
      return false;
    }
    patch.hasColor = true;
    patch.color = {static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b)};
  }
  if (obj.Has("showBorder")) {
    if (!obj.Get("showBorder").IsBoolean()) {
      return false;
    }
    patch.hasShowBorder = true;
    patch.showBorder = obj.Get("showBorder").As<Napi::Boolean>().Value();
  }
  if (obj.Has("text")) {
    if (!obj.Get("text").IsString()) {
      return false;
    }
    patch.hasText = true;
    patch.text = obj.Get("text").As<Napi::String>().Utf8Value();
  }
  return patch.hasColor || patch.hasShowBorder || patch.hasText;
}

Napi::Value SetBodyMaterial(const Napi::CallbackInfo& info) {
  std::uint32_t id = 0;
  physim::MaterialPatch patch;
  if (!readUint32(info[0], id) || info.Length() < 2 || !materialPatchFromJs(info[1], patch)) {
    return Napi::Boolean::New(info.Env(), false);
  }
  return Napi::Boolean::New(info.Env(), sim().setBodyMaterial(id, patch, epochArg(info, 2)));
}

bool circlePatchFromJs(const Napi::Value& value, physim::CirclePatch& patch) {
  if (!value.IsObject()) {
    return false;
  }
  const Napi::Object obj = value.As<Napi::Object>();
  if (obj.Has("radius")) {
    if (!obj.Get("radius").IsNumber()) {
      return false;
    }
    patch.hasRadius = true;
    patch.radius = obj.Get("radius").As<Napi::Number>().FloatValue();
  }
  if (obj.Has("limitRotation")) {
    if (!obj.Get("limitRotation").IsBoolean()) {
      return false;
    }
    patch.hasLimitRotation = true;
    patch.limitRotation = obj.Get("limitRotation").As<Napi::Boolean>().Value();
  }
  return patch.hasRadius || patch.hasLimitRotation;
}

Napi::Value SetBodyCircle(const Napi::CallbackInfo& info) {
  std::uint32_t id = 0;
  physim::CirclePatch patch;
  if (!readUint32(info[0], id) || info.Length() < 2 || !circlePatchFromJs(info[1], patch)) {
    return Napi::Boolean::New(info.Env(), false);
  }
  return Napi::Boolean::New(info.Env(), sim().setBodyCircle(id, patch, epochArg(info, 2)));
}

Napi::Value SetBodyAppearance(const Napi::CallbackInfo& info) {
  std::uint32_t id = 0;
  physim::AppearancePatch patch;
  if (!readUint32(info[0], id) || info.Length() < 2 || !appearancePatchFromJs(info[1], patch)) {
    return Napi::Boolean::New(info.Env(), false);
  }
  return Napi::Boolean::New(info.Env(), sim().setBodyAppearance(id, patch, epochArg(info, 2)));
}

Napi::Buffer<std::uint8_t> bytesToBuffer(Napi::Env env, const std::vector<std::uint8_t>& bytes) {
  Napi::Buffer<std::uint8_t> buffer = Napi::Buffer<std::uint8_t>::Copy(env, bytes.data(), bytes.size());
  return buffer;
}

Napi::Value GetSnapshot(const Napi::CallbackInfo& info) {
  return bytesToBuffer(info.Env(), sim().copySnapshotBytes());
}

Napi::Value GetStaticScene(const Napi::CallbackInfo& info) {
  return bytesToBuffer(info.Env(), sim().copyStaticBytes());
}

Napi::Value GetStaticGeneration(const Napi::CallbackInfo& info) {
  return Napi::Number::New(info.Env(), sim().staticGeneration());
}

Napi::Object propertyUpdateToJs(Napi::Env env, const physim::BodyPropertyUpdate& update) {
  Napi::Object out = Napi::Object::New(env);
  out.Set("id", update.id);
  if (update.material.hasDensity) {
    out.Set("density", update.material.density);
  }
  if (update.material.hasFriction) {
    out.Set("friction", update.material.friction);
  }
  if (update.material.hasRestitution) {
    out.Set("restitution", update.material.restitution);
  }
  if (update.appearance.hasColor) {
    Napi::Object color = Napi::Object::New(env);
    color.Set("r", update.appearance.color.r);
    color.Set("g", update.appearance.color.g);
    color.Set("b", update.appearance.color.b);
    out.Set("color", color);
  }
  if (update.appearance.hasShowBorder) {
    out.Set("showBorder", update.appearance.showBorder);
  }
  if (update.appearance.hasText) {
    out.Set("text", update.appearance.text);
  }
  if (update.circle.hasRadius) {
    out.Set("radius", update.circle.radius);
  }
  if (update.circle.hasLimitRotation) {
    out.Set("limitRotation", update.circle.limitRotation);
  }
  if (update.hasCollisionLayers) {
    out.Set("collisionLayers", update.collisionLayers);
  }
  return out;
}

Napi::Value GetFrame(const Napi::CallbackInfo& info) {
  std::uint32_t known = 0;
  std::uint32_t knownRevision = 0;
  if (info.Length() > 0 && info[0].IsNumber()) {
    readUint32(info[0], known);
  }
  if (info.Length() > 1 && info[1].IsNumber()) {
    readUint32(info[1], knownRevision);
  }
  std::uint64_t knownSequence = 0;
  if (info.Length() > 2 && info[2].IsNumber()) {
    knownSequence = static_cast<std::uint64_t>(info[2].As<Napi::Number>().Int64Value());
  }
  const physim::Simulation::FrameCopy frame = sim().copyFrame(known, knownRevision, knownSequence);
  Napi::Object out = Napi::Object::New(info.Env());
  if (frame.hasSnapshot) {
    out.Set("snapshot", bytesToBuffer(info.Env(), frame.snapshotBytes));
  } else {
    out.Set("snapshot", info.Env().Null());
  }
  if (frame.hasStatic) {
    out.Set("staticScene", bytesToBuffer(info.Env(), frame.staticBytes));
  } else {
    out.Set("staticScene", info.Env().Null());
  }
  out.Set("sceneEpoch", frame.sceneEpoch);
  out.Set("propertyRevision", frame.propertyRevision);
  out.Set("snapshotSequence", Napi::Number::New(info.Env(), static_cast<double>(frame.snapshotSequence)));
  Napi::Array updates = Napi::Array::New(info.Env(), frame.propertyUpdates.size());
  for (std::size_t i = 0; i < frame.propertyUpdates.size(); ++i) {
    updates.Set(i, propertyUpdateToJs(info.Env(), frame.propertyUpdates[i]));
  }
  out.Set("propertyUpdates", updates);
  Napi::Array jointUpdates = Napi::Array::New(info.Env(), frame.jointUpdates.size());
  for (std::size_t i = 0; i < frame.jointUpdates.size(); ++i) {
    const physim::JointRecord& joint = frame.jointUpdates[i];
    Napi::Object item = Napi::Object::New(info.Env());
    item.Set("id", joint.id);
    item.Set("kind", static_cast<int>(joint.kind));
    item.Set("bodyA", joint.bodyA);
    item.Set("bodyB", joint.bodyB);
    item.Set("collideConnected", joint.collideConnected);
    item.Set("localAnchorAx", joint.localAnchorA.x);
    item.Set("localAnchorAy", joint.localAnchorA.y);
    item.Set("localAnchorBx", joint.localAnchorB.x);
    item.Set("localAnchorBy", joint.localAnchorB.y);
    item.Set("localAngleA", joint.localAngleA);
    item.Set("localAngleB", joint.localAngleB);
    item.Set("enableLimit", joint.enableLimit);
    item.Set("enableMotor", joint.enableMotor);
    item.Set("enableSpring", joint.enableSpring);
    item.Set("restLength", joint.restLength);
    item.Set("lowerLimit", joint.lowerLimit);
    item.Set("upperLimit", joint.upperLimit);
    item.Set("motorSpeed", joint.motorSpeed);
    item.Set("maxMotorForce", joint.maxMotorForce);
    item.Set("hertz", joint.hertz);
    item.Set("dampingRatio", joint.dampingRatio);
    item.Set("linearHertz", joint.linearHertz);
    item.Set("linearDampingRatio", joint.linearDampingRatio);
    item.Set("angularHertz", joint.angularHertz);
    item.Set("angularDampingRatio", joint.angularDampingRatio);
    item.Set("target", joint.target);
    item.Set("brake", joint.brake);
    item.Set("rigidSync", joint.rigidSync);
    item.Set("lowerSpringForce", joint.lowerSpringForce);
    item.Set("upperSpringForce", joint.upperSpringForce);
    item.Set("colorR", joint.color.r);
    item.Set("colorG", joint.color.g);
    item.Set("colorB", joint.color.b);
    item.Set("displayWidth", joint.displayWidth);
    jointUpdates.Set(i, item);
  }
  out.Set("jointUpdates", jointUpdates);
  out.Set("eventSequence", frame.eventSequence);
  out.Set("eventOverflow", frame.eventOverflow);
  Napi::Array events = Napi::Array::New(info.Env(), frame.events.size());
  for (std::size_t i = 0; i < frame.events.size(); ++i) {
    const physim::FigureEvent& event = frame.events[i];
    Napi::Object item = Napi::Object::New(info.Env());
    item.Set("kind", static_cast<int>(event.kind));
    item.Set("figureA", event.figureA);
    item.Set("figureB", event.figureB);
    item.Set("bodyA", event.bodyA);
    item.Set("bodyB", event.bodyB);
    item.Set("stepIndex", Napi::Number::New(info.Env(), static_cast<double>(event.stepIndex)));
    item.Set("sequence", event.sequence);
    events.Set(i, item);
  }
  out.Set("events", events);
  Napi::Array sensors = Napi::Array::New(info.Env(), frame.sensors.size());
  for (std::size_t i = 0; i < frame.sensors.size(); ++i) {
    Napi::Object item = Napi::Object::New(info.Env());
    item.Set("figureId", frame.sensors[i].figureId);
    item.Set("visitorCount", frame.sensors[i].visitorCount);
    sensors.Set(i, item);
  }
  out.Set("sensors", sensors);
  Napi::Array lifetimes = Napi::Array::New(info.Env(), frame.lifetimes.size());
  for (std::size_t i = 0; i < frame.lifetimes.size(); ++i) {
    Napi::Object item = Napi::Object::New(info.Env());
    item.Set("bodyId", frame.lifetimes[i].bodyId);
    item.Set("remaining", frame.lifetimes[i].remaining);
    item.Set("duration", frame.lifetimes[i].duration);
    lifetimes.Set(i, item);
  }
  out.Set("lifetimes", lifetimes);
  Napi::Array emitters = Napi::Array::New(info.Env(), frame.emitters.size());
  for (std::size_t i = 0; i < frame.emitters.size(); ++i) {
    Napi::Object item = Napi::Object::New(info.Env());
    item.Set("emitterId", frame.emitters[i].emitterId);
    item.Set("liveCount", frame.emitters[i].liveCount);
    item.Set("atLimit", frame.emitters[i].atLimit);
    item.Set("enabled", frame.emitters[i].enabled);
    emitters.Set(i, item);
  }
  out.Set("emitters", emitters);
  return out;
}

Napi::Value GetSceneEpoch(const Napi::CallbackInfo& info) {
  return Napi::Number::New(info.Env(), sim().sceneEpoch());
}

Napi::Value GetCommandStats(const Napi::CallbackInfo& info) {
  const physim::Simulation::CommandStats stats = sim().commandStats();
  Napi::Object out = Napi::Object::New(info.Env());
  out.Set("enqueued", stats.enqueued);
  out.Set("executed", stats.executed);
  out.Set("coalesced", stats.coalesced);
  out.Set("queueSize", stats.queueSize);
  out.Set("maxQueueSize", stats.maxQueueSize);
  out.Set("frameCopies", stats.frameCopies);
  out.Set("frameCopyMs", stats.frameCopyMs);
  return out;
}

Napi::Value StartVisualSuite(const Napi::CallbackInfo& info) {
  const std::string suite = info.Length() > 0 ? info[0].As<Napi::String>().Utf8Value() : "quick";
  const std::string out = info.Length() > 1 ? info[1].As<Napi::String>().Utf8Value() : "benchmark-results";
  sim().startVisualSuite(suite, out);
  return info.Env().Undefined();
}

Napi::Value GetVisualStatus(const Napi::CallbackInfo& info) {
  return Napi::String::New(info.Env(), sim().visualStatusJson());
}

Napi::Object vec2ToJs(Napi::Env env, const physim::Vec2& v) {
  Napi::Object obj = Napi::Object::New(env);
  obj.Set("x", v.x);
  obj.Set("y", v.y);
  return obj;
}

Napi::Object captureToJs(Napi::Env env, const physim::SceneCapture& capture) {
  Napi::Object root = Napi::Object::New(env);
  Napi::Object bounds = Napi::Object::New(env);
  bounds.Set("minX", capture.bounds.minX);
  bounds.Set("minY", capture.bounds.minY);
  bounds.Set("maxX", capture.bounds.maxX);
  bounds.Set("maxY", capture.bounds.maxY);
  Napi::Object walls = Napi::Object::New(env);
  walls.Set("left", capture.walls.left);
  walls.Set("right", capture.walls.right);
  walls.Set("bottom", capture.walls.bottom);
  walls.Set("top", capture.walls.top);
  bounds.Set("walls", walls);
  root.Set("bounds", bounds);
  root.Set("walls", walls);

  Napi::Object params = Napi::Object::New(env);
  params.Set("physicsHz", capture.params.physicsHz);
  params.Set("timeScale", capture.params.timeScale);
  params.Set("substeps", capture.params.substeps);
  params.Set("gravity", capture.params.gravity);
  params.Set("ccd", capture.params.ccd);
  params.Set("sleeping", capture.params.sleeping);
  params.Set("workerAuto", capture.params.workerAuto);
  params.Set("workerCount", capture.params.workerCount);
  params.Set("seed", capture.params.seed);
  root.Set("simulation", params);

  Napi::Array bodies = Napi::Array::New(env, capture.bodies.size());
  for (std::size_t i = 0; i < capture.bodies.size(); ++i) {
    const physim::SceneBodyRecord& body = capture.bodies[i];
    Napi::Object item = Napi::Object::New(env);
    item.Set("id", body.desc.id);
    item.Set("shape", static_cast<int>(body.desc.shape));
    item.Set("kind", static_cast<int>(body.desc.kind));
    item.Set("heavy", body.desc.heavy);
    Napi::Object color = Napi::Object::New(env);
    color.Set("r", body.desc.color.r);
    color.Set("g", body.desc.color.g);
    color.Set("b", body.desc.color.b);
    item.Set("color", color);
    item.Set("showBorder", body.desc.showBorder);
    item.Set("text", body.desc.text);
    item.Set("radius", body.desc.radius);
    item.Set("halfWidth", body.desc.halfWidth);
    item.Set("halfHeight", body.desc.halfHeight);
    Napi::Array vertices = Napi::Array::New(env, body.desc.vertices.size());
    for (std::size_t v = 0; v < body.desc.vertices.size(); ++v) {
      vertices.Set(v, vec2ToJs(env, body.desc.vertices[v]));
    }
    item.Set("vertices", vertices);
    item.Set("x", body.x);
    item.Set("y", body.y);
    item.Set("angle", body.angle);
    item.Set("vx", body.vx);
    item.Set("vy", body.vy);
    item.Set("omega", body.omega);
    item.Set("density", body.density);
    item.Set("friction", body.friction);
    item.Set("restitution", body.restitution);
    item.Set("mass", body.mass);
    item.Set("inertia", body.inertia);
    item.Set("linearDamping", body.linearDamping);
    item.Set("angularDamping", body.angularDamping);
    item.Set("awake", body.awake);
    item.Set("limitRotation", body.desc.limitRotation);
    item.Set("collisionLayers", body.desc.collisionLayers);
    item.Set("lifetimeEnabled", body.lifetime.enabled);
    item.Set("lifetimeDuration", body.lifetime.duration);
    item.Set("lifetimeRemaining", body.lifetime.remaining);
    item.Set("emitterId", body.emitterId);
    Napi::Array figures = Napi::Array::New(env, body.figures.size());
    for (std::size_t f = 0; f < body.figures.size(); ++f) {
      const physim::FigureStaticDesc& figure = body.figures[f];
      Napi::Object figureItem = Napi::Object::New(env);
      figureItem.Set("id", figure.id);
      figureItem.Set("bodyId", figure.bodyId);
      figureItem.Set("shape", static_cast<int>(figure.shape));
      Napi::Object figureColor = Napi::Object::New(env);
      figureColor.Set("r", figure.color.r);
      figureColor.Set("g", figure.color.g);
      figureColor.Set("b", figure.color.b);
      figureItem.Set("color", figureColor);
      figureItem.Set("showBorder", figure.showBorder);
      figureItem.Set("text", figure.text);
      figureItem.Set("radius", figure.radius);
      figureItem.Set("halfWidth", figure.halfWidth);
      figureItem.Set("halfHeight", figure.halfHeight);
      Napi::Array figureVertices = Napi::Array::New(env, figure.vertices.size());
      for (std::size_t v = 0; v < figure.vertices.size(); ++v) {
        figureVertices.Set(v, vec2ToJs(env, figure.vertices[v]));
      }
      figureItem.Set("vertices", figureVertices);
      figureItem.Set("density", figure.density);
      figureItem.Set("friction", figure.friction);
      figureItem.Set("restitution", figure.restitution);
      figureItem.Set("limitRotation", figure.limitRotation);
      figureItem.Set("collisionLayers", figure.collisionLayers);
      figureItem.Set("sensor", figure.sensor);
      figureItem.Set("contactEvents", figure.contactEvents);
      figureItem.Set("localX", figure.localX);
      figureItem.Set("localY", figure.localY);
      figureItem.Set("localAngle", figure.localAngle);
      figures.Set(f, figureItem);
    }
    item.Set("figures", figures);
    bodies.Set(i, item);
  }
  root.Set("bodies", bodies);

  Napi::Array joints = Napi::Array::New(env, capture.joints.size());
  for (std::size_t i = 0; i < capture.joints.size(); ++i) {
    const physim::JointRecord& joint = capture.joints[i];
    Napi::Object item = Napi::Object::New(env);
    item.Set("id", joint.id);
    item.Set("kind", static_cast<int>(joint.kind));
    item.Set("bodyA", joint.bodyA);
    item.Set("bodyB", joint.bodyB);
    item.Set("figureA", joint.figureA);
    item.Set("figureB", joint.figureB);
    item.Set("collideConnected", joint.collideConnected);
    item.Set("localAnchorAx", joint.localAnchorA.x);
    item.Set("localAnchorAy", joint.localAnchorA.y);
    item.Set("localAnchorBx", joint.localAnchorB.x);
    item.Set("localAnchorBy", joint.localAnchorB.y);
    item.Set("localAngleA", joint.localAngleA);
    item.Set("localAngleB", joint.localAngleB);
    item.Set("enableLimit", joint.enableLimit);
    item.Set("enableMotor", joint.enableMotor);
    item.Set("enableSpring", joint.enableSpring);
    item.Set("restLength", joint.restLength);
    item.Set("lowerLimit", joint.lowerLimit);
    item.Set("upperLimit", joint.upperLimit);
    item.Set("motorSpeed", joint.motorSpeed);
    item.Set("maxMotorForce", joint.maxMotorForce);
    item.Set("hertz", joint.hertz);
    item.Set("dampingRatio", joint.dampingRatio);
    item.Set("linearHertz", joint.linearHertz);
    item.Set("linearDampingRatio", joint.linearDampingRatio);
    item.Set("angularHertz", joint.angularHertz);
    item.Set("angularDampingRatio", joint.angularDampingRatio);
    item.Set("target", joint.target);
    item.Set("brake", joint.brake);
    item.Set("rigidSync", joint.rigidSync);
    item.Set("phaseStored", joint.phaseStored);
    item.Set("phaseA", joint.phaseA);
    item.Set("phaseB", joint.phaseB);
    item.Set("phaseTarget", joint.phaseTarget);
    item.Set("lowerSpringForce", joint.lowerSpringForce);
    item.Set("upperSpringForce", joint.upperSpringForce);
    item.Set("colorR", joint.color.r);
    item.Set("colorG", joint.color.g);
    item.Set("colorB", joint.color.b);
    item.Set("displayWidth", joint.displayWidth);
    joints.Set(i, item);
  }
  root.Set("joints", joints);

  Napi::Array emitters = Napi::Array::New(env, capture.emitters.size());
  for (std::size_t i = 0; i < capture.emitters.size(); ++i) {
    const physim::EmitterRecord& emitter = capture.emitters[i];
    Napi::Object item = Napi::Object::New(env);
    item.Set("id", emitter.id);
    item.Set("x", emitter.x);
    item.Set("y", emitter.y);
    item.Set("angle", emitter.angle);
    item.Set("enabled", emitter.enabled);
    item.Set("rate", emitter.rate);
    item.Set("burst", emitter.burst);
    item.Set("speed", emitter.speed);
    item.Set("omega", emitter.omega);
    item.Set("ttlEnabled", emitter.ttlEnabled);
    item.Set("ttlSeconds", emitter.ttlSeconds);
    item.Set("maxAlive", emitter.maxAlive);
    item.Set("emitIntervalRemaining", emitter.emitIntervalRemaining);
    Napi::Object templ = Napi::Object::New(env);
    templ.Set("shape", static_cast<int>(emitter.templ.shape));
    templ.Set("kind", static_cast<int>(emitter.templ.kind));
    Napi::Object color = Napi::Object::New(env);
    color.Set("r", emitter.templ.color.r);
    color.Set("g", emitter.templ.color.g);
    color.Set("b", emitter.templ.color.b);
    templ.Set("color", color);
    templ.Set("radius", emitter.templ.radius);
    templ.Set("halfWidth", emitter.templ.halfWidth);
    templ.Set("halfHeight", emitter.templ.halfHeight);
    Napi::Array vertices = Napi::Array::New(env, emitter.templ.vertices.size());
    for (std::size_t v = 0; v < emitter.templ.vertices.size(); ++v) {
      vertices.Set(v, vec2ToJs(env, emitter.templ.vertices[v]));
    }
    templ.Set("vertices", vertices);
    templ.Set("showBorder", emitter.templ.showBorder);
    templ.Set("text", emitter.templ.text);
    templ.Set("density", emitter.templ.density);
    templ.Set("friction", emitter.templ.friction);
    templ.Set("restitution", emitter.templ.restitution);
    templ.Set("limitRotation", emitter.templ.limitRotation);
    templ.Set("collisionLayers", emitter.templ.collisionLayers);
    templ.Set("sensor", emitter.templ.sensor);
    templ.Set("contactEvents", emitter.templ.contactEvents);
    templ.Set("bodyScriptId", emitter.templ.bodyScriptId);
    templ.Set("bodyScriptEnabled", emitter.templ.bodyScriptEnabled);
    templ.Set("figureScriptId", emitter.templ.figureScriptId);
    templ.Set("figureScriptEnabled", emitter.templ.figureScriptEnabled);
    item.Set("template", templ);
    emitters.Set(i, item);
  }
  root.Set("emitters", emitters);

  Napi::Object scripts = Napi::Object::New(env);
  scripts.Set("nextScriptId", capture.scripts.nextScriptId);
  Napi::Array resources = Napi::Array::New(env, capture.scripts.scripts.size());
  for (std::size_t i = 0; i < capture.scripts.scripts.size(); ++i) {
    const physim::ScriptResource& script = capture.scripts.scripts[i];
    Napi::Object item = Napi::Object::New(env);
    item.Set("id", script.id);
    item.Set("name", script.name);
    item.Set("ownerKind", physim::scriptOwnerKindName(script.ownerKind));
    item.Set("source", script.source);
    resources.Set(i, item);
  }
  scripts.Set("scripts", resources);
  Napi::Array bindings = Napi::Array::New(env, capture.scripts.bindings.size());
  for (std::size_t i = 0; i < capture.scripts.bindings.size(); ++i) {
    const physim::ScriptBinding& binding = capture.scripts.bindings[i];
    Napi::Object item = Napi::Object::New(env);
    item.Set("ownerKind", physim::scriptOwnerKindName(binding.ownerKind));
    item.Set("ownerId", binding.ownerId);
    item.Set("scriptId", binding.scriptId);
    item.Set("enabled", binding.enabled);
    bindings.Set(i, item);
  }
  scripts.Set("bindings", bindings);
  Napi::Array globals = Napi::Array::New(env, capture.scripts.globals.size());
  for (std::size_t i = 0; i < capture.scripts.globals.size(); ++i) {
    const physim::ScriptGlobalDecl& decl = capture.scripts.globals[i];
    Napi::Object item = Napi::Object::New(env);
    item.Set("name", decl.name);
    item.Set("type", decl.type);
    item.Set("value", decl.value);
    globals.Set(i, item);
  }
  scripts.Set("globals", globals);
  root.Set("scripts", scripts);
  return root;
}

bool readFiniteFloat(const Napi::Value& value, float& out) {
  if (!value.IsNumber()) {
    return false;
  }
  const double raw = value.As<Napi::Number>().DoubleValue();
  if (!std::isfinite(raw)) {
    return false;
  }
  const float converted = static_cast<float>(raw);
  if (!std::isfinite(converted)) {
    return false;
  }
  out = converted;
  return true;
}

bool readInt(const Napi::Value& value, int& out) {
  if (!value.IsNumber()) {
    return false;
  }
  const double raw = value.As<Napi::Number>().DoubleValue();
  if (!std::isfinite(raw) || std::floor(raw) != raw || raw < static_cast<double>(INT32_MIN) || raw > static_cast<double>(INT32_MAX)) {
    return false;
  }
  out = static_cast<int>(raw);
  return true;
}

bool readUint32(const Napi::Value& value, std::uint32_t& out) {
  if (!value.IsNumber()) {
    return false;
  }
  const double raw = value.As<Napi::Number>().DoubleValue();
  if (!std::isfinite(raw) || std::floor(raw) != raw || raw < 0.0 || raw > 4294967295.0) {
    return false;
  }
  out = static_cast<std::uint32_t>(raw);
  return true;
}

bool numberField(const Napi::Object& obj, const char* name, float fallback, float& out) {
  if (!obj.Has(name)) {
    out = fallback;
    return true;
  }
  return readFiniteFloat(obj.Get(name), out);
}

bool intField(const Napi::Object& obj, const char* name, int fallback, int& out) {
  if (!obj.Has(name)) {
    out = fallback;
    return true;
  }
  return readInt(obj.Get(name), out);
}

bool boolField(const Napi::Object& obj, const char* name, bool fallback) {
  return obj.Has(name) ? obj.Get(name).As<Napi::Boolean>().Value() : fallback;
}

bool captureFromJs(const Napi::Object& root, physim::SceneCapture& capture) {
  capture = {};
  if (!root.Has("bounds") || !root.Get("bounds").IsObject() || !root.Has("simulation") || !root.Get("simulation").IsObject() ||
      !root.Has("bodies") || !root.Get("bodies").IsArray()) {
    return false;
  }
  const Napi::Object bounds = root.Get("bounds").As<Napi::Object>();
  if (!numberField(bounds, "minX", capture.bounds.minX, capture.bounds.minX) ||
      !numberField(bounds, "minY", capture.bounds.minY, capture.bounds.minY) ||
      !numberField(bounds, "maxX", capture.bounds.maxX, capture.bounds.maxX) ||
      !numberField(bounds, "maxY", capture.bounds.maxY, capture.bounds.maxY) || !(capture.bounds.minX < capture.bounds.maxX) ||
      !(capture.bounds.minY < capture.bounds.maxY)) {
    return false;
  }
  const Napi::Value wallsValue = root.Has("walls") ? root.Get("walls") : bounds.Get("walls");
  if (wallsValue.IsObject()) {
    const Napi::Object walls = wallsValue.As<Napi::Object>();
    capture.walls.left = boolField(walls, "left", false);
    capture.walls.right = boolField(walls, "right", false);
    capture.walls.bottom = boolField(walls, "bottom", false);
    capture.walls.top = boolField(walls, "top", false);
  }
  const Napi::Object params = root.Get("simulation").As<Napi::Object>();
  if (!numberField(params, "physicsHz", capture.params.physicsHz, capture.params.physicsHz) ||
      !numberField(params, "timeScale", capture.params.timeScale, capture.params.timeScale) ||
      !intField(params, "substeps", capture.params.substeps, capture.params.substeps) ||
      !numberField(params, "gravity", capture.params.gravity, capture.params.gravity) ||
      !intField(params, "workerCount", capture.params.workerCount, capture.params.workerCount)) {
    return false;
  }
  capture.params.ccd = boolField(params, "ccd", capture.params.ccd);
  capture.params.sleeping = boolField(params, "sleeping", capture.params.sleeping);
  capture.params.workerAuto = boolField(params, "workerAuto", capture.params.workerAuto);
  if (params.Has("seed") && !readUint32(params.Get("seed"), capture.params.seed)) {
    return false;
  }
  const Napi::Array bodies = root.Get("bodies").As<Napi::Array>();
  capture.bodies.reserve(bodies.Length());
  for (std::uint32_t i = 0; i < bodies.Length(); ++i) {
    if (!bodies.Get(i).IsObject()) {
      return false;
    }
    const Napi::Object item = bodies.Get(i).As<Napi::Object>();
    physim::SceneBodyRecord body;
    std::uint32_t shape = 0;
    std::uint32_t kind = 0;
    if (!readUint32(item.Get("id"), body.desc.id) || body.desc.id == 0 || !readUint32(item.Get("shape"), shape) || shape > 2 ||
        !readUint32(item.Get("kind"), kind) || kind > 1) {
      return false;
    }
    body.desc.shape = static_cast<physim::ShapeKind>(shape);
    body.desc.kind = static_cast<physim::BodyKind>(kind);
    body.desc.heavy = boolField(item, "heavy", false);
    if (item.Has("color") && item.Get("color").IsObject()) {
      const Napi::Object color = item.Get("color").As<Napi::Object>();
      int r = 200;
      int g = 200;
      int b = 200;
      if (!intField(color, "r", 200, r) || !intField(color, "g", 200, g) || !intField(color, "b", 200, b) || r < 0 || r > 255 ||
          g < 0 || g > 255 || b < 0 || b > 255) {
        return false;
      }
      body.desc.color.r = static_cast<std::uint8_t>(r);
      body.desc.color.g = static_cast<std::uint8_t>(g);
      body.desc.color.b = static_cast<std::uint8_t>(b);
    }
    body.desc.showBorder = boolField(item, "showBorder", true);
    if (item.Has("text") && item.Get("text").IsString()) {
      body.desc.text = item.Get("text").As<Napi::String>().Utf8Value();
    }
    if (!numberField(item, "radius", 0.0f, body.desc.radius) || !numberField(item, "halfWidth", 0.0f, body.desc.halfWidth) ||
        !numberField(item, "halfHeight", 0.0f, body.desc.halfHeight) || !numberField(item, "x", 0.0f, body.x) ||
        !numberField(item, "y", 0.0f, body.y) || !numberField(item, "angle", 0.0f, body.angle) ||
        !numberField(item, "vx", 0.0f, body.vx) || !numberField(item, "vy", 0.0f, body.vy) ||
        !numberField(item, "omega", 0.0f, body.omega) || !numberField(item, "density", 1.0f, body.density) ||
        !numberField(item, "friction", 0.4f, body.friction) || !numberField(item, "restitution", 0.1f, body.restitution) ||
        !numberField(item, "mass", 0.0f, body.mass) || !numberField(item, "inertia", 0.0f, body.inertia) ||
        !numberField(item, "linearDamping", 0.0f, body.linearDamping) ||
        !numberField(item, "angularDamping", 0.0f, body.angularDamping)) {
      return false;
    }
    body.desc.limitRotation = boolField(item, "limitRotation", true);
    if (body.desc.shape != physim::ShapeKind::Circle) {
      body.desc.limitRotation = true;
    }
    body.desc.collisionLayers = physim::kDefaultCollisionLayers;
    if (item.Has("collisionLayers")) {
      int layers = 0;
      if (!readInt(item.Get("collisionLayers"), layers) || layers < 0 || layers > 65535) {
        return false;
      }
      body.desc.collisionLayers = static_cast<std::uint16_t>(layers);
    }
    body.lifetime.enabled = boolField(item, "lifetimeEnabled", false);
    if (!numberField(item, "lifetimeDuration", 0.0f, body.lifetime.duration) ||
        !numberField(item, "lifetimeRemaining", 0.0f, body.lifetime.remaining)) {
      return false;
    }
    if (item.Has("emitterId") && !readUint32(item.Get("emitterId"), body.emitterId)) {
      return false;
    }
    if (item.Has("vertices") && item.Get("vertices").IsArray()) {
      const Napi::Array vertices = item.Get("vertices").As<Napi::Array>();
      for (std::uint32_t v = 0; v < vertices.Length(); ++v) {
        if (!vertices.Get(v).IsObject()) {
          return false;
        }
        const Napi::Object vertex = vertices.Get(v).As<Napi::Object>();
        physim::Vec2 point;
        if (!numberField(vertex, "x", 0.0f, point.x) || !numberField(vertex, "y", 0.0f, point.y)) {
          return false;
        }
        body.desc.vertices.push_back(point);
      }
    }
    body.awake = boolField(item, "awake", true);
    if (!item.Has("figures") || !item.Get("figures").IsArray()) {
      return false;
    }
    {
      const Napi::Array figures = item.Get("figures").As<Napi::Array>();
      if (figures.Length() == 0) {
        return false;
      }
      for (std::uint32_t f = 0; f < figures.Length(); ++f) {
        if (!figures.Get(f).IsObject()) {
          return false;
        }
        const Napi::Object figureItem = figures.Get(f).As<Napi::Object>();
        physim::FigureStaticDesc figure;
        std::uint32_t figureShape = 0;
        if (!readUint32(figureItem.Get("id"), figure.id) || figure.id == 0 || !readUint32(figureItem.Get("shape"), figureShape) || figureShape > 2) {
          return false;
        }
        figure.shape = static_cast<physim::ShapeKind>(figureShape);
        figure.bodyId = body.desc.id;
        if (figureItem.Has("bodyId")) {
          std::uint32_t owner = 0;
          if (!readUint32(figureItem.Get("bodyId"), owner) || owner != body.desc.id) {
            return false;
          }
        }
        if (figureItem.Has("color") && figureItem.Get("color").IsObject()) {
          const Napi::Object color = figureItem.Get("color").As<Napi::Object>();
          int r = 200;
          int g = 200;
          int b = 200;
          if (!intField(color, "r", 200, r) || !intField(color, "g", 200, g) || !intField(color, "b", 200, b)) {
            return false;
          }
          figure.color = {static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b)};
        }
        figure.showBorder = boolField(figureItem, "showBorder", true);
        if (figureItem.Has("text") && figureItem.Get("text").IsString()) {
          figure.text = figureItem.Get("text").As<Napi::String>().Utf8Value();
        }
        if (!numberField(figureItem, "radius", 0.0f, figure.radius) || !numberField(figureItem, "halfWidth", 0.0f, figure.halfWidth) ||
            !numberField(figureItem, "halfHeight", 0.0f, figure.halfHeight) || !numberField(figureItem, "density", 1.0f, figure.density) ||
            !numberField(figureItem, "friction", 0.4f, figure.friction) || !numberField(figureItem, "restitution", 0.1f, figure.restitution) ||
            !numberField(figureItem, "localX", 0.0f, figure.localX) || !numberField(figureItem, "localY", 0.0f, figure.localY) ||
            !numberField(figureItem, "localAngle", 0.0f, figure.localAngle)) {
          return false;
        }
        figure.limitRotation = boolField(figureItem, "limitRotation", true);
        figure.collisionLayers = physim::kDefaultCollisionLayers;
        if (figureItem.Has("collisionLayers")) {
          int layers = 0;
          if (!readInt(figureItem.Get("collisionLayers"), layers) || layers < 0 || layers > 65535) {
            return false;
          }
          figure.collisionLayers = static_cast<std::uint16_t>(layers);
        }
        figure.sensor = boolField(figureItem, "sensor", false);
        figure.contactEvents = boolField(figureItem, "contactEvents", false);
        if (figure.sensor) {
          figure.contactEvents = false;
        }
        if (figureItem.Has("vertices") && figureItem.Get("vertices").IsArray()) {
          const Napi::Array vertices = figureItem.Get("vertices").As<Napi::Array>();
          for (std::uint32_t v = 0; v < vertices.Length(); ++v) {
            if (!vertices.Get(v).IsObject()) {
              return false;
            }
            const Napi::Object vertex = vertices.Get(v).As<Napi::Object>();
            physim::Vec2 point;
            if (!numberField(vertex, "x", 0.0f, point.x) || !numberField(vertex, "y", 0.0f, point.y)) {
              return false;
            }
            figure.vertices.push_back(point);
          }
        }
        body.figures.push_back(figure);
      }
    }
    capture.bodies.push_back(std::move(body));
  }
  if (root.Has("joints") && !root.Get("joints").IsUndefined() && !root.Get("joints").IsNull()) {
    if (!root.Get("joints").IsArray()) {
      return false;
    }
    const Napi::Array joints = root.Get("joints").As<Napi::Array>();
    capture.joints.reserve(joints.Length());
    for (std::uint32_t i = 0; i < joints.Length(); ++i) {
      if (!joints.Get(i).IsObject()) {
        return false;
      }
      const Napi::Object item = joints.Get(i).As<Napi::Object>();
      physim::JointRecord joint;
      std::uint32_t kind = 0;
      if (!readUint32(item.Get("id"), joint.id) || joint.id == 0 || !readUint32(item.Get("kind"), kind) || kind > 6) {
        return false;
      }
      joint.kind = static_cast<physim::JointKind>(kind);
      if (!readUint32(item.Get("bodyA"), joint.bodyA) || !readUint32(item.Get("bodyB"), joint.bodyB)) {
        return false;
      }
      if (!item.Has("figureA") || !readUint32(item.Get("figureA"), joint.figureA) || !item.Has("figureB") ||
          !readUint32(item.Get("figureB"), joint.figureB)) {
        return false;
      }
      if ((joint.bodyA == 0 && joint.figureA != 0) || (joint.bodyB == 0 && joint.figureB != 0) || (joint.bodyA != 0 && joint.figureA == 0) ||
          (joint.bodyB != 0 && joint.figureB == 0)) {
        return false;
      }
      joint.collideConnected = boolField(item, "collideConnected", false);
      joint.enableLimit = boolField(item, "enableLimit", false);
      joint.enableMotor = boolField(item, "enableMotor", false);
      joint.enableSpring = boolField(item, "enableSpring", false);
      if (!numberField(item, "localAnchorAx", 0.0f, joint.localAnchorA.x) || !numberField(item, "localAnchorAy", 0.0f, joint.localAnchorA.y) ||
          !numberField(item, "localAnchorBx", 0.0f, joint.localAnchorB.x) || !numberField(item, "localAnchorBy", 0.0f, joint.localAnchorB.y) ||
          !numberField(item, "localAngleA", 0.0f, joint.localAngleA) || !numberField(item, "localAngleB", 0.0f, joint.localAngleB) ||
          !numberField(item, "restLength", 1.0f, joint.restLength) || !numberField(item, "lowerLimit", 0.0f, joint.lowerLimit) ||
          !numberField(item, "upperLimit", 0.0f, joint.upperLimit) || !numberField(item, "motorSpeed", 0.0f, joint.motorSpeed) ||
          !numberField(item, "maxMotorForce", 0.0f, joint.maxMotorForce) || !numberField(item, "hertz", 0.0f, joint.hertz) ||
          !numberField(item, "dampingRatio", 0.0f, joint.dampingRatio) || !numberField(item, "linearHertz", 0.0f, joint.linearHertz) ||
          !numberField(item, "linearDampingRatio", 0.0f, joint.linearDampingRatio) ||
          !numberField(item, "angularHertz", 0.0f, joint.angularHertz) ||
          !numberField(item, "angularDampingRatio", 0.0f, joint.angularDampingRatio) || !numberField(item, "target", 0.0f, joint.target) ||
          !numberField(item, "lowerSpringForce", -physim::kUnlimitedSpringForce, joint.lowerSpringForce) ||
          !numberField(item, "upperSpringForce", physim::kUnlimitedSpringForce, joint.upperSpringForce) ||
          !numberField(item, "displayWidth", physim::kDefaultJointDisplayWidth, joint.displayWidth)) {
        return false;
      }
      joint.brake = boolField(item, "brake", false);
      joint.rigidSync = boolField(item, "rigidSync", false);
      if (item.Has("phaseA") || item.Has("phaseB") || item.Has("phaseTarget")) {
        if (!item.Get("phaseA").IsNumber() || !item.Get("phaseB").IsNumber() || !item.Get("phaseTarget").IsNumber()) {
          return false;
        }
        joint.phaseA = item.Get("phaseA").As<Napi::Number>().DoubleValue();
        joint.phaseB = item.Get("phaseB").As<Napi::Number>().DoubleValue();
        joint.phaseTarget = item.Get("phaseTarget").As<Napi::Number>().DoubleValue();
        if (!std::isfinite(joint.phaseA) || !std::isfinite(joint.phaseB) || !std::isfinite(joint.phaseTarget)) {
          return false;
        }
        joint.phaseStored = true;
      }
      int colorR = physim::kDefaultJointColorR;
      int colorG = physim::kDefaultJointColorG;
      int colorB = physim::kDefaultJointColorB;
      if (item.Has("colorR")) {
        if (!readInt(item.Get("colorR"), colorR)) {
          return false;
        }
      }
      if (item.Has("colorG")) {
        if (!readInt(item.Get("colorG"), colorG)) {
          return false;
        }
      }
      if (item.Has("colorB")) {
        if (!readInt(item.Get("colorB"), colorB)) {
          return false;
        }
      }
      joint.color = {static_cast<std::uint8_t>(std::clamp(colorR, 0, 255)), static_cast<std::uint8_t>(std::clamp(colorG, 0, 255)),
                     static_cast<std::uint8_t>(std::clamp(colorB, 0, 255))};
      capture.joints.push_back(joint);
    }
  }
  if (root.Has("emitters") && !root.Get("emitters").IsUndefined() && !root.Get("emitters").IsNull()) {
    if (!root.Get("emitters").IsArray()) {
      return false;
    }
    const Napi::Array emitters = root.Get("emitters").As<Napi::Array>();
    capture.emitters.reserve(emitters.Length());
    for (std::uint32_t i = 0; i < emitters.Length(); ++i) {
      if (!emitters.Get(i).IsObject()) {
        return false;
      }
      const Napi::Object item = emitters.Get(i).As<Napi::Object>();
      physim::EmitterRecord emitter;
      if (!readUint32(item.Get("id"), emitter.id) || emitter.id == 0 || !numberField(item, "x", 0.0f, emitter.x) ||
          !numberField(item, "y", 0.0f, emitter.y) || !numberField(item, "angle", 0.0f, emitter.angle) ||
          !numberField(item, "rate", 1.0f, emitter.rate) || !numberField(item, "speed", 0.0f, emitter.speed) ||
          !numberField(item, "omega", 0.0f, emitter.omega) || !numberField(item, "ttlSeconds", 0.0f, emitter.ttlSeconds) ||
          !numberField(item, "emitIntervalRemaining", 0.0f, emitter.emitIntervalRemaining)) {
        return false;
      }
      emitter.enabled = boolField(item, "enabled", true);
      emitter.ttlEnabled = boolField(item, "ttlEnabled", false);
      if (!intField(item, "burst", 1, emitter.burst) || !intField(item, "maxAlive", physim::kDefaultEmitterMaxAlive, emitter.maxAlive)) {
        return false;
      }
      if (!item.Has("template") || !item.Get("template").IsObject()) {
        return false;
      }
      {
        const Napi::Object templ = item.Get("template").As<Napi::Object>();
        int shape = 0;
        int kind = 0;
        if (!intField(templ, "shape", 0, shape) || shape < 0 || shape > 2 || !intField(templ, "kind", 0, kind) || kind < 0 || kind > 1) {
          return false;
        }
        emitter.templ.shape = static_cast<physim::ShapeKind>(shape);
        emitter.templ.kind = static_cast<physim::BodyKind>(kind);
        if (!templ.Has("color") || !templ.Get("color").IsObject()) {
          return false;
        }
        const Napi::Object color = templ.Get("color").As<Napi::Object>();
        int r = 0;
        int g = 0;
        int b = 0;
        if (!color.Has("r") || !color.Has("g") || !color.Has("b") || !readInt(color.Get("r"), r) || !readInt(color.Get("g"), g) ||
            !readInt(color.Get("b"), b)) {
          return false;
        }
        emitter.templ.color = {static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b)};
        if (!templ.Has("radius") || !templ.Has("halfWidth") || !templ.Has("halfHeight") || !templ.Has("density") || !templ.Has("friction") ||
            !templ.Has("restitution") || !numberField(templ, "radius", 0.2f, emitter.templ.radius) ||
            !numberField(templ, "halfWidth", 0.25f, emitter.templ.halfWidth) || !numberField(templ, "halfHeight", 0.25f, emitter.templ.halfHeight) ||
            !numberField(templ, "density", 1.0f, emitter.templ.density) || !numberField(templ, "friction", 0.4f, emitter.templ.friction) ||
            !numberField(templ, "restitution", 0.1f, emitter.templ.restitution)) {
          return false;
        }
        if (!templ.Has("limitRotation") || !templ.Get("limitRotation").IsBoolean() || !templ.Has("showBorder") ||
            !templ.Get("showBorder").IsBoolean() || !templ.Has("sensor") || !templ.Get("sensor").IsBoolean() ||
            !templ.Has("contactEvents") || !templ.Get("contactEvents").IsBoolean() || !templ.Has("collisionLayers")) {
          return false;
        }
        emitter.templ.limitRotation = templ.Get("limitRotation").As<Napi::Boolean>().Value();
        emitter.templ.showBorder = templ.Get("showBorder").As<Napi::Boolean>().Value();
        emitter.templ.sensor = templ.Get("sensor").As<Napi::Boolean>().Value();
        emitter.templ.contactEvents = emitter.templ.sensor ? false : templ.Get("contactEvents").As<Napi::Boolean>().Value();
        {
          int layers = 1;
          if (!readInt(templ.Get("collisionLayers"), layers) || layers < 0 || layers > 65535) {
            return false;
          }
          emitter.templ.collisionLayers = static_cast<std::uint16_t>(layers);
        }
        if (templ.Has("text") && templ.Get("text").IsString()) {
          emitter.templ.text = templ.Get("text").As<Napi::String>().Utf8Value();
        }
        if (templ.Has("vertices") && templ.Get("vertices").IsArray()) {
          const Napi::Array vertices = templ.Get("vertices").As<Napi::Array>();
          for (std::uint32_t v = 0; v < vertices.Length(); ++v) {
            if (!vertices.Get(v).IsObject()) {
              return false;
            }
            const Napi::Object vertex = vertices.Get(v).As<Napi::Object>();
            physim::Vec2 point;
            if (!numberField(vertex, "x", 0.0f, point.x) || !numberField(vertex, "y", 0.0f, point.y)) {
              return false;
            }
            emitter.templ.vertices.push_back(point);
          }
        }
        if (templ.Has("bodyScriptId") && !readUint32(templ.Get("bodyScriptId"), emitter.templ.bodyScriptId)) {
          return false;
        }
        emitter.templ.bodyScriptEnabled = boolField(templ, "bodyScriptEnabled", true);
        if (templ.Has("figureScriptId") && !readUint32(templ.Get("figureScriptId"), emitter.templ.figureScriptId)) {
          return false;
        }
        emitter.templ.figureScriptEnabled = boolField(templ, "figureScriptEnabled", true);
      }
      capture.emitters.push_back(emitter);
    }
  }
  if (root.Has("scripts") && !root.Get("scripts").IsUndefined() && !root.Get("scripts").IsNull()) {
    if (!root.Get("scripts").IsObject()) {
      return false;
    }
    const Napi::Object scripts = root.Get("scripts").As<Napi::Object>();
    if (scripts.Has("nextScriptId") && !readUint32(scripts.Get("nextScriptId"), capture.scripts.nextScriptId)) {
      return false;
    }
    if (scripts.Has("scripts")) {
      if (!scripts.Get("scripts").IsArray()) {
        return false;
      }
      const Napi::Array resources = scripts.Get("scripts").As<Napi::Array>();
      capture.scripts.scripts.reserve(resources.Length());
      for (std::uint32_t i = 0; i < resources.Length(); ++i) {
        if (!resources.Get(i).IsObject()) {
          return false;
        }
        const Napi::Object item = resources.Get(i).As<Napi::Object>();
        physim::ScriptResource script;
        if (!readUint32(item.Get("id"), script.id) || !item.Has("name") || !item.Get("name").IsString() || !item.Has("source") ||
            !item.Get("source").IsString() || !item.Has("ownerKind") || !item.Get("ownerKind").IsString()) {
          return false;
        }
        script.name = item.Get("name").As<Napi::String>().Utf8Value();
        script.source = item.Get("source").As<Napi::String>().Utf8Value();
        if (!physim::parseScriptOwnerKind(item.Get("ownerKind").As<Napi::String>().Utf8Value(), script.ownerKind)) {
          return false;
        }
        capture.scripts.scripts.push_back(std::move(script));
      }
    }
    if (scripts.Has("bindings")) {
      if (!scripts.Get("bindings").IsArray()) {
        return false;
      }
      const Napi::Array bindings = scripts.Get("bindings").As<Napi::Array>();
      capture.scripts.bindings.reserve(bindings.Length());
      for (std::uint32_t i = 0; i < bindings.Length(); ++i) {
        if (!bindings.Get(i).IsObject()) {
          return false;
        }
        const Napi::Object item = bindings.Get(i).As<Napi::Object>();
        physim::ScriptBinding binding;
        if (!item.Has("ownerKind") || !item.Get("ownerKind").IsString() || !readUint32(item.Get("ownerId"), binding.ownerId) ||
            !readUint32(item.Get("scriptId"), binding.scriptId)) {
          return false;
        }
        if (!physim::parseScriptOwnerKind(item.Get("ownerKind").As<Napi::String>().Utf8Value(), binding.ownerKind)) {
          return false;
        }
        binding.enabled = boolField(item, "enabled", true);
        capture.scripts.bindings.push_back(binding);
      }
    }
    if (scripts.Has("globals")) {
      if (!scripts.Get("globals").IsArray()) {
        return false;
      }
      const Napi::Array globals = scripts.Get("globals").As<Napi::Array>();
      for (std::uint32_t i = 0; i < globals.Length(); ++i) {
        if (!globals.Get(i).IsObject()) {
          return false;
        }
        const Napi::Object item = globals.Get(i).As<Napi::Object>();
        if (!item.Has("name") || !item.Get("name").IsString() || !item.Has("type") || !item.Get("type").IsString()) {
          return false;
        }
        physim::ScriptGlobalDecl decl;
        decl.name = item.Get("name").As<Napi::String>().Utf8Value();
        decl.type = item.Get("type").As<Napi::String>().Utf8Value();
        if (item.Has("value") && item.Get("value").IsString()) {
          decl.value = item.Get("value").As<Napi::String>().Utf8Value();
        }
        capture.scripts.globals.push_back(std::move(decl));
      }
    }
  }
  return true;
}

bool jointCreateFromJs(const Napi::Value& value, physim::JointCreateDesc& desc) {
  if (!value.IsObject()) {
    return false;
  }
  const Napi::Object obj = value.As<Napi::Object>();
  std::uint32_t kind = 0;
  if (obj.Has("kind") && obj.Get("kind").IsString()) {
    const std::string name = obj.Get("kind").As<Napi::String>().Utf8Value();
    if (name == "revolute") {
      kind = 0;
    } else if (name == "weld") {
      kind = 1;
    } else if (name == "distance") {
      kind = 2;
    } else if (name == "prismatic") {
      kind = 3;
    } else if (name == "wheel") {
      kind = 4;
    } else if (name == "coupling") {
      kind = 5;
    } else if (name == "belt") {
      kind = 6;
    } else {
      return false;
    }
  } else if (!readUint32(obj.Get("kind"), kind) || kind > 6) {
    return false;
  }
  desc.kind = static_cast<physim::JointKind>(kind);
  if (!readUint32(obj.Get("bodyA"), desc.bodyA) || !readUint32(obj.Get("bodyB"), desc.bodyB)) {
    return false;
  }
  if (!numberField(obj, "anchorAx", 0.0f, desc.anchorAx) || !numberField(obj, "anchorAy", 0.0f, desc.anchorAy) ||
      !numberField(obj, "anchorBx", 0.0f, desc.anchorBx) || !numberField(obj, "anchorBy", 0.0f, desc.anchorBy) ||
      !numberField(obj, "axisX", 1.0f, desc.axisX) || !numberField(obj, "axisY", 0.0f, desc.axisY)) {
    return false;
  }
  desc.collideConnected = boolField(obj, "collideConnected", false);
  if (obj.Has("figureA") && !obj.Get("figureA").IsNull() && !obj.Get("figureA").IsUndefined() &&
      !readUint32(obj.Get("figureA"), desc.figureA)) {
    return false;
  }
  if (obj.Has("figureB") && !obj.Get("figureB").IsNull() && !obj.Get("figureB").IsUndefined() &&
      !readUint32(obj.Get("figureB"), desc.figureB)) {
    return false;
  }
  return true;
}

bool jointPatchFromJs(const Napi::Value& value, physim::JointPatch& patch) {
  if (!value.IsObject()) {
    return false;
  }
  const Napi::Object obj = value.As<Napi::Object>();
  auto readBool = [&](const char* name, bool& flag, bool& out) {
    if (!obj.Has(name)) {
      return true;
    }
    if (!obj.Get(name).IsBoolean()) {
      return false;
    }
    flag = true;
    out = obj.Get(name).As<Napi::Boolean>().Value();
    return true;
  };
  auto readNum = [&](const char* name, bool& flag, float& out) {
    if (!obj.Has(name)) {
      return true;
    }
    if (!readFiniteFloat(obj.Get(name), out)) {
      return false;
    }
    flag = true;
    return true;
  };
  return readBool("collideConnected", patch.hasCollideConnected, patch.collideConnected) &&
         readBool("enableLimit", patch.hasEnableLimit, patch.enableLimit) &&
         readBool("enableMotor", patch.hasEnableMotor, patch.enableMotor) &&
         readBool("enableSpring", patch.hasEnableSpring, patch.enableSpring) &&
         readNum("restLength", patch.hasRestLength, patch.restLength) && readNum("lowerLimit", patch.hasLowerLimit, patch.lowerLimit) &&
         readNum("upperLimit", patch.hasUpperLimit, patch.upperLimit) && readNum("motorSpeed", patch.hasMotorSpeed, patch.motorSpeed) &&
         readNum("maxMotorForce", patch.hasMaxMotorForce, patch.maxMotorForce) && readNum("hertz", patch.hasHertz, patch.hertz) &&
         readNum("dampingRatio", patch.hasDampingRatio, patch.dampingRatio) &&
         readNum("linearHertz", patch.hasLinearHertz, patch.linearHertz) &&
         readNum("linearDampingRatio", patch.hasLinearDampingRatio, patch.linearDampingRatio) &&
         readNum("angularHertz", patch.hasAngularHertz, patch.angularHertz) &&
         readNum("angularDampingRatio", patch.hasAngularDampingRatio, patch.angularDampingRatio) &&
         readNum("target", patch.hasTarget, patch.target) && readBool("brake", patch.hasBrake, patch.brake) &&
         readBool("rigidSync", patch.hasRigidSync, patch.rigidSync) &&
         readNum("lowerSpringForce", patch.hasLowerSpringForce, patch.lowerSpringForce) &&
         readNum("upperSpringForce", patch.hasUpperSpringForce, patch.upperSpringForce) &&
         readNum("stiffnessNm", patch.hasStiffnessNm, patch.stiffnessNm) &&
         readNum("displayWidth", patch.hasDisplayWidth, patch.displayWidth) &&
         [&]() {
           if (!obj.Has("color") || !obj.Get("color").IsObject()) {
             return true;
           }
           const Napi::Object color = obj.Get("color").As<Napi::Object>();
           int r = 0;
           int g = 0;
           int b = 0;
           if (!readInt(color.Get("r"), r) || !readInt(color.Get("g"), g) || !readInt(color.Get("b"), b)) {
             return false;
           }
           patch.hasColor = true;
           patch.color = {static_cast<std::uint8_t>(std::clamp(r, 0, 255)), static_cast<std::uint8_t>(std::clamp(g, 0, 255)),
                          static_cast<std::uint8_t>(std::clamp(b, 0, 255))};
           return true;
         }() &&
         !physim::jointPatchEmpty(patch);
}

Napi::Value CreateJoint(const Napi::CallbackInfo& info) {
  physim::JointCreateDesc desc;
  if (info.Length() < 1 || !jointCreateFromJs(info[0], desc)) {
    return Napi::Number::New(info.Env(), 0);
  }
  return Napi::Number::New(info.Env(), sim().createJoint(desc, epochArg(info, 1)));
}

Napi::Value DestroyJoint(const Napi::CallbackInfo& info) {
  std::uint32_t id = 0;
  if (!readUint32(info[0], id)) {
    return Napi::Boolean::New(info.Env(), false);
  }
  return Napi::Boolean::New(info.Env(), sim().destroyJoint(id, epochArg(info, 1)));
}

Napi::Value SetJointWorldAnchor(const Napi::CallbackInfo& info) {
  std::uint32_t id = 0;
  if (!readUint32(info[0], id) || info.Length() < 4 || !info[1].IsBoolean()) {
    return Napi::Boolean::New(info.Env(), false);
  }
  float x = 0.0f;
  float y = 0.0f;
  if (!readFiniteFloat(info[2], x) || !readFiniteFloat(info[3], y)) {
    return Napi::Boolean::New(info.Env(), false);
  }
  return Napi::Boolean::New(info.Env(), sim().setJointWorldAnchor(id, info[1].As<Napi::Boolean>().Value(), x, y, epochArg(info, 4)));
}

Napi::Value SetJointProperties(const Napi::CallbackInfo& info) {
  std::uint32_t id = 0;
  physim::JointPatch patch;
  if (!readUint32(info[0], id) || info.Length() < 2 || !jointPatchFromJs(info[1], patch)) {
    return Napi::Boolean::New(info.Env(), false);
  }
  return Napi::Boolean::New(info.Env(), sim().setJointProperties(id, patch, epochArg(info, 2)));
}

Napi::Value GetJointProperties(const Napi::CallbackInfo& info) {
  std::uint32_t id = 0;
  physim::JointRecord joint;
  if (!readUint32(info[0], id) || !sim().jointProperties(id, joint)) {
    return info.Env().Null();
  }
  Napi::Object item = Napi::Object::New(info.Env());
  item.Set("id", joint.id);
  item.Set("kind", static_cast<int>(joint.kind));
  item.Set("bodyA", joint.bodyA);
  item.Set("bodyB", joint.bodyB);
  item.Set("collideConnected", joint.collideConnected);
  item.Set("enableLimit", joint.enableLimit);
  item.Set("enableMotor", joint.enableMotor);
  item.Set("enableSpring", joint.enableSpring);
  item.Set("restLength", joint.restLength);
  item.Set("lowerLimit", joint.lowerLimit);
  item.Set("upperLimit", joint.upperLimit);
  item.Set("motorSpeed", joint.motorSpeed);
  item.Set("maxMotorForce", joint.maxMotorForce);
  item.Set("hertz", joint.hertz);
  item.Set("dampingRatio", joint.dampingRatio);
  item.Set("linearHertz", joint.linearHertz);
  item.Set("linearDampingRatio", joint.linearDampingRatio);
  item.Set("angularHertz", joint.angularHertz);
  item.Set("angularDampingRatio", joint.angularDampingRatio);
  item.Set("target", joint.target);
  item.Set("brake", joint.brake);
  item.Set("lowerSpringForce", joint.lowerSpringForce);
  item.Set("upperSpringForce", joint.upperSpringForce);
  item.Set("colorR", joint.color.r);
  item.Set("colorG", joint.color.g);
  item.Set("colorB", joint.color.b);
  item.Set("displayWidth", joint.displayWidth);
  item.Set("rigidSync", joint.rigidSync);
  item.Set("phaseA", joint.phaseA);
  item.Set("phaseB", joint.phaseB);
  item.Set("phaseTarget", joint.phaseTarget);
  if (joint.kind == physim::JointKind::Distance) {
    const physim::SceneCapture capture = sim().captureScene();
    float currentLength = joint.restLength;
    float stiffnessNm = 0.0f;
    const physim::SceneBodyRecord* bodyA = nullptr;
    const physim::SceneBodyRecord* bodyB = nullptr;
    for (const physim::SceneBodyRecord& body : capture.bodies) {
      if (body.desc.id == joint.bodyA) {
        bodyA = &body;
      }
      if (body.desc.id == joint.bodyB) {
        bodyB = &body;
      }
    }
    auto worldAnchor = [](const physim::SceneBodyRecord* body, const physim::Vec2& local) {
      if (!body) {
        return local;
      }
      const float c = std::cos(body->angle);
      const float s = std::sin(body->angle);
      return physim::Vec2{body->x + local.x * c - local.y * s, body->y + local.x * s + local.y * c};
    };
    const physim::Vec2 a = worldAnchor(joint.bodyA == 0 ? nullptr : bodyA, joint.localAnchorA);
    const physim::Vec2 b = worldAnchor(joint.bodyB == 0 ? nullptr : bodyB, joint.localAnchorB);
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    currentLength = std::hypot(dx, dy);
    if (currentLength > 1.0e-5f) {
      const float nx = dx / currentLength;
      const float ny = dy / currentLength;
      float invMass = 0.0f;
      bool reliable = true;
      auto addBody = [&](const physim::SceneBodyRecord* body, const physim::Vec2& anchor) {
        if (!body || body->desc.kind != physim::BodyKind::Dynamic) {
          return;
        }
        if (!(body->mass > 0.0f) || !(body->inertia > 0.0f)) {
          reliable = false;
          return;
        }
        const float rx = anchor.x - body->x;
        const float ry = anchor.y - body->y;
        const float cross = rx * ny - ry * nx;
        invMass += 1.0f / body->mass + (cross * cross) / body->inertia;
      };
      addBody(bodyA, a);
      addBody(bodyB, b);
      if (reliable && invMass > 1.0e-8f) {
        const float meff = 1.0f / invMass;
        stiffnessNm = meff * (2.0f * 3.14159265358979323846f * joint.hertz) * (2.0f * 3.14159265358979323846f * joint.hertz);
      }
    }
    item.Set("currentLength", currentLength);
    item.Set("stiffnessNm", stiffnessNm);
  }
  if (joint.kind == physim::JointKind::Belt) {
    const physim::SceneCapture capture = sim().captureScene();
    float radiusA = 0.0f;
    float radiusB = 0.0f;
    float omegaA = 0.0f;
    float omegaB = 0.0f;
    for (const physim::SceneBodyRecord& body : capture.bodies) {
      if (body.desc.id == joint.bodyA) {
        radiusA = body.desc.radius;
        omegaA = body.omega;
      }
      if (body.desc.id == joint.bodyB) {
        radiusB = body.desc.radius;
        omegaB = body.omega;
      }
    }
    item.Set("radiusA", radiusA);
    item.Set("radiusB", radiusB);
    item.Set("ratio", radiusB > 1.0e-6f ? radiusA / radiusB : 0.0f);
    item.Set("omegaA", omegaA);
    item.Set("omegaB", omegaB);
    item.Set("slip", radiusA * omegaA - radiusB * omegaB);
  }
  if (joint.kind == physim::JointKind::Coupling || joint.kind == physim::JointKind::Belt) {
    float radiusA = joint.kind == physim::JointKind::Coupling ? 1.0f : 0.0f;
    float radiusB = radiusA;
    float omegaA = 0.0f;
    float omegaB = 0.0f;
    const physim::SceneCapture capture = sim().captureScene();
    for (const physim::SceneBodyRecord& body : capture.bodies) {
      if (body.desc.id == joint.bodyA) {
        radiusA = joint.kind == physim::JointKind::Coupling ? 1.0f : body.desc.radius;
        omegaA = body.omega;
      }
      if (body.desc.id == joint.bodyB) {
        radiusB = joint.kind == physim::JointKind::Coupling ? 1.0f : body.desc.radius;
        omegaB = body.omega;
      }
    }
    item.Set("speedError", radiusA * omegaA - radiusB * omegaB);
    const double phaseError = static_cast<double>(radiusA) * joint.phaseA - static_cast<double>(radiusB) * joint.phaseB - joint.phaseTarget;
    item.Set("phaseError", phaseError);
    item.Set("phaseErrorDeg", phaseError * 180.0 / 3.14159265358979323846 / std::max(1.0e-6f, radiusA));
  }
  return item;
}

bool readIdArray(const Napi::Value& value, std::vector<std::uint32_t>& out) {
  if (value.IsUndefined() || value.IsNull()) {
    return true;
  }
  if (!value.IsArray()) {
    return false;
  }
  const Napi::Array array = value.As<Napi::Array>();
  out.reserve(array.Length());
  for (std::uint32_t i = 0; i < array.Length(); ++i) {
    std::uint32_t id = 0;
    if (!readUint32(array.Get(i), id)) {
      return false;
    }
    out.push_back(id);
  }
  return true;
}

Napi::Value EditorOp(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();
  Napi::Object out = Napi::Object::New(env);
  out.Set("ok", false);
  out.Set("createdIds", Napi::Array::New(env, 0));
  if (info.Length() < 1 || !info[0].IsObject()) {
    return out;
  }
  const Napi::Object obj = info[0].As<Napi::Object>();
  if (!obj.Has("kind") || !obj.Get("kind").IsString()) {
    return out;
  }
  physim::EditorOp op;
  const std::string kind = obj.Get("kind").As<Napi::String>().Utf8Value();
  if (kind == "destroy") {
    op.kind = physim::EditorOpKind::Destroy;
  } else if (kind == "clone") {
    op.kind = physim::EditorOpKind::Clone;
  } else if (kind == "transform") {
    op.kind = physim::EditorOpKind::Transform;
  } else if (kind == "velocity") {
    op.kind = physim::EditorOpKind::Velocity;
  } else if (kind == "bodyKind") {
    op.kind = physim::EditorOpKind::Kind;
  } else if (kind == "convert") {
    op.kind = physim::EditorOpKind::Convert;
  } else if (kind == "flip") {
    op.kind = physim::EditorOpKind::Flip;
  } else if (kind == "createJoints") {
    op.kind = physim::EditorOpKind::CreateJoints;
  } else if (kind == "material") {
    op.kind = physim::EditorOpKind::Material;
  } else if (kind == "appearance") {
    op.kind = physim::EditorOpKind::Appearance;
  } else if (kind == "joints") {
    op.kind = physim::EditorOpKind::Joints;
  } else if (kind == "circle") {
    op.kind = physim::EditorOpKind::Circle;
  } else if (kind == "collisionLayers") {
    op.kind = physim::EditorOpKind::CollisionLayers;
  } else if (kind == "merge") {
    op.kind = physim::EditorOpKind::Merge;
  } else if (kind == "split") {
    op.kind = physim::EditorOpKind::Split;
  } else if (kind == "sensor") {
    op.kind = physim::EditorOpKind::Sensor;
  } else if (kind == "lifetime") {
    op.kind = physim::EditorOpKind::Lifetime;
  } else if (kind == "restartLifetime") {
    op.kind = physim::EditorOpKind::RestartLifetime;
  } else if (kind == "createEmitter") {
    op.kind = physim::EditorOpKind::CreateEmitter;
  } else if (kind == "destroyEmitter") {
    op.kind = physim::EditorOpKind::DestroyEmitter;
  } else if (kind == "emitterTransform") {
    op.kind = physim::EditorOpKind::EmitterTransform;
  } else if (kind == "emitterProps") {
    op.kind = physim::EditorOpKind::EmitterProps;
  } else if (kind == "emitterTemplate") {
    op.kind = physim::EditorOpKind::EmitterTemplate;
  } else if (kind == "fireEmitter") {
    op.kind = physim::EditorOpKind::FireEmitter;
  } else {
    return out;
  }
  if (!readIdArray(obj.Get("bodyIds"), op.bodyIds) || !readIdArray(obj.Get("jointIds"), op.jointIds) ||
      !readIdArray(obj.Get("jointPatchIds"), op.jointPatchIds) || !readIdArray(obj.Get("figureIds"), op.figureIds) ||
      !readIdArray(obj.Get("emitterIds"), op.emitterIds)) {
    return out;
  }
  op.lifetimeEnabled = boolField(obj, "lifetimeEnabled", false);
  op.lifetimeRestart = boolField(obj, "lifetimeRestart", false);
  if (obj.Has("lifetimeDuration") && !readFiniteFloat(obj.Get("lifetimeDuration"), op.lifetimeDuration)) {
    return out;
  }
  if (obj.Has("templateBodyId") && !readUint32(obj.Get("templateBodyId"), op.templateBodyId)) {
    return out;
  }
  if (obj.Has("emitter") && obj.Get("emitter").IsObject()) {
    const Napi::Object item = obj.Get("emitter").As<Napi::Object>();
    if (item.Has("id") && !readUint32(item.Get("id"), op.emitter.id)) {
      return out;
    }
    if (!numberField(item, "x", 0.0f, op.emitter.x) || !numberField(item, "y", 0.0f, op.emitter.y) ||
        !numberField(item, "angle", 0.0f, op.emitter.angle) || !numberField(item, "rate", 1.0f, op.emitter.rate) ||
        !numberField(item, "speed", 0.0f, op.emitter.speed) || !numberField(item, "omega", 0.0f, op.emitter.omega) ||
        !numberField(item, "ttlSeconds", 0.0f, op.emitter.ttlSeconds) ||
        !numberField(item, "emitIntervalRemaining", 0.0f, op.emitter.emitIntervalRemaining)) {
      return out;
    }
    op.emitter.enabled = boolField(item, "enabled", true);
    op.emitter.ttlEnabled = boolField(item, "ttlEnabled", false);
    if (!intField(item, "burst", 1, op.emitter.burst) || !intField(item, "maxAlive", physim::kDefaultEmitterMaxAlive, op.emitter.maxAlive)) {
      return out;
    }
    if (item.Has("template") && item.Get("template").IsObject()) {
      const Napi::Object templ = item.Get("template").As<Napi::Object>();
      int shape = 0;
      int kindValue = 0;
      if (!intField(templ, "shape", 0, shape) || shape < 0 || shape > 2 || !intField(templ, "kind", 0, kindValue) || kindValue < 0 ||
          kindValue > 1) {
        return out;
      }
      op.emitter.templ.shape = static_cast<physim::ShapeKind>(shape);
      op.emitter.templ.kind = static_cast<physim::BodyKind>(kindValue);
      if (!numberField(templ, "radius", 0.2f, op.emitter.templ.radius) || !numberField(templ, "halfWidth", 0.25f, op.emitter.templ.halfWidth) ||
          !numberField(templ, "halfHeight", 0.25f, op.emitter.templ.halfHeight) ||
          !numberField(templ, "density", 1.0f, op.emitter.templ.density) || !numberField(templ, "friction", 0.4f, op.emitter.templ.friction) ||
          !numberField(templ, "restitution", 0.1f, op.emitter.templ.restitution)) {
        return out;
      }
      op.emitter.templ.limitRotation = boolField(templ, "limitRotation", true);
      op.emitter.templ.sensor = boolField(templ, "sensor", false);
      op.emitter.templ.contactEvents = op.emitter.templ.sensor ? false : boolField(templ, "contactEvents", false);
      op.emitter.templ.showBorder = boolField(templ, "showBorder", true);
      if (templ.Has("text") && templ.Get("text").IsString()) {
        op.emitter.templ.text = templ.Get("text").As<Napi::String>().Utf8Value();
      }
      if (templ.Has("color") && templ.Get("color").IsObject()) {
        const Napi::Object color = templ.Get("color").As<Napi::Object>();
        int r = 200, g = 200, b = 200;
        intField(color, "r", 200, r);
        intField(color, "g", 200, g);
        intField(color, "b", 200, b);
        op.emitter.templ.color.r = static_cast<std::uint8_t>(std::max(0, std::min(255, r)));
        op.emitter.templ.color.g = static_cast<std::uint8_t>(std::max(0, std::min(255, g)));
        op.emitter.templ.color.b = static_cast<std::uint8_t>(std::max(0, std::min(255, b)));
      }
      int layers = 1;
      if (intField(templ, "collisionLayers", 1, layers) && layers >= 0 && layers <= 65535) {
        op.emitter.templ.collisionLayers = static_cast<std::uint16_t>(layers);
      }
      if (templ.Has("bodyScriptId") && !readUint32(templ.Get("bodyScriptId"), op.emitter.templ.bodyScriptId)) {
        return out;
      }
      op.emitter.templ.bodyScriptEnabled = boolField(templ, "bodyScriptEnabled", true);
      if (templ.Has("figureScriptId") && !readUint32(templ.Get("figureScriptId"), op.emitter.templ.figureScriptId)) {
        return out;
      }
      op.emitter.templ.figureScriptEnabled = boolField(templ, "figureScriptEnabled", true);
      if (templ.Has("vertices") && templ.Get("vertices").IsArray()) {
        const Napi::Array vertices = templ.Get("vertices").As<Napi::Array>();
        for (std::uint32_t v = 0; v < vertices.Length(); ++v) {
          if (!vertices.Get(v).IsObject()) {
            return out;
          }
          const Napi::Object vertex = vertices.Get(v).As<Napi::Object>();
          physim::Vec2 point;
          if (!numberField(vertex, "x", 0.0f, point.x) || !numberField(vertex, "y", 0.0f, point.y)) {
            return out;
          }
          op.emitter.templ.vertices.push_back(point);
        }
      }
    }
  }
  if (obj.Has("primaryId") && !readUint32(obj.Get("primaryId"), op.primaryId)) {
    return out;
  }
  if (obj.Has("dx") && !readFiniteFloat(obj.Get("dx"), op.dx)) {
    return out;
  }
  if (obj.Has("dy") && !readFiniteFloat(obj.Get("dy"), op.dy)) {
    return out;
  }
  op.horizontal = boolField(obj, "horizontal", true);
  if (obj.Has("bodyKind")) {
    int bodyKind = 0;
    if (!readInt(obj.Get("bodyKind"), bodyKind) || bodyKind < 0 || bodyKind > 1) {
      return out;
    }
    op.bodyKind = static_cast<physim::BodyKind>(bodyKind);
  }
  if (obj.Has("shape")) {
    int shape = 0;
    if (!readInt(obj.Get("shape"), shape) || shape < 0 || shape > 1) {
      return out;
    }
    op.shape = static_cast<physim::ShapeKind>(shape);
  }
  if (obj.Has("transforms") && obj.Get("transforms").IsArray()) {
    const Napi::Array transforms = obj.Get("transforms").As<Napi::Array>();
    for (std::uint32_t i = 0; i < transforms.Length(); ++i) {
      if (!transforms.Get(i).IsObject()) {
        return out;
      }
      const Napi::Object item = transforms.Get(i).As<Napi::Object>();
      physim::BodyTransformEdit edit;
      if (!readUint32(item.Get("id"), edit.id) || !readFiniteFloat(item.Get("x"), edit.x) || !readFiniteFloat(item.Get("y"), edit.y) ||
          !readFiniteFloat(item.Get("angle"), edit.angle)) {
        return out;
      }
      op.transforms.push_back(edit);
    }
  }
  if (obj.Has("velocities") && obj.Get("velocities").IsArray()) {
    const Napi::Array velocities = obj.Get("velocities").As<Napi::Array>();
    for (std::uint32_t i = 0; i < velocities.Length(); ++i) {
      if (!velocities.Get(i).IsObject()) {
        return out;
      }
      const Napi::Object item = velocities.Get(i).As<Napi::Object>();
      physim::BodyVelocityEdit edit;
      if (!readUint32(item.Get("id"), edit.id)) {
        return out;
      }
      if (item.Has("vx")) {
        if (!readFiniteFloat(item.Get("vx"), edit.vx)) {
          return out;
        }
        edit.hasVx = true;
      }
      if (item.Has("vy")) {
        if (!readFiniteFloat(item.Get("vy"), edit.vy)) {
          return out;
        }
        edit.hasVy = true;
      }
      if (item.Has("omega")) {
        if (!readFiniteFloat(item.Get("omega"), edit.omega)) {
          return out;
        }
        edit.hasOmega = true;
      }
      if (item.Has("speed")) {
        if (!readFiniteFloat(item.Get("speed"), edit.speed) || edit.speed < 0.0f) {
          return out;
        }
        edit.hasSpeed = true;
      }
      if (item.Has("heading")) {
        if (!readFiniteFloat(item.Get("heading"), edit.heading)) {
          return out;
        }
        edit.hasHeading = true;
      }
      op.velocities.push_back(edit);
    }
  }
  if (obj.Has("joints") && obj.Get("joints").IsArray()) {
    const Napi::Array joints = obj.Get("joints").As<Napi::Array>();
    for (std::uint32_t i = 0; i < joints.Length(); ++i) {
      physim::JointCreateDesc desc;
      if (!jointCreateFromJs(joints.Get(i), desc)) {
        return out;
      }
      op.joints.push_back(desc);
    }
  }
  if (obj.Has("jointPatch") && !jointPatchFromJs(obj.Get("jointPatch"), op.jointPatch)) {
    return out;
  }
  if (obj.Has("material") && !materialPatchFromJs(obj.Get("material"), op.material)) {
    return out;
  }
  if (obj.Has("appearance") && !appearancePatchFromJs(obj.Get("appearance"), op.appearance)) {
    return out;
  }
  if (obj.Has("circle") && !circlePatchFromJs(obj.Get("circle"), op.circle)) {
    return out;
  }
  if (obj.Has("collision") && obj.Get("collision").IsObject()) {
    const Napi::Object collision = obj.Get("collision").As<Napi::Object>();
    if (collision.Has("mask")) {
      int mask = 0;
      if (!readInt(collision.Get("mask"), mask) || mask < 0 || mask > 65535) {
        return out;
      }
      op.collision.hasMask = true;
      op.collision.mask = static_cast<std::uint16_t>(mask);
    }
    if (collision.Has("layer")) {
      int layer = 0;
      if (!readInt(collision.Get("layer"), layer) || layer < 1 || layer > 16) {
        return out;
      }
      op.collision.hasLayer = true;
      op.collision.layer = layer;
      op.collision.enabled = boolField(collision, "enabled", true);
    }
    if (!op.collision.hasMask && !op.collision.hasLayer) {
      return out;
    }
  } else if (op.kind == physim::EditorOpKind::CollisionLayers) {
    return out;
  }
  if (obj.Has("sensor") && obj.Get("sensor").IsObject()) {
    const Napi::Object sensor = obj.Get("sensor").As<Napi::Object>();
    if (sensor.Has("sensor")) {
      op.sensor.hasSensor = true;
      op.sensor.sensor = boolField(sensor, "sensor", false);
    }
    if (sensor.Has("contactEvents")) {
      op.sensor.hasContactEvents = true;
      op.sensor.contactEvents = boolField(sensor, "contactEvents", false);
    }
    if (!op.sensor.hasSensor && !op.sensor.hasContactEvents) {
      return out;
    }
  } else if (op.kind == physim::EditorOpKind::Sensor) {
    return out;
  }
  const physim::EditorOpResult result = sim().editorOp(op, epochArg(info, 1));
  out.Set("ok", result.ok);
  Napi::Array created = Napi::Array::New(env, result.createdIds.size());
  for (std::size_t i = 0; i < result.createdIds.size(); ++i) {
    created.Set(static_cast<std::uint32_t>(i), result.createdIds[i]);
  }
  out.Set("createdIds", created);
  out.Set("error", result.error);
  out.Set("changed", result.changed);
  return out;
}

Napi::Value CaptureScene(const Napi::CallbackInfo& info) {
  return captureToJs(info.Env(), sim().captureScene());
}

Napi::Value LoadScene(const Napi::CallbackInfo& info) {
  if (info.Length() < 1 || !info[0].IsObject()) {
    return Napi::Boolean::New(info.Env(), false);
  }
  physim::SceneCapture capture;
  if (!captureFromJs(info[0].As<Napi::Object>(), capture)) {
    return Napi::Boolean::New(info.Env(), false);
  }
  return Napi::Boolean::New(info.Env(), sim().loadScene(capture));
}

bool catalogFromJs(const Napi::Object& root, physim::ScriptCatalog& catalog) {
  catalog = {};
  if (root.Has("nextScriptId") && !readUint32(root.Get("nextScriptId"), catalog.nextScriptId)) {
    return false;
  }
  if (!root.Has("scripts") || !root.Get("scripts").IsArray() || !root.Has("bindings") || !root.Get("bindings").IsArray()) {
    return false;
  }
  const Napi::Array resources = root.Get("scripts").As<Napi::Array>();
  for (std::uint32_t i = 0; i < resources.Length(); ++i) {
    if (!resources.Get(i).IsObject()) {
      return false;
    }
    const Napi::Object item = resources.Get(i).As<Napi::Object>();
    physim::ScriptResource script;
    if (!readUint32(item.Get("id"), script.id) || !item.Has("name") || !item.Get("name").IsString() || !item.Has("source") ||
        !item.Get("source").IsString() || !item.Has("ownerKind") || !item.Get("ownerKind").IsString()) {
      return false;
    }
    script.name = item.Get("name").As<Napi::String>().Utf8Value();
    script.source = item.Get("source").As<Napi::String>().Utf8Value();
    if (!physim::parseScriptOwnerKind(item.Get("ownerKind").As<Napi::String>().Utf8Value(), script.ownerKind)) {
      return false;
    }
    catalog.scripts.push_back(std::move(script));
  }
  const Napi::Array bindings = root.Get("bindings").As<Napi::Array>();
  for (std::uint32_t i = 0; i < bindings.Length(); ++i) {
    if (!bindings.Get(i).IsObject()) {
      return false;
    }
    const Napi::Object item = bindings.Get(i).As<Napi::Object>();
    physim::ScriptBinding binding;
    if (!item.Has("ownerKind") || !item.Get("ownerKind").IsString() || !readUint32(item.Get("ownerId"), binding.ownerId) ||
        !readUint32(item.Get("scriptId"), binding.scriptId)) {
      return false;
    }
    if (!physim::parseScriptOwnerKind(item.Get("ownerKind").As<Napi::String>().Utf8Value(), binding.ownerKind)) {
      return false;
    }
    binding.enabled = boolField(item, "enabled", true);
    catalog.bindings.push_back(binding);
  }
  if (root.Has("globals")) {
    if (!root.Get("globals").IsArray()) {
      return false;
    }
    const Napi::Array globals = root.Get("globals").As<Napi::Array>();
    for (std::uint32_t i = 0; i < globals.Length(); ++i) {
      if (!globals.Get(i).IsObject()) {
        return false;
      }
      const Napi::Object item = globals.Get(i).As<Napi::Object>();
      if (!item.Has("name") || !item.Get("name").IsString() || !item.Has("type") || !item.Get("type").IsString()) {
        return false;
      }
      physim::ScriptGlobalDecl decl;
      decl.name = item.Get("name").As<Napi::String>().Utf8Value();
      decl.type = item.Get("type").As<Napi::String>().Utf8Value();
      if (item.Has("value") && item.Get("value").IsString()) {
        decl.value = item.Get("value").As<Napi::String>().Utf8Value();
      }
      catalog.globals.push_back(std::move(decl));
    }
  }
  return true;
}

Napi::Object catalogToJs(Napi::Env env, const physim::ScriptCatalog& catalog) {
  Napi::Object scripts = Napi::Object::New(env);
  scripts.Set("nextScriptId", catalog.nextScriptId);
  Napi::Array resources = Napi::Array::New(env, catalog.scripts.size());
  for (std::size_t i = 0; i < catalog.scripts.size(); ++i) {
    const physim::ScriptResource& script = catalog.scripts[i];
    Napi::Object item = Napi::Object::New(env);
    item.Set("id", script.id);
    item.Set("name", script.name);
    item.Set("ownerKind", physim::scriptOwnerKindName(script.ownerKind));
    item.Set("source", script.source);
    resources.Set(i, item);
  }
  scripts.Set("scripts", resources);
  Napi::Array bindings = Napi::Array::New(env, catalog.bindings.size());
  for (std::size_t i = 0; i < catalog.bindings.size(); ++i) {
    const physim::ScriptBinding& binding = catalog.bindings[i];
    Napi::Object item = Napi::Object::New(env);
    item.Set("ownerKind", physim::scriptOwnerKindName(binding.ownerKind));
    item.Set("ownerId", binding.ownerId);
    item.Set("scriptId", binding.scriptId);
    item.Set("enabled", binding.enabled);
    bindings.Set(i, item);
  }
  scripts.Set("bindings", bindings);
  Napi::Array globals = Napi::Array::New(env, catalog.globals.size());
  for (std::size_t i = 0; i < catalog.globals.size(); ++i) {
    Napi::Object item = Napi::Object::New(env);
    item.Set("name", catalog.globals[i].name);
    item.Set("type", catalog.globals[i].type);
    item.Set("value", catalog.globals[i].value);
    globals.Set(i, item);
  }
  scripts.Set("globals", globals);
  return scripts;
}

Napi::Value GetScriptState(const Napi::CallbackInfo& info) {
  const physim::Simulation::ScriptUiState state = sim().scriptState();
  Napi::Object out = Napi::Object::New(info.Env());
  out.Set("catalog", catalogToJs(info.Env(), state.catalog));
  out.Set("sceneEpoch", state.sceneEpoch);
  out.Set("permitted", state.permitted);
  Napi::Array logs = Napi::Array::New(info.Env(), state.logs.size());
  for (std::size_t i = 0; i < state.logs.size(); ++i) {
    const physim::ScriptLogEntry& entry = state.logs[i];
    Napi::Object item = Napi::Object::New(info.Env());
    item.Set("tick", Napi::Number::New(info.Env(), static_cast<double>(entry.tick)));
    item.Set("time", entry.time);
    item.Set("scriptId", entry.scriptId);
    item.Set("scriptName", entry.scriptName);
    item.Set("ownerKind", physim::scriptOwnerKindName(entry.ownerKind));
    item.Set("ownerId", entry.ownerId);
    item.Set("level", static_cast<int>(entry.level));
    item.Set("message", entry.message);
    item.Set("line", entry.line);
    logs.Set(i, item);
  }
  out.Set("logs", logs);
  Napi::Array problems = Napi::Array::New(info.Env(), state.problems.size());
  for (std::size_t i = 0; i < state.problems.size(); ++i) {
    const physim::ScriptProblem& problem = state.problems[i];
    Napi::Object item = Napi::Object::New(info.Env());
    item.Set("scriptId", problem.scriptId);
    item.Set("scriptName", problem.scriptName);
    item.Set("ownerKind", physim::scriptOwnerKindName(problem.ownerKind));
    item.Set("ownerId", problem.ownerId);
    item.Set("message", problem.message);
    item.Set("line", problem.line);
    item.Set("warning", problem.warning);
    problems.Set(i, item);
  }
  out.Set("problems", problems);
  Napi::Array globals = Napi::Array::New(info.Env(), state.globals.size());
  for (std::size_t i = 0; i < state.globals.size(); ++i) {
    Napi::Object item = Napi::Object::New(info.Env());
    item.Set("name", state.globals[i].name);
    item.Set("type", state.globals[i].type);
    item.Set("value", state.globals[i].value);
    item.Set("builtin", state.globals[i].builtin);
    item.Set("declared", state.globals[i].declared);
    item.Set("initial", state.globals[i].initial);
    globals.Set(i, item);
  }
  out.Set("globals", globals);
  Napi::Object stats = Napi::Object::New(info.Env());
  stats.Set("compileCount", Napi::Number::New(info.Env(), static_cast<double>(state.stats.compileCount)));
  stats.Set("compileMs", state.stats.compileMs);
  stats.Set("dispatchCount", Napi::Number::New(info.Env(), static_cast<double>(state.stats.dispatchCount)));
  stats.Set("dispatchMs", state.stats.dispatchMs);
  stats.Set("memoryBytes", Napi::Number::New(info.Env(), static_cast<double>(state.stats.memoryBytes)));
  stats.Set("permitted", state.stats.permitted);
  stats.Set("hasActiveHandlers", state.stats.hasActiveHandlers);
  out.Set("stats", stats);
  return out;
}

Napi::Value ApplyScriptCatalog(const Napi::CallbackInfo& info) {
  Napi::Object result = Napi::Object::New(info.Env());
  result.Set("ok", false);
  if (info.Length() < 1 || !info[0].IsObject()) {
    result.Set("error", "Некорректный каталог скриптов.");
    return result;
  }
  physim::ScriptCatalog catalog;
  if (!catalogFromJs(info[0].As<Napi::Object>(), catalog)) {
    result.Set("error", "Некорректный каталог скриптов.");
    return result;
  }
  std::uint32_t sceneEpoch = 0;
  if (info.Length() > 1 && info[1].IsNumber()) {
    sceneEpoch = info[1].As<Napi::Number>().Uint32Value();
  }
  std::string error;
  const bool ok = sim().applyScriptCatalog(catalog, error, sceneEpoch);
  result.Set("ok", ok);
  result.Set("error", error);
  return result;
}

Napi::Value SetScriptsEnabled(const Napi::CallbackInfo& info) {
  if (info.Length() < 1 || !info[0].IsBoolean()) {
    return Napi::Boolean::New(info.Env(), false);
  }
  std::uint32_t sceneEpoch = 0;
  if (info.Length() > 1 && info[1].IsNumber()) {
    sceneEpoch = info[1].As<Napi::Number>().Uint32Value();
  }
  sim().setScriptsEnabled(info[0].As<Napi::Boolean>().Value(), sceneEpoch);
  return Napi::Boolean::New(info.Env(), true);
}

Napi::Value SetScriptGlobal(const Napi::CallbackInfo& info) {
  Napi::Object result = Napi::Object::New(info.Env());
  result.Set("ok", false);
  if (info.Length() < 2 || !info[0].IsString() || !info[1].IsString()) {
    result.Set("error", "Некорректное поле global.");
    return result;
  }
  std::string error;
  const bool ok = sim().setScriptGlobal(info[0].As<Napi::String>().Utf8Value(), info[1].As<Napi::String>().Utf8Value(), error);
  result.Set("ok", ok);
  result.Set("error", error);
  return result;
}

Napi::Value ClearScriptLogs(const Napi::CallbackInfo& info) {
  (void)info;
  sim().clearScriptLogs();
  return info.Env().Undefined();
}

Napi::Value NewEmptyScene(const Napi::CallbackInfo& info) {
  if (info.Length() > 0 && info[0].IsObject()) {
    const Napi::Object config = info[0].As<Napi::Object>();
    float width = physim::kDefaultWorldWidth;
    float height = physim::kDefaultWorldHeight;
    if (!numberField(config, "width", width, width) || !numberField(config, "height", height, height) ||
        !physim::worldSizeValid(width, height)) {
      return info.Env().Undefined();
    }
    physim::SceneWalls walls = physim::allWallsEnabled();
    walls.left = boolField(config, "left", true);
    walls.right = boolField(config, "right", true);
    walls.bottom = boolField(config, "bottom", true);
    walls.top = boolField(config, "top", true);
    sim().newEmptyScene(width, height, walls);
    return info.Env().Undefined();
  }
  sim().newEmptyScene();
  return info.Env().Undefined();
}

Napi::Value LoadDemoScene(const Napi::CallbackInfo& info) {
  sim().loadDemoScene();
  return info.Env().Undefined();
}

Napi::Object Init(Napi::Env env, Napi::Object exports) {
  exports.Set("start", Napi::Function::New(env, Start));
  exports.Set("stop", Napi::Function::New(env, Stop));
  exports.Set("setPaused", Napi::Function::New(env, SetPaused));
  exports.Set("isPaused", Napi::Function::New(env, IsPaused));
  exports.Set("stepOnce", Napi::Function::New(env, StepOnce));
  exports.Set("resetScene", Napi::Function::New(env, ResetScene));
  exports.Set("setParams", Napi::Function::New(env, SetParams));
  exports.Set("pointerDown", Napi::Function::New(env, PointerDown));
  exports.Set("pointerMove", Napi::Function::New(env, PointerMove));
  exports.Set("pointerUp", Napi::Function::New(env, PointerUp));
  exports.Set("cancelDrag", Napi::Function::New(env, CancelDrag));
  exports.Set("spawnBody", Napi::Function::New(env, SpawnBody));
  exports.Set("destroyBody", Napi::Function::New(env, DestroyBody));
  exports.Set("setBodyTransform", Napi::Function::New(env, SetBodyTransform));
  exports.Set("setBodyKind", Napi::Function::New(env, SetBodyKind));
  exports.Set("setBodyMaterial", Napi::Function::New(env, SetBodyMaterial));
  exports.Set("setBodyAppearance", Napi::Function::New(env, SetBodyAppearance));
  exports.Set("setBodyCircle", Napi::Function::New(env, SetBodyCircle));
  exports.Set("createJoint", Napi::Function::New(env, CreateJoint));
  exports.Set("destroyJoint", Napi::Function::New(env, DestroyJoint));
  exports.Set("setJointProperties", Napi::Function::New(env, SetJointProperties));
  exports.Set("setJointWorldAnchor", Napi::Function::New(env, SetJointWorldAnchor));
  exports.Set("getJointProperties", Napi::Function::New(env, GetJointProperties));
  exports.Set("editorOp", Napi::Function::New(env, EditorOp));
  exports.Set("getSnapshot", Napi::Function::New(env, GetSnapshot));
  exports.Set("getStaticScene", Napi::Function::New(env, GetStaticScene));
  exports.Set("getStaticGeneration", Napi::Function::New(env, GetStaticGeneration));
  exports.Set("getFrame", Napi::Function::New(env, GetFrame));
  exports.Set("getSceneEpoch", Napi::Function::New(env, GetSceneEpoch));
  exports.Set("getCommandStats", Napi::Function::New(env, GetCommandStats));
  exports.Set("startVisualSuite", Napi::Function::New(env, StartVisualSuite));
  exports.Set("getVisualStatus", Napi::Function::New(env, GetVisualStatus));
  exports.Set("captureScene", Napi::Function::New(env, CaptureScene));
  exports.Set("loadScene", Napi::Function::New(env, LoadScene));
  exports.Set("newEmptyScene", Napi::Function::New(env, NewEmptyScene));
  exports.Set("loadDemoScene", Napi::Function::New(env, LoadDemoScene));
  exports.Set("getScriptState", Napi::Function::New(env, GetScriptState));
  exports.Set("applyScriptCatalog", Napi::Function::New(env, ApplyScriptCatalog));
  exports.Set("setScriptsEnabled", Napi::Function::New(env, SetScriptsEnabled));
  exports.Set("setScriptGlobal", Napi::Function::New(env, SetScriptGlobal));
  exports.Set("clearScriptLogs", Napi::Function::New(env, ClearScriptLogs));
  return exports;
}

NODE_API_MODULE(physim_native, Init)

}  // namespace
