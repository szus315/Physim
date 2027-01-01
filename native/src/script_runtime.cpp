#include "physim/script_runtime.hpp"

#include "physim/physics_world.hpp"

#include <quickjs.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace physim {
namespace {

using Clock = std::chrono::steady_clock;

bool finiteNumber(double value) { return std::isfinite(value); }

std::string jsToString(JSContext* ctx, JSValueConst value) {
  const char* text = JS_ToCString(ctx, value);
  if (!text) {
    return {};
  }
  std::string out = text;
  JS_FreeCString(ctx, text);
  return out;
}

int exceptionLine(JSContext* ctx) {
  JSValue exception = JS_GetException(ctx);
  int line = 0;
  if (JS_IsObject(exception)) {
    JSValue lineVal = JS_GetPropertyStr(ctx, exception, "lineNumber");
    int32_t value = 0;
    if (!JS_IsUndefined(lineVal) && JS_ToInt32(ctx, &value, lineVal) == 0) {
      line = value;
    }
    JS_FreeValue(ctx, lineVal);
  }
  JS_Throw(ctx, exception);
  return line;
}

std::string takeException(JSContext* ctx, int& line) {
  line = exceptionLine(ctx);
  JSValue exception = JS_GetException(ctx);
  std::string text = jsToString(ctx, exception);
  JS_FreeValue(ctx, exception);
  return text.empty() ? "Ошибка выполнения скрипта." : text;
}

bool readNumber(JSContext* ctx, JSValueConst value, double& out) {
  return JS_ToFloat64(ctx, &out, value) == 0 && finiteNumber(out);
}

bool readUint(JSContext* ctx, JSValueConst value, std::uint32_t& out) {
  double number = 0.0;
  if (!readNumber(ctx, value, number) || number < 0.0 || number > 4294967295.0 || std::floor(number) != number) {
    return false;
  }
  out = static_cast<std::uint32_t>(number);
  return true;
}

JSValue makeVec2(JSContext* ctx, float x, float y) {
  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "x", JS_NewFloat64(ctx, x));
  JS_SetPropertyStr(ctx, obj, "y", JS_NewFloat64(ctx, y));
  return obj;
}

bool readVec2(JSContext* ctx, JSValueConst value, float& x, float& y) {
  if (!JS_IsObject(value)) {
    return false;
  }
  JSValue xv = JS_GetPropertyStr(ctx, value, "x");
  JSValue yv = JS_GetPropertyStr(ctx, value, "y");
  double dx = 0.0;
  double dy = 0.0;
  const bool ok = readNumber(ctx, xv, dx) && readNumber(ctx, yv, dy);
  JS_FreeValue(ctx, xv);
  JS_FreeValue(ctx, yv);
  if (!ok) {
    return false;
  }
  x = static_cast<float>(dx);
  y = static_cast<float>(dy);
  return std::isfinite(x) && std::isfinite(y);
}

std::uint64_t bindingKey(ScriptOwnerKind kind, std::uint32_t ownerId) {
  return (static_cast<std::uint64_t>(kind) << 32) | ownerId;
}

const char* eventHandlerName(FigureEventKind kind) {
  switch (kind) {
    case FigureEventKind::SensorEnter:
      return "onSensorEnter";
    case FigureEventKind::SensorExit:
      return "onSensorExit";
    case FigureEventKind::ContactBegin:
      return "onContactBegin";
    case FigureEventKind::ContactEnd:
      return "onContactEnd";
  }
  return "onSensorEnter";
}

}  // namespace

struct ScriptRuntime::Impl {
  JSRuntime* rt = nullptr;
  JSContext* ctx = nullptr;
  JSValue sceneObj = JS_UNDEFINED;
  JSValue globalObj = JS_UNDEFINED;
  JSValue consoleObj = JS_UNDEFINED;
  ScriptRuntime* host = nullptr;
  PhysicsWorld* world = nullptr;
  ScriptStepClock clock{};
  Clock::time_point stepDeadline{};
  Clock::time_point handlerDeadline{};
  int apiCalls = 0;
  int creates = 0;
  int logsThisStep = 0;
  bool interrupted = false;
  std::uint64_t compileCount = 0;
  double compileMs = 0.0;
  std::uint64_t dispatchCount = 0;
  double dispatchMs = 0.0;
  std::uint32_t currentScriptId = 0;
  std::string currentScriptName;
  ScriptOwnerKind currentOwnerKind = ScriptOwnerKind::Body;
  std::uint32_t currentOwnerId = 0;
  std::vector<ScriptBinding> stepBindings;
  std::unordered_set<std::uint64_t> warnedReporting;
  std::unordered_set<std::string> declaredGlobals;
  bool inOnEmit = false;

  struct Compiled {
    std::uint32_t id = 0;
    std::string source;
    std::string name;
    ScriptOwnerKind ownerKind = ScriptOwnerKind::Body;
    JSValue factory = JS_UNDEFINED;
    JSValue handlers = JS_UNDEFINED;
    JSValue onStart = JS_UNDEFINED;
    JSValue onStep = JS_UNDEFINED;
    JSValue onSensorEnter = JS_UNDEFINED;
    JSValue onSensorExit = JS_UNDEFINED;
    JSValue onContactBegin = JS_UNDEFINED;
    JSValue onContactEnd = JS_UNDEFINED;
    JSValue onEmit = JS_UNDEFINED;
    bool compiledOk = false;
    bool initialized = false;
    bool initFailed = false;
    std::string error;
    int line = 0;
  };

  struct Instance {
    JSValue state = JS_UNDEFINED;
    bool started = false;
    bool disabled = false;
  };

  std::unordered_map<std::uint32_t, Compiled> compiled;
  std::unordered_map<std::uint64_t, Instance> instances;
};

namespace {

ScriptRuntime::Impl* implOf(JSContext* ctx) {
  return static_cast<ScriptRuntime::Impl*>(JS_GetContextOpaque(ctx));
}

PhysicsWorld* worldOf(JSContext* ctx) {
  ScriptRuntime::Impl* impl = implOf(ctx);
  return impl ? impl->world : nullptr;
}

bool chargeApi(JSContext* ctx) {
  ScriptRuntime::Impl* impl = implOf(ctx);
  if (!impl) {
    JS_ThrowInternalError(ctx, "runtime missing");
    return false;
  }
  impl->apiCalls += 1;
  if (impl->apiCalls > kScriptApiCallsPerStep || Clock::now() > impl->stepDeadline) {
    JS_ThrowInternalError(ctx, "script step budget exceeded");
    return false;
  }
  return true;
}

bool ownerAlive(PhysicsWorld* world, ScriptOwnerKind kind, std::uint32_t id, std::uint32_t generation) {
  if (!world || (kind != ScriptOwnerKind::Scene && id == 0)) {
    return false;
  }
  if (kind == ScriptOwnerKind::Body) {
    return world->findStaticBody(id) != nullptr && world->bodyGeneration(id) == generation;
  }
  if (kind == ScriptOwnerKind::Figure) {
    return world->findFigure(id) != nullptr && world->figureGeneration(id) == generation;
  }
  if (kind == ScriptOwnerKind::Emitter) {
    return world->findEmitter(id) != nullptr && world->emitterGeneration(id) == generation;
  }
  if (scriptOwnerIsJoint(kind)) {
    const JointRecord* joint = world->findJoint(id);
    return joint != nullptr && scriptOwnerKindFromJoint(joint->kind) == kind && world->jointGeneration(id) == generation;
  }
  return kind == ScriptOwnerKind::Scene;
}

bool rejectOnEmitMutation(JSContext* ctx) {
  ScriptRuntime::Impl* impl = static_cast<ScriptRuntime::Impl*>(JS_GetContextOpaque(ctx));
  if (impl && impl->inOnEmit) {
    JS_ThrowInternalError(ctx, "onEmit cannot create, destroy, fire or change the emitter template");
    return true;
  }
  return false;
}

JSValue makeOwner(JSContext* ctx, ScriptOwnerKind kind, std::uint32_t id);
JSValue emitterTemplateGet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic);
JSValue emitterTemplateSet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic);

std::uint32_t thisId(JSContext* ctx, JSValueConst thisVal, std::uint32_t& generation) {
  JSValue idVal = JS_GetPropertyStr(ctx, thisVal, "id");
  JSValue genVal = JS_GetPropertyStr(ctx, thisVal, "_gen");
  std::uint32_t id = 0;
  std::uint32_t gen = 0;
  readUint(ctx, idVal, id);
  readUint(ctx, genVal, gen);
  JS_FreeValue(ctx, idVal);
  JS_FreeValue(ctx, genVal);
  generation = gen;
  return id;
}

JSValue bodyGet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)argc;
  (void)argv;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  if (!ownerAlive(world, ScriptOwnerKind::Body, id, gen)) {
    return JS_UNDEFINED;
  }
  BodyDynamicState state;
  float mass = 0.0f;
  float inertia = 0.0f;
  world->readBodyDynamic(id, state, mass, inertia);
  switch (magic) {
    case 1:
      return JS_NewFloat64(ctx, state.x);
    case 2:
      return JS_NewFloat64(ctx, state.y);
    case 3:
      return JS_NewFloat64(ctx, state.angle);
    case 4:
      return JS_NewFloat64(ctx, state.vx);
    case 5:
      return JS_NewFloat64(ctx, state.vy);
    case 6:
      return JS_NewFloat64(ctx, state.omega);
    case 7:
      return JS_NewFloat64(ctx, mass);
    case 8:
      return JS_NewFloat64(ctx, inertia);
    case 9: {
      BodyLifetime life;
      if (!world->bodyLifetime(id, life) || !life.enabled) {
        return JS_NewFloat64(ctx, 0.0);
      }
      return JS_NewFloat64(ctx, life.remaining);
    }
    case 10:
      return makeVec2(ctx, state.x, state.y);
    case 11:
      return makeVec2(ctx, state.vx, state.vy);
    case 12: {
      const BodyStaticDesc* body = world->findStaticBody(id);
      return JS_NewString(ctx, body && body->kind == BodyKind::Static ? "static" : "dynamic");
    }
    case 13: {
      const std::vector<std::uint32_t>& ids = world->bodyFigureIds(id);
      JSValue array = JS_NewArray(ctx);
      for (std::uint32_t i = 0; i < ids.size(); ++i) {
        JS_SetPropertyUint32(ctx, array, i, makeOwner(ctx, ScriptOwnerKind::Figure, ids[i]));
      }
      return array;
    }
    case 14: {
      const std::vector<std::uint32_t>& ids = world->bodyFigureIds(id);
      if (ids.size() != 1) {
        return JS_NULL;
      }
      return makeOwner(ctx, ScriptOwnerKind::Figure, ids.front());
    }
    case 15:
    case 16: {
      float linear = 0.0f;
      float angular = 0.0f;
      world->readBodyDamping(id, linear, angular);
      return JS_NewFloat64(ctx, magic == 15 ? linear : angular);
    }
    default:
      return JS_NewUint32(ctx, id);
  }
}

JSValue bodySet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  double number = 0.0;
  JSValueConst value = argc > 0 ? argv[0] : JS_UNDEFINED;
  if (!ownerAlive(world, ScriptOwnerKind::Body, id, gen)) {
    return JS_UNDEFINED;
  }
  if (magic == 10 || magic == 11) {
    float x = 0.0f;
    float y = 0.0f;
    if (!readVec2(ctx, value, x, y)) {
      return JS_ThrowTypeError(ctx, "expected {x, y} with finite numbers");
    }
    BodyDynamicState state;
    float mass = 0.0f;
    float inertia = 0.0f;
    world->readBodyDynamic(id, state, mass, inertia);
    if (magic == 10) {
      world->setBodyTransform(id, x, y, state.angle);
    } else {
      world->setBodyVelocity(id, true, x, true, y, false, 0);
    }
    return JS_UNDEFINED;
  }
  if (!readNumber(ctx, value, number)) {
    return JS_ThrowTypeError(ctx, "expected finite number");
  }
  if (magic == 1 || magic == 2 || magic == 3) {
    BodyDynamicState state;
    float mass = 0.0f;
    float inertia = 0.0f;
    world->readBodyDynamic(id, state, mass, inertia);
    if (magic == 1) {
      world->setBodyTransform(id, static_cast<float>(number), state.y, state.angle);
    } else if (magic == 2) {
      world->setBodyTransform(id, state.x, static_cast<float>(number), state.angle);
    } else {
      world->setBodyTransform(id, state.x, state.y, static_cast<float>(number));
    }
  } else if (magic == 4) {
    world->setBodyVelocity(id, true, static_cast<float>(number), false, 0, false, 0);
  } else if (magic == 5) {
    world->setBodyVelocity(id, false, 0, true, static_cast<float>(number), false, 0);
  } else if (magic == 6) {
    world->setBodyVelocity(id, false, 0, false, 0, true, static_cast<float>(number));
  } else if (magic == 9) {
    world->setBodyLifetime(id, number > 0.0, number > 0.0 ? static_cast<float>(number) : 0.0f, true);
  } else if (magic == 15 || magic == 16) {
    bool changed = false;
    world->setBodyDamping(id, magic == 15, static_cast<float>(number), magic == 16, static_cast<float>(number), changed);
  }
  return JS_UNDEFINED;
}

JSValue figureGet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)argc;
  (void)argv;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  const FigureStaticDesc* figure = world ? world->findFigure(id) : nullptr;
  if (!figure || world->figureGeneration(id) != gen) {
    return JS_UNDEFINED;
  }
  switch (magic) {
    case 1:
      return JS_NewUint32(ctx, figure->bodyId);
    case 2:
      return JS_NewFloat64(ctx, figure->radius);
    case 3:
      return JS_NewFloat64(ctx, figure->density);
    case 4:
      return JS_NewFloat64(ctx, figure->friction);
    case 5:
      return JS_NewFloat64(ctx, figure->restitution);
    case 6:
      return JS_NewUint32(ctx, figure->collisionLayers);
    case 7:
      return JS_NewBool(ctx, figure->sensor);
    case 8:
      return JS_NewBool(ctx, figure->contactEvents);
    case 9:
      return JS_NewString(ctx, figure->shape == ShapeKind::Box ? "box" : figure->shape == ShapeKind::Polygon ? "polygon" : "circle");
    case 10:
      return JS_NewFloat64(ctx, figure->halfWidth * 2.0f);
    case 11:
      return JS_NewFloat64(ctx, figure->halfHeight * 2.0f);
    case 12:
      return JS_NewFloat64(ctx, figure->localX);
    case 13:
      return JS_NewFloat64(ctx, figure->localY);
    case 14:
      return JS_NewFloat64(ctx, figure->localAngle);
    case 15: {
      JSValue color = JS_NewObject(ctx);
      JS_SetPropertyStr(ctx, color, "r", JS_NewUint32(ctx, figure->color.r));
      JS_SetPropertyStr(ctx, color, "g", JS_NewUint32(ctx, figure->color.g));
      JS_SetPropertyStr(ctx, color, "b", JS_NewUint32(ctx, figure->color.b));
      return color;
    }
    case 16:
      return JS_NewBool(ctx, figure->showBorder);
    case 17:
      return JS_NewString(ctx, figure->text.c_str());
    case 18:
      return JS_NewBool(ctx, figure->limitRotation);
    default:
      return JS_NewUint32(ctx, id);
  }
}

JSValue figureSet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  JSValueConst value = argc > 0 ? argv[0] : JS_UNDEFINED;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  if (!world || !world->findFigure(id) || world->figureGeneration(id) != gen) {
    return JS_UNDEFINED;
  }
  bool changed = false;
  if (magic == 2) {
    double number = 0.0;
    if (!readNumber(ctx, value, number)) {
      return JS_ThrowTypeError(ctx, "radius must be finite");
    }
    CirclePatch patch;
    patch.hasRadius = true;
    patch.radius = static_cast<float>(number);
    world->setFigureCircle(id, patch, changed);
  } else if (magic >= 3 && magic <= 5) {
    double number = 0.0;
    if (!readNumber(ctx, value, number)) {
      return JS_ThrowTypeError(ctx, "material must be finite");
    }
    MaterialPatch patch;
    patch.hasDensity = magic == 3;
    patch.hasFriction = magic == 4;
    patch.hasRestitution = magic == 5;
    patch.density = patch.friction = patch.restitution = static_cast<float>(number);
    world->setFigureMaterial(id, patch, changed);
  } else if (magic == 6) {
    std::uint32_t layers = 0;
    if (!readUint(ctx, value, layers) || layers > 65535) {
      return JS_ThrowTypeError(ctx, "collisionLayers must be 0..65535");
    }
    CollisionPatch patch;
    patch.hasMask = true;
    patch.mask = static_cast<std::uint16_t>(layers);
    world->setFigureCollisionLayers(id, patch, changed);
  } else if (magic == 7 || magic == 8) {
    SensorPatch patch;
    patch.hasSensor = magic == 7;
    patch.sensor = JS_ToBool(ctx, value) > 0;
    patch.hasContactEvents = magic == 8;
    patch.contactEvents = JS_ToBool(ctx, value) > 0;
    world->setFigureSensor(id, patch, changed);
  } else if (magic == 15) {
    if (!JS_IsObject(value)) {
      return JS_ThrowTypeError(ctx, "color must be {r, g, b}");
    }
    JSValue rv = JS_GetPropertyStr(ctx, value, "r");
    JSValue gv = JS_GetPropertyStr(ctx, value, "g");
    JSValue bv = JS_GetPropertyStr(ctx, value, "b");
    std::uint32_t r = 0, g = 0, b = 0;
    const bool ok = readUint(ctx, rv, r) && readUint(ctx, gv, g) && readUint(ctx, bv, b) && r <= 255 && g <= 255 && b <= 255;
    JS_FreeValue(ctx, rv);
    JS_FreeValue(ctx, gv);
    JS_FreeValue(ctx, bv);
    if (!ok) {
      return JS_ThrowTypeError(ctx, "color channels must be 0..255");
    }
    AppearancePatch patch;
    patch.hasColor = true;
    patch.color.r = static_cast<std::uint8_t>(r);
    patch.color.g = static_cast<std::uint8_t>(g);
    patch.color.b = static_cast<std::uint8_t>(b);
    world->setFigureAppearance(id, patch, changed);
  } else if (magic == 16) {
    AppearancePatch patch;
    patch.hasShowBorder = true;
    patch.showBorder = JS_ToBool(ctx, value) > 0;
    world->setFigureAppearance(id, patch, changed);
  } else if (magic == 17) {
    AppearancePatch patch;
    patch.hasText = true;
    patch.text = jsToString(ctx, value);
    world->setFigureAppearance(id, patch, changed);
  } else if (magic == 18) {
    CirclePatch patch;
    patch.hasLimitRotation = true;
    patch.limitRotation = JS_ToBool(ctx, value) > 0;
    world->setFigureCircle(id, patch, changed);
  }
  return JS_UNDEFINED;
}

JSValue jointGet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)argc;
  (void)argv;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  const JointRecord* joint = world ? world->findJoint(id) : nullptr;
  if (!joint || world->jointGeneration(id) != gen) {
    return JS_UNDEFINED;
  }
  switch (magic) {
    case 1:
      return JS_NewString(ctx, scriptOwnerKindName(scriptOwnerKindFromJoint(joint->kind)));
    case 2:
      return JS_NewBool(ctx, joint->enableMotor);
    case 3:
      return JS_NewFloat64(ctx, joint->motorSpeed);
    case 4:
      return JS_NewFloat64(ctx, joint->maxMotorForce);
    case 5:
      return JS_NewBool(ctx, joint->brake);
    case 6:
      return JS_NewFloat64(ctx, joint->hertz);
    case 7:
      return JS_NewFloat64(ctx, joint->dampingRatio);
    case 8:
      return JS_NewBool(ctx, joint->rigidSync);
    default:
      return JS_NewUint32(ctx, id);
  }
}

JSValue jointSet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  JSValueConst value = argc > 0 ? argv[0] : JS_UNDEFINED;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  if (!world || !world->findJoint(id) || world->jointGeneration(id) != gen) {
    return JS_UNDEFINED;
  }
  JointPatch patch;
  bool changed = false;
  if (magic == 2 || magic == 5 || magic == 8) {
    const bool flag = JS_ToBool(ctx, value) > 0;
    patch.hasEnableMotor = magic == 2;
    patch.enableMotor = flag;
    patch.hasBrake = magic == 5;
    patch.brake = flag;
    patch.hasRigidSync = magic == 8;
    patch.rigidSync = flag;
  } else {
    double number = 0.0;
    if (!readNumber(ctx, value, number)) {
      return JS_ThrowTypeError(ctx, "joint property must be finite");
    }
    patch.hasMotorSpeed = magic == 3;
    patch.motorSpeed = static_cast<float>(number);
    patch.hasMaxMotorForce = magic == 4;
    patch.maxMotorForce = static_cast<float>(number);
    patch.hasHertz = magic == 6;
    patch.hertz = static_cast<float>(number);
    patch.hasDampingRatio = magic == 7;
    patch.dampingRatio = static_cast<float>(number);
  }
  world->setJointProperties(id, patch, changed);
  return JS_UNDEFINED;
}

JSValue emitterGet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)argc;
  (void)argv;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  const EmitterRecord* emitter = world ? world->findEmitter(id) : nullptr;
  if (!emitter || world->emitterGeneration(id) != gen) {
    return JS_UNDEFINED;
  }
  switch (magic) {
    case 1:
      return JS_NewBool(ctx, emitter->enabled);
    case 2:
      return JS_NewFloat64(ctx, emitter->rate);
    case 3:
      return JS_NewFloat64(ctx, emitter->x);
    case 4:
      return JS_NewFloat64(ctx, emitter->y);
    case 5:
      return JS_NewInt32(ctx, emitter->burst);
    case 6:
      return JS_NewFloat64(ctx, emitter->speed);
    case 7:
      return JS_NewFloat64(ctx, emitter->omega);
    case 8:
      return JS_NewBool(ctx, emitter->ttlEnabled);
    case 9:
      return JS_NewFloat64(ctx, emitter->ttlSeconds);
    case 10:
      return JS_NewInt32(ctx, emitter->maxAlive);
    case 11:
      return JS_NewInt32(ctx, world->emitterLiveCount(id));
    case 12:
      return JS_NewFloat64(ctx, emitter->angle);
    default:
      return JS_NewUint32(ctx, id);
  }
}

JSValue emitterSet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  JSValueConst value = argc > 0 ? argv[0] : JS_UNDEFINED;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  const EmitterRecord* current = world ? world->findEmitter(id) : nullptr;
  if (!current || world->emitterGeneration(id) != gen) {
    return JS_UNDEFINED;
  }
  if (magic == 3 || magic == 4 || magic == 12) {
    double number = 0.0;
    if (!readNumber(ctx, value, number)) {
      return JS_ThrowTypeError(ctx, "emitter transform must be finite");
    }
    const float x = magic == 3 ? static_cast<float>(number) : current->x;
    const float y = magic == 4 ? static_cast<float>(number) : current->y;
    const float angle = magic == 12 ? static_cast<float>(number) : current->angle;
    world->setEmitterTransform(id, x, y, angle);
    return JS_UNDEFINED;
  }
  EmitterRecord patch = *current;
  bool changed = false;
  if (magic == 1 || magic == 8) {
    if (magic == 1) {
      patch.enabled = JS_ToBool(ctx, value) > 0;
    } else {
      patch.ttlEnabled = JS_ToBool(ctx, value) > 0;
    }
  } else {
    double number = 0.0;
    if (!readNumber(ctx, value, number)) {
      return JS_ThrowTypeError(ctx, "emitter property must be finite");
    }
    if (magic == 2) {
      patch.rate = static_cast<float>(number);
    } else if (magic == 5) {
      if (number < 1.0 || number > kMaxEmitterBurst || std::floor(number) != number) {
        return JS_ThrowTypeError(ctx, "burst must be 1..32");
      }
      patch.burst = static_cast<int>(number);
    } else if (magic == 6) {
      patch.speed = static_cast<float>(number);
    } else if (magic == 7) {
      patch.omega = static_cast<float>(number);
    } else if (magic == 9) {
      patch.ttlSeconds = static_cast<float>(number);
      patch.ttlEnabled = number > 0.0;
    } else if (magic == 10) {
      if (number < 1.0 || number > kMaxEmitterAlive || std::floor(number) != number) {
        return JS_ThrowTypeError(ctx, "maxAlive must be 1..10000");
      }
      patch.maxAlive = static_cast<int>(number);
    }
  }
  world->setEmitterProperties(id, patch, changed);
  return JS_UNDEFINED;
}

void defineGetSet(JSContext* ctx, JSValue obj, const char* name, JSCFunctionMagic* getter, JSCFunctionMagic* setter,
                  int magic) {
  JSValue getFn = getter ? JS_NewCFunctionMagic(ctx, getter, name, 0, JS_CFUNC_generic_magic, magic) : JS_UNDEFINED;
  JSValue setFn = setter ? JS_NewCFunctionMagic(ctx, setter, name, 1, JS_CFUNC_generic_magic, magic) : JS_UNDEFINED;
  JSAtom atom = JS_NewAtom(ctx, name);
  JS_DefinePropertyGetSet(ctx, obj, atom, getFn, setFn, JS_PROP_ENUMERABLE);
  JS_FreeAtom(ctx, atom);
}

JSValue bodyMethod(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  if (!ownerAlive(world, ScriptOwnerKind::Body, id, gen)) {
    return JS_UNDEFINED;
  }
  if ((magic == 5 || magic == 6) && rejectOnEmitMutation(ctx)) {
    return JS_EXCEPTION;
  }
  BodyDynamicState state;
  float mass = 0, inertia = 0;
  world->readBodyDynamic(id, state, mass, inertia);
  double a = 0, b = 0, c = state.x, d = state.y;
  if (argc > 0 && !readNumber(ctx, argv[0], a)) {
    return JS_ThrowTypeError(ctx, "expected finite number");
  }
  if (argc > 1 && !readNumber(ctx, argv[1], b)) {
    return JS_ThrowTypeError(ctx, "expected finite number");
  }
  if (argc > 2 && !readNumber(ctx, argv[2], c)) {
    return JS_ThrowTypeError(ctx, "expected finite number");
  }
  if (argc > 3 && !readNumber(ctx, argv[3], d)) {
    return JS_ThrowTypeError(ctx, "expected finite number");
  }
  if (magic == 1) {
    world->applyForce(id, static_cast<float>(a), static_cast<float>(b), static_cast<float>(c), static_cast<float>(d));
  } else if (magic == 2) {
    world->applyLinearImpulse(id, static_cast<float>(a), static_cast<float>(b), static_cast<float>(c), static_cast<float>(d));
  } else if (magic == 3) {
    world->applyTorque(id, static_cast<float>(a));
  } else if (magic == 4) {
    world->applyAngularImpulse(id, static_cast<float>(a));
  } else if (magic == 5) {
    world->destroyBody(id);
  } else if (magic == 6) {
    ScriptRuntime::Impl* impl = implOf(ctx);
    if (impl->creates >= kScriptCreatesPerStep) {
      return JS_ThrowInternalError(ctx, "script create budget exceeded");
    }
    std::vector<std::uint32_t> created;
    world->cloneBodies({id}, argc > 0 ? static_cast<float>(a) : 0.4f, argc > 1 ? static_cast<float>(b) : 0.4f, created);
    impl->creates += static_cast<int>(created.size());
    return created.empty() ? JS_NULL : makeOwner(ctx, ScriptOwnerKind::Body, created.front());
  }
  return JS_UNDEFINED;
}

JSValue emitterFire(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv) {
  (void)argc;
  (void)argv;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  if (!ownerAlive(world, ScriptOwnerKind::Emitter, id, gen)) {
    return JS_UNDEFINED;
  }
  if (rejectOnEmitMutation(ctx)) {
    return JS_EXCEPTION;
  }
  std::vector<std::uint32_t> created;
  std::string error;
  world->fireEmitterOnce(id, created, error);
  return JS_NewInt32(ctx, static_cast<int>(created.size()));
}

JSValue makeOwner(JSContext* ctx, ScriptOwnerKind kind, std::uint32_t id) {
  PhysicsWorld* world = worldOf(ctx);
  if (!world) {
    return JS_NULL;
  }
  std::uint32_t generation = 0;
  if (kind == ScriptOwnerKind::Body) {
    if (!world->findStaticBody(id)) {
      return JS_NULL;
    }
    generation = world->bodyGeneration(id);
  } else if (kind == ScriptOwnerKind::Figure) {
    if (!world->findFigure(id)) {
      return JS_NULL;
    }
    generation = world->figureGeneration(id);
  } else if (kind == ScriptOwnerKind::Emitter) {
    if (!world->findEmitter(id)) {
      return JS_NULL;
    }
    generation = world->emitterGeneration(id);
  } else if (scriptOwnerIsJoint(kind)) {
    if (!world->findJoint(id)) {
      return JS_NULL;
    }
    generation = world->jointGeneration(id);
  } else if (kind != ScriptOwnerKind::Scene) {
    return JS_NULL;
  }

  JSValue obj = JS_NewObject(ctx);
  JS_DefinePropertyValueStr(ctx, obj, "id", JS_NewUint32(ctx, id), JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(ctx, obj, "_gen", JS_NewUint32(ctx, generation), 0);
  JS_DefinePropertyValueStr(ctx, obj, "type", JS_NewString(ctx, scriptOwnerKindName(kind)), JS_PROP_ENUMERABLE);
  if (kind == ScriptOwnerKind::Body) {
    defineGetSet(ctx, obj, "x", bodyGet, bodySet, 1);
    defineGetSet(ctx, obj, "y", bodyGet, bodySet, 2);
    defineGetSet(ctx, obj, "angle", bodyGet, bodySet, 3);
    defineGetSet(ctx, obj, "vx", bodyGet, bodySet, 4);
    defineGetSet(ctx, obj, "vy", bodyGet, bodySet, 5);
    defineGetSet(ctx, obj, "omega", bodyGet, bodySet, 6);
    defineGetSet(ctx, obj, "mass", bodyGet, nullptr, 7);
    defineGetSet(ctx, obj, "inertia", bodyGet, nullptr, 8);
    defineGetSet(ctx, obj, "ttl", bodyGet, bodySet, 9);
    defineGetSet(ctx, obj, "position", bodyGet, bodySet, 10);
    defineGetSet(ctx, obj, "velocity", bodyGet, bodySet, 11);
    defineGetSet(ctx, obj, "kind", bodyGet, nullptr, 12);
    defineGetSet(ctx, obj, "figures", bodyGet, nullptr, 13);
    defineGetSet(ctx, obj, "figure", bodyGet, nullptr, 14);
    defineGetSet(ctx, obj, "linearDamping", bodyGet, bodySet, 15);
    defineGetSet(ctx, obj, "angularDamping", bodyGet, bodySet, 16);
    JS_DefinePropertyValueStr(ctx, obj, "applyForce",
                              JS_NewCFunctionMagic(ctx, bodyMethod, "applyForce", 4, JS_CFUNC_generic_magic, 1),
                              JS_PROP_ENUMERABLE);
    JS_DefinePropertyValueStr(ctx, obj, "applyImpulse",
                              JS_NewCFunctionMagic(ctx, bodyMethod, "applyImpulse", 4, JS_CFUNC_generic_magic, 2),
                              JS_PROP_ENUMERABLE);
    JS_DefinePropertyValueStr(ctx, obj, "applyTorque",
                              JS_NewCFunctionMagic(ctx, bodyMethod, "applyTorque", 1, JS_CFUNC_generic_magic, 3),
                              JS_PROP_ENUMERABLE);
    JS_DefinePropertyValueStr(ctx, obj, "applyAngularImpulse",
                              JS_NewCFunctionMagic(ctx, bodyMethod, "applyAngularImpulse", 1, JS_CFUNC_generic_magic, 4),
                              JS_PROP_ENUMERABLE);
    JS_DefinePropertyValueStr(ctx, obj, "destroy",
                              JS_NewCFunctionMagic(ctx, bodyMethod, "destroy", 0, JS_CFUNC_generic_magic, 5),
                              JS_PROP_ENUMERABLE);
    JS_DefinePropertyValueStr(ctx, obj, "clone",
                              JS_NewCFunctionMagic(ctx, bodyMethod, "clone", 2, JS_CFUNC_generic_magic, 6),
                              JS_PROP_ENUMERABLE);
  } else if (kind == ScriptOwnerKind::Figure) {
    defineGetSet(ctx, obj, "bodyId", figureGet, nullptr, 1);
    defineGetSet(ctx, obj, "radius", figureGet, figureSet, 2);
    defineGetSet(ctx, obj, "density", figureGet, figureSet, 3);
    defineGetSet(ctx, obj, "friction", figureGet, figureSet, 4);
    defineGetSet(ctx, obj, "restitution", figureGet, figureSet, 5);
    defineGetSet(ctx, obj, "collisionLayers", figureGet, figureSet, 6);
    defineGetSet(ctx, obj, "sensor", figureGet, figureSet, 7);
    defineGetSet(ctx, obj, "contactEvents", figureGet, figureSet, 8);
    defineGetSet(ctx, obj, "kind", figureGet, nullptr, 9);
    defineGetSet(ctx, obj, "width", figureGet, nullptr, 10);
    defineGetSet(ctx, obj, "height", figureGet, nullptr, 11);
    defineGetSet(ctx, obj, "localX", figureGet, nullptr, 12);
    defineGetSet(ctx, obj, "localY", figureGet, nullptr, 13);
    defineGetSet(ctx, obj, "localAngle", figureGet, nullptr, 14);
    defineGetSet(ctx, obj, "color", figureGet, figureSet, 15);
    defineGetSet(ctx, obj, "showBorder", figureGet, figureSet, 16);
    defineGetSet(ctx, obj, "text", figureGet, figureSet, 17);
    defineGetSet(ctx, obj, "limitRotation", figureGet, figureSet, 18);
  } else if (scriptOwnerIsJoint(kind)) {
    defineGetSet(ctx, obj, "kind", jointGet, nullptr, 1);
    defineGetSet(ctx, obj, "enableMotor", jointGet, jointSet, 2);
    defineGetSet(ctx, obj, "motorSpeed", jointGet, jointSet, 3);
    defineGetSet(ctx, obj, "maxMotorForce", jointGet, jointSet, 4);
    defineGetSet(ctx, obj, "brake", jointGet, jointSet, 5);
    defineGetSet(ctx, obj, "hertz", jointGet, jointSet, 6);
    defineGetSet(ctx, obj, "dampingRatio", jointGet, jointSet, 7);
    defineGetSet(ctx, obj, "rigidSync", jointGet, jointSet, 8);
  } else if (kind == ScriptOwnerKind::Emitter) {
    defineGetSet(ctx, obj, "enabled", emitterGet, emitterSet, 1);
    defineGetSet(ctx, obj, "rate", emitterGet, emitterSet, 2);
    defineGetSet(ctx, obj, "x", emitterGet, emitterSet, 3);
    defineGetSet(ctx, obj, "y", emitterGet, emitterSet, 4);
    defineGetSet(ctx, obj, "burst", emitterGet, emitterSet, 5);
    defineGetSet(ctx, obj, "speed", emitterGet, emitterSet, 6);
    defineGetSet(ctx, obj, "omega", emitterGet, emitterSet, 7);
    defineGetSet(ctx, obj, "ttlEnabled", emitterGet, emitterSet, 8);
    defineGetSet(ctx, obj, "ttl", emitterGet, emitterSet, 9);
    defineGetSet(ctx, obj, "maxAlive", emitterGet, emitterSet, 10);
    defineGetSet(ctx, obj, "liveCount", emitterGet, nullptr, 11);
    defineGetSet(ctx, obj, "angle", emitterGet, emitterSet, 12);
    defineGetSet(ctx, obj, "template", emitterTemplateGet, emitterTemplateSet, 13);
    JS_DefinePropertyValueStr(ctx, obj, "fire", JS_NewCFunction(ctx, emitterFire, "fire", 0), JS_PROP_ENUMERABLE);
  }
  return obj;
}

JSValue sceneGet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)thisVal;
  if (!chargeApi(ctx) || argc < 1) {
    return argc < 1 ? JS_NULL : JS_EXCEPTION;
  }
  std::uint32_t id = 0;
  if (!readUint(ctx, argv[0], id) || id == 0) {
    return JS_NULL;
  }
  PhysicsWorld* world = worldOf(ctx);
  if (!world) {
    return JS_NULL;
  }
  if (magic == 1) {
    return makeOwner(ctx, ScriptOwnerKind::Body, id);
  }
  if (magic == 2) {
    return makeOwner(ctx, ScriptOwnerKind::Figure, id);
  }
  if (magic == 3) {
    const JointRecord* joint = world->findJoint(id);
    return joint ? makeOwner(ctx, scriptOwnerKindFromJoint(joint->kind), id) : JS_NULL;
  }
  return makeOwner(ctx, ScriptOwnerKind::Emitter, id);
}

bool jsHas(JSContext* ctx, JSValueConst obj, const char* name) {
  JSAtom atom = JS_NewAtom(ctx, name);
  const int has = JS_HasProperty(ctx, obj, atom);
  JS_FreeAtom(ctx, atom);
  return has > 0;
}

bool readColor(JSContext* ctx, JSValueConst value, ColorRgb& color) {
  if (!JS_IsObject(value)) {
    return false;
  }
  JSValue rv = JS_GetPropertyStr(ctx, value, "r");
  JSValue gv = JS_GetPropertyStr(ctx, value, "g");
  JSValue bv = JS_GetPropertyStr(ctx, value, "b");
  std::uint32_t r = 0, g = 0, b = 0;
  const bool ok = readUint(ctx, rv, r) && readUint(ctx, gv, g) && readUint(ctx, bv, b) && r <= 255 && g <= 255 && b <= 255;
  JS_FreeValue(ctx, rv);
  JS_FreeValue(ctx, gv);
  JS_FreeValue(ctx, bv);
  if (!ok) {
    return false;
  }
  color.r = static_cast<std::uint8_t>(r);
  color.g = static_cast<std::uint8_t>(g);
  color.b = static_cast<std::uint8_t>(b);
  return true;
}

bool rejectUnknownKeys(JSContext* ctx, JSValueConst obj, const char* const* allowed, int count, std::string& error) {
  JSPropertyEnum* tab = nullptr;
  uint32_t len = 0;
  if (JS_GetOwnPropertyNames(ctx, &tab, &len, obj, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) != 0) {
    error = "Не удалось прочитать описание тела.";
    return false;
  }
  bool ok = true;
  for (uint32_t i = 0; i < len; ++i) {
    const char* name = JS_AtomToCString(ctx, tab[i].atom);
    if (!name) {
      continue;
    }
    bool found = false;
    for (int k = 0; k < count; ++k) {
      if (std::strcmp(name, allowed[k]) == 0) {
        found = true;
        break;
      }
    }
    if (!found) {
      error = std::string("Неизвестное поле описания: ") + name;
      ok = false;
    }
    JS_FreeCString(ctx, name);
    if (!ok) {
      break;
    }
  }
  JS_FreePropertyEnum(ctx, tab, len);
  return ok;
}

void syncRecordFigure(SceneBodyRecord& record) {
  record.density = record.desc.density;
  record.friction = record.desc.friction;
  record.restitution = record.desc.restitution;
  FigureStaticDesc figure;
  figure.shape = record.desc.shape;
  figure.color = record.desc.color;
  figure.radius = record.desc.radius;
  figure.halfWidth = record.desc.halfWidth;
  figure.halfHeight = record.desc.halfHeight;
  figure.vertices = record.desc.vertices;
  figure.showBorder = record.desc.showBorder;
  figure.text = record.desc.text;
  figure.density = record.desc.density;
  figure.friction = record.desc.friction;
  figure.restitution = record.desc.restitution;
  figure.limitRotation = record.desc.limitRotation;
  figure.collisionLayers = record.desc.collisionLayers;
  record.figures.clear();
  record.figures.push_back(figure);
}

bool parseBodyDescription(JSContext* ctx, JSValueConst desc, PhysicsWorld* world, SceneBodyRecord& record, std::uint32_t& bodyScriptId,
                          bool& bodyScriptEnabled, std::uint32_t& figureScriptId, bool& figureScriptEnabled, std::string& error) {
  error.clear();
  if (!JS_IsObject(desc)) {
    error = "Описание тела должно быть объектом.";
    return false;
  }
  const char* allowed[] = {"kind",          "geometry",     "position",        "angle",           "velocity",
                           "omega",         "density",      "friction",        "restitution",     "collisionLayers",
                           "color",         "showBorder",   "text",            "sensor",          "contactEvents",
                           "linearDamping", "angularDamping", "limitRotation", "ttl",             "bodyScriptId",
                           "figureScriptId", "bodyScriptEnabled", "figureScriptEnabled", "scriptId"};
  if (!rejectUnknownKeys(ctx, desc, allowed, 24, error)) {
    return false;
  }
  record = SceneBodyRecord{};
  record.desc.kind = BodyKind::Dynamic;
  record.desc.density = 1.0f;
  record.desc.friction = 0.4f;
  record.desc.restitution = 0.1f;
  record.desc.collisionLayers = kDefaultCollisionLayers;
  record.desc.limitRotation = true;
  record.desc.showBorder = true;
  bodyScriptId = 0;
  figureScriptId = 0;
  bodyScriptEnabled = true;
  figureScriptEnabled = true;

  JSValue geometry = JS_GetPropertyStr(ctx, desc, "geometry");
  if (JS_IsUndefined(geometry) || !JS_IsObject(geometry)) {
    JS_FreeValue(ctx, geometry);
    error = "Поле geometry обязательно.";
    return false;
  }
  JSValue kindVal = JS_GetPropertyStr(ctx, geometry, "kind");
  const std::string geomKind = jsToString(ctx, kindVal);
  JS_FreeValue(ctx, kindVal);
  if (geomKind == "circle") {
    const char* geomAllowed[] = {"kind", "radius"};
    if (!rejectUnknownKeys(ctx, geometry, geomAllowed, 2, error)) {
      JS_FreeValue(ctx, geometry);
      return false;
    }
    JSValue radiusVal = JS_GetPropertyStr(ctx, geometry, "radius");
    double radius = 0.0;
    const bool ok = readNumber(ctx, radiusVal, radius) && circleRadiusValid(static_cast<float>(radius));
    JS_FreeValue(ctx, radiusVal);
    JS_FreeValue(ctx, geometry);
    if (!ok) {
      error = "Радиус круга недопустим.";
      return false;
    }
    record.desc.shape = ShapeKind::Circle;
    record.desc.radius = static_cast<float>(radius);
  } else if (geomKind == "box") {
    const char* geomAllowed[] = {"kind", "width", "height"};
    if (!rejectUnknownKeys(ctx, geometry, geomAllowed, 3, error)) {
      JS_FreeValue(ctx, geometry);
      return false;
    }
    JSValue wVal = JS_GetPropertyStr(ctx, geometry, "width");
    JSValue hVal = JS_GetPropertyStr(ctx, geometry, "height");
    double width = 0.0;
    double height = 0.0;
    const bool ok = readNumber(ctx, wVal, width) && readNumber(ctx, hVal, height) && boxHalfValid(static_cast<float>(width) * 0.5f) &&
                    boxHalfValid(static_cast<float>(height) * 0.5f);
    JS_FreeValue(ctx, wVal);
    JS_FreeValue(ctx, hVal);
    JS_FreeValue(ctx, geometry);
    if (!ok) {
      error = "Размеры прямоугольника недопустимы.";
      return false;
    }
    record.desc.shape = ShapeKind::Box;
    record.desc.halfWidth = static_cast<float>(width) * 0.5f;
    record.desc.halfHeight = static_cast<float>(height) * 0.5f;
  } else if (geomKind == "polygon") {
    const char* geomAllowed[] = {"kind", "vertices"};
    if (!rejectUnknownKeys(ctx, geometry, geomAllowed, 2, error)) {
      JS_FreeValue(ctx, geometry);
      return false;
    }
    JSValue verts = JS_GetPropertyStr(ctx, geometry, "vertices");
    if (!JS_IsArray(verts)) {
      JS_FreeValue(ctx, verts);
      JS_FreeValue(ctx, geometry);
      error = "Полигон требует массив vertices.";
      return false;
    }
    JSValue lengthVal = JS_GetPropertyStr(ctx, verts, "length");
    std::uint32_t length = 0;
    readUint(ctx, lengthVal, length);
    JS_FreeValue(ctx, lengthVal);
    if (length < 3 || length > 128) {
      JS_FreeValue(ctx, verts);
      JS_FreeValue(ctx, geometry);
      error = "Полигон должен содержать 3…128 вершин.";
      return false;
    }
    record.desc.shape = ShapeKind::Polygon;
    record.desc.vertices.clear();
    for (std::uint32_t i = 0; i < length; ++i) {
      JSValue item = JS_GetPropertyUint32(ctx, verts, i);
      float x = 0.0f;
      float y = 0.0f;
      const bool ok = readVec2(ctx, item, x, y);
      JS_FreeValue(ctx, item);
      if (!ok) {
        JS_FreeValue(ctx, verts);
        JS_FreeValue(ctx, geometry);
        error = "Вершина полигона недопустима.";
        return false;
      }
      record.desc.vertices.push_back({x, y});
    }
    JS_FreeValue(ctx, verts);
    JS_FreeValue(ctx, geometry);
  } else {
    JS_FreeValue(ctx, geometry);
    error = "Неизвестная геометрия.";
    return false;
  }

  if (jsHas(ctx, desc, "kind")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "kind");
    const std::string kind = jsToString(ctx, value);
    JS_FreeValue(ctx, value);
    if (kind == "static") {
      record.desc.kind = BodyKind::Static;
    } else if (kind != "dynamic") {
      error = "kind должен быть dynamic или static.";
      return false;
    }
  }
  if (jsHas(ctx, desc, "position")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "position");
    const bool ok = readVec2(ctx, value, record.x, record.y);
    JS_FreeValue(ctx, value);
    if (!ok) {
      error = "position должен быть {x, y}.";
      return false;
    }
  }
  auto readRequiredNumber = [&](const char* name, float& dest) -> bool {
    if (!jsHas(ctx, desc, name)) {
      return true;
    }
    JSValue value = JS_GetPropertyStr(ctx, desc, name);
    double number = 0.0;
    const bool ok = readNumber(ctx, value, number);
    JS_FreeValue(ctx, value);
    if (!ok) {
      error = std::string(name) + " должен быть конечным числом.";
      return false;
    }
    dest = static_cast<float>(number);
    return true;
  };
  if (!readRequiredNumber("angle", record.angle) || !readRequiredNumber("omega", record.omega) ||
      !readRequiredNumber("density", record.desc.density) || !readRequiredNumber("friction", record.desc.friction) ||
      !readRequiredNumber("restitution", record.desc.restitution) || !readRequiredNumber("linearDamping", record.linearDamping) ||
      !readRequiredNumber("angularDamping", record.angularDamping)) {
    return false;
  }
  if (!(record.desc.density > 0.0f) || record.desc.friction < 0.0f || record.desc.restitution < 0.0f || record.linearDamping < 0.0f ||
      record.angularDamping < 0.0f) {
    error = "Материал или damping недопустимы.";
    return false;
  }
  if (jsHas(ctx, desc, "velocity")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "velocity");
    const bool ok = readVec2(ctx, value, record.vx, record.vy);
    JS_FreeValue(ctx, value);
    if (!ok) {
      error = "velocity должен быть {x, y}.";
      return false;
    }
  }
  if (jsHas(ctx, desc, "collisionLayers")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "collisionLayers");
    std::uint32_t layers = 0;
    const bool ok = readUint(ctx, value, layers) && layers <= 65535;
    JS_FreeValue(ctx, value);
    if (!ok) {
      error = "collisionLayers должен быть целым 0…65535.";
      return false;
    }
    record.desc.collisionLayers = static_cast<std::uint16_t>(layers);
  }
  if (jsHas(ctx, desc, "color")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "color");
    const bool ok = readColor(ctx, value, record.desc.color);
    JS_FreeValue(ctx, value);
    if (!ok) {
      error = "color должен быть {r, g, b}.";
      return false;
    }
  }
  if (jsHas(ctx, desc, "showBorder")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "showBorder");
    record.desc.showBorder = JS_ToBool(ctx, value) > 0;
    JS_FreeValue(ctx, value);
  }
  if (jsHas(ctx, desc, "text")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "text");
    if (!JS_IsString(value)) {
      JS_FreeValue(ctx, value);
      error = "text должен быть строкой.";
      return false;
    }
    record.desc.text = jsToString(ctx, value);
    JS_FreeValue(ctx, value);
  }
  bool sensor = false;
  bool contact = false;
  if (jsHas(ctx, desc, "sensor")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "sensor");
    sensor = JS_ToBool(ctx, value) > 0;
    JS_FreeValue(ctx, value);
  }
  if (jsHas(ctx, desc, "contactEvents")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "contactEvents");
    contact = JS_ToBool(ctx, value) > 0;
    JS_FreeValue(ctx, value);
  }
  if (sensor && contact) {
    error = "Сенсор не может одновременно включать contactEvents.";
    return false;
  }
  if (jsHas(ctx, desc, "limitRotation")) {
    if (record.desc.shape != ShapeKind::Circle) {
      error = "limitRotation допустим только для круга.";
      return false;
    }
    JSValue value = JS_GetPropertyStr(ctx, desc, "limitRotation");
    record.desc.limitRotation = JS_ToBool(ctx, value) > 0;
    JS_FreeValue(ctx, value);
  }
  if (jsHas(ctx, desc, "ttl")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "ttl");
    double ttl = 0.0;
    const bool ok = readNumber(ctx, value, ttl);
    JS_FreeValue(ctx, value);
    if (!ok || ttl < 0.0 || (ttl > 0.0 && (ttl < kMinLifetimeSeconds || ttl > kMaxLifetimeSeconds))) {
      error = "ttl недопустим.";
      return false;
    }
    if (ttl > 0.0) {
      record.lifetime.enabled = true;
      record.lifetime.duration = static_cast<float>(ttl);
      record.lifetime.remaining = static_cast<float>(ttl);
    }
  }
  auto readScriptId = [&](const char* name, std::uint32_t& dest, ScriptOwnerKind expected) -> bool {
    if (!jsHas(ctx, desc, name)) {
      return true;
    }
    JSValue value = JS_GetPropertyStr(ctx, desc, name);
    const bool ok = readUint(ctx, value, dest);
    JS_FreeValue(ctx, value);
    if (!ok) {
      error = std::string(name) + " должен быть целым.";
      return false;
    }
    if (dest == 0) {
      return true;
    }
    const ScriptResource* script = world ? world->findScript(dest) : nullptr;
    if (!script || script->ownerKind != expected) {
      error = std::string(name) + " ссылается на несовместимый скрипт.";
      return false;
    }
    return true;
  };
  if (!readScriptId("bodyScriptId", bodyScriptId, ScriptOwnerKind::Body) || !readScriptId("scriptId", bodyScriptId, ScriptOwnerKind::Body) ||
      !readScriptId("figureScriptId", figureScriptId, ScriptOwnerKind::Figure)) {
    return false;
  }
  if (jsHas(ctx, desc, "bodyScriptEnabled")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "bodyScriptEnabled");
    bodyScriptEnabled = JS_ToBool(ctx, value) > 0;
    JS_FreeValue(ctx, value);
  }
  if (jsHas(ctx, desc, "figureScriptEnabled")) {
    JSValue value = JS_GetPropertyStr(ctx, desc, "figureScriptEnabled");
    figureScriptEnabled = JS_ToBool(ctx, value) > 0;
    JS_FreeValue(ctx, value);
  }
  syncRecordFigure(record);
  record.figures[0].sensor = sensor;
  record.figures[0].contactEvents = sensor ? false : contact;
  return true;
}

JSValue recordToDescription(JSContext* ctx, const SceneBodyRecord& record, std::uint32_t bodyScriptId, bool bodyScriptEnabled,
                            std::uint32_t figureScriptId, bool figureScriptEnabled) {
  JSValue desc = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, desc, "kind", JS_NewString(ctx, record.desc.kind == BodyKind::Static ? "static" : "dynamic"));
  JSValue geometry = JS_NewObject(ctx);
  if (record.desc.shape == ShapeKind::Box) {
    JS_SetPropertyStr(ctx, geometry, "kind", JS_NewString(ctx, "box"));
    JS_SetPropertyStr(ctx, geometry, "width", JS_NewFloat64(ctx, record.desc.halfWidth * 2.0f));
    JS_SetPropertyStr(ctx, geometry, "height", JS_NewFloat64(ctx, record.desc.halfHeight * 2.0f));
  } else if (record.desc.shape == ShapeKind::Polygon) {
    JS_SetPropertyStr(ctx, geometry, "kind", JS_NewString(ctx, "polygon"));
    JSValue verts = JS_NewArray(ctx);
    for (std::uint32_t i = 0; i < record.desc.vertices.size(); ++i) {
      JS_SetPropertyUint32(ctx, verts, i, makeVec2(ctx, record.desc.vertices[i].x, record.desc.vertices[i].y));
    }
    JS_SetPropertyStr(ctx, geometry, "vertices", verts);
  } else {
    JS_SetPropertyStr(ctx, geometry, "kind", JS_NewString(ctx, "circle"));
    JS_SetPropertyStr(ctx, geometry, "radius", JS_NewFloat64(ctx, record.desc.radius));
  }
  JS_SetPropertyStr(ctx, desc, "geometry", geometry);
  JS_SetPropertyStr(ctx, desc, "position", makeVec2(ctx, record.x, record.y));
  JS_SetPropertyStr(ctx, desc, "angle", JS_NewFloat64(ctx, record.angle));
  JS_SetPropertyStr(ctx, desc, "velocity", makeVec2(ctx, record.vx, record.vy));
  JS_SetPropertyStr(ctx, desc, "omega", JS_NewFloat64(ctx, record.omega));
  JS_SetPropertyStr(ctx, desc, "density", JS_NewFloat64(ctx, record.desc.density));
  JS_SetPropertyStr(ctx, desc, "friction", JS_NewFloat64(ctx, record.desc.friction));
  JS_SetPropertyStr(ctx, desc, "restitution", JS_NewFloat64(ctx, record.desc.restitution));
  JS_SetPropertyStr(ctx, desc, "collisionLayers", JS_NewUint32(ctx, record.desc.collisionLayers));
  JSValue color = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, color, "r", JS_NewUint32(ctx, record.desc.color.r));
  JS_SetPropertyStr(ctx, color, "g", JS_NewUint32(ctx, record.desc.color.g));
  JS_SetPropertyStr(ctx, color, "b", JS_NewUint32(ctx, record.desc.color.b));
  JS_SetPropertyStr(ctx, desc, "color", color);
  JS_SetPropertyStr(ctx, desc, "showBorder", JS_NewBool(ctx, record.desc.showBorder));
  JS_SetPropertyStr(ctx, desc, "text", JS_NewString(ctx, record.desc.text.c_str()));
  const bool sensor = !record.figures.empty() && record.figures[0].sensor;
  const bool contact = !record.figures.empty() && record.figures[0].contactEvents;
  JS_SetPropertyStr(ctx, desc, "sensor", JS_NewBool(ctx, sensor));
  JS_SetPropertyStr(ctx, desc, "contactEvents", JS_NewBool(ctx, contact));
  JS_SetPropertyStr(ctx, desc, "linearDamping", JS_NewFloat64(ctx, record.linearDamping));
  JS_SetPropertyStr(ctx, desc, "angularDamping", JS_NewFloat64(ctx, record.angularDamping));
  if (record.desc.shape == ShapeKind::Circle) {
    JS_SetPropertyStr(ctx, desc, "limitRotation", JS_NewBool(ctx, record.desc.limitRotation));
  }
  JS_SetPropertyStr(ctx, desc, "ttl", JS_NewFloat64(ctx, record.lifetime.enabled ? record.lifetime.duration : 0.0));
  JS_SetPropertyStr(ctx, desc, "bodyScriptId", JS_NewUint32(ctx, bodyScriptId));
  JS_SetPropertyStr(ctx, desc, "bodyScriptEnabled", JS_NewBool(ctx, bodyScriptEnabled));
  JS_SetPropertyStr(ctx, desc, "figureScriptId", JS_NewUint32(ctx, figureScriptId));
  JS_SetPropertyStr(ctx, desc, "figureScriptEnabled", JS_NewBool(ctx, figureScriptEnabled));
  return desc;
}

JSValue spawnFromDescription(JSContext* ctx, JSValueConst desc) {
  if (rejectOnEmitMutation(ctx)) {
    return JS_EXCEPTION;
  }
  ScriptRuntime::Impl* impl = implOf(ctx);
  PhysicsWorld* world = worldOf(ctx);
  if (!world || impl->creates >= kScriptCreatesPerStep) {
    return JS_ThrowInternalError(ctx, "script create budget exceeded");
  }
  SceneBodyRecord record;
  std::uint32_t bodyScriptId = 0;
  std::uint32_t figureScriptId = 0;
  bool bodyEnabled = true;
  bool figureEnabled = true;
  std::string error;
  if (!parseBodyDescription(ctx, desc, world, record, bodyScriptId, bodyEnabled, figureScriptId, figureEnabled, error)) {
    return JS_ThrowTypeError(ctx, "%s", error.c_str());
  }
  const std::uint32_t id = world->spawnBody(record);
  if (id == 0) {
    return JS_ThrowInternalError(ctx, "Не удалось создать тело.");
  }
  impl->creates += 1;
  if (bodyScriptId != 0) {
    world->bindScript(ScriptOwnerKind::Body, id, bodyScriptId, bodyEnabled, error);
  }
  const std::vector<std::uint32_t>& figures = world->bodyFigureIds(id);
  if (!figures.empty() && figureScriptId != 0) {
    world->bindScript(ScriptOwnerKind::Figure, figures.front(), figureScriptId, figureEnabled, error);
  }
  return makeOwner(ctx, ScriptOwnerKind::Body, id);
}

JSValue sceneCreateBody(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv) {
  (void)thisVal;
  if (!chargeApi(ctx) || argc < 1) {
    return argc < 1 ? JS_ThrowTypeError(ctx, "createBody requires a description") : JS_EXCEPTION;
  }
  return spawnFromDescription(ctx, argv[0]);
}

JSValue sceneCreate(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)thisVal;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  double x = 0, y = 0, a = 0.2, b = 0.2;
  if ((argc > 0 && !readNumber(ctx, argv[0], x)) || (argc > 1 && !readNumber(ctx, argv[1], y)) ||
      (argc > 2 && !readNumber(ctx, argv[2], a)) || (magic == 2 && argc > 3 && !readNumber(ctx, argv[3], b))) {
    return JS_ThrowTypeError(ctx, "create arguments must be finite");
  }
  JSValue desc = JS_NewObject(ctx);
  JSValue geometry = JS_NewObject(ctx);
  if (magic == 1) {
    JS_SetPropertyStr(ctx, geometry, "kind", JS_NewString(ctx, "circle"));
    JS_SetPropertyStr(ctx, geometry, "radius", JS_NewFloat64(ctx, a));
  } else {
    JS_SetPropertyStr(ctx, geometry, "kind", JS_NewString(ctx, "box"));
    JS_SetPropertyStr(ctx, geometry, "width", JS_NewFloat64(ctx, a * 2.0));
    JS_SetPropertyStr(ctx, geometry, "height", JS_NewFloat64(ctx, b * 2.0));
  }
  JS_SetPropertyStr(ctx, desc, "geometry", geometry);
  JS_SetPropertyStr(ctx, desc, "position", makeVec2(ctx, static_cast<float>(x), static_cast<float>(y)));
  const int optIndex = magic == 1 ? 3 : 4;
  if (argc > optIndex && JS_IsObject(argv[optIndex])) {
    JSPropertyEnum* tab = nullptr;
    uint32_t len = 0;
    if (JS_GetOwnPropertyNames(ctx, &tab, &len, argv[optIndex], JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
      for (uint32_t i = 0; i < len; ++i) {
        JSValue value = JS_GetProperty(ctx, argv[optIndex], tab[i].atom);
        JS_SetProperty(ctx, desc, tab[i].atom, value);
      }
      JS_FreePropertyEnum(ctx, tab, len);
    }
  }
  JSValue created = spawnFromDescription(ctx, desc);
  JS_FreeValue(ctx, desc);
  return created;
}

JSValue emitterTemplateGet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)argc;
  (void)argv;
  (void)magic;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  const EmitterRecord* emitter = world ? world->findEmitter(id) : nullptr;
  if (!emitter || world->emitterGeneration(id) != gen) {
    return JS_UNDEFINED;
  }
  SceneBodyRecord record;
  record.desc.shape = emitter->templ.shape;
  record.desc.kind = emitter->templ.kind;
  record.desc.color = emitter->templ.color;
  record.desc.radius = emitter->templ.radius;
  record.desc.halfWidth = emitter->templ.halfWidth;
  record.desc.halfHeight = emitter->templ.halfHeight;
  record.desc.vertices = emitter->templ.vertices;
  record.desc.showBorder = emitter->templ.showBorder;
  record.desc.text = emitter->templ.text;
  record.desc.density = emitter->templ.density;
  record.desc.friction = emitter->templ.friction;
  record.desc.restitution = emitter->templ.restitution;
  record.desc.limitRotation = emitter->templ.limitRotation;
  record.desc.collisionLayers = emitter->templ.collisionLayers;
  FigureStaticDesc figure;
  figure.sensor = emitter->templ.sensor;
  figure.contactEvents = emitter->templ.contactEvents;
  record.figures.push_back(figure);
  return recordToDescription(ctx, record, emitter->templ.bodyScriptId, emitter->templ.bodyScriptEnabled, emitter->templ.figureScriptId,
                             emitter->templ.figureScriptEnabled);
}

JSValue emitterTemplateSet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)magic;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  if (rejectOnEmitMutation(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::uint32_t gen = 0;
  const std::uint32_t id = thisId(ctx, thisVal, gen);
  if (!world || !world->findEmitter(id) || world->emitterGeneration(id) != gen) {
    return JS_UNDEFINED;
  }
  if (argc < 1) {
    return JS_ThrowTypeError(ctx, "template requires a description");
  }
  SceneBodyRecord record;
  std::uint32_t bodyScriptId = 0;
  std::uint32_t figureScriptId = 0;
  bool bodyEnabled = true;
  bool figureEnabled = true;
  std::string error;
  if (!parseBodyDescription(ctx, argv[0], world, record, bodyScriptId, bodyEnabled, figureScriptId, figureEnabled, error)) {
    return JS_ThrowTypeError(ctx, "%s", error.c_str());
  }
  EmitterTemplate templ;
  templ.shape = record.desc.shape;
  templ.kind = record.desc.kind;
  templ.color = record.desc.color;
  templ.radius = record.desc.radius;
  templ.halfWidth = record.desc.halfWidth;
  templ.halfHeight = record.desc.halfHeight;
  templ.vertices = record.desc.vertices;
  templ.showBorder = record.desc.showBorder;
  templ.text = record.desc.text;
  templ.density = record.desc.density;
  templ.friction = record.desc.friction;
  templ.restitution = record.desc.restitution;
  templ.limitRotation = record.desc.limitRotation;
  templ.collisionLayers = record.desc.collisionLayers;
  templ.sensor = !record.figures.empty() && record.figures[0].sensor;
  templ.contactEvents = !record.figures.empty() && record.figures[0].contactEvents;
  templ.bodyScriptId = bodyScriptId;
  templ.bodyScriptEnabled = bodyEnabled;
  templ.figureScriptId = figureScriptId;
  templ.figureScriptEnabled = figureEnabled;
  if (!world->setEmitterTemplate(id, templ, error)) {
    return JS_ThrowTypeError(ctx, "%s", error.c_str());
  }
  return JS_UNDEFINED;
}

JSValue sceneDestroy(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv) {
  (void)thisVal;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  if (rejectOnEmitMutation(ctx)) {
    return JS_EXCEPTION;
  }
  PhysicsWorld* world = worldOf(ctx);
  std::vector<std::uint32_t> ids;
  auto pushId = [&](JSValueConst value) {
    std::uint32_t id = 0;
    if (JS_IsObject(value)) {
      JSValue idVal = JS_GetPropertyStr(ctx, value, "id");
      readUint(ctx, idVal, id);
      JS_FreeValue(ctx, idVal);
    } else {
      readUint(ctx, value, id);
    }
    if (id != 0) {
      ids.push_back(id);
    }
  };
  if (argc > 0 && JS_IsArray(argv[0])) {
    JSValue lengthVal = JS_GetPropertyStr(ctx, argv[0], "length");
    std::uint32_t length = 0;
    readUint(ctx, lengthVal, length);
    JS_FreeValue(ctx, lengthVal);
    for (std::uint32_t i = 0; i < length; ++i) {
      JSValue item = JS_GetPropertyUint32(ctx, argv[0], i);
      pushId(item);
      JS_FreeValue(ctx, item);
    }
  } else if (argc > 0) {
    pushId(argv[0]);
  }
  if (world && !ids.empty()) {
    world->destroyBodies(ids);
  }
  return JS_UNDEFINED;
}

JSValue consoleWrite(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)thisVal;
  ScriptRuntime::Impl* impl = implOf(ctx);
  if (!impl || !impl->host || impl->logsThisStep >= kScriptLogsPerStep) {
    return JS_UNDEFINED;
  }
  std::string message;
  for (int i = 0; i < argc; ++i) {
    if (i) {
      message.push_back(' ');
    }
    message += jsToString(ctx, argv[i]);
  }
  if (static_cast<int>(message.size()) > kScriptLogChars) {
    message.resize(static_cast<std::size_t>(kScriptLogChars));
  }
  impl->host->appendLog(static_cast<ScriptLogLevel>(magic), message);
  impl->logsThisStep += 1;
  return JS_UNDEFINED;
}

JSValue globalGet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)thisVal;
  (void)argc;
  (void)argv;
  ScriptRuntime::Impl* impl = implOf(ctx);
  if (!impl) {
    return JS_UNDEFINED;
  }
  switch (magic) {
    case 1:
      return JS_NewInt64(ctx, static_cast<int64_t>(impl->clock.tick));
    case 2:
      return JS_NewFloat64(ctx, impl->clock.dt);
    case 3:
      return JS_NewFloat64(ctx, impl->clock.time);
    case 4:
      return JS_NewFloat64(ctx, impl->clock.hz);
    default:
      return JS_NewFloat64(ctx, impl->clock.timeScale);
  }
}

JSValue globalSet(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)thisVal;
  (void)argc;
  (void)argv;
  (void)magic;
  return JS_ThrowTypeError(ctx, "builtin global field is read-only");
}

int interruptHandler(JSContext* ctx, void* opaque) {
  (void)ctx;
  auto* impl = static_cast<ScriptRuntime::Impl*>(opaque);
  if (!impl) {
    return 0;
  }
  const auto now = Clock::now();
  if (now > impl->handlerDeadline || now > impl->stepDeadline) {
    impl->interrupted = true;
    return 1;
  }
  return 0;
}

void hideDangerous(JSContext* ctx) {
  JSValue global = JS_GetGlobalObject(ctx);
  const char* names[] = {"eval",        "Function", "Date", "Promise", "queueMicrotask", "Atomics",
                         "SharedArrayBuffer", "WebAssembly", "setTimeout", "setInterval", "setImmediate", "clearTimeout",
                         "clearInterval"};
  for (const char* name : names) {
    JS_SetPropertyStr(ctx, global, name, JS_UNDEFINED);
  }
  JS_FreeValue(ctx, global);
}

std::string wrapSource(const std::string& source) {
  std::string wrapped;
  wrapped.reserve(source.size() + 320);
  wrapped += "(function(global, console, scene) {\n\"use strict\";\n";
  wrapped += source;
  wrapped +=
      "\nreturn {\n"
      "onStart: typeof onStart === 'function' ? onStart : undefined,\n"
      "onStep: typeof onStep === 'function' ? onStep : undefined,\n"
      "onSensorEnter: typeof onSensorEnter === 'function' ? onSensorEnter : undefined,\n"
      "onSensorExit: typeof onSensorExit === 'function' ? onSensorExit : undefined,\n"
      "onContactBegin: typeof onContactBegin === 'function' ? onContactBegin : undefined,\n"
      "onContactEnd: typeof onContactEnd === 'function' ? onContactEnd : undefined,\n"
      "onEmit: typeof onEmit === 'function' ? onEmit : undefined\n"
      "};\n})";
  return wrapped;
}

void freeCompiled(JSContext* ctx, ScriptRuntime::Impl::Compiled& compiled) {
  JS_FreeValue(ctx, compiled.factory);
  JS_FreeValue(ctx, compiled.handlers);
  JS_FreeValue(ctx, compiled.onStart);
  JS_FreeValue(ctx, compiled.onStep);
  JS_FreeValue(ctx, compiled.onSensorEnter);
  JS_FreeValue(ctx, compiled.onSensorExit);
  JS_FreeValue(ctx, compiled.onContactBegin);
  JS_FreeValue(ctx, compiled.onContactEnd);
  JS_FreeValue(ctx, compiled.onEmit);
  compiled = {};
}

JSValue handlerOf(const ScriptRuntime::Impl::Compiled& compiled, const char* name) {
  if (std::strcmp(name, "onStart") == 0) {
    return compiled.onStart;
  }
  if (std::strcmp(name, "onStep") == 0) {
    return compiled.onStep;
  }
  if (std::strcmp(name, "onSensorEnter") == 0) {
    return compiled.onSensorEnter;
  }
  if (std::strcmp(name, "onSensorExit") == 0) {
    return compiled.onSensorExit;
  }
  if (std::strcmp(name, "onContactBegin") == 0) {
    return compiled.onContactBegin;
  }
  if (std::strcmp(name, "onEmit") == 0) {
    return compiled.onEmit;
  }
  return compiled.onContactEnd;
}

}  // namespace

void ScriptRuntime::appendLog(ScriptLogLevel level, const std::string& message) {
  ScriptLogEntry entry;
  entry.tick = impl_ ? impl_->clock.tick : 0;
  entry.time = impl_ ? impl_->clock.time : 0.0;
  entry.level = level;
  entry.message = message;
  if (impl_) {
    entry.scriptId = impl_->currentScriptId;
    entry.scriptName = impl_->currentScriptName;
    entry.ownerKind = impl_->currentOwnerKind;
    entry.ownerId = impl_->currentOwnerId;
  }
  logs_.push_back(std::move(entry));
  if (static_cast<int>(logs_.size()) > kScriptConsoleCapacity) {
    logs_.erase(logs_.begin());
  }
  logSequence_ += 1;
}

void ScriptRuntime::appendProblem(const ScriptProblem& problem) {
  problems_.push_back(problem);
  if (problems_.size() > 200) {
    problems_.erase(problems_.begin());
  }
  problemSequence_ += 1;
}

ScriptRuntime::ScriptRuntime() {
  impl_ = new Impl();
  impl_->host = this;
}

ScriptRuntime::~ScriptRuntime() {
  reset();
  delete impl_;
  impl_ = nullptr;
}

void ScriptRuntime::reset() {
  if (!impl_) {
    return;
  }
  if (impl_->ctx) {
    for (auto& entry : impl_->compiled) {
      freeCompiled(impl_->ctx, entry.second);
    }
    for (auto& entry : impl_->instances) {
      JS_FreeValue(impl_->ctx, entry.second.state);
    }
    JS_FreeValue(impl_->ctx, impl_->sceneObj);
    JS_FreeValue(impl_->ctx, impl_->globalObj);
    JS_FreeValue(impl_->ctx, impl_->consoleObj);
    JS_FreeContext(impl_->ctx);
  }
  if (impl_->rt) {
    JS_FreeRuntime(impl_->rt);
  }
  const ScriptRuntime* host = this;
  PhysicsWorld* world = world_;
  *impl_ = Impl();
  impl_->host = const_cast<ScriptRuntime*>(host);
  impl_->world = world;
  problems_.clear();
  problemSequence_ += 1;
}

void ScriptRuntime::ensureEngine() {
  if (impl_->rt) {
    return;
  }
  impl_->rt = JS_NewRuntime();
  JS_SetMemoryLimit(impl_->rt, kScriptMemoryLimitBytes);
  JS_SetMaxStackSize(impl_->rt, kScriptStackLimitBytes);
  JS_SetInterruptHandler(impl_->rt, interruptHandler, impl_);
  impl_->ctx = JS_NewContext(impl_->rt);
  JS_SetContextOpaque(impl_->ctx, impl_);
  hideDangerous(impl_->ctx);

  impl_->globalObj = JS_NewObject(impl_->ctx);
  defineGetSet(impl_->ctx, impl_->globalObj, "tick", globalGet, globalSet, 1);
  defineGetSet(impl_->ctx, impl_->globalObj, "dt", globalGet, globalSet, 2);
  defineGetSet(impl_->ctx, impl_->globalObj, "time", globalGet, globalSet, 3);
  defineGetSet(impl_->ctx, impl_->globalObj, "hz", globalGet, globalSet, 4);
  defineGetSet(impl_->ctx, impl_->globalObj, "timeScale", globalGet, globalSet, 5);

  impl_->consoleObj = JS_NewObject(impl_->ctx);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->consoleObj, "log",
                            JS_NewCFunctionMagic(impl_->ctx, consoleWrite, "log", 1, JS_CFUNC_generic_magic, 0),
                            JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->consoleObj, "warn",
                            JS_NewCFunctionMagic(impl_->ctx, consoleWrite, "warn", 1, JS_CFUNC_generic_magic, 1),
                            JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->consoleObj, "error",
                            JS_NewCFunctionMagic(impl_->ctx, consoleWrite, "error", 1, JS_CFUNC_generic_magic, 2),
                            JS_PROP_ENUMERABLE);

  impl_->sceneObj = JS_NewObject(impl_->ctx);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->sceneObj, "id", JS_NewUint32(impl_->ctx, 0), JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->sceneObj, "type", JS_NewString(impl_->ctx, "scene"), JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->sceneObj, "getBody",
                            JS_NewCFunctionMagic(impl_->ctx, sceneGet, "getBody", 1, JS_CFUNC_generic_magic, 1),
                            JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->sceneObj, "getFigure",
                            JS_NewCFunctionMagic(impl_->ctx, sceneGet, "getFigure", 1, JS_CFUNC_generic_magic, 2),
                            JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->sceneObj, "getJoint",
                            JS_NewCFunctionMagic(impl_->ctx, sceneGet, "getJoint", 1, JS_CFUNC_generic_magic, 3),
                            JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->sceneObj, "getEmitter",
                            JS_NewCFunctionMagic(impl_->ctx, sceneGet, "getEmitter", 1, JS_CFUNC_generic_magic, 4),
                            JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->sceneObj, "createCircle",
                            JS_NewCFunctionMagic(impl_->ctx, sceneCreate, "createCircle", 4, JS_CFUNC_generic_magic, 1),
                            JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->sceneObj, "createBox",
                            JS_NewCFunctionMagic(impl_->ctx, sceneCreate, "createBox", 5, JS_CFUNC_generic_magic, 2),
                            JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->sceneObj, "createBody", JS_NewCFunction(impl_->ctx, sceneCreateBody, "createBody", 1),
                            JS_PROP_ENUMERABLE);
  JS_DefinePropertyValueStr(impl_->ctx, impl_->sceneObj, "destroy", JS_NewCFunction(impl_->ctx, sceneDestroy, "destroy", 1),
                            JS_PROP_ENUMERABLE);

  JSValue global = JS_GetGlobalObject(impl_->ctx);
  JS_SetPropertyStr(impl_->ctx, global, "global", JS_DupValue(impl_->ctx, impl_->globalObj));
  JS_SetPropertyStr(impl_->ctx, global, "console", JS_DupValue(impl_->ctx, impl_->consoleObj));
  JS_SetPropertyStr(impl_->ctx, global, "scene", JS_DupValue(impl_->ctx, impl_->sceneObj));
  JS_FreeValue(impl_->ctx, global);
}

void ScriptRuntime::setWorld(PhysicsWorld* world) {
  world_ = world;
  if (impl_) {
    impl_->world = world;
  }
}

void ScriptRuntime::setSceneEpoch(std::uint32_t epoch) {
  if (sceneEpoch_ != 0 && epoch != sceneEpoch_) {
    reset();
    logs_.clear();
  }
  sceneEpoch_ = epoch;
}

void ScriptRuntime::setPermitted(bool permitted) {
  permitted_ = permitted;
}

bool ScriptRuntime::compileScript(Impl& impl, const ScriptResource& script) {
  ensureEngine();
  Impl::Compiled previous = impl.compiled[script.id];
  const bool keepPrevious = previous.compiledOk;
  const auto begin = Clock::now();
  const std::string wrapped = wrapSource(script.source);
  JSValue compiledFn = JS_Eval(impl.ctx, wrapped.c_str(), wrapped.size(), script.name.c_str(),
                               JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
  impl.compileCount += 1;
  impl.compileMs += std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
  if (JS_IsException(compiledFn)) {
    int line = 0;
    const std::string error = takeException(impl.ctx, line);
    ScriptProblem problem;
    problem.scriptId = script.id;
    problem.scriptName = script.name;
    problem.ownerKind = script.ownerKind;
    problem.message = error;
    problem.line = line > 2 ? line - 2 : line;
    appendProblem(problem);
    if (keepPrevious) {
      impl.compiled[script.id] = previous;
      impl.compiled[script.id].name = script.name;
    } else {
      previous.compiledOk = false;
      previous.error = error;
      previous.line = problem.line;
      previous.id = script.id;
      previous.name = script.name;
      previous.ownerKind = script.ownerKind;
      previous.source = script.source;
      impl.compiled[script.id] = previous;
    }
    return false;
  }
  if (keepPrevious) {
    freeCompiled(impl.ctx, previous);
  }
  Impl::Compiled compiled;
  compiled.id = script.id;
  compiled.source = script.source;
  compiled.name = script.name;
  compiled.ownerKind = script.ownerKind;
  compiled.factory = compiledFn;
  compiled.compiledOk = true;
  impl.compiled[script.id] = compiled;
  for (auto it = impl.instances.begin(); it != impl.instances.end();) {
    const ScriptOwnerKind kind = static_cast<ScriptOwnerKind>(it->first >> 32);
    const std::uint32_t ownerId = static_cast<std::uint32_t>(it->first);
    const ScriptBinding* binding = world_ ? world_->findBinding(kind, ownerId) : nullptr;
    if (binding && binding->scriptId == script.id) {
      JS_FreeValue(impl.ctx, it->second.state);
      it = impl.instances.erase(it);
    } else {
      ++it;
    }
  }
  return true;
}

bool ScriptRuntime::initializeScript(Impl& impl, std::uint32_t scriptId) {
  Impl::Compiled& compiled = impl.compiled[scriptId];
  if (!compiled.compiledOk || compiled.initialized || compiled.initFailed || !permitted_) {
    return compiled.initialized;
  }
  impl.handlerDeadline = Clock::now() + std::chrono::microseconds(kScriptHandlerBudgetUs * 4);
  impl.currentScriptId = compiled.id;
  impl.currentScriptName = compiled.name;
  impl.currentOwnerKind = compiled.ownerKind;
  impl.currentOwnerId = 0;
  JSValue fn = JS_EvalFunction(impl.ctx, JS_DupValue(impl.ctx, compiled.factory));
  if (JS_IsException(fn)) {
    int line = 0;
    compiled.error = takeException(impl.ctx, line);
    compiled.line = line;
    compiled.initFailed = true;
    ScriptProblem problem{compiled.id, compiled.name, compiled.ownerKind, 0, compiled.error, line, false};
    appendProblem(problem);
    return false;
  }
  JSValue args[3] = {impl.globalObj, impl.consoleObj, impl.sceneObj};
  JSValue handlers = JS_Call(impl.ctx, fn, JS_UNDEFINED, 3, args);
  JS_FreeValue(impl.ctx, fn);
  if (JS_IsException(handlers)) {
    int line = 0;
    compiled.error = takeException(impl.ctx, line);
    compiled.line = line;
    compiled.initFailed = true;
    ScriptProblem problem{compiled.id, compiled.name, compiled.ownerKind, 0, compiled.error, line, false};
    appendProblem(problem);
    return false;
  }
  compiled.handlers = handlers;
  compiled.onStart = JS_GetPropertyStr(impl.ctx, handlers, "onStart");
  compiled.onStep = JS_GetPropertyStr(impl.ctx, handlers, "onStep");
  compiled.onSensorEnter = JS_GetPropertyStr(impl.ctx, handlers, "onSensorEnter");
  compiled.onSensorExit = JS_GetPropertyStr(impl.ctx, handlers, "onSensorExit");
  compiled.onContactBegin = JS_GetPropertyStr(impl.ctx, handlers, "onContactBegin");
  compiled.onContactEnd = JS_GetPropertyStr(impl.ctx, handlers, "onContactEnd");
  compiled.onEmit = JS_GetPropertyStr(impl.ctx, handlers, "onEmit");
  compiled.initialized = true;
  return true;
}

void ScriptRuntime::syncCatalog() {
  if (!world_) {
    return;
  }
  std::string error;
  applyCatalog(world_->scriptCatalog(), error);
}

bool ScriptRuntime::applyCatalog(const ScriptCatalog& catalog, std::string& error) {
  error.clear();
  if (world_) {
    if (!world_->setScriptCatalog(catalog, error)) {
      return false;
    }
  }
  if (catalog.scripts.empty() && catalog.bindings.empty() && catalog.globals.empty()) {
    if (impl_->ctx) {
      reset();
    }
    return true;
  }
  ensureEngine();
  seedDeclaredGlobals(true);
  std::unordered_set<std::uint32_t> live;
  for (const ScriptResource& script : catalog.scripts) {
    live.insert(script.id);
    Impl::Compiled& compiled = impl_->compiled[script.id];
    const bool same = compiled.compiledOk && compiled.source == script.source;
    if (!same) {
      compileScript(*impl_, script);
    } else {
      compiled.name = script.name;
    }
  }
  for (auto it = impl_->compiled.begin(); it != impl_->compiled.end();) {
    if (!live.count(it->first)) {
      freeCompiled(impl_->ctx, it->second);
      it = impl_->compiled.erase(it);
    } else {
      ++it;
    }
  }
  std::unordered_set<std::uint64_t> liveBindings;
  for (const ScriptBinding& binding : catalog.bindings) {
    liveBindings.insert(bindingKey(binding.ownerKind, binding.ownerId));
  }
  for (auto it = impl_->instances.begin(); it != impl_->instances.end();) {
    if (!liveBindings.count(it->first)) {
      JS_FreeValue(impl_->ctx, it->second.state);
      it = impl_->instances.erase(it);
    } else {
      ++it;
    }
  }
  return true;
}

void ScriptRuntime::disableInstance(ScriptOwnerKind kind, std::uint32_t ownerId, const std::string& message, int line) {
  Impl::Instance& instance = impl_->instances[bindingKey(kind, ownerId)];
  instance.disabled = true;
  ScriptProblem problem;
  problem.scriptId = impl_ ? impl_->currentScriptId : 0;
  problem.scriptName = impl_ ? impl_->currentScriptName : std::string();
  problem.ownerKind = kind;
  problem.ownerId = ownerId;
  problem.message = message;
  problem.line = line;
  appendProblem(problem);
  appendLog(ScriptLogLevel::Error, message);
}

bool ScriptRuntime::invoke(std::uint32_t scriptId, ScriptOwnerKind kind, std::uint32_t ownerId, const char* handler,
                           JSValue owner, JSValue event) {
  Impl::Compiled& compiled = impl_->compiled[scriptId];
  Impl::Instance& instance = impl_->instances[bindingKey(kind, ownerId)];
  if (!compiled.initialized || instance.disabled) {
    return true;
  }
  JSValue fn = handlerOf(compiled, handler);
  if (!JS_IsFunction(impl_->ctx, fn)) {
    return true;
  }
  if (JS_IsUndefined(instance.state)) {
    instance.state = JS_NewObject(impl_->ctx);
  }
  impl_->handlerDeadline = Clock::now() + std::chrono::microseconds(kScriptHandlerBudgetUs);
  impl_->interrupted = false;
  impl_->currentScriptId = scriptId;
  impl_->currentScriptName = compiled.name;
  impl_->currentOwnerKind = kind;
  impl_->currentOwnerId = ownerId;
  JSValue args[3];
  int argc = 2;
  args[0] = owner;
  if (JS_IsUndefined(event)) {
    args[1] = instance.state;
  } else {
    args[1] = event;
    args[2] = instance.state;
    argc = 3;
  }
  const auto begin = Clock::now();
  JSValue result = JS_Call(impl_->ctx, fn, JS_UNDEFINED, argc, args);
  impl_->dispatchCount += 1;
  impl_->dispatchMs += std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
  if (JS_IsException(result)) {
    int line = 0;
    const std::string message = takeException(impl_->ctx, line);
    disableInstance(kind, ownerId, message, line);
    JS_FreeValue(impl_->ctx, result);
    return false;
  }
  JS_FreeValue(impl_->ctx, result);
  return true;
}

void ScriptRuntime::dispatchPhase(const char* startName, const char* stepName) {
  if (!permitted_ || !world_ || !hasActiveHandlers()) {
    return;
  }
  std::vector<ScriptBinding> ordered = impl_->stepBindings.empty() ? world_->scriptCatalog().bindings : impl_->stepBindings;
  std::sort(ordered.begin(), ordered.end(), [](const ScriptBinding& a, const ScriptBinding& b) {
    if (a.ownerKind != b.ownerKind) {
      return a.ownerKind < b.ownerKind;
    }
    return a.ownerId < b.ownerId;
  });
  for (const ScriptBinding& binding : ordered) {
    if (!binding.enabled) {
      continue;
    }
    Impl::Compiled* compiled = nullptr;
    const auto cit = impl_->compiled.find(binding.scriptId);
    if (cit == impl_->compiled.end()) {
      continue;
    }
    compiled = &cit->second;
    if (!compiled->compiledOk || compiled->initFailed) {
      continue;
    }
    if (!initializeScript(*impl_, binding.scriptId)) {
      continue;
    }
    compiled = &impl_->compiled[binding.scriptId];
    const bool hasStart = startName && JS_IsFunction(impl_->ctx, compiled->onStart);
    const bool hasStep = stepName && JS_IsFunction(impl_->ctx, compiled->onStep);
    if (!hasStart && !hasStep) {
      continue;
    }
    Impl::Instance& instance = impl_->instances[bindingKey(binding.ownerKind, binding.ownerId)];
    if (instance.disabled) {
      continue;
    }
    JSValue owner = binding.ownerKind == ScriptOwnerKind::Scene ? JS_DupValue(impl_->ctx, impl_->sceneObj)
                                                                : makeOwner(impl_->ctx, binding.ownerKind, binding.ownerId);
    if (!instance.started && startName) {
      invoke(binding.scriptId, binding.ownerKind, binding.ownerId, startName, owner, JS_UNDEFINED);
      instance.started = true;
    }
    if (stepName && !instance.disabled) {
      invoke(binding.scriptId, binding.ownerKind, binding.ownerId, stepName, owner, JS_UNDEFINED);
    }
    JS_FreeValue(impl_->ctx, owner);
  }
}

void ScriptRuntime::pruneInstances() {
  if (!impl_ || !impl_->ctx || !world_) {
    return;
  }
  for (auto it = impl_->instances.begin(); it != impl_->instances.end();) {
    const ScriptOwnerKind kind = static_cast<ScriptOwnerKind>(it->first >> 32);
    const std::uint32_t ownerId = static_cast<std::uint32_t>(it->first);
    if (!world_->findBinding(kind, ownerId)) {
      JS_FreeValue(impl_->ctx, it->second.state);
      it = impl_->instances.erase(it);
    } else {
      ++it;
    }
  }
}

void ScriptRuntime::beginHostCall() {
  if (!impl_) {
    return;
  }
  if (Clock::now() > impl_->stepDeadline) {
    impl_->apiCalls = 0;
    impl_->creates = 0;
    impl_->logsThisStep = 0;
    impl_->stepDeadline = Clock::now() + std::chrono::microseconds(kScriptStepBudgetUs);
  }
}

void ScriptRuntime::beginPausedHostCall() {
  beginHostCall();
}

void ScriptRuntime::seedDeclaredGlobals(bool onlyMissing) {
  if (!world_) {
    return;
  }
  ensureEngine();
  std::unordered_set<std::string> live;
  for (const ScriptGlobalDecl& decl : world_->scriptCatalog().globals) {
    live.insert(decl.name);
    JSValue existing = JS_GetPropertyStr(impl_->ctx, impl_->globalObj, decl.name.c_str());
    const bool missing = JS_IsUndefined(existing);
    JS_FreeValue(impl_->ctx, existing);
    impl_->declaredGlobals.insert(decl.name);
    if (onlyMissing && !missing) {
      continue;
    }
    if (decl.type == "null") {
      JS_SetPropertyStr(impl_->ctx, impl_->globalObj, decl.name.c_str(), JS_NULL);
    } else if (decl.type == "boolean") {
      JS_SetPropertyStr(impl_->ctx, impl_->globalObj, decl.name.c_str(), JS_NewBool(impl_->ctx, decl.value == "true"));
    } else if (decl.type == "number") {
      JS_SetPropertyStr(impl_->ctx, impl_->globalObj, decl.name.c_str(), JS_NewFloat64(impl_->ctx, std::strtod(decl.value.c_str(), nullptr)));
    } else {
      JS_SetPropertyStr(impl_->ctx, impl_->globalObj, decl.name.c_str(), JS_NewString(impl_->ctx, decl.value.c_str()));
    }
  }
  for (auto it = impl_->declaredGlobals.begin(); it != impl_->declaredGlobals.end();) {
    if (!live.count(*it)) {
      it = impl_->declaredGlobals.erase(it);
    } else {
      ++it;
    }
  }
}

void ScriptRuntime::beforeStep(const ScriptStepClock& clock) {
  if (!world_) {
    return;
  }
  pruneInstances();
  impl_->clock = clock;
  impl_->apiCalls = 0;
  impl_->creates = 0;
  impl_->logsThisStep = 0;
  impl_->stepBindings = world_->scriptCatalog().bindings;
  impl_->stepDeadline = Clock::now() + std::chrono::microseconds(kScriptStepBudgetUs);
  dispatchPhase("onStart", "onStep");
}

void ScriptRuntime::afterEvents(const ScriptStepClock& clock) {
  if (!permitted_ || !world_ || !impl_->ctx) {
    return;
  }
  impl_->clock = clock;
  const auto& events = world_->stepFigureEvents();
  if (events.empty()) {
    return;
  }
  for (const FigureEvent& event : events) {
    const char* handler = eventHandlerName(event.kind);
    std::uint32_t figures[2] = {event.figureA, event.figureB};
    if (figures[1] < figures[0]) {
      std::swap(figures[0], figures[1]);
    }
    for (std::uint32_t figureId : figures) {
      const ScriptBinding* binding = world_->findBinding(ScriptOwnerKind::Figure, figureId);
      if (!binding || !binding->enabled) {
        continue;
      }
      bool existed = impl_->stepBindings.empty();
      for (const ScriptBinding& snap : impl_->stepBindings) {
        if (snap.ownerKind == ScriptOwnerKind::Figure && snap.ownerId == figureId) {
          existed = true;
          break;
        }
      }
      if (!existed) {
        continue;
      }
      auto cit = impl_->compiled.find(binding->scriptId);
      if (cit == impl_->compiled.end() || !initializeScript(*impl_, binding->scriptId)) {
        continue;
      }
      Impl::Instance& instance = impl_->instances[bindingKey(ScriptOwnerKind::Figure, figureId)];
      if (instance.disabled) {
        continue;
      }
      JSValue owner = makeOwner(impl_->ctx, ScriptOwnerKind::Figure, figureId);
      JSValue ev = JS_NewObject(impl_->ctx);
      const bool first = figureId == event.figureA;
      JS_SetPropertyStr(impl_->ctx, ev, "otherFigure",
                        makeOwner(impl_->ctx, ScriptOwnerKind::Figure, first ? event.figureB : event.figureA));
      JS_SetPropertyStr(impl_->ctx, ev, "otherBody",
                        makeOwner(impl_->ctx, ScriptOwnerKind::Body, first ? event.bodyB : event.bodyA));
      JS_SetPropertyStr(impl_->ctx, ev, "figure", JS_DupValue(impl_->ctx, owner));
      JS_SetPropertyStr(impl_->ctx, ev, "body", makeOwner(impl_->ctx, ScriptOwnerKind::Body, first ? event.bodyA : event.bodyB));
      const FigureStaticDesc* figure = world_->findFigure(figureId);
      const bool sensorHandler = event.kind == FigureEventKind::SensorEnter || event.kind == FigureEventKind::SensorExit;
      if (figure && ((sensorHandler && !figure->sensor) || (!sensorHandler && !figure->contactEvents))) {
        const std::uint64_t warnKey = bindingKey(ScriptOwnerKind::Figure, figureId);
        if (impl_->warnedReporting.insert(warnKey).second) {
          ScriptProblem problem;
          problem.scriptId = binding->scriptId;
          problem.scriptName = cit->second.name;
          problem.ownerKind = ScriptOwnerKind::Figure;
          problem.ownerId = figureId;
          problem.warning = true;
          problem.message = sensorHandler ? "Обработчик сенсора назначен фигуре без включённого sensor."
                                          : "Обработчик контакта назначен фигуре без включённого contactEvents.";
          appendProblem(problem);
        }
      }
      if (!instance.started) {
        invoke(binding->scriptId, ScriptOwnerKind::Figure, figureId, "onStart", owner, JS_UNDEFINED);
        instance.started = true;
      }
      invoke(binding->scriptId, ScriptOwnerKind::Figure, figureId, handler, owner, ev);
      JS_FreeValue(impl_->ctx, ev);
      JS_FreeValue(impl_->ctx, owner);
    }
  }
}

bool ScriptRuntime::hasActiveHandlers() const {
  if (!permitted_ || !world_ || !impl_ || world_->scriptCatalog().bindings.empty()) {
    return false;
  }
  for (const ScriptBinding& binding : world_->scriptCatalog().bindings) {
    if (!binding.enabled) {
      continue;
    }
    const auto it = impl_->instances.find(bindingKey(binding.ownerKind, binding.ownerId));
    if (it != impl_->instances.end() && it->second.disabled) {
      continue;
    }
    const auto compiled = impl_->compiled.find(binding.scriptId);
    if (compiled != impl_->compiled.end() && compiled->second.compiledOk && !compiled->second.initFailed) {
      return true;
    }
    if (compiled == impl_->compiled.end()) {
      return true;
    }
  }
  return false;
}

ScriptRuntimeStats ScriptRuntime::stats() const {
  ScriptRuntimeStats stats;
  stats.permitted = permitted_;
  stats.hasActiveHandlers = hasActiveHandlers();
  if (impl_) {
    stats.compileCount = impl_->compileCount;
    stats.compileMs = impl_->compileMs;
    stats.dispatchCount = impl_->dispatchCount;
    stats.dispatchMs = impl_->dispatchMs;
    if (impl_->rt) {
      JSMemoryUsage usage{};
      JS_ComputeMemoryUsage(impl_->rt, &usage);
      stats.memoryBytes = static_cast<std::size_t>(usage.malloc_size);
    }
  }
  return stats;
}

void ScriptRuntime::clearLogs() {
  logs_.clear();
  logSequence_ += 1;
}

std::vector<ScriptGlobalField> ScriptRuntime::globalFields() const {
  std::vector<ScriptGlobalField> fields;
  auto addBuiltin = [&](const char* name, const std::string& value) {
    ScriptGlobalField field;
    field.name = name;
    field.type = "number";
    field.value = value;
    field.builtin = true;
    fields.push_back(field);
  };
  if (impl_) {
    addBuiltin("tick", std::to_string(impl_->clock.tick));
    addBuiltin("dt", std::to_string(impl_->clock.dt));
    addBuiltin("time", std::to_string(impl_->clock.time));
    addBuiltin("hz", std::to_string(impl_->clock.hz));
    addBuiltin("timeScale", std::to_string(impl_->clock.timeScale));
  }
  std::unordered_set<std::string> seen;
  if (world_) {
    for (const ScriptGlobalDecl& decl : world_->scriptCatalog().globals) {
      ScriptGlobalField field;
      field.name = decl.name;
      field.type = decl.type;
      field.value = decl.value;
      field.declared = true;
      field.initial = decl.value;
      if (impl_ && impl_->ctx && !JS_IsUndefined(impl_->globalObj)) {
        JSValue value = JS_GetPropertyStr(impl_->ctx, impl_->globalObj, decl.name.c_str());
        if (!JS_IsUndefined(value)) {
          if (JS_IsNull(value)) {
            field.type = "null";
            field.value = "null";
          } else if (JS_IsNumber(value)) {
            field.type = "number";
            field.value = jsToString(impl_->ctx, value);
          } else if (JS_IsBool(value)) {
            field.type = "boolean";
            field.value = JS_ToBool(impl_->ctx, value) ? "true" : "false";
          } else if (JS_IsString(value)) {
            field.type = "string";
            field.value = jsToString(impl_->ctx, value);
          }
        }
        JS_FreeValue(impl_->ctx, value);
      }
      seen.insert(decl.name);
      fields.push_back(field);
    }
  }
  if (!impl_ || !impl_->ctx || JS_IsUndefined(impl_->globalObj)) {
    return fields;
  }
  JSPropertyEnum* tab = nullptr;
  uint32_t len = 0;
  if (JS_GetOwnPropertyNames(impl_->ctx, &tab, &len, impl_->globalObj, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) != 0) {
    return fields;
  }
  for (uint32_t i = 0; i < len; ++i) {
    const char* name = JS_AtomToCString(impl_->ctx, tab[i].atom);
    if (!name) {
      continue;
    }
    const std::string key = name;
    JS_FreeCString(impl_->ctx, name);
    if (key == "tick" || key == "dt" || key == "time" || key == "hz" || key == "timeScale" || seen.count(key)) {
      continue;
    }
    JSValue value = JS_GetProperty(impl_->ctx, impl_->globalObj, tab[i].atom);
    ScriptGlobalField field;
    field.name = key;
    if (JS_IsNull(value)) {
      field.type = "null";
      field.value = "null";
    } else if (JS_IsNumber(value)) {
      field.type = "number";
      field.value = jsToString(impl_->ctx, value);
    } else if (JS_IsBool(value)) {
      field.type = "boolean";
      field.value = JS_ToBool(impl_->ctx, value) ? "true" : "false";
    } else if (JS_IsString(value)) {
      field.type = "string";
      field.value = jsToString(impl_->ctx, value);
    } else {
      JS_FreeValue(impl_->ctx, value);
      continue;
    }
    JS_FreeValue(impl_->ctx, value);
    fields.push_back(field);
  }
  JS_FreePropertyEnum(impl_->ctx, tab, len);
  return fields;
}

bool ScriptRuntime::setGlobalField(const std::string& name, const std::string& value, std::string& error) {
  error.clear();
  if (name == "tick" || name == "dt" || name == "time" || name == "hz" || name == "timeScale") {
    error = "Встроенное поле global нельзя изменить.";
    return false;
  }
  ensureEngine();
  if (value == "null") {
    JS_SetPropertyStr(impl_->ctx, impl_->globalObj, name.c_str(), JS_NULL);
    return true;
  }
  if (value == "true" || value == "false") {
    JS_SetPropertyStr(impl_->ctx, impl_->globalObj, name.c_str(), JS_NewBool(impl_->ctx, value == "true"));
    return true;
  }
  char* end = nullptr;
  const double number = std::strtod(value.c_str(), &end);
  if (end && *end == '\0' && finiteNumber(number)) {
    JS_SetPropertyStr(impl_->ctx, impl_->globalObj, name.c_str(), JS_NewFloat64(impl_->ctx, number));
    return true;
  }
  JS_SetPropertyStr(impl_->ctx, impl_->globalObj, name.c_str(), JS_NewString(impl_->ctx, value.c_str()));
  return true;
}

ScriptRuntime::EmitPrepare ScriptRuntime::prepareEmit(const EmitterRecord& emitter, SceneBodyRecord& record, std::uint32_t& bodyScriptId,
                                                     bool& bodyScriptEnabled, std::uint32_t& figureScriptId, bool& figureScriptEnabled,
                                                     std::string& error) {
  error.clear();
  if (!permitted_ || !world_) {
    return EmitPrepare::UseDraft;
  }
  const ScriptBinding* binding = world_->findBinding(ScriptOwnerKind::Emitter, emitter.id);
  if (!binding || !binding->enabled) {
    return EmitPrepare::UseDraft;
  }
  auto cit = impl_->compiled.find(binding->scriptId);
  if (cit == impl_->compiled.end() || !cit->second.compiledOk || cit->second.source.find("onEmit") == std::string::npos) {
    return EmitPrepare::UseDraft;
  }
  if (inOnEmit_) {
    error = "Рекурсивный onEmit запрещён.";
    return EmitPrepare::Failed;
  }
  beginHostCall();
  ensureEngine();
  if (!initializeScript(*impl_, binding->scriptId)) {
    error = "Не удалось инициализировать скрипт генератора.";
    disableInstance(ScriptOwnerKind::Emitter, emitter.id, error, 0);
    return EmitPrepare::Failed;
  }
  Impl::Compiled& compiled = impl_->compiled[binding->scriptId];
  if (!JS_IsFunction(impl_->ctx, compiled.onEmit)) {
    return EmitPrepare::UseDraft;
  }
  Impl::Instance& instance = impl_->instances[bindingKey(ScriptOwnerKind::Emitter, emitter.id)];
  if (instance.disabled) {
    return EmitPrepare::UseDraft;
  }
  JSValue owner = makeOwner(impl_->ctx, ScriptOwnerKind::Emitter, emitter.id);
  if (!instance.started) {
    invoke(binding->scriptId, ScriptOwnerKind::Emitter, emitter.id, "onStart", owner, JS_UNDEFINED);
    instance.started = true;
  }
  if (instance.disabled) {
    JS_FreeValue(impl_->ctx, owner);
    error = "Привязка генератора отключена.";
    return EmitPrepare::Failed;
  }
  if (JS_IsUndefined(instance.state)) {
    instance.state = JS_NewObject(impl_->ctx);
  }
  JSValue draft = recordToDescription(impl_->ctx, record, bodyScriptId, bodyScriptEnabled, figureScriptId, figureScriptEnabled);
  impl_->handlerDeadline = Clock::now() + std::chrono::microseconds(kScriptHandlerBudgetUs);
  impl_->interrupted = false;
  impl_->currentScriptId = binding->scriptId;
  impl_->currentScriptName = compiled.name;
  impl_->currentOwnerKind = ScriptOwnerKind::Emitter;
  impl_->currentOwnerId = emitter.id;
  JSValue args[3] = {owner, draft, instance.state};
  inOnEmit_ = true;
  impl_->inOnEmit = true;
  const auto begin = Clock::now();
  JSValue result = JS_Call(impl_->ctx, compiled.onEmit, JS_UNDEFINED, 3, args);
  impl_->inOnEmit = false;
  inOnEmit_ = false;
  impl_->dispatchCount += 1;
  impl_->dispatchMs += std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
  JS_FreeValue(impl_->ctx, owner);
  if (JS_IsException(result)) {
    int line = 0;
    error = takeException(impl_->ctx, line);
    disableInstance(ScriptOwnerKind::Emitter, emitter.id, error, line);
    JS_FreeValue(impl_->ctx, result);
    JS_FreeValue(impl_->ctx, draft);
    return EmitPrepare::Failed;
  }
  if (JS_IsNull(result)) {
    JS_FreeValue(impl_->ctx, result);
    JS_FreeValue(impl_->ctx, draft);
    return EmitPrepare::Skip;
  }
  JSValue source = draft;
  JSValue merged = JS_UNDEFINED;
  if (!JS_IsUndefined(result)) {
    if (!JS_IsObject(result)) {
      error = "onEmit должен вернуть описание, undefined или null.";
      disableInstance(ScriptOwnerKind::Emitter, emitter.id, error, 0);
      JS_FreeValue(impl_->ctx, result);
      JS_FreeValue(impl_->ctx, draft);
      return EmitPrepare::Failed;
    }
    merged = JS_NewObject(impl_->ctx);
    JSPropertyEnum* tab = nullptr;
    uint32_t len = 0;
    if (JS_GetOwnPropertyNames(impl_->ctx, &tab, &len, draft, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
      for (uint32_t i = 0; i < len; ++i) {
        JSValue value = JS_GetProperty(impl_->ctx, draft, tab[i].atom);
        JS_SetProperty(impl_->ctx, merged, tab[i].atom, value);
      }
      JS_FreePropertyEnum(impl_->ctx, tab, len);
    }
    tab = nullptr;
    len = 0;
    if (JS_GetOwnPropertyNames(impl_->ctx, &tab, &len, result, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
      for (uint32_t i = 0; i < len; ++i) {
        JSValue value = JS_GetProperty(impl_->ctx, result, tab[i].atom);
        JS_SetProperty(impl_->ctx, merged, tab[i].atom, value);
      }
      JS_FreePropertyEnum(impl_->ctx, tab, len);
    }
    source = merged;
  }
  SceneBodyRecord parsed;
  std::uint32_t nextBody = bodyScriptId;
  std::uint32_t nextFigure = figureScriptId;
  bool nextBodyEnabled = bodyScriptEnabled;
  bool nextFigureEnabled = figureScriptEnabled;
  const bool ok = parseBodyDescription(impl_->ctx, source, world_, parsed, nextBody, nextBodyEnabled, nextFigure, nextFigureEnabled, error);
  if (!JS_IsUndefined(merged)) {
    JS_FreeValue(impl_->ctx, merged);
  }
  JS_FreeValue(impl_->ctx, result);
  JS_FreeValue(impl_->ctx, draft);
  if (!ok) {
    disableInstance(ScriptOwnerKind::Emitter, emitter.id, error, 0);
    return EmitPrepare::Failed;
  }
  parsed.emitterId = emitter.id;
  record = parsed;
  bodyScriptId = nextBody;
  figureScriptId = nextFigure;
  bodyScriptEnabled = nextBodyEnabled;
  figureScriptEnabled = nextFigureEnabled;
  return EmitPrepare::UseDraft;
}

}  // namespace physim
