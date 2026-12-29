import { worldToBodyLocal } from '../coords';
import type { DynamicBody, Snapshot, StaticBody, StaticJoint } from '../protocol';
import { jointWorldPose } from './jointPose';

export interface SceneLookup {
  staticBodies: StaticBody[];
  staticJoints?: StaticJoint[];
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

function distanceToSegment(px: number, py: number, ax: number, ay: number, bx: number, by: number): number {
  const dx = bx - ax;
  const dy = by - ay;
  const lengthSq = dx * dx + dy * dy;
  if (lengthSq < 1e-10) {
    return Math.hypot(px - ax, py - ay);
  }
  const t = Math.max(0, Math.min(1, ((px - ax) * dx + (py - ay) * dy) / lengthSq));
  return Math.hypot(px - (ax + dx * t), py - (ay + dy * t));
}

export function pickJoint(scene: SceneLookup, worldX: number, worldY: number, pixelsPerMeter: number): number | null {
  const snapshot = scene.snapshot;
  const joints = scene.staticJoints ?? [];
  if (!snapshot || joints.length === 0) {
    return null;
  }
  const radius = Math.max(0.12, 12 / Math.max(pixelsPerMeter, 1));
  for (let i = joints.length - 1; i >= 0; i -= 1) {
    const joint = joints[i];
    const pose = jointWorldPose(joint, snapshot);
    if (!pose) {
      continue;
    }
    const marker = Math.hypot(worldX - (pose.ax + pose.bx) * 0.5, worldY - (pose.ay + pose.by) * 0.5);
    if (marker <= radius || Math.hypot(worldX - pose.ax, worldY - pose.ay) <= radius || Math.hypot(worldX - pose.bx, worldY - pose.by) <= radius) {
      return joint.id;
    }
    if (joint.kind === 2 || joint.kind === 3 || joint.kind === 4) {
      if (distanceToSegment(worldX, worldY, pose.ax, pose.ay, pose.bx, pose.by) <= radius * 0.7) {
        return joint.id;
      }
    }
  }
  return null;
}

export function findJoint(scene: SceneLookup, id: number): StaticJoint | null {
  return scene.staticJoints?.find((joint) => joint.id === id) ?? null;
}

export function findBody(scene: SceneLookup, id: number): { desc: StaticBody; pose: DynamicBody } | null {
  const desc = scene.staticBodies.find((body) => body.id === id);
  const pose = scene.snapshot?.bodies.find((body) => body.id === id);
  if (!desc || !pose) {
    return null;
  }
  return { desc, pose };
}
