#include "physim/snapshot.hpp"

#include "physim/joint.hpp"

#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace physim {
namespace {

void appendBytes(std::vector<std::uint8_t>& out, const void* data, std::size_t size) {
  const auto* bytes = static_cast<const std::uint8_t*>(data);
  out.insert(out.end(), bytes, bytes + size);
}

}  // namespace

std::vector<std::uint8_t> encodeSnapshot(const Snapshot& snapshot) {
  std::vector<std::uint8_t> out;
  out.reserve(sizeof(SnapshotHeader) + snapshot.bodies.size() * sizeof(SnapshotBody));
  appendBytes(out, &snapshot.header, sizeof(SnapshotHeader));
  if (!snapshot.bodies.empty()) {
    appendBytes(out, snapshot.bodies.data(), snapshot.bodies.size() * sizeof(SnapshotBody));
  }
  return out;
}

std::vector<std::uint8_t> encodeStaticScene(
    std::uint32_t generation,
    const std::vector<FigureStaticDesc>& figures,
    const std::vector<BodyStaticDesc>& bodies,
    const std::vector<JointRecord>& joints,
    const std::vector<EmitterRecord>& emitters) {
  std::vector<std::uint8_t> out;
  StaticHeader header{};
  header.generation = generation;
  header.bodyCount = static_cast<std::uint32_t>(figures.size());
  appendBytes(out, &header, sizeof(header));
  const std::uint32_t bodyCount = static_cast<std::uint32_t>(bodies.size());
  appendBytes(out, &bodyCount, sizeof(bodyCount));
  for (const BodyStaticDesc& body : bodies) {
    appendBytes(out, &body.id, sizeof(body.id));
    const std::uint8_t kind = static_cast<std::uint8_t>(body.kind);
    const std::uint8_t heavy = body.heavy ? 1 : 0;
    const std::uint8_t limitRotation = body.limitRotation ? 1 : 0;
    appendBytes(out, &kind, 1);
    appendBytes(out, &heavy, 1);
    appendBytes(out, &limitRotation, 1);
  }

  std::unordered_map<std::uint32_t, const BodyStaticDesc*> owners;
  owners.reserve(bodies.size());
  for (const BodyStaticDesc& item : bodies) {
    owners[item.id] = &item;
  }
  for (const FigureStaticDesc& body : figures) {
    const std::uint32_t id = body.id;
    const std::uint32_t bodyId = body.bodyId;
    const std::uint8_t shape = static_cast<std::uint8_t>(body.shape);
    const auto ownerIt = owners.find(body.bodyId);
    const BodyStaticDesc* owner = ownerIt == owners.end() ? nullptr : ownerIt->second;
    const std::uint8_t kind = owner ? static_cast<std::uint8_t>(owner->kind) : 0;
    const std::uint8_t heavy = owner && owner->heavy ? 1 : 0;
    const std::uint8_t vertexCount = static_cast<std::uint8_t>(body.vertices.size());
    appendBytes(out, &id, sizeof(id));
    appendBytes(out, &bodyId, sizeof(bodyId));
    appendBytes(out, &shape, sizeof(shape));
    appendBytes(out, &kind, sizeof(kind));
    appendBytes(out, &heavy, sizeof(heavy));
    appendBytes(out, &vertexCount, sizeof(vertexCount));
    appendBytes(out, &body.color.r, 1);
    appendBytes(out, &body.color.g, 1);
    appendBytes(out, &body.color.b, 1);
    const std::uint8_t pad = body.limitRotation ? 1 : 0;
    appendBytes(out, &pad, 1);
    appendBytes(out, &body.radius, sizeof(float));
    appendBytes(out, &body.halfWidth, sizeof(float));
    appendBytes(out, &body.halfHeight, sizeof(float));
    appendBytes(out, &body.localX, sizeof(float));
    appendBytes(out, &body.localY, sizeof(float));
    appendBytes(out, &body.localAngle, sizeof(float));
    for (const Vec2& v : body.vertices) {
      appendBytes(out, &v.x, sizeof(float));
      appendBytes(out, &v.y, sizeof(float));
    }
    const std::uint8_t showBorder = body.showBorder ? 1 : 0;
    appendBytes(out, &showBorder, 1);
    const std::uint16_t textLen = static_cast<std::uint16_t>(std::min<std::size_t>(body.text.size(), 512));
    appendBytes(out, &textLen, sizeof(textLen));
    if (textLen > 0) {
      appendBytes(out, body.text.data(), textLen);
    }
    appendBytes(out, &body.density, sizeof(float));
    appendBytes(out, &body.friction, sizeof(float));
    appendBytes(out, &body.restitution, sizeof(float));
    appendBytes(out, &body.collisionLayers, sizeof(body.collisionLayers));
    const std::uint8_t sensor = body.sensor ? 1 : 0;
    const std::uint8_t contactEvents = body.contactEvents ? 1 : 0;
    appendBytes(out, &sensor, 1);
    appendBytes(out, &contactEvents, 1);
  }

  const std::uint32_t jointCount = static_cast<std::uint32_t>(joints.size());
  appendBytes(out, &jointCount, sizeof(jointCount));
  for (const JointRecord& joint : joints) {
    const std::uint32_t id = joint.id;
    const std::uint8_t kind = static_cast<std::uint8_t>(joint.kind);
    std::uint8_t flags = 0;
    if (joint.collideConnected) {
      flags |= 1u;
    }
    if (joint.enableLimit) {
      flags |= 2u;
    }
    if (joint.enableMotor) {
      flags |= 4u;
    }
    if (joint.enableSpring) {
      flags |= 8u;
    }
    if (joint.brake) {
      flags |= 16u;
    }
    if (joint.rigidSync) {
      flags |= 32u;
    }
    appendBytes(out, &id, sizeof(id));
    appendBytes(out, &kind, 1);
    appendBytes(out, &flags, 1);
    const std::uint16_t pad = 0;
    appendBytes(out, &pad, sizeof(pad));
    appendBytes(out, &joint.bodyA, sizeof(joint.bodyA));
    appendBytes(out, &joint.bodyB, sizeof(joint.bodyB));
    appendBytes(out, &joint.figureA, sizeof(joint.figureA));
    appendBytes(out, &joint.figureB, sizeof(joint.figureB));
    appendBytes(out, &joint.localAnchorA.x, sizeof(float));
    appendBytes(out, &joint.localAnchorA.y, sizeof(float));
    appendBytes(out, &joint.localAnchorB.x, sizeof(float));
    appendBytes(out, &joint.localAnchorB.y, sizeof(float));
    appendBytes(out, &joint.localAngleA, sizeof(float));
    appendBytes(out, &joint.localAngleB, sizeof(float));
    appendBytes(out, &joint.restLength, sizeof(float));
    appendBytes(out, &joint.lowerLimit, sizeof(float));
    appendBytes(out, &joint.upperLimit, sizeof(float));
    appendBytes(out, &joint.motorSpeed, sizeof(float));
    appendBytes(out, &joint.maxMotorForce, sizeof(float));
    appendBytes(out, &joint.hertz, sizeof(float));
    appendBytes(out, &joint.dampingRatio, sizeof(float));
    appendBytes(out, &joint.linearHertz, sizeof(float));
    appendBytes(out, &joint.linearDampingRatio, sizeof(float));
    appendBytes(out, &joint.angularHertz, sizeof(float));
    appendBytes(out, &joint.angularDampingRatio, sizeof(float));
    appendBytes(out, &joint.target, sizeof(float));
    appendBytes(out, &joint.lowerSpringForce, sizeof(float));
    appendBytes(out, &joint.upperSpringForce, sizeof(float));
    appendBytes(out, &joint.color.r, 1);
    appendBytes(out, &joint.color.g, 1);
    appendBytes(out, &joint.color.b, 1);
    const std::uint8_t colorPad = 0;
    appendBytes(out, &colorPad, 1);
    appendBytes(out, &joint.displayWidth, sizeof(float));
  }

  const std::uint32_t emitterCount = static_cast<std::uint32_t>(emitters.size());
  appendBytes(out, &emitterCount, sizeof(emitterCount));
  for (const EmitterRecord& emitter : emitters) {
    appendBytes(out, &emitter.id, sizeof(emitter.id));
    appendBytes(out, &emitter.x, sizeof(float));
    appendBytes(out, &emitter.y, sizeof(float));
    appendBytes(out, &emitter.angle, sizeof(float));
    const std::uint8_t enabled = emitter.enabled ? 1 : 0;
    appendBytes(out, &enabled, 1);
    appendBytes(out, &emitter.rate, sizeof(float));
    const std::int32_t burst = emitter.burst;
    appendBytes(out, &burst, sizeof(burst));
    appendBytes(out, &emitter.speed, sizeof(float));
    appendBytes(out, &emitter.omega, sizeof(float));
    const std::uint8_t ttlEnabled = emitter.ttlEnabled ? 1 : 0;
    appendBytes(out, &ttlEnabled, 1);
    appendBytes(out, &emitter.ttlSeconds, sizeof(float));
    const std::int32_t maxAlive = emitter.maxAlive;
    appendBytes(out, &maxAlive, sizeof(maxAlive));
    appendBytes(out, &emitter.emitIntervalRemaining, sizeof(float));
    const std::uint8_t shape = static_cast<std::uint8_t>(emitter.templ.shape);
    const std::uint8_t kind = static_cast<std::uint8_t>(emitter.templ.kind);
    appendBytes(out, &shape, 1);
    appendBytes(out, &kind, 1);
    appendBytes(out, &emitter.templ.color.r, 1);
    appendBytes(out, &emitter.templ.color.g, 1);
    appendBytes(out, &emitter.templ.color.b, 1);
    appendBytes(out, &emitter.templ.radius, sizeof(float));
    appendBytes(out, &emitter.templ.halfWidth, sizeof(float));
    appendBytes(out, &emitter.templ.halfHeight, sizeof(float));
    const std::uint8_t vertexCount = static_cast<std::uint8_t>(std::min<std::size_t>(emitter.templ.vertices.size(), 128));
    appendBytes(out, &vertexCount, 1);
    for (std::uint8_t v = 0; v < vertexCount; ++v) {
      appendBytes(out, &emitter.templ.vertices[v].x, sizeof(float));
      appendBytes(out, &emitter.templ.vertices[v].y, sizeof(float));
    }
    appendBytes(out, &emitter.templ.density, sizeof(float));
    appendBytes(out, &emitter.templ.friction, sizeof(float));
    appendBytes(out, &emitter.templ.restitution, sizeof(float));
    const std::uint8_t limitRotation = emitter.templ.limitRotation ? 1 : 0;
    appendBytes(out, &limitRotation, 1);
    appendBytes(out, &emitter.templ.collisionLayers, sizeof(emitter.templ.collisionLayers));
    const std::uint8_t sensor = emitter.templ.sensor ? 1 : 0;
    const std::uint8_t contactEvents = emitter.templ.contactEvents ? 1 : 0;
    appendBytes(out, &sensor, 1);
    appendBytes(out, &contactEvents, 1);
    const std::uint8_t showBorder = emitter.templ.showBorder ? 1 : 0;
    appendBytes(out, &showBorder, 1);
    const std::uint16_t textLen = static_cast<std::uint16_t>(std::min<std::size_t>(emitter.templ.text.size(), 65535));
    appendBytes(out, &textLen, sizeof(textLen));
    if (textLen > 0) {
      appendBytes(out, emitter.templ.text.data(), textLen);
    }
    appendBytes(out, &emitter.templ.bodyScriptId, sizeof(emitter.templ.bodyScriptId));
    const std::uint8_t bodyScriptEnabled = emitter.templ.bodyScriptEnabled ? 1 : 0;
    appendBytes(out, &bodyScriptEnabled, 1);
    appendBytes(out, &emitter.templ.figureScriptId, sizeof(emitter.templ.figureScriptId));
    const std::uint8_t figureScriptEnabled = emitter.templ.figureScriptEnabled ? 1 : 0;
    appendBytes(out, &figureScriptEnabled, 1);
  }
  return out;
}

}  // namespace physim
