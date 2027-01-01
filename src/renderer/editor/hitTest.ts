import { worldToBodyLocal } from '../coords';
import type { DynamicBody, Snapshot, StaticBody, StaticEmitter, StaticJoint } from '../protocol';
import { buildBodyPoseIndex, jointWorldPose, sampleBeltContour, springCoilCount, type BodyPoseIndex } from './jointPose';

export interface SceneLookup {
  staticBodies: StaticBody[];
  staticJoints?: StaticJoint[];
  staticEmitters?: StaticEmitter[];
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
  const bodyLocal = worldToBodyLocal(pose.x, pose.y, pose.angle, worldX, worldY);
  const localAngle = desc.localAngle ?? 0;
  const shifted = worldToBodyLocal(desc.localX ?? 0, desc.localY ?? 0, localAngle, bodyLocal.x, bodyLocal.y);
  const local = shifted;
  if (desc.shape === 0) {
    return Math.hypot(local.x, local.y) <= desc.radius;
  }
  if (desc.vertices.length >= 3) {
    return pointInPolygon(local.x, local.y, desc.vertices);
  }
  return Math.abs(local.x) <= desc.halfWidth && Math.abs(local.y) <= desc.halfHeight;
}

export function pickBodies(scene: SceneLookup, worldX: number, worldY: number): number[] {
  const snapshot = scene.snapshot;
  if (!snapshot) {
    return [];
  }
  const poses = buildBodyPoseIndex(snapshot);
  const hits: number[] = [];
  for (let i = scene.staticBodies.length - 1; i >= 0; i -= 1) {
    const desc = scene.staticBodies[i];
    const pose = poses.get(desc.bodyId ?? desc.id);
    const owner = desc.bodyId ?? desc.id;
    if (pose && bodyContainsPoint(desc, pose, worldX, worldY) && !hits.includes(owner)) {
      hits.push(owner);
    }
  }
  return hits;
}

export function pickBody(scene: SceneLookup, worldX: number, worldY: number): number | null {
  return pickBodies(scene, worldX, worldY)[0] ?? null;
}

export function pickEmitter(scene: SceneLookup, worldX: number, worldY: number, pixelsPerMeter: number): number | null {
  const emitters = scene.staticEmitters ?? [];
  const radius = 12 / Math.max(pixelsPerMeter, 1);
  for (let i = emitters.length - 1; i >= 0; i -= 1) {
    const emitter = emitters[i];
    if (Math.hypot(emitter.x - worldX, emitter.y - worldY) <= radius) {
      return emitter.id;
    }
  }
  return null;
}

export function pickFigure(scene: SceneLookup, worldX: number, worldY: number): { bodyId: number; figureId: number } | null {
  const snapshot = scene.snapshot;
  if (!snapshot) {
    return null;
  }
  const poses = buildBodyPoseIndex(snapshot);
  for (let i = scene.staticBodies.length - 1; i >= 0; i -= 1) {
    const desc = scene.staticBodies[i];
    const owner = desc.bodyId ?? desc.id;
    const pose = poses.get(owner);
    if (pose && bodyContainsPoint(desc, pose, worldX, worldY)) {
      return { bodyId: owner, figureId: desc.id };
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

function jointHitRadius(pixelsPerMeter: number): number {
  return 8 / Math.max(pixelsPerMeter, 1);
}

function springHit(
  worldX: number,
  worldY: number,
  ax: number,
  ay: number,
  bx: number,
  by: number,
  restLength: number,
  radius: number,
): boolean {
  const dx = bx - ax;
  const dy = by - ay;
  const length = Math.hypot(dx, dy);
  if (!(length > 1e-6)) {
    return Math.hypot(worldX - ax, worldY - ay) <= radius;
  }
  const nx = -dy / length;
  const ny = dx / length;
  const coils = springCoilCount(restLength);
  const amp = Math.min(0.12, Math.max(0.05, restLength * 0.08));
  const lead = Math.min(0.12, length * 0.12);
  const ux = dx / length;
  const uy = dy / length;
  let prevX = ax;
  let prevY = ay;
  const firstX = ax + ux * lead;
  const firstY = ay + uy * lead;
  if (distanceToSegment(worldX, worldY, prevX, prevY, firstX, firstY) <= radius) {
    return true;
  }
  prevX = firstX;
  prevY = firstY;
  for (let i = 1; i <= coils; i += 1) {
    const t = lead / length + ((length - 2 * lead) / length) * (i / (coils + 1));
    const offset = (i % 2 === 0 ? 1 : -1) * amp;
    const x = ax + dx * t + nx * offset;
    const y = ay + dy * t + ny * offset;
    if (distanceToSegment(worldX, worldY, prevX, prevY, x, y) <= radius) {
      return true;
    }
    prevX = x;
    prevY = y;
  }
  const endLeadX = bx - ux * lead;
  const endLeadY = by - uy * lead;
  if (distanceToSegment(worldX, worldY, prevX, prevY, endLeadX, endLeadY) <= radius) {
    return true;
  }
  return distanceToSegment(worldX, worldY, endLeadX, endLeadY, bx, by) <= radius;
}

export function springAnchorHitRadius(pixelsPerMeter: number): number {
  return 10 / Math.max(pixelsPerMeter, 1);
}

export function pickSpringAnchor(
  joint: StaticJoint,
  pose: { ax: number; ay: number; bx: number; by: number },
  worldX: number,
  worldY: number,
  pixelsPerMeter: number,
): 'A' | 'B' | null {
  if (joint.kind !== 2) {
    return null;
  }
  const radius = springAnchorHitRadius(pixelsPerMeter);
  const distA = Math.hypot(worldX - pose.ax, worldY - pose.ay);
  const distB = Math.hypot(worldX - pose.bx, worldY - pose.by);
  if (distA <= radius && distA <= distB) {
    return 'A';
  }
  if (distB <= radius) {
    return 'B';
  }
  return null;
}

export function pickJoint(
  scene: SceneLookup,
  worldX: number,
  worldY: number,
  pixelsPerMeter: number,
  poseIndex?: BodyPoseIndex,
): number | null {
  const snapshot = scene.snapshot;
  const joints = scene.staticJoints ?? [];
  if (!snapshot || joints.length === 0) {
    return null;
  }
  const index = poseIndex ?? buildBodyPoseIndex(snapshot);
  const radius = jointHitRadius(pixelsPerMeter);
  for (let i = joints.length - 1; i >= 0; i -= 1) {
    const joint = joints[i];
    const pose = jointWorldPose(joint, snapshot, index);
    if (!pose) {
      continue;
    }
    if (Math.hypot(worldX - pose.ax, worldY - pose.ay) <= radius || Math.hypot(worldX - pose.bx, worldY - pose.by) <= radius) {
      return joint.id;
    }
    if (joint.kind === 0 || joint.kind === 1 || joint.kind === 5) {
      const mx = (pose.ax + pose.bx) * 0.5;
      const my = (pose.ay + pose.by) * 0.5;
      if (Math.hypot(worldX - mx, worldY - my) <= radius * 1.15) {
        return joint.id;
      }
    }
    if (joint.kind === 5 && distanceToSegment(worldX, worldY, pose.ax, pose.ay, pose.bx, pose.by) <= radius) {
      return joint.id;
    }
    if (joint.kind === 6) {
      const descA = scene.staticBodies.find((body) => body.id === joint.figureA) ?? scene.staticBodies.find((body) => (body.bodyId ?? body.id) === joint.bodyA);
      const descB = scene.staticBodies.find((body) => body.id === joint.figureB) ?? scene.staticBodies.find((body) => (body.bodyId ?? body.id) === joint.bodyB);
      const radiusA = descA?.shape === 0 ? descA.radius : 0;
      const radiusB = descB?.shape === 0 ? descB.radius : 0;
      const points = sampleBeltContour(pose.ax, pose.ay, radiusA, pose.bx, pose.by, radiusB);
      for (let p = 1; p < points.length; p += 1) {
        if (distanceToSegment(worldX, worldY, points[p - 1].x, points[p - 1].y, points[p].x, points[p].y) <= radius) {
          return joint.id;
        }
      }
    }
    if (joint.kind === 2 && joint.enableSpring) {
      if (springHit(worldX, worldY, pose.ax, pose.ay, pose.bx, pose.by, joint.restLength, radius)) {
        return joint.id;
      }
    } else if (joint.kind === 2 || joint.kind === 3 || joint.kind === 4) {
      if (distanceToSegment(worldX, worldY, pose.ax, pose.ay, pose.bx, pose.by) <= radius) {
        return joint.id;
      }
    }
    if (joint.kind === 3 || joint.kind === 4) {
      if (distanceToSegment(worldX, worldY, pose.ax, pose.ay, pose.ax + pose.axisX * 0.8, pose.ay + pose.axisY * 0.8) <= radius) {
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
  const desc = scene.staticBodies.find((body) => (body.bodyId ?? body.id) === id) ?? scene.staticBodies.find((body) => body.id === id);
  const owner = desc?.bodyId ?? desc?.id ?? id;
  const pose = scene.snapshot?.bodies.find((body) => body.id === owner);
  if (!desc || !pose) {
    return null;
  }
  return { desc, pose };
}

export function bodyIntersectsRect(desc: StaticBody, pose: DynamicBody, minX: number, minY: number, maxX: number, maxY: number): boolean {
  const origin = {
    x: pose.x + Math.cos(pose.angle) * (desc.localX ?? 0) - Math.sin(pose.angle) * (desc.localY ?? 0),
    y: pose.y + Math.sin(pose.angle) * (desc.localX ?? 0) + Math.cos(pose.angle) * (desc.localY ?? 0),
  };
  if (origin.x >= minX && origin.x <= maxX && origin.y >= minY && origin.y <= maxY) {
    return true;
  }
  const corners = [
    { x: minX, y: minY },
    { x: maxX, y: minY },
    { x: maxX, y: maxY },
    { x: minX, y: maxY },
  ];
  if (corners.some((point) => bodyContainsPoint(desc, pose, point.x, point.y))) {
    return true;
  }
  const edgeHits = [
    { x: Math.max(minX, Math.min(maxX, origin.x)), y: minY },
    { x: Math.max(minX, Math.min(maxX, origin.x)), y: maxY },
    { x: minX, y: Math.max(minY, Math.min(maxY, origin.y)) },
    { x: maxX, y: Math.max(minY, Math.min(maxY, origin.y)) },
  ];
  return edgeHits.some((point) => bodyContainsPoint(desc, pose, point.x, point.y));
}

export function jointIntersectsRect(
  joint: StaticJoint,
  scene: SceneLookup,
  pose: { ax: number; ay: number; bx: number; by: number },
  minX: number,
  minY: number,
  maxX: number,
  maxY: number,
): boolean {
  if (joint.kind === 6) {
    const descA = scene.staticBodies.find((body) => body.id === joint.figureA) ?? scene.staticBodies.find((body) => (body.bodyId ?? body.id) === joint.bodyA);
    const descB = scene.staticBodies.find((body) => body.id === joint.figureB) ?? scene.staticBodies.find((body) => (body.bodyId ?? body.id) === joint.bodyB);
    const radiusA = descA?.shape === 0 ? descA.radius : 0;
    const radiusB = descB?.shape === 0 ? descB.radius : 0;
    const points = sampleBeltContour(pose.ax, pose.ay, radiusA, pose.bx, pose.by, radiusB);
    for (let i = 1; i < points.length; i += 1) {
      if (segmentIntersectsRect(points[i - 1].x, points[i - 1].y, points[i].x, points[i].y, minX, minY, maxX, maxY)) {
        return true;
      }
    }
    return false;
  }
  return segmentIntersectsRect(pose.ax, pose.ay, pose.bx, pose.by, minX, minY, maxX, maxY);
}

export function segmentIntersectsRect(ax: number, ay: number, bx: number, by: number, minX: number, minY: number, maxX: number, maxY: number): boolean {
  const inside = (x: number, y: number) => x >= minX && x <= maxX && y >= minY && y <= maxY;
  if (inside(ax, ay) || inside(bx, by)) {
    return true;
  }
  const edges = [
    [minX, minY, maxX, minY],
    [maxX, minY, maxX, maxY],
    [maxX, maxY, minX, maxY],
    [minX, maxY, minX, minY],
  ];
  const cross = (x1: number, y1: number, x2: number, y2: number, x3: number, y3: number, x4: number, y4: number) => {
    const d = (x1 - x2) * (y3 - y4) - (y1 - y2) * (x3 - x4);
    if (Math.abs(d) < 1e-8) {
      return false;
    }
    const t = ((x1 - x3) * (y3 - y4) - (y1 - y3) * (x3 - x4)) / d;
    const u = ((x1 - x3) * (y1 - y2) - (y1 - y3) * (x1 - x2)) / d;
    return t >= 0 && t <= 1 && u >= 0 && u <= 1;
  };
  return edges.some((edge) => cross(ax, ay, bx, by, edge[0], edge[1], edge[2], edge[3]));
}
