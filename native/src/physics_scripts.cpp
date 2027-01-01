#include "physim/physics_world.hpp"

#include "physics_world_impl.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <unordered_map>
#include <unordered_set>

namespace physim {
namespace {

bool nameValid(const std::string& name) {
  if (name.empty() || name.size() > kMaxScriptNameBytes) {
    return false;
  }
  for (unsigned char ch : name) {
    if (ch < 32) {
      return false;
    }
  }
  return true;
}

bool identStart(unsigned char ch) {
  return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_' || ch == '$';
}

bool identPart(unsigned char ch) {
  return identStart(ch) || (ch >= '0' && ch <= '9');
}

bool reservedGlobalName(const std::string& name) {
  return name == "tick" || name == "dt" || name == "time" || name == "hz" || name == "timeScale" || name == "constructor" ||
         name == "prototype" || name == "__proto__" || name == "eval" || name == "arguments" || name == "undefined" ||
         name == "NaN" || name == "Infinity";
}

bool globalNameValid(const std::string& name) {
  if (name.empty() || name.size() > 64 || reservedGlobalName(name) || !identStart(static_cast<unsigned char>(name[0]))) {
    return false;
  }
  for (std::size_t i = 1; i < name.size(); ++i) {
    if (!identPart(static_cast<unsigned char>(name[i]))) {
      return false;
    }
  }
  return true;
}

bool globalDeclValid(const ScriptGlobalDecl& decl, std::string& error) {
  if (!globalNameValid(decl.name)) {
    error = "Имя глобальной переменной недопустимо.";
    return false;
  }
  if (decl.type == "null") {
    return decl.value.empty() || decl.value == "null";
  }
  if (decl.type == "boolean") {
    return decl.value == "true" || decl.value == "false";
  }
  if (decl.type == "string") {
    return true;
  }
  if (decl.type == "number") {
    char* end = nullptr;
    const double number = std::strtod(decl.value.c_str(), &end);
    return end && *end == '\0' && std::isfinite(number);
  }
  error = "Тип глобальной переменной должен быть number, boolean, string или null.";
  return false;
}

bool ownerExists(const PhysicsWorld& world, ScriptOwnerKind kind, std::uint32_t ownerId) {
  if (kind == ScriptOwnerKind::Scene) {
    return ownerId == 0;
  }
  if (kind == ScriptOwnerKind::Body) {
    return world.findStaticBody(ownerId) != nullptr;
  }
  if (kind == ScriptOwnerKind::Figure) {
    return world.findFigure(ownerId) != nullptr;
  }
  if (kind == ScriptOwnerKind::Emitter) {
    return world.findEmitter(ownerId) != nullptr;
  }
  if (scriptOwnerIsJoint(kind)) {
    const JointRecord* joint = world.findJoint(ownerId);
    return joint != nullptr && scriptOwnerKindFromJoint(joint->kind) == kind;
  }
  return false;
}

const ScriptBinding* findBindingIn(const std::vector<ScriptBinding>& bindings, ScriptOwnerKind kind, std::uint32_t ownerId) {
  for (const ScriptBinding& binding : bindings) {
    if (binding.ownerKind == kind && binding.ownerId == ownerId) {
      return &binding;
    }
  }
  return nullptr;
}

void upsertBinding(std::vector<ScriptBinding>& bindings, const ScriptBinding& incoming) {
  for (ScriptBinding& binding : bindings) {
    if (binding.ownerKind == incoming.ownerKind && binding.ownerId == incoming.ownerId) {
      binding = incoming;
      return;
    }
  }
  bindings.push_back(incoming);
}

}  // namespace

bool PhysicsWorld::validateScriptCatalog(const ScriptCatalog& catalog, std::string& error) const {
  error.clear();
  std::unordered_set<std::uint32_t> ids;
  std::unordered_set<std::string> names;
  for (const ScriptResource& script : catalog.scripts) {
    if (script.id == 0 || !ids.insert(script.id).second) {
      error = "Повторяющийся или пустой идентификатор скрипта.";
      return false;
    }
    if (!nameValid(script.name) || !names.insert(script.name).second) {
      error = "Имя скрипта пустое, слишком длинное или не уникально.";
      return false;
    }
    if (script.ownerKind < ScriptOwnerKind::Scene || script.ownerKind > ScriptOwnerKind::Emitter) {
      error = "Неизвестный тип владельца скрипта.";
      return false;
    }
    if (script.source.size() > kMaxScriptSourceBytes) {
      error = "Исходник скрипта слишком большой.";
      return false;
    }
  }
  std::unordered_set<std::uint64_t> owners;
  int sceneBindings = 0;
  for (const ScriptBinding& binding : catalog.bindings) {
    const std::uint64_t key = (static_cast<std::uint64_t>(binding.ownerKind) << 32) | binding.ownerId;
    if (!owners.insert(key).second) {
      error = "У сущности больше одной привязки скрипта.";
      return false;
    }
    const ScriptResource* script = nullptr;
    for (const ScriptResource& item : catalog.scripts) {
      if (item.id == binding.scriptId) {
        script = &item;
        break;
      }
    }
    if (!script) {
      error = "Привязка ссылается на отсутствующий скрипт.";
      return false;
    }
    if (script->ownerKind != binding.ownerKind) {
      error = "Тип скрипта несовместим с типом владельца.";
      return false;
    }
    if (binding.ownerKind == ScriptOwnerKind::Scene) {
      sceneBindings += 1;
      if (binding.ownerId != 0) {
        error = "Привязка сцены должна иметь нулевой идентификатор.";
        return false;
      }
    } else if (binding.ownerId == 0) {
      error = "Привязка сущности должна иметь ненулевой идентификатор.";
      return false;
    }
  }
  if (sceneBindings > 1) {
    error = "У сцены может быть только один скрипт.";
    return false;
  }
  std::unordered_set<std::string> globalNames;
  for (const ScriptGlobalDecl& decl : catalog.globals) {
    if (!globalNames.insert(decl.name).second) {
      error = "Имя глобальной переменной повторяется.";
      return false;
    }
    if (!globalDeclValid(decl, error)) {
      return false;
    }
  }
  return true;
}

bool PhysicsWorld::setScriptCatalog(const ScriptCatalog& catalog, std::string& error) {
  if (!validateScriptCatalog(catalog, error)) {
    return false;
  }
  scripts_ = catalog;
  if (scripts_.nextScriptId == 0) {
    scripts_.nextScriptId = 1;
  }
  for (const ScriptResource& script : scripts_.scripts) {
    if (script.id >= scripts_.nextScriptId) {
      scripts_.nextScriptId = script.id == 0xffffffffu ? 0 : script.id + 1;
    }
  }
  pruneScriptBindings();
  impl_->topologyChanged = true;
  return true;
}

const ScriptResource* PhysicsWorld::findScript(std::uint32_t scriptId) const {
  for (const ScriptResource& script : scripts_.scripts) {
    if (script.id == scriptId) {
      return &script;
    }
  }
  return nullptr;
}

const ScriptBinding* PhysicsWorld::findBinding(ScriptOwnerKind ownerKind, std::uint32_t ownerId) const {
  return findBindingIn(scripts_.bindings, ownerKind, ownerId);
}

int PhysicsWorld::scriptBindingCount(std::uint32_t scriptId) const {
  int count = 0;
  for (const ScriptBinding& binding : scripts_.bindings) {
    if (binding.scriptId == scriptId) {
      count += 1;
    }
  }
  return count;
}

bool PhysicsWorld::bindScript(ScriptOwnerKind ownerKind, std::uint32_t ownerId, std::uint32_t scriptId, bool enabled,
                              std::string& error) {
  error.clear();
  if (scriptId == 0) {
    unbindScript(ownerKind, ownerId);
    return true;
  }
  const ScriptResource* script = findScript(scriptId);
  if (!script) {
    error = "Скрипт не найден.";
    return false;
  }
  if (script->ownerKind != ownerKind) {
    error = "Скрипт несовместим с типом владельца.";
    return false;
  }
  if (!ownerExists(*this, ownerKind, ownerId)) {
    error = "Владелец скрипта не найден.";
    return false;
  }
  ScriptBinding binding;
  binding.ownerKind = ownerKind;
  binding.ownerId = ownerId;
  binding.scriptId = scriptId;
  binding.enabled = enabled;
  upsertBinding(scripts_.bindings, binding);
  impl_->topologyChanged = true;
  return true;
}

bool PhysicsWorld::unbindScript(ScriptOwnerKind ownerKind, std::uint32_t ownerId) {
  const auto before = scripts_.bindings.size();
  scripts_.bindings.erase(std::remove_if(scripts_.bindings.begin(), scripts_.bindings.end(),
                                         [&](const ScriptBinding& binding) {
                                           return binding.ownerKind == ownerKind && binding.ownerId == ownerId;
                                         }),
                          scripts_.bindings.end());
  if (scripts_.bindings.size() != before) {
    impl_->topologyChanged = true;
    return true;
  }
  return false;
}

bool PhysicsWorld::deleteScript(std::uint32_t scriptId, int& unbound, std::string& error) {
  unbound = 0;
  error.clear();
  const auto it = std::find_if(scripts_.scripts.begin(), scripts_.scripts.end(),
                               [&](const ScriptResource& script) { return script.id == scriptId; });
  if (it == scripts_.scripts.end()) {
    error = "Скрипт не найден.";
    return false;
  }
  scripts_.bindings.erase(std::remove_if(scripts_.bindings.begin(), scripts_.bindings.end(),
                                         [&](const ScriptBinding& binding) {
                                           if (binding.scriptId == scriptId) {
                                             unbound += 1;
                                             return true;
                                           }
                                           return false;
                                         }),
                          scripts_.bindings.end());
  scripts_.scripts.erase(it);
  for (auto& entry : impl_->emitters) {
    if (entry.second.templ.bodyScriptId == scriptId) {
      entry.second.templ.bodyScriptId = 0;
    }
    if (entry.second.templ.figureScriptId == scriptId) {
      entry.second.templ.figureScriptId = 0;
    }
  }
  impl_->topologyChanged = true;
  return true;
}

void PhysicsWorld::pruneScriptBindings() {
  scripts_.bindings.erase(std::remove_if(scripts_.bindings.begin(), scripts_.bindings.end(),
                                         [&](const ScriptBinding& binding) {
                                           const ScriptResource* script = findScript(binding.scriptId);
                                           if (!script || script->ownerKind != binding.ownerKind) {
                                             return true;
                                           }
                                           return !ownerExists(*this, binding.ownerKind, binding.ownerId);
                                         }),
                          scripts_.bindings.end());
}

void PhysicsWorld::copyCloneScriptBindings(const std::vector<std::uint32_t>& sourceBodies,
                                           const std::vector<std::uint32_t>& createdBodies) {
  if (sourceBodies.size() != createdBodies.size()) {
    return;
  }
  std::unordered_map<std::uint32_t, std::uint32_t> bodyRemap;
  std::unordered_map<std::uint32_t, std::uint32_t> figureRemap;
  for (std::size_t i = 0; i < sourceBodies.size(); ++i) {
    bodyRemap[sourceBodies[i]] = createdBodies[i];
    const std::vector<std::uint32_t>& sourceFigures = bodyFigureIds(sourceBodies[i]);
    const std::vector<std::uint32_t>& clonedFigures = bodyFigureIds(createdBodies[i]);
    if (sourceFigures.size() != clonedFigures.size()) {
      continue;
    }
    for (std::size_t f = 0; f < sourceFigures.size(); ++f) {
      figureRemap[sourceFigures[f]] = clonedFigures[f];
    }
    if (const ScriptBinding* binding = findBinding(ScriptOwnerKind::Body, sourceBodies[i])) {
      ScriptBinding copy = *binding;
      copy.ownerId = createdBodies[i];
      upsertBinding(scripts_.bindings, copy);
    }
    for (std::size_t f = 0; f < sourceFigures.size(); ++f) {
      if (const ScriptBinding* binding = findBinding(ScriptOwnerKind::Figure, sourceFigures[f])) {
        ScriptBinding copy = *binding;
        copy.ownerId = clonedFigures[f];
        upsertBinding(scripts_.bindings, copy);
      }
    }
  }
  for (const JointRecord& joint : joints_) {
    const bool aCloned = joint.bodyA != 0 && bodyRemap.count(joint.bodyA);
    const bool bCloned = joint.bodyB != 0 && bodyRemap.count(joint.bodyB);
    if (!aCloned || !bCloned) {
      continue;
    }
    for (const JointRecord& original : joints_) {
      if (original.id == joint.id) {
        continue;
      }
      if (original.kind != joint.kind) {
        continue;
      }
      const bool aMatch = (original.bodyA == 0 && joint.bodyA == 0) ||
                          (bodyRemap.count(original.bodyA) && bodyRemap[original.bodyA] == joint.bodyA);
      const bool bMatch = (original.bodyB == 0 && joint.bodyB == 0) ||
                          (bodyRemap.count(original.bodyB) && bodyRemap[original.bodyB] == joint.bodyB);
      if (!aMatch || !bMatch) {
        continue;
      }
      if (const ScriptBinding* binding = findBinding(scriptOwnerKindFromJoint(original.kind), original.id)) {
        ScriptBinding copy = *binding;
        copy.ownerId = joint.id;
        upsertBinding(scripts_.bindings, copy);
      }
    }
  }
}

bool PhysicsWorld::prepareMergeScriptBindings(const std::vector<std::uint32_t>& bodyIds, std::uint32_t primaryId,
                                              std::string& error) {
  error.clear();
  std::uint32_t scriptId = 0;
  bool enabled = true;
  bool found = false;
  for (std::uint32_t id : bodyIds) {
    const ScriptBinding* binding = findBinding(ScriptOwnerKind::Body, id);
    if (!binding) {
      continue;
    }
    if (!found) {
      scriptId = binding->scriptId;
      enabled = binding->enabled;
      found = true;
      continue;
    }
    if (binding->scriptId != scriptId) {
      error = "Нельзя объединять тела с разными скриптами тела.";
      return false;
    }
  }
  (void)primaryId;
  (void)enabled;
  return true;
}

void PhysicsWorld::finishMergeScriptBindings(const std::vector<std::uint32_t>& bodyIds, std::uint32_t mergedId) {
  const ScriptBinding* keep = findBinding(ScriptOwnerKind::Body, mergedId);
  ScriptBinding chosen{};
  bool found = keep != nullptr;
  if (keep) {
    chosen = *keep;
  }
  for (std::uint32_t id : bodyIds) {
    if (id == mergedId) {
      continue;
    }
    if (const ScriptBinding* binding = findBinding(ScriptOwnerKind::Body, id)) {
      if (!found) {
        chosen = *binding;
        chosen.ownerId = mergedId;
        found = true;
      }
    }
  }
  pruneScriptBindings();
  if (found) {
    chosen.ownerKind = ScriptOwnerKind::Body;
    chosen.ownerId = mergedId;
    upsertBinding(scripts_.bindings, chosen);
  }
}

void PhysicsWorld::finishSplitScriptBindings(std::uint32_t sourceBodyId, const std::vector<std::uint32_t>& createdIds) {
  const ScriptBinding* source = findBinding(ScriptOwnerKind::Body, sourceBodyId);
  ScriptBinding inherited{};
  const bool has = source != nullptr;
  if (source) {
    inherited = *source;
  }
  pruneScriptBindings();
  if (!has) {
    return;
  }
  for (std::uint32_t id : createdIds) {
    inherited.ownerKind = ScriptOwnerKind::Body;
    inherited.ownerId = id;
    upsertBinding(scripts_.bindings, inherited);
  }
}

void PhysicsWorld::applyEmitterTemplateScripts(std::uint32_t bodyId) {
  const BodyStaticDesc* body = findStaticBody(bodyId);
  if (!body) {
    return;
  }
  const auto emitterIt = impl_->bodyEmitter.find(bodyId);
  if (emitterIt == impl_->bodyEmitter.end()) {
    return;
  }
  const auto recordIt = impl_->emitters.find(emitterIt->second);
  if (recordIt == impl_->emitters.end()) {
    return;
  }
  const EmitterTemplate& templ = recordIt->second.templ;
  std::string error;
  if (templ.bodyScriptId != 0) {
    bindScript(ScriptOwnerKind::Body, bodyId, templ.bodyScriptId, templ.bodyScriptEnabled, error);
  }
  const std::vector<std::uint32_t>& figures = bodyFigureIds(bodyId);
  if (!figures.empty() && templ.figureScriptId != 0) {
    bindScript(ScriptOwnerKind::Figure, figures.front(), templ.figureScriptId, templ.figureScriptEnabled, error);
  }
}

std::uint32_t PhysicsWorld::bodyGeneration(std::uint32_t id) const {
  const auto it = impl_->bodyGeneration.find(id);
  return it == impl_->bodyGeneration.end() ? 0 : it->second;
}

std::uint32_t PhysicsWorld::figureGeneration(std::uint32_t id) const {
  const auto it = impl_->figureGeneration.find(id);
  return it == impl_->figureGeneration.end() ? 0 : it->second;
}

std::uint32_t PhysicsWorld::jointGeneration(std::uint32_t id) const {
  const auto it = impl_->jointGeneration.find(id);
  return it == impl_->jointGeneration.end() ? 0 : it->second;
}

std::uint32_t PhysicsWorld::emitterGeneration(std::uint32_t id) const {
  const auto it = impl_->emitterGeneration.find(id);
  return it == impl_->emitterGeneration.end() ? 0 : it->second;
}

void PhysicsWorld::noteEntityCreated(ScriptOwnerKind kind, std::uint32_t id) {
  if (id == 0) {
    return;
  }
  const std::uint32_t generation = impl_->nextEntityGeneration++;
  if (impl_->nextEntityGeneration == 0) {
    impl_->nextEntityGeneration = 1;
  }
  if (kind == ScriptOwnerKind::Body) {
    impl_->bodyGeneration[id] = generation;
  } else if (kind == ScriptOwnerKind::Figure) {
    impl_->figureGeneration[id] = generation;
  } else if (kind == ScriptOwnerKind::Emitter) {
    impl_->emitterGeneration[id] = generation;
  } else if (scriptOwnerIsJoint(kind)) {
    impl_->jointGeneration[id] = generation;
  }
}

}  // namespace physim
