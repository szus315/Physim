import { physicsLocalToWorld, rotatePoint } from '../coords';
import type { DynamicBody, Snapshot, StaticJoint } from '../protocol';

export interface JointWorldPose {
  ax: number;
  ay: number;
  bx: number;
  by: number;
  axisX: number;
  axisY: number;
}

export type BodyPoseIndex = Map<number, DynamicBody>;

export function buildBodyPoseIndex(snapshot: Snapshot): BodyPoseIndex {
  return new Map(snapshot.bodies.map((body) => [body.id, body]));
}

function bodyPose(index: BodyPoseIndex, bodyId: number): { x: number; y: number; angle: number } | null {
  if (bodyId === 0) {
    return { x: 0, y: 0, angle: 0 };
  }
  return index.get(bodyId) ?? null;
}

export function jointWorldPose(joint: StaticJoint, snapshot: Snapshot, index = buildBodyPoseIndex(snapshot)): JointWorldPose | null {
  const poseA = bodyPose(index, joint.bodyA);
  const poseB = bodyPose(index, joint.bodyB);
  if (!poseA || !poseB) {
    return null;
  }
  const a = physicsLocalToWorld(poseA.x, poseA.y, poseA.angle, joint.localAnchorA.x, joint.localAnchorA.y);
  const b = physicsLocalToWorld(poseB.x, poseB.y, poseB.angle, joint.localAnchorB.x, joint.localAnchorB.y);
  const axis = rotatePoint(1, 0, poseA.angle + joint.localAngleA);
  return { ax: a.x, ay: a.y, bx: b.x, by: b.y, axisX: axis.x, axisY: axis.y };
}

export function jointKindName(kind: number): 'revolute' | 'weld' | 'distance' | 'prismatic' | 'wheel' | 'coupling' | 'belt' {
  if (kind === 1) {
    return 'weld';
  }
  if (kind === 2) {
    return 'distance';
  }
  if (kind === 3) {
    return 'prismatic';
  }
  if (kind === 4) {
    return 'wheel';
  }
  if (kind === 5) {
    return 'coupling';
  }
  if (kind === 6) {
    return 'belt';
  }
  return 'revolute';
}

export interface BeltContour {
  t1a: { x: number; y: number };
  t1b: { x: number; y: number };
  t2a: { x: number; y: number };
  t2b: { x: number; y: number };
}

export function beltContour(
  ax: number,
  ay: number,
  radiusA: number,
  bx: number,
  by: number,
  radiusB: number,
): BeltContour | null {
  if (!(radiusA > 0) || !(radiusB > 0) || !Number.isFinite(radiusA) || !Number.isFinite(radiusB)) {
    return null;
  }
  const dx = bx - ax;
  const dy = by - ay;
  const dist = Math.hypot(dx, dy);
  if (!(dist > 1e-5) || dist <= Math.abs(radiusA - radiusB) + 1e-5) {
    return null;
  }
  const nx = dx / dist;
  const ny = dy / dist;
  const c = (radiusA - radiusB) / dist;
  if (Math.abs(c) >= 1) {
    return null;
  }
  const h = Math.sqrt(Math.max(0, 1 - c * c));
  const contour = {
    t1a: { x: ax + radiusA * (c * nx - h * ny), y: ay + radiusA * (c * ny + h * nx) },
    t1b: { x: bx + radiusB * (c * nx - h * ny), y: by + radiusB * (c * ny + h * nx) },
    t2a: { x: ax + radiusA * (c * nx + h * ny), y: ay + radiusA * (c * ny - h * nx) },
    t2b: { x: bx + radiusB * (c * nx + h * ny), y: by + radiusB * (c * ny - h * nx) },
  };
  if (
    ![contour.t1a, contour.t1b, contour.t2a, contour.t2b].every(
      (point) => Number.isFinite(point.x) && Number.isFinite(point.y),
    )
  ) {
    return null;
  }
  return contour;
}

export function sampleBeltContour(
  ax: number,
  ay: number,
  radiusA: number,
  bx: number,
  by: number,
  radiusB: number,
  samples = 12,
): Array<{ x: number; y: number }> {
  const contour = beltContour(ax, ay, radiusA, bx, by, radiusB);
  if (!contour) {
    return [
      { x: ax, y: ay },
      { x: bx, y: by },
    ];
  }
  const points: Array<{ x: number; y: number }> = [];
  const pushArc = (cx: number, cy: number, radius: number, from: { x: number; y: number }, to: { x: number; y: number }, awayX: number, awayY: number) => {
    const a0 = Math.atan2(from.y - cy, from.x - cx);
    const a1 = Math.atan2(to.y - cy, to.x - cx);
    let delta = a1 - a0;
    while (delta <= -Math.PI) {
      delta += Math.PI * 2;
    }
    while (delta > Math.PI) {
      delta -= Math.PI * 2;
    }
    const midShort = a0 + delta * 0.5;
    const outX = Math.cos(midShort);
    const outY = Math.sin(midShort);
    if (outX * awayX + outY * awayY > 0) {
      delta += delta > 0 ? -Math.PI * 2 : Math.PI * 2;
    }
    for (let i = 0; i <= samples; i += 1) {
      const t = i / samples;
      const angle = a0 + delta * t;
      points.push({ x: cx + Math.cos(angle) * radius, y: cy + Math.sin(angle) * radius });
    }
  };
  points.push(contour.t1a, contour.t1b);
  pushArc(bx, by, radiusB, contour.t1b, contour.t2b, ax - bx, ay - by);
  points.push(contour.t2b, contour.t2a);
  pushArc(ax, ay, radiusA, contour.t2a, contour.t1a, bx - ax, by - ay);
  return points;
}

export function beltPhaseOffset(angleA: number, radiusA: number): number {
  return angleA * radiusA;
}

export function springCoilCount(restLength: number): number {
  const coils = Math.round(Math.max(restLength, 0.2) / 0.16);
  return Math.max(5, Math.min(22, coils));
}

export function jointRgb(joint: StaticJoint): number {
  const match = /rgba?\((\d+),\s*(\d+),\s*(\d+)/.exec(joint.color);
  if (!match) {
    return 0xd7e7f7;
  }
  return (Number(match[1]) << 16) | (Number(match[2]) << 8) | Number(match[3]);
}
