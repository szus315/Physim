import { physicsLocalToWorld } from '../coords';

const kTargetGridPx = 40;

export function visibleGridStep(pixelsPerMeter: number): number {
  const ppm = Number.isFinite(pixelsPerMeter) && pixelsPerMeter > 0 ? pixelsPerMeter : 42;
  const raw = kTargetGridPx / ppm;
  if (!(raw > 0) || !Number.isFinite(raw)) {
    return 1;
  }
  return 2 ** Math.ceil(Math.log2(raw));
}

export function snapWorld(value: number, step: number): number {
  if (!(step > 0) || !Number.isFinite(value) || !Number.isFinite(step)) {
    return value;
  }
  return Math.round(value / step) * step;
}

export function snapPoint(x: number, y: number, step: number): { x: number; y: number } {
  return { x: snapWorld(x, step), y: snapWorld(y, step) };
}

export interface MoveSnapBody {
  shape: number;
  halfWidth: number;
  halfHeight: number;
  vertices: Array<{ x: number; y: number }>;
}

export interface MoveSnapPose {
  x: number;
  y: number;
  angle: number;
}

export function nearestMoveSnapLocal(
  desc: MoveSnapBody,
  pose: MoveSnapPose,
  grabX: number,
  grabY: number,
): { x: number; y: number } {
  if (desc.shape === 0) {
    return { x: 0, y: 0 };
  }
  const points =
    desc.shape === 1
      ? [
          { x: -desc.halfWidth, y: -desc.halfHeight },
          { x: desc.halfWidth, y: -desc.halfHeight },
          { x: desc.halfWidth, y: desc.halfHeight },
          { x: -desc.halfWidth, y: desc.halfHeight },
        ]
      : desc.vertices.length >= 3
        ? desc.vertices
        : [{ x: 0, y: 0 }];
  let best = points[0];
  let bestDist = Number.POSITIVE_INFINITY;
  for (const point of points) {
    const world = physicsLocalToWorld(pose.x, pose.y, pose.angle, point.x, point.y);
    const dist = Math.hypot(world.x - grabX, world.y - grabY);
    if (dist < bestDist) {
      best = point;
      bestDist = dist;
    }
  }
  return { x: best.x, y: best.y };
}

export function snappedMoveTranslation(
  startX: number,
  startY: number,
  rawDx: number,
  rawDy: number,
  step: number,
  enabled: boolean,
): { x: number; y: number } {
  if (!enabled) {
    return { x: rawDx, y: rawDy };
  }
  const snapped = snapPoint(startX + rawDx, startY + rawDy, step);
  return { x: snapped.x - startX, y: snapped.y - startY };
}
