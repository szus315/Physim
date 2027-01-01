#pragma once

#include "physim/joint.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace physim {

enum class ScriptOwnerKind : std::uint8_t {
  Scene = 0,
  Body = 1,
  Figure = 2,
  Revolute = 3,
  Weld = 4,
  Distance = 5,
  Prismatic = 6,
  Wheel = 7,
  Coupling = 8,
  Belt = 9,
  Emitter = 10,
};

inline constexpr int kScriptOwnerKindCount = 11;
inline constexpr std::uint32_t kMaxScriptSourceBytes = 256u * 1024u;
inline constexpr std::uint32_t kMaxScriptNameBytes = 80u;
inline constexpr std::size_t kScriptMemoryLimitBytes = 32u * 1024u * 1024u;
inline constexpr std::size_t kScriptStackLimitBytes = 512u * 1024u;
inline constexpr int kScriptStepBudgetUs = 8000;
inline constexpr int kScriptHandlerBudgetUs = 4000;
inline constexpr int kScriptApiCallsPerStep = 20000;
inline constexpr int kScriptCreatesPerStep = 128;
inline constexpr int kScriptLogsPerStep = 32;
inline constexpr int kScriptLogChars = 240;
inline constexpr int kScriptConsoleCapacity = 200;

struct ScriptResource {
  std::uint32_t id = 0;
  std::string name;
  ScriptOwnerKind ownerKind = ScriptOwnerKind::Body;
  std::string source;
};

struct ScriptBinding {
  ScriptOwnerKind ownerKind = ScriptOwnerKind::Body;
  std::uint32_t ownerId = 0;
  std::uint32_t scriptId = 0;
  bool enabled = true;
};

struct ScriptGlobalDecl {
  std::string name;
  std::string type;
  std::string value;
};

struct ScriptCatalog {
  std::vector<ScriptResource> scripts;
  std::vector<ScriptBinding> bindings;
  std::vector<ScriptGlobalDecl> globals;
  std::uint32_t nextScriptId = 1;
};

enum class ScriptLogLevel : std::uint8_t {
  Log = 0,
  Warn = 1,
  Error = 2,
};

struct ScriptLogEntry {
  std::uint64_t tick = 0;
  double time = 0.0;
  std::uint32_t scriptId = 0;
  std::string scriptName;
  ScriptOwnerKind ownerKind = ScriptOwnerKind::Body;
  std::uint32_t ownerId = 0;
  ScriptLogLevel level = ScriptLogLevel::Log;
  std::string message;
  int line = 0;
};

struct ScriptProblem {
  std::uint32_t scriptId = 0;
  std::string scriptName;
  ScriptOwnerKind ownerKind = ScriptOwnerKind::Body;
  std::uint32_t ownerId = 0;
  std::string message;
  int line = 0;
  bool warning = false;
};

struct ScriptGlobalField {
  std::string name;
  std::string type;
  std::string value;
  bool builtin = false;
  bool declared = false;
  std::string initial;
};

struct ScriptRuntimeStats {
  std::uint64_t compileCount = 0;
  double compileMs = 0.0;
  std::uint64_t dispatchCount = 0;
  double dispatchMs = 0.0;
  double nativeApiMs = 0.0;
  std::size_t memoryBytes = 0;
  bool permitted = false;
  bool hasActiveHandlers = false;
};

inline const char* scriptOwnerKindName(ScriptOwnerKind kind) {
  switch (kind) {
    case ScriptOwnerKind::Scene:
      return "scene";
    case ScriptOwnerKind::Body:
      return "body";
    case ScriptOwnerKind::Figure:
      return "figure";
    case ScriptOwnerKind::Revolute:
      return "revolute";
    case ScriptOwnerKind::Weld:
      return "weld";
    case ScriptOwnerKind::Distance:
      return "distance";
    case ScriptOwnerKind::Prismatic:
      return "prismatic";
    case ScriptOwnerKind::Wheel:
      return "wheel";
    case ScriptOwnerKind::Coupling:
      return "coupling";
    case ScriptOwnerKind::Belt:
      return "belt";
    case ScriptOwnerKind::Emitter:
      return "emitter";
  }
  return "body";
}

inline bool parseScriptOwnerKind(const std::string& name, ScriptOwnerKind& out) {
  if (name == "scene") {
    out = ScriptOwnerKind::Scene;
    return true;
  }
  if (name == "body") {
    out = ScriptOwnerKind::Body;
    return true;
  }
  if (name == "figure") {
    out = ScriptOwnerKind::Figure;
    return true;
  }
  if (name == "revolute") {
    out = ScriptOwnerKind::Revolute;
    return true;
  }
  if (name == "weld") {
    out = ScriptOwnerKind::Weld;
    return true;
  }
  if (name == "distance") {
    out = ScriptOwnerKind::Distance;
    return true;
  }
  if (name == "prismatic") {
    out = ScriptOwnerKind::Prismatic;
    return true;
  }
  if (name == "wheel") {
    out = ScriptOwnerKind::Wheel;
    return true;
  }
  if (name == "coupling") {
    out = ScriptOwnerKind::Coupling;
    return true;
  }
  if (name == "belt") {
    out = ScriptOwnerKind::Belt;
    return true;
  }
  if (name == "emitter") {
    out = ScriptOwnerKind::Emitter;
    return true;
  }
  return false;
}

inline ScriptOwnerKind scriptOwnerKindFromJoint(JointKind kind) {
  switch (kind) {
    case JointKind::Revolute:
      return ScriptOwnerKind::Revolute;
    case JointKind::Weld:
      return ScriptOwnerKind::Weld;
    case JointKind::Distance:
      return ScriptOwnerKind::Distance;
    case JointKind::Prismatic:
      return ScriptOwnerKind::Prismatic;
    case JointKind::Wheel:
      return ScriptOwnerKind::Wheel;
    case JointKind::Coupling:
      return ScriptOwnerKind::Coupling;
    case JointKind::Belt:
      return ScriptOwnerKind::Belt;
  }
  return ScriptOwnerKind::Revolute;
}

inline bool scriptOwnerIsJoint(ScriptOwnerKind kind) {
  return kind >= ScriptOwnerKind::Revolute && kind <= ScriptOwnerKind::Belt;
}

}  // namespace physim
