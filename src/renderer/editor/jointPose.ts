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

export function jointKindName(kind: number): 'revolute' | 'weld' | 'distance' | 'prismatic' | 'wheel' {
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
  return 'revolute';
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
