import { physicsLocalToWorld } from '../coords';
import type { SceneModel } from '../scene/SceneModel';
import { findBody } from './hitTest';
import { beltContour, buildBodyPoseIndex, jointWorldPose } from './jointPose';

export interface WorldExtents {
  minX: number;
  minY: number;
  maxX: number;
  maxY: number;
}

function include(extents: WorldExtents | null, x: number, y: number): WorldExtents {
  if (!extents) {
    return { minX: x, minY: y, maxX: x, maxY: y };
  }
  return {
    minX: Math.min(extents.minX, x),
    minY: Math.min(extents.minY, y),
    maxX: Math.max(extents.maxX, x),
    maxY: Math.max(extents.maxY, y),
  };
}

function includeBody(scene: SceneModel, id: number, extents: WorldExtents | null): WorldExtents | null {
  const found = findBody(scene, id);
  if (!found) {
    return extents;
  }
  const { desc, pose } = found;
  if (desc.shape === 0) {
    extents = include(extents, pose.x - desc.radius, pose.y - desc.radius);
    extents = include(extents, pose.x + desc.radius, pose.y + desc.radius);
    return extents;
  }
  const corners =
    desc.vertices.length >= 3
      ? desc.vertices
      : [
          { x: -desc.halfWidth, y: -desc.halfHeight },
          { x: desc.halfWidth, y: -desc.halfHeight },
          { x: desc.halfWidth, y: desc.halfHeight },
          { x: -desc.halfWidth, y: desc.halfHeight },
        ];
  for (const corner of corners) {
    const world = physicsLocalToWorld(pose.x, pose.y, pose.angle, corner.x, corner.y);
    extents = include(extents, world.x, world.y);
  }
  return extents;
}

function includeJoint(scene: SceneModel, id: number, extents: WorldExtents | null): WorldExtents | null {
  const snapshot = scene.snapshot;
  const joint = scene.staticJoints.find((item) => item.id === id);
  if (!snapshot || !joint) {
    return extents;
  }
  const pose = jointWorldPose(joint, snapshot, buildBodyPoseIndex(snapshot));
  if (!pose) {
    return extents;
  }
  extents = include(extents, pose.ax, pose.ay);
  extents = include(extents, pose.bx, pose.by);
  if (joint.kind === 6) {
    const bodyA = scene.staticBodies.find((body) => body.id === joint.figureA) ?? scene.staticBodies.find((body) => (body.bodyId ?? body.id) === joint.bodyA);
    const bodyB = scene.staticBodies.find((body) => body.id === joint.figureB) ?? scene.staticBodies.find((body) => (body.bodyId ?? body.id) === joint.bodyB);
    const contour = bodyA && bodyB ? beltContour(pose.ax, pose.ay, bodyA.radius, pose.bx, pose.by, bodyB.radius) : null;
    if (contour) {
      extents = include(extents, contour.t1a.x, contour.t1a.y);
      extents = include(extents, contour.t1b.x, contour.t1b.y);
      extents = include(extents, contour.t2a.x, contour.t2a.y);
      extents = include(extents, contour.t2b.x, contour.t2b.y);
    }
  }
  return extents;
}

export function selectionExtents(scene: SceneModel, bodyIds: number[], jointIds: number[]): WorldExtents | null {
  let extents: WorldExtents | null = null;
  for (const id of bodyIds) {
    extents = includeBody(scene, id, extents);
  }
  for (const id of jointIds) {
    extents = includeJoint(scene, id, extents);
  }
  return extents;
}
