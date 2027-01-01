#pragma once

#include "physim/joint.hpp"
#include "physim/script_types.hpp"
#include "physim/types.hpp"

#include <cstdint>
#include <vector>

namespace physim {

struct SceneBodyRecord {
  BodyStaticDesc desc{};
  float x = 0.0f;
  float y = 0.0f;
  float angle = 0.0f;
  float vx = 0.0f;
  float vy = 0.0f;
  float omega = 0.0f;
  float density = 1.0f;
  float friction = 0.4f;
  float restitution = 0.1f;
  float mass = 0.0f;
  float inertia = 0.0f;
  float linearDamping = 0.0f;
  float angularDamping = 0.0f;
  bool awake = true;
  bool polygonWorldVertices = false;
  BodyLifetime lifetime{};
  std::uint32_t emitterId = 0;
  std::vector<FigureStaticDesc> figures;
};

struct SceneCapture {
  SceneBounds bounds{};
  SceneWalls walls{};
  SimulationParams params{};
  std::vector<SceneBodyRecord> bodies;
  std::vector<JointRecord> joints;
  std::vector<EmitterRecord> emitters;
  ScriptCatalog scripts;
};

}  // namespace physim
