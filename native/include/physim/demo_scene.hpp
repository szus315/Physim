#pragma once

#include "physim/types.hpp"

#include <vector>

#include <box2d/box2d.h>

namespace physim {

struct DemoSceneResult {
  std::vector<BodyStaticDesc> bodies;
  std::vector<b2BodyId> bodyIds;
  SceneBounds bounds;
};

DemoSceneResult buildDemoScene(b2WorldId worldId, std::uint32_t seed = kDemoSeed);

}  // namespace physim
