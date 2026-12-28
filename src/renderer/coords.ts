export interface Vec2 {
  x: number;
  y: number;
}

export interface CameraPose {
  x: number;
  y: number;
  pixelsPerMeter: number;
}

/** Box2D uses Y-up. PixiJS stage and the screen use Y-down. */
export const WORLD_CONTAINER_Y_SCALE_SIGN = -1;

export function worldContainerScale(pixelsPerMeter: number): Vec2 {
  return {
    x: pixelsPerMeter,
    y: WORLD_CONTAINER_Y_SCALE_SIGN * pixelsPerMeter,
  };
}

/**
 * Atlas bitmaps become Pixi particle textures. Particle local +Y points to the
 * bottom of the texture, which matches world +Y inside the Y-up world container.
 * The bake therefore keeps canvas Y aligned with physics Y. The parent container
 * performs the only Y inversion, from world space to the screen.
 */
export function atlasBakeScale(scale: number): Vec2 {
  return { x: scale, y: scale };
}

/** Particle rotation is counter-clockwise in the Y-up world container, matching Box2D. */
export function physicsAngleToParticleRotation(angle: number): number {
  return angle;
}

export function rotatePoint(x: number, y: number, angle: number): Vec2 {
  const c = Math.cos(angle);
  const s = Math.sin(angle);
  return {
    x: x * c - y * s,
    y: x * s + y * c,
  };
}

export function physicsLocalToWorld(bodyX: number, bodyY: number, angle: number, localX: number, localY: number): Vec2 {
  const rotated = rotatePoint(localX, localY, angle);
  return {
    x: bodyX + rotated.x,
    y: bodyY + rotated.y,
  };
}

export function worldToBodyLocal(bodyX: number, bodyY: number, angle: number, worldX: number, worldY: number): Vec2 {
  return rotatePoint(worldX - bodyX, worldY - bodyY, -angle);
}

export function worldToScreen(
  wx: number,
  wy: number,
  camera: CameraPose,
  width: number,
  height: number,
): Vec2 {
  return {
    x: (wx - camera.x) * camera.pixelsPerMeter + width * 0.5,
    y: height * 0.5 - (wy - camera.y) * camera.pixelsPerMeter,
  };
}

export function screenToWorld(
  sx: number,
  sy: number,
  camera: CameraPose,
  width: number,
  height: number,
): Vec2 {
  return {
    x: (sx - width * 0.5) / camera.pixelsPerMeter + camera.x,
    y: (height * 0.5 - sy) / camera.pixelsPerMeter + camera.y,
  };
}

/** Same parent transform as PixiWebglRenderer: position, Y-flip scale, camera pivot. */
export function worldPointToScreenViaContainer(
  wx: number,
  wy: number,
  camera: CameraPose,
  width: number,
  height: number,
): Vec2 {
  const scale = worldContainerScale(camera.pixelsPerMeter);
  return {
    x: width * 0.5 + (wx - camera.x) * scale.x,
    y: height * 0.5 + (wy - camera.y) * scale.y,
  };
}

export function visualLocalToWorld(
  bodyX: number,
  bodyY: number,
  angle: number,
  localX: number,
  localY: number,
): Vec2 {
  const bake = atlasBakeScale(1);
  const particleLocal = rotatePoint(localX * bake.x, localY * bake.y, physicsAngleToParticleRotation(angle));
  return {
    x: bodyX + particleLocal.x,
    y: bodyY + particleLocal.y,
  };
}
