#include "physim/scene_capture.hpp"
#include "physim/simulation.hpp"

#include <napi.h>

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
    bodies.Set(i, item);
  }
  root.Set("bodies", bodies);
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
    capture.bodies.push_back(std::move(body));
  }
  return true;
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
  return exports;
}

NODE_API_MODULE(physim_native, Init)

}  // namespace
