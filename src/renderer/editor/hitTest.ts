import { worldToBodyLocal } from '../coords';
import type { DynamicBody, Snapshot, StaticBody } from '../protocol';

export interface SceneLookup {
  staticBodies: StaticBody[];
  snapshot: Snapshot | null;
}

function pointInPolygon(x: number, y: number, vertices: Array<{ x: number; y: number }>): boolean {
  let inside = false;
  for (let i = 0, j = vertices.length - 1; i < vertices.length; j = i, i += 1) {
    const yi = vertices[i].y;
    const yj = vertices[j].y;
    const intersects = yi > y !== yj > y && x < ((vertices[j].x - vertices[i].x) * (y - yi)) / (yj - yi) + vertices[i].x;
    if (intersects) {
      inside = !inside;
    }
  }
  return inside;
}

export function bodyContainsPoint(desc: StaticBody, pose: DynamicBody, worldX: number, worldY: number): boolean {
  const local = worldToBodyLocal(pose.x, pose.y, pose.angle, worldX, worldY);
  if (desc.shape === 0) {
    return Math.hypot(local.x, local.y) <= desc.radius;
  }
  if (desc.vertices.length >= 3) {
    return pointInPolygon(local.x, local.y, desc.vertices);
  }
  return Math.abs(local.x) <= desc.halfWidth && Math.abs(local.y) <= desc.halfHeight;
}

export function pickBody(scene: SceneLookup, worldX: number, worldY: number): number | null {
  const snapshot = scene.snapshot;
  if (!snapshot) {
    return null;
  }
  const poses = new Map(snapshot.bodies.map((body) => [body.id, body]));
  for (let i = scene.staticBodies.length - 1; i >= 0; i -= 1) {
    const desc = scene.staticBodies[i];
    const pose = poses.get(desc.id);
    if (pose && bodyContainsPoint(desc, pose, worldX, worldY)) {
      return desc.id;
    }
  }
  return null;
}

export function findBody(scene: SceneLookup, id: number): { desc: StaticBody; pose: DynamicBody } | null {
  const desc = scene.staticBodies.find((body) => body.id === id);
  const pose = scene.snapshot?.bodies.find((body) => body.id === id);
  if (!desc || !pose) {
    return null;
  }
  return { desc, pose };
}
