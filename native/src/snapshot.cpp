#include "physim/snapshot.hpp"

#include <algorithm>
#include <cstring>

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

std::vector<std::uint8_t> encodeStaticScene(std::uint32_t generation, const std::vector<BodyStaticDesc>& bodies) {
  std::vector<std::uint8_t> out;
  StaticHeader header{};
  header.generation = generation;
  header.bodyCount = static_cast<std::uint32_t>(bodies.size());
  appendBytes(out, &header, sizeof(header));

  for (const BodyStaticDesc& body : bodies) {
    const std::uint32_t id = body.id;
    const std::uint8_t shape = static_cast<std::uint8_t>(body.shape);
    const std::uint8_t kind = static_cast<std::uint8_t>(body.kind);
    const std::uint8_t heavy = body.heavy ? 1 : 0;
    const std::uint8_t vertexCount = static_cast<std::uint8_t>(body.vertices.size());
    appendBytes(out, &id, sizeof(id));
    appendBytes(out, &shape, sizeof(shape));
    appendBytes(out, &kind, sizeof(kind));
    appendBytes(out, &heavy, sizeof(heavy));
    appendBytes(out, &vertexCount, sizeof(vertexCount));
    appendBytes(out, &body.color.r, 1);
    appendBytes(out, &body.color.g, 1);
    appendBytes(out, &body.color.b, 1);
    const std::uint8_t pad = 0;
    appendBytes(out, &pad, 1);
    appendBytes(out, &body.radius, sizeof(float));
    appendBytes(out, &body.halfWidth, sizeof(float));
    appendBytes(out, &body.halfHeight, sizeof(float));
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
  }
  return out;
}

}  // namespace physim
