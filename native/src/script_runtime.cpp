#include "physim/script_runtime.hpp"

#include "physim/physics_world.hpp"

#include <quickjs.h>

#include <algorithm>
#include <chrono>
#include <cmath>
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

JSValue makeOwner(JSContext* ctx, ScriptOwnerKind kind, std::uint32_t id);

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
  if (!ownerAlive(world, ScriptOwnerKind::Body, id, gen) || !readNumber(ctx, value, number)) {
    return JS_UNDEFINED;
  }
  if (magic == 4) {
    world->setBodyVelocity(id, true, static_cast<float>(number), false, 0, false, 0);
  } else if (magic == 5) {
    world->setBodyVelocity(id, false, 0, true, static_cast<float>(number), false, 0);
  } else if (magic == 6) {
    world->setBodyVelocity(id, false, 0, false, 0, true, static_cast<float>(number));
  } else if (magic == 9) {
    world->setBodyLifetime(id, number > 0.0, number > 0.0 ? static_cast<float>(number) : 0.0f, true);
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
  EmitterRecord patch = *current;
  bool changed = false;
  if (magic == 1) {
    patch.enabled = JS_ToBool(ctx, value) > 0;
  } else {
    double number = 0.0;
    if (!readNumber(ctx, value, number)) {
      return JS_ThrowTypeError(ctx, "emitter property must be finite");
    }
    if (magic == 2) {
      patch.rate = static_cast<float>(number);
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
    defineGetSet(ctx, obj, "x", bodyGet, nullptr, 1);
    defineGetSet(ctx, obj, "y", bodyGet, nullptr, 2);
    defineGetSet(ctx, obj, "angle", bodyGet, nullptr, 3);
    defineGetSet(ctx, obj, "vx", bodyGet, bodySet, 4);
    defineGetSet(ctx, obj, "vy", bodyGet, bodySet, 5);
    defineGetSet(ctx, obj, "omega", bodyGet, bodySet, 6);
    defineGetSet(ctx, obj, "mass", bodyGet, nullptr, 7);
    defineGetSet(ctx, obj, "inertia", bodyGet, nullptr, 8);
    defineGetSet(ctx, obj, "ttl", bodyGet, bodySet, 9);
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
    defineGetSet(ctx, obj, "x", emitterGet, nullptr, 3);
    defineGetSet(ctx, obj, "y", emitterGet, nullptr, 4);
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

JSValue sceneCreate(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv, int magic) {
  (void)thisVal;
  if (!chargeApi(ctx)) {
    return JS_EXCEPTION;
  }
  ScriptRuntime::Impl* impl = implOf(ctx);
  PhysicsWorld* world = worldOf(ctx);
  if (!world || impl->creates >= kScriptCreatesPerStep) {
    return JS_ThrowInternalError(ctx, "script create budget exceeded");
  }
  double x = 0, y = 0, a = 0.2, b = 0.2;
  if ((argc > 0 && !readNumber(ctx, argv[0], x)) || (argc > 1 && !readNumber(ctx, argv[1], y)) ||
      (argc > 2 && !readNumber(ctx, argv[2], a)) || (magic == 2 && argc > 3 && !readNumber(ctx, argv[3], b))) {
    return JS_ThrowTypeError(ctx, "create arguments must be finite");
  }
  SceneBodyRecord record;
  record.x = static_cast<float>(x);
  record.y = static_cast<float>(y);
  record.desc.kind = BodyKind::Dynamic;
  if (magic == 1) {
    record.desc.shape = ShapeKind::Circle;
    record.desc.radius = static_cast<float>(a);
  } else {
    record.desc.shape = ShapeKind::Box;
    record.desc.halfWidth = static_cast<float>(a);
    record.desc.halfHeight = static_cast<float>(b);
  }
  const int optIndex = magic == 1 ? 3 : 4;
  JSValueConst options = (argc > optIndex && JS_IsObject(argv[optIndex])) ? argv[optIndex] : JS_UNDEFINED;
  if (!JS_IsUndefined(options)) {
    auto readOptNumber = [&](const char* name, float& dest) {
      JSValue value = JS_GetPropertyStr(ctx, options, name);
      double number = 0.0;
      if (!JS_IsUndefined(value) && readNumber(ctx, value, number)) {
        dest = static_cast<float>(number);
      }
      JS_FreeValue(ctx, value);
    };
    readOptNumber("density", record.desc.density);
    readOptNumber("friction", record.desc.friction);
    readOptNumber("restitution", record.desc.restitution);
    JSValue layersVal = JS_GetPropertyStr(ctx, options, "collisionLayers");
    std::uint32_t layers = 0;
    if (readUint(ctx, layersVal, layers) && layers <= 65535) {
      record.desc.collisionLayers = static_cast<std::uint16_t>(layers);
    }
    JS_FreeValue(ctx, layersVal);
    JSValue ttlVal = JS_GetPropertyStr(ctx, options, "ttl");
    double ttl = 0.0;
    if (readNumber(ctx, ttlVal, ttl) && ttl > 0.0) {
      record.lifetime.enabled = true;
      record.lifetime.duration = static_cast<float>(ttl);
      record.lifetime.remaining = static_cast<float>(ttl);
    }
    JS_FreeValue(ctx, ttlVal);
  }
  const std::uint32_t id = world->spawnBody(record);
  if (id == 0) {
    return JS_NULL;
  }
  impl->creates += 1;
  if (!JS_IsUndefined(options)) {
    JSValue scriptVal = JS_GetPropertyStr(ctx, options, "scriptId");
    std::uint32_t scriptId = 0;
    if (readUint(ctx, scriptVal, scriptId) && scriptId != 0) {
      std::string error;
      world->bindScript(ScriptOwnerKind::Body, id, scriptId, true, error);
    }
    JS_FreeValue(ctx, scriptVal);
  }
  return makeOwner(ctx, ScriptOwnerKind::Body, id);
}

JSValue sceneDestroy(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv) {
  (void)thisVal;
  if (!chargeApi(ctx)) {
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
      "onContactEnd: typeof onContactEnd === 'function' ? onContactEnd : undefined\n"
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
  if (catalog.scripts.empty() && catalog.bindings.empty()) {
    if (impl_->ctx) {
      reset();
    }
    return true;
  }
  ensureEngine();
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
    if (key == "tick" || key == "dt" || key == "time" || key == "hz" || key == "timeScale") {
      continue;
    }
    JSValue value = JS_GetProperty(impl_->ctx, impl_->globalObj, tab[i].atom);
    ScriptGlobalField field;
    field.name = key;
    if (JS_IsNumber(value)) {
      field.type = "number";
    } else if (JS_IsBool(value)) {
      field.type = "boolean";
    } else if (JS_IsString(value)) {
      field.type = "string";
    } else {
      JS_FreeValue(impl_->ctx, value);
      continue;
    }
    field.value = jsToString(impl_->ctx, value);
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

}  // namespace physim
