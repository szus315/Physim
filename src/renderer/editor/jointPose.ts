import { physicsLocalToWorld, rotatePoint } from '../coords';
import type { Snapshot, StaticJoint } from '../protocol';

export interface JointWorldPose {
  ax: number;
  ay: number;
  bx: number;
  by: number;
  axisX: number;
  axisY: number;
}

function bodyPose(snapshot: Snapshot, bodyId: number): { x: number; y: number; angle: number } | null {
  if (bodyId === 0) {
    return { x: 0, y: 0, angle: 0 };
  }
  return snapshot.bodies.find((body) => body.id === bodyId) ?? null;
}

export function jointWorldPose(joint: StaticJoint, snapshot: Snapshot): JointWorldPose | null {
  const poseA = bodyPose(snapshot, joint.bodyA);
  const poseB = bodyPose(snapshot, joint.bodyB);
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
