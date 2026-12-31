#include "physim/demo_scene.hpp"

#include "collision_filter.hpp"

#include <box2d/box2d.h>
#include <box2d/math_functions.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

namespace physim {
namespace {

constexpr float kPi = 3.14159265358979323846f;

struct Rng {
  explicit Rng(std::uint32_t seed) : engine(seed) {}

  std::mt19937 engine;

  float uniform(float a, float b) {
    std::uniform_real_distribution<float> dist(a, b);
    return dist(engine);
  }

  int uniformInt(int a, int b) {
    std::uniform_int_distribution<int> dist(a, b);
    return dist(engine);
  }
};

ColorRgb hsv(float h, float s, float v) {
  h = std::fmod(h, 360.0f);
  if (h < 0.0f) {
    h += 360.0f;
  }
  const float c = v * s;
  const float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
  const float m = v - c;
  float r = 0, g = 0, b = 0;
  if (h < 60) {
    r = c;
    g = x;
  } else if (h < 120) {
    r = x;
    g = c;
  } else if (h < 180) {
    g = c;
    b = x;
  } else if (h < 240) {
    g = x;
    b = c;
  } else if (h < 300) {
    r = x;
    b = c;
  } else {
    r = c;
    b = x;
  }
  return ColorRgb{
      static_cast<std::uint8_t>(std::clamp((r + m) * 255.0f, 0.0f, 255.0f)),
      static_cast<std::uint8_t>(std::clamp((g + m) * 255.0f, 0.0f, 255.0f)),
      static_cast<std::uint8_t>(std::clamp((b + m) * 255.0f, 0.0f, 255.0f)),
  };
}

b2BodyId createStaticBox(b2WorldId world, float cx, float cy, float hx, float hy, float angle, ColorRgb color,
                         std::uint32_t id, std::vector<BodyStaticDesc>& out) {
  b2BodyDef bodyDef = b2DefaultBodyDef();
  bodyDef.type = b2_staticBody;
  bodyDef.position = {cx, cy};
  bodyDef.rotation = b2MakeRot(angle);
  const b2BodyId bodyId = b2CreateBody(world, &bodyDef);

  b2ShapeDef shapeDef = b2DefaultShapeDef();
  shapeDef.material.friction = 0.7f;
  shapeDef.material.restitution = 0.05f;
  fillCollisionFilter(shapeDef, kDefaultCollisionLayers);
  const b2Polygon box = b2MakeBox(hx, hy);
  b2CreatePolygonShape(bodyId, &shapeDef, &box);

  BodyStaticDesc desc;
  desc.id = id;
  desc.shape = ShapeKind::Box;
  desc.kind = BodyKind::Static;
  desc.color = color;
  desc.halfWidth = hx;
  desc.halfHeight = hy;
  desc.vertices = {{-hx, -hy}, {hx, -hy}, {hx, hy}, {-hx, hy}};
  out.push_back(desc);
  b2Body_SetUserData(bodyId, reinterpret_cast<void*>(static_cast<uintptr_t>(id)));
  return bodyId;
}

void rememberBody(DemoSceneResult& result, b2BodyId bodyId) {
  result.bodyIds.push_back(bodyId);
}

}  // namespace

DemoSceneResult buildDemoScene(b2WorldId worldId, std::uint32_t seed) {
  DemoSceneResult result;
  result.bounds = {-13.5f, -1.6f, 13.5f, 15.0f};

  const ColorRgb ground{72, 78, 92};
  const ColorRgb wall{86, 92, 108};
  const ColorRgb ramp{110, 96, 74};

  std::uint32_t nextId = 1;
  rememberBody(result, createStaticBox(worldId, 0.0f, -0.6f, 13.0f, 0.6f, 0.0f, ground, nextId++, result.bodies));
  rememberBody(result, createStaticBox(worldId, -13.0f, 7.0f, 0.5f, 8.0f, 0.0f, wall, nextId++, result.bodies));
  rememberBody(result, createStaticBox(worldId, 13.0f, 7.0f, 0.5f, 8.0f, 0.0f, wall, nextId++, result.bodies));
  rememberBody(result, createStaticBox(worldId, -7.4f, 1.55f, 3.4f, 0.22f, 0.38f, ramp, nextId++, result.bodies));
  rememberBody(result, createStaticBox(worldId, 7.4f, 1.55f, 3.4f, 0.22f, -0.38f, ramp, nextId++, result.bodies));
  rememberBody(result, createStaticBox(worldId, 0.0f, 3.15f, 2.4f, 0.18f, 0.0f, ramp, nextId++, result.bodies));
  rememberBody(result, createStaticBox(worldId, -3.6f, 4.55f, 1.8f, 0.16f, -0.28f, ramp, nextId++, result.bodies));
  rememberBody(result, createStaticBox(worldId, 3.8f, 4.70f, 1.7f, 0.16f, 0.32f, ramp, nextId++, result.bodies));

  Rng rng(seed == 0 ? kDemoSeed : seed);

  struct Spec {
    ShapeKind shape = ShapeKind::Circle;
    bool heavy = false;
    float radius = 0.2f;
    float halfWidth = 0.2f;
    float halfHeight = 0.2f;
    std::vector<Vec2> localVerts;
    float density = 1.0f;
    float friction = 0.4f;
    float restitution = 0.1f;
    ColorRgb color{};
    float placeRadius = 0.25f;
  };

  std::vector<Spec> specs;
  specs.reserve(kDemoDynamicCount);

  auto makeCircle = [&](bool heavy) {
    Spec spec;
    spec.shape = ShapeKind::Circle;
    spec.heavy = heavy;
    spec.radius = heavy ? rng.uniform(0.72f, 0.92f) : rng.uniform(0.13f, 0.28f);
    spec.density = heavy ? rng.uniform(6.5f, 9.0f) : rng.uniform(0.45f, 2.1f);
    spec.friction = rng.uniform(0.08f, 0.72f);
    spec.restitution = heavy ? rng.uniform(0.02f, 0.12f) : rng.uniform(0.0f, 0.42f);
    spec.color = heavy ? ColorRgb{236, 196, 64} : hsv(rng.uniform(0.0f, 360.0f), 0.62f, 0.92f);
    spec.placeRadius = spec.radius;
    specs.push_back(spec);
  };

  auto makeBox = [&](bool heavy) {
    Spec spec;
    spec.shape = ShapeKind::Box;
    spec.heavy = heavy;
    spec.halfWidth = heavy ? rng.uniform(0.70f, 0.95f) : rng.uniform(0.12f, 0.30f);
    spec.halfHeight = heavy ? rng.uniform(0.55f, 0.85f) : rng.uniform(0.12f, 0.28f);
    spec.density = heavy ? rng.uniform(7.0f, 10.0f) : rng.uniform(0.5f, 2.3f);
    spec.friction = rng.uniform(0.10f, 0.75f);
    spec.restitution = heavy ? rng.uniform(0.02f, 0.10f) : rng.uniform(0.0f, 0.38f);
    spec.color = heavy ? ColorRgb{214, 86, 72} : hsv(rng.uniform(0.0f, 360.0f), 0.55f, 0.88f);
    spec.localVerts = {{-spec.halfWidth, -spec.halfHeight},
                       {spec.halfWidth, -spec.halfHeight},
                       {spec.halfWidth, spec.halfHeight},
                       {-spec.halfWidth, spec.halfHeight}};
    spec.placeRadius = std::sqrt(spec.halfWidth * spec.halfWidth + spec.halfHeight * spec.halfHeight);
    specs.push_back(spec);
  };

  auto makePolygon = [&]() {
    Spec spec;
    spec.shape = ShapeKind::Polygon;
    const int count = rng.uniformInt(3, 6);
    const float base = rng.uniform(0.15f, 0.27f);
    std::vector<b2Vec2> points;
    points.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
      const float a = (static_cast<float>(i) / static_cast<float>(count)) * 2.0f * kPi + rng.uniform(-0.18f, 0.18f);
      const float r = base * rng.uniform(0.78f, 1.12f);
      points.push_back({r * std::cos(a), r * std::sin(a)});
    }
    const b2Hull hull = b2ComputeHull(points.data(), count);
    const b2Polygon poly = b2MakePolygon(&hull, 0.0f);
    spec.localVerts.reserve(static_cast<std::size_t>(poly.count));
    for (int i = 0; i < poly.count; ++i) {
      spec.localVerts.push_back({poly.vertices[i].x, poly.vertices[i].y});
    }
    spec.density = rng.uniform(0.5f, 2.2f);
    spec.friction = rng.uniform(0.12f, 0.70f);
    spec.restitution = rng.uniform(0.0f, 0.35f);
    spec.color = hsv(rng.uniform(0.0f, 360.0f), 0.58f, 0.90f);
    spec.placeRadius = 0.0f;
    for (const Vec2& v : spec.localVerts) {
      spec.placeRadius = std::max(spec.placeRadius, std::sqrt(v.x * v.x + v.y * v.y));
    }
    specs.push_back(spec);
  };

  for (int i = 0; i < 4; ++i) {
    makeCircle(true);
  }
  for (int i = 0; i < 4; ++i) {
    makeBox(true);
  }
  for (int i = 0; i < kDemoCircleCount - 4; ++i) {
    makeCircle(false);
  }
  for (int i = 0; i < kDemoBoxCount - 4; ++i) {
    makeBox(false);
  }
  for (int i = 0; i < kDemoPolygonCount; ++i) {
    makePolygon();
  }

  struct Placed {
    float x;
    float y;
    float r;
  };
  std::vector<Placed> placed;
  placed.reserve(specs.size());

  auto overlaps = [&](float x, float y, float r) {
    for (const Placed& p : placed) {
      const float dx = x - p.x;
      const float dy = y - p.y;
      const float minDist = r + p.r + 0.03f;
      if (dx * dx + dy * dy < minDist * minDist) {
        return true;
      }
    }
    return false;
  };

  // Heavies sit in a sparse top band so they stay easy to grab after the pile forms.
  const float heavyXs[8] = {-7.0f, -5.0f, -3.0f, -1.0f, 1.0f, 3.0f, 5.0f, 7.0f};
  for (int i = 0; i < 8; ++i) {
    Spec& spec = specs[static_cast<std::size_t>(i)];
    const float x = heavyXs[i];
    const float y = 12.6f + rng.uniform(-0.08f, 0.08f);
    placed.push_back({x, y, spec.placeRadius});

    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = b2_dynamicBody;
    bodyDef.position = {x, y};
    bodyDef.rotation = b2MakeRot(rng.uniform(0.0f, 2.0f * kPi));
    bodyDef.linearDamping = 0.02f;
    bodyDef.angularDamping = 0.04f;
    const b2BodyId bodyId = b2CreateBody(worldId, &bodyDef);

    b2ShapeDef shapeDef = b2DefaultShapeDef();
    shapeDef.density = spec.density;
    shapeDef.material.friction = spec.friction;
    shapeDef.material.restitution = spec.restitution;
    fillCollisionFilter(shapeDef, kDefaultCollisionLayers);
    if (spec.shape == ShapeKind::Circle) {
      b2Circle circle{{0.0f, 0.0f}, spec.radius};
      b2CreateCircleShape(bodyId, &shapeDef, &circle);
    } else {
      const b2Polygon box = b2MakeBox(spec.halfWidth, spec.halfHeight);
      b2CreatePolygonShape(bodyId, &shapeDef, &box);
    }

    BodyStaticDesc desc;
    desc.id = nextId++;
    desc.shape = spec.shape;
    desc.kind = BodyKind::Dynamic;
    desc.heavy = true;
    desc.color = spec.color;
    desc.radius = spec.radius;
    desc.halfWidth = spec.halfWidth;
    desc.halfHeight = spec.halfHeight;
    desc.vertices = spec.localVerts;
    result.bodies.push_back(desc);
    result.bodyIds.push_back(bodyId);
    b2Body_SetUserData(bodyId, reinterpret_cast<void*>(static_cast<uintptr_t>(desc.id)));
  }

  const float minX = -8.4f;
  const float maxX = 8.4f;
  const float minY = 5.4f;
  const float maxY = 11.5f;

  for (std::size_t i = 8; i < specs.size(); ++i) {
    Spec& spec = specs[i];
    float x = 0.0f;
    float y = 0.0f;
    bool found = false;
    for (int attempt = 0; attempt < 80; ++attempt) {
      x = rng.uniform(minX + spec.placeRadius, maxX - spec.placeRadius);
      y = rng.uniform(minY + spec.placeRadius, maxY - spec.placeRadius);
      if (!overlaps(x, y, spec.placeRadius)) {
        found = true;
        break;
      }
    }
    if (!found) {
      // Deterministic fallback grid if rejection sampling fails for a large radius.
      const int index = static_cast<int>(i - 8);
      const int cols = 22;
      const int col = index % cols;
      const int row = index / cols;
      x = minX + 0.4f + static_cast<float>(col) * 0.76f;
      y = minY + 0.3f + static_cast<float>(row) * 0.42f;
    }
    placed.push_back({x, y, spec.placeRadius});

    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = b2_dynamicBody;
    bodyDef.position = {x, y};
    bodyDef.rotation = b2MakeRot(rng.uniform(0.0f, 2.0f * kPi));
    const b2BodyId bodyId = b2CreateBody(worldId, &bodyDef);

    b2ShapeDef shapeDef = b2DefaultShapeDef();
    shapeDef.density = spec.density;
    shapeDef.material.friction = spec.friction;
    shapeDef.material.restitution = spec.restitution;
    fillCollisionFilter(shapeDef, kDefaultCollisionLayers);

    if (spec.shape == ShapeKind::Circle) {
      b2Circle circle{{0.0f, 0.0f}, spec.radius};
      b2CreateCircleShape(bodyId, &shapeDef, &circle);
    } else if (spec.shape == ShapeKind::Box) {
      const b2Polygon box = b2MakeBox(spec.halfWidth, spec.halfHeight);
      b2CreatePolygonShape(bodyId, &shapeDef, &box);
    } else {
      std::vector<b2Vec2> pts;
      pts.reserve(spec.localVerts.size());
      for (const Vec2& v : spec.localVerts) {
        pts.push_back({v.x, v.y});
      }
      const b2Hull hull = b2ComputeHull(pts.data(), static_cast<int>(pts.size()));
      const b2Polygon poly = b2MakePolygon(&hull, 0.0f);
      b2CreatePolygonShape(bodyId, &shapeDef, &poly);
    }

    BodyStaticDesc desc;
    desc.id = nextId++;
    desc.shape = spec.shape;
    desc.kind = BodyKind::Dynamic;
    desc.heavy = false;
    desc.color = spec.color;
    desc.radius = spec.radius;
    desc.halfWidth = spec.halfWidth;
    desc.halfHeight = spec.halfHeight;
    desc.vertices = spec.localVerts;
    result.bodies.push_back(desc);
    result.bodyIds.push_back(bodyId);
    b2Body_SetUserData(bodyId, reinterpret_cast<void*>(static_cast<uintptr_t>(desc.id)));
  }

  return result;
}

}  // namespace physim
