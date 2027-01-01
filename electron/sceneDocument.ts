export const SCENE_FORMAT = 'physcene';
export const SCENE_FORMAT_VERSION = 2;
export const SCENE_FORMAT_VERSION_V1 = 1;

export interface SceneCamera {
  x: number;
  y: number;
  pixelsPerMeter: number;
}

export interface SceneSimulation {
  physicsHz: number;
  timeScale: number;
  substeps: number;
  gravity: number;
  ccd: boolean;
  sleeping: boolean;
  workerAuto: boolean;
  workerCount: number;
  seed: number;
}

export interface SceneBodyDocument {
  id: number;
  kind: 'static' | 'dynamic';
  shape: 'circle' | 'box' | 'polygon';
  heavy: boolean;
  color: { r: number; g: number; b: number };
  showBorder: boolean;
  text: string;
  radius: number;
  halfWidth: number;
  halfHeight: number;
  vertices: Array<{ x: number; y: number }>;
  x: number;
  y: number;
  angle: number;
  vx: number;
  vy: number;
  omega: number;
  density: number;
  friction: number;
  restitution: number;
  mass: number;
  inertia: number;
  linearDamping: number;
  angularDamping: number;
  awake: boolean;
  limitRotation?: boolean;
  collisionLayers?: number;
  contour?: boolean;
  figures?: SceneFigureDocument[];
}

export interface SceneFigureDocument {
  id: number;
  bodyId: number;
  shape: 'circle' | 'box' | 'polygon';
  color: { r: number; g: number; b: number };
  showBorder: boolean;
  text: string;
  radius: number;
  halfWidth: number;
  halfHeight: number;
  vertices: Array<{ x: number; y: number }>;
  density: number;
  friction: number;
  restitution: number;
  limitRotation?: boolean;
  collisionLayers?: number;
  localX: number;
  localY: number;
  localAngle: number;
  contour?: boolean;
}

export interface SceneWalls {
  left: boolean;
  right: boolean;
  bottom: boolean;
  top: boolean;
}

export type SceneJointType = 'revolute' | 'weld' | 'distance' | 'prismatic' | 'wheel' | 'coupling' | 'belt';

export interface SceneJointDocument {
  id: number;
  type: SceneJointType;
  bodyA: number;
  bodyB: number;
  figureA?: number;
  figureB?: number;
  worldA: boolean;
  worldB: boolean;
  collideConnected: boolean;
  localAnchorA: { x: number; y: number };
  localAnchorB: { x: number; y: number };
  localAngleA: number;
  localAngleB: number;
  enableLimit: boolean;
  enableMotor: boolean;
  enableSpring: boolean;
  restLength: number;
  lowerLimit: number;
  upperLimit: number;
  motorSpeed: number;
  maxMotorForce: number;
  hertz: number;
  dampingRatio: number;
  linearHertz: number;
  linearDampingRatio: number;
  angularHertz: number;
  angularDampingRatio: number;
  target: number;
  brake: boolean;
  rigidSync: boolean;
  phaseA?: number;
  phaseB?: number;
  phaseTarget?: number;
  lowerSpringForce: number;
  upperSpringForce: number;
  color: { r: number; g: number; b: number };
  displayWidth: number;
}

export interface SceneDocument {
  format: typeof SCENE_FORMAT;
  formatVersion: number;
  id: string;
  name: string;
  bounds: { minX: number; minY: number; maxX: number; maxY: number };
  walls: SceneWalls;
  simulation: SceneSimulation;
  camera: SceneCamera;
  bodies: SceneBodyDocument[];
  joints: SceneJointDocument[];
  materials: unknown[];
  scripts: unknown[];
}

export interface NativeSceneCapture {
  bounds: { minX: number; minY: number; maxX: number; maxY: number; walls?: SceneWalls };
  walls?: SceneWalls;
  simulation: SceneSimulation;
  bodies: Array<{
    id: number;
    shape: number;
    kind: number;
    heavy: boolean;
    color: { r: number; g: number; b: number };
    showBorder?: boolean;
    text?: string;
    radius: number;
    halfWidth: number;
    halfHeight: number;
    vertices: Array<{ x: number; y: number }>;
    x: number;
    y: number;
    angle: number;
    vx: number;
    vy: number;
    omega: number;
    density: number;
    friction: number;
    restitution: number;
    mass: number;
    inertia: number;
    linearDamping: number;
    angularDamping: number;
    awake: boolean;
    limitRotation?: boolean;
    collisionLayers?: number;
    legacyPolygonHull?: boolean;
    figures?: Array<{
      id: number;
      bodyId: number;
      shape: number;
      color: { r: number; g: number; b: number };
      showBorder?: boolean;
      text?: string;
      radius: number;
      halfWidth: number;
      halfHeight: number;
      vertices: Array<{ x: number; y: number }>;
      density: number;
      friction: number;
      restitution: number;
      limitRotation?: boolean;
      collisionLayers?: number;
      localX?: number;
      localY?: number;
      localAngle?: number;
      legacyPolygonHull?: boolean;
    }>;
  }>;
  joints?: Array<{
    id: number;
    kind: number;
    bodyA: number;
    bodyB: number;
    figureA?: number;
    figureB?: number;
    collideConnected: boolean;
    localAnchorAx: number;
    localAnchorAy: number;
    localAnchorBx: number;
    localAnchorBy: number;
    localAngleA: number;
    localAngleB: number;
    enableLimit: boolean;
    enableMotor: boolean;
    enableSpring: boolean;
    restLength: number;
    lowerLimit: number;
    upperLimit: number;
    motorSpeed: number;
    maxMotorForce: number;
    hertz: number;
    dampingRatio: number;
    linearHertz: number;
    linearDampingRatio: number;
    angularHertz: number;
    angularDampingRatio: number;
    target: number;
    brake?: boolean;
    rigidSync?: boolean;
    phaseStored?: boolean;
    phaseA?: number;
    phaseB?: number;
    phaseTarget?: number;
    lowerSpringForce?: number;
    upperSpringForce?: number;
    colorR?: number;
    colorG?: number;
    colorB?: number;
    displayWidth?: number;
  }>;
}

export const DEFAULT_CAMERA: SceneCamera = { x: 0, y: 6.4, pixelsPerMeter: 42 };

function isFiniteNumber(value: unknown): value is number {
  return typeof value === 'number' && Number.isFinite(value);
}

function readJointColor(value: unknown): { r: number; g: number; b: number } {
  if (!value || typeof value !== 'object') {
    return { r: 215, g: 231, b: 247 };
  }
  const color = value as { r?: unknown; g?: unknown; b?: unknown };
  const channel = (part: unknown, fallback: number) =>
    typeof part === 'number' && Number.isFinite(part) ? Math.max(0, Math.min(255, Math.round(part))) : fallback;
  return { r: channel(color.r, 215), g: channel(color.g, 231), b: channel(color.b, 247) };
}

function isByte(value: unknown): value is number {
  return isFiniteNumber(value) && value >= 0 && value <= 255 && Number.isInteger(value);
}

function shapeName(shape: number): SceneBodyDocument['shape'] {
  if (shape === 1) {
    return 'box';
  }
  if (shape === 2) {
    return 'polygon';
  }
  return 'circle';
}

function jointTypeName(kind: number): SceneJointType {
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

function jointTypeCode(type: SceneJointType): number {
  if (type === 'weld') {
    return 1;
  }
  if (type === 'distance') {
    return 2;
  }
  if (type === 'prismatic') {
    return 3;
  }
  if (type === 'wheel') {
    return 4;
  }
  if (type === 'coupling') {
    return 5;
  }
  if (type === 'belt') {
    return 6;
  }
  return 0;
}

function shapeCode(shape: SceneBodyDocument['shape']): number {
  if (shape === 'box') {
    return 1;
  }
  if (shape === 'polygon') {
    return 2;
  }
  return 0;
}

export function documentFromCapture(
  capture: NativeSceneCapture,
  meta: { id: string; name: string; camera: SceneCamera },
): SceneDocument {
  return {
    format: SCENE_FORMAT,
    formatVersion: SCENE_FORMAT_VERSION,
    id: meta.id,
    name: meta.name,
    bounds: {
      minX: capture.bounds.minX,
      minY: capture.bounds.minY,
      maxX: capture.bounds.maxX,
      maxY: capture.bounds.maxY,
    },
    walls: {
      left: Boolean(capture.walls?.left ?? capture.bounds.walls?.left),
      right: Boolean(capture.walls?.right ?? capture.bounds.walls?.right),
      bottom: Boolean(capture.walls?.bottom ?? capture.bounds.walls?.bottom),
      top: Boolean(capture.walls?.top ?? capture.bounds.walls?.top),
    },
    simulation: { ...capture.simulation },
    camera: { ...meta.camera },
    bodies: capture.bodies.map((body) => ({
      id: body.id,
      kind: body.kind === 1 ? 'static' : 'dynamic',
      shape: shapeName(body.shape),
      heavy: body.heavy,
      color: { ...body.color },
      showBorder: body.showBorder !== false,
      text: body.text ?? '',
      radius: body.radius,
      halfWidth: body.halfWidth,
      halfHeight: body.halfHeight,
      vertices: body.vertices.map((vertex) => ({ ...vertex })),
      x: body.x,
      y: body.y,
      angle: body.angle,
      vx: body.vx,
      vy: body.vy,
      omega: body.omega,
      density: body.density,
      friction: body.friction,
      restitution: body.restitution,
      mass: body.mass,
      inertia: body.inertia,
      linearDamping: body.linearDamping,
      angularDamping: body.angularDamping,
      awake: body.awake,
      limitRotation: body.shape === 0 ? body.limitRotation !== false : true,
      collisionLayers: body.collisionLayers ?? 1,
      ...(body.shape === 2 ? { contour: true } : {}),
      figures: ((body.figures && body.figures.length > 0)
        ? body.figures
        : [{
            id: body.id,
            bodyId: body.id,
            shape: body.shape,
            color: body.color,
            showBorder: body.showBorder,
            text: body.text,
            radius: body.radius,
            halfWidth: body.halfWidth,
            halfHeight: body.halfHeight,
            vertices: body.vertices,
            density: body.density,
            friction: body.friction,
            restitution: body.restitution,
            limitRotation: body.limitRotation,
            collisionLayers: body.collisionLayers,
            localX: 0,
            localY: 0,
            localAngle: 0,
          }]
      ).map((figure) => ({
        id: figure.id,
        bodyId: figure.bodyId,
        shape: shapeName(figure.shape),
        color: { ...figure.color },
        showBorder: figure.showBorder !== false,
        text: figure.text ?? '',
        radius: figure.radius,
        halfWidth: figure.halfWidth,
        halfHeight: figure.halfHeight,
        vertices: figure.vertices.map((vertex) => ({ ...vertex })),
        density: figure.density,
        friction: figure.friction,
        restitution: figure.restitution,
        limitRotation: figure.shape === 0 ? figure.limitRotation !== false : true,
        collisionLayers: figure.collisionLayers ?? 1,
        localX: figure.localX ?? 0,
        localY: figure.localY ?? 0,
        localAngle: figure.localAngle ?? 0,
        ...(figure.shape === 2 ? { contour: true } : {}),
      })),
    })),
    joints: (capture.joints ?? []).map((joint) => ({
      id: joint.id,
      type: jointTypeName(joint.kind),
      bodyA: joint.bodyA,
      bodyB: joint.bodyB,
      figureA: joint.figureA,
      figureB: joint.figureB,
      worldA: joint.bodyA === 0,
      worldB: joint.bodyB === 0,
      collideConnected: Boolean(joint.collideConnected),
      localAnchorA: { x: joint.localAnchorAx, y: joint.localAnchorAy },
      localAnchorB: { x: joint.localAnchorBx, y: joint.localAnchorBy },
      localAngleA: joint.localAngleA,
      localAngleB: joint.localAngleB,
      enableLimit: Boolean(joint.enableLimit),
      enableMotor: Boolean(joint.enableMotor),
      enableSpring: Boolean(joint.enableSpring),
      restLength: joint.restLength,
      lowerLimit: joint.lowerLimit,
      upperLimit: joint.upperLimit,
      motorSpeed: joint.motorSpeed,
      maxMotorForce: joint.maxMotorForce,
      hertz: joint.hertz,
      dampingRatio: joint.dampingRatio,
      linearHertz: joint.linearHertz,
      linearDampingRatio: joint.linearDampingRatio,
      angularHertz: joint.angularHertz,
      angularDampingRatio: joint.angularDampingRatio,
      target: joint.target,
      brake: Boolean(joint.brake),
      rigidSync: joint.rigidSync === true,
      ...(joint.phaseStored
        ? { phaseA: Number(joint.phaseA), phaseB: Number(joint.phaseB), phaseTarget: Number(joint.phaseTarget) }
        : {}),
      lowerSpringForce: joint.lowerSpringForce ?? -1e30,
      upperSpringForce: joint.upperSpringForce ?? 1e30,
      color: { r: joint.colorR ?? 215, g: joint.colorG ?? 231, b: joint.colorB ?? 247 },
      displayWidth: joint.displayWidth ?? 1.6,
    })),
    materials: [],
    scripts: [],
  };
}

export function captureFromDocument(document: SceneDocument): NativeSceneCapture {
  return {
    bounds: {
      ...document.bounds,
      walls: { ...document.walls },
    },
    walls: { ...document.walls },
    simulation: { ...document.simulation },
    bodies: document.bodies.map((body) => ({
      id: body.id,
      shape: shapeCode(body.shape),
      kind: body.kind === 'static' ? 1 : 0,
      heavy: body.heavy,
      color: { ...body.color },
      showBorder: body.showBorder !== false,
      text: body.text ?? '',
      radius: body.radius,
      halfWidth: body.halfWidth,
      halfHeight: body.halfHeight,
      vertices: body.vertices.map((vertex) => ({ ...vertex })),
      x: body.x,
      y: body.y,
      angle: body.angle,
      vx: body.vx,
      vy: body.vy,
      omega: body.omega,
      density: body.density,
      friction: body.friction,
      restitution: body.restitution,
      mass: body.mass,
      inertia: body.inertia,
      linearDamping: body.linearDamping,
      angularDamping: body.angularDamping,
      awake: body.awake,
      limitRotation: body.shape === 'circle' ? body.limitRotation !== false : true,
      collisionLayers: body.collisionLayers ?? 1,
      legacyPolygonHull: body.shape === 'polygon' && body.contour !== true,
      figures: (body.figures ?? []).map((figure) => ({
        id: figure.id,
        bodyId: figure.bodyId,
        shape: shapeCode(figure.shape),
        color: { ...figure.color },
        showBorder: figure.showBorder !== false,
        text: figure.text ?? '',
        radius: figure.radius,
        halfWidth: figure.halfWidth,
        halfHeight: figure.halfHeight,
        vertices: figure.vertices.map((vertex) => ({ ...vertex })),
        density: figure.density,
        friction: figure.friction,
        restitution: figure.restitution,
        limitRotation: figure.shape === 'circle' ? figure.limitRotation !== false : true,
        collisionLayers: figure.collisionLayers ?? 1,
        localX: figure.localX,
        localY: figure.localY,
        localAngle: figure.localAngle,
        legacyPolygonHull: figure.shape === 'polygon' && figure.contour !== true,
      })),
    })),
    joints: document.joints.map((joint) => ({
      id: joint.id,
      kind: jointTypeCode(joint.type),
      bodyA: joint.worldA ? 0 : joint.bodyA,
      bodyB: joint.worldB ? 0 : joint.bodyB,
      figureA: joint.figureA,
      figureB: joint.figureB,
      collideConnected: joint.collideConnected,
      localAnchorAx: joint.localAnchorA.x,
      localAnchorAy: joint.localAnchorA.y,
      localAnchorBx: joint.localAnchorB.x,
      localAnchorBy: joint.localAnchorB.y,
      localAngleA: joint.localAngleA,
      localAngleB: joint.localAngleB,
      enableLimit: joint.enableLimit,
      enableMotor: joint.enableMotor,
      enableSpring: joint.enableSpring,
      restLength: joint.restLength,
      lowerLimit: joint.lowerLimit,
      upperLimit: joint.upperLimit,
      motorSpeed: joint.motorSpeed,
      maxMotorForce: joint.maxMotorForce,
      hertz: joint.hertz,
      dampingRatio: joint.dampingRatio,
      linearHertz: joint.linearHertz,
      linearDampingRatio: joint.linearDampingRatio,
      angularHertz: joint.angularHertz,
      angularDampingRatio: joint.angularDampingRatio,
      target: joint.target,
      brake: joint.brake,
      rigidSync: joint.rigidSync === true,
      ...(joint.phaseA !== undefined && joint.phaseB !== undefined && joint.phaseTarget !== undefined
        ? { phaseA: joint.phaseA, phaseB: joint.phaseB, phaseTarget: joint.phaseTarget, phaseStored: true }
        : {}),
      lowerSpringForce: joint.lowerSpringForce,
      upperSpringForce: joint.upperSpringForce,
      colorR: joint.color.r,
      colorG: joint.color.g,
      colorB: joint.color.b,
      displayWidth: joint.displayWidth,
    })),
  };
}

export function serializeScene(document: SceneDocument): string {
  return `${JSON.stringify(document, null, 2)}\n`;
}

export function parseSceneText(text: string): unknown {
  return JSON.parse(text) as unknown;
}

function readVec(value: unknown, label: string, errors: string[]): { x: number; y: number } | null {
  if (!value || typeof value !== 'object') {
    errors.push(`${label} must be an object`);
    return null;
  }
  const item = value as { x?: unknown; y?: unknown };
  if (!isFiniteNumber(item.x) || !isFiniteNumber(item.y)) {
    errors.push(`${label} must contain finite x/y`);
    return null;
  }
  return { x: item.x, y: item.y };
}

export function validateScene(value: unknown): { ok: true; document: SceneDocument } | { ok: false; error: string } {
  const errors: string[] = [];
  if (!value || typeof value !== 'object') {
    return { ok: false, error: 'Документ сцены должен быть объектом JSON.' };
  }
  const raw = value as Record<string, unknown>;
  if (raw.format !== SCENE_FORMAT) {
    errors.push('Неизвестная сигнатура формата сцены.');
  }
  if (raw.formatVersion !== SCENE_FORMAT_VERSION && raw.formatVersion !== SCENE_FORMAT_VERSION_V1) {
    return { ok: false, error: `Неподдерживаемая версия формата: ${String(raw.formatVersion)}.` };
  }
  if (typeof raw.id !== 'string' || raw.id.length === 0) {
    errors.push('Отсутствует идентификатор сцены.');
  }
  if (typeof raw.name !== 'string') {
    errors.push('Отсутствует название сцены.');
  }
  const bounds = raw.bounds as Record<string, unknown> | undefined;
  if (
    !bounds ||
    !isFiniteNumber(bounds.minX) ||
    !isFiniteNumber(bounds.minY) ||
    !isFiniteNumber(bounds.maxX) ||
    !isFiniteNumber(bounds.maxY) ||
    !(bounds.minX < bounds.maxX) ||
    !(bounds.minY < bounds.maxY)
  ) {
    errors.push('Некорректные границы сцены.');
  }
  const wallsRaw = raw.walls as Record<string, unknown> | undefined;
  const walls: SceneWalls = {
    left: false,
    right: false,
    bottom: false,
    top: false,
  };
  if (wallsRaw !== undefined) {
    if (
      typeof wallsRaw !== 'object' ||
      typeof wallsRaw.left !== 'boolean' ||
      typeof wallsRaw.right !== 'boolean' ||
      typeof wallsRaw.bottom !== 'boolean' ||
      typeof wallsRaw.top !== 'boolean'
    ) {
      errors.push('Некорректные физические границы.');
    } else {
      walls.left = wallsRaw.left;
      walls.right = wallsRaw.right;
      walls.bottom = wallsRaw.bottom;
      walls.top = wallsRaw.top;
    }
  }
  const simulation = raw.simulation as Record<string, unknown> | undefined;
  if (
    !simulation ||
    !isFiniteNumber(simulation.physicsHz) ||
    !isFiniteNumber(simulation.timeScale) ||
    !isFiniteNumber(simulation.substeps) ||
    !isFiniteNumber(simulation.gravity) ||
    typeof simulation.ccd !== 'boolean' ||
    typeof simulation.sleeping !== 'boolean' ||
    typeof simulation.workerAuto !== 'boolean' ||
    !isFiniteNumber(simulation.workerCount) ||
    !isFiniteNumber(simulation.seed)
  ) {
    errors.push('Некорректные настройки симуляции.');
  }
  const camera = raw.camera as Record<string, unknown> | undefined;
  if (
    !camera ||
    !isFiniteNumber(camera.x) ||
    !isFiniteNumber(camera.y) ||
    !isFiniteNumber(camera.pixelsPerMeter) ||
    !(camera.pixelsPerMeter > 0)
  ) {
    errors.push('Некорректная камера.');
  }
  if (!Array.isArray(raw.bodies)) {
    errors.push('Список тел отсутствует.');
  }
  const bodies: SceneBodyDocument[] = [];
  const ids = new Set<number>();
  const sceneFigureIds = new Set<number>();
  if (Array.isArray(raw.bodies)) {
    raw.bodies.forEach((entry, index) => {
      if (!entry || typeof entry !== 'object') {
        errors.push(`Тело ${index} повреждено.`);
        return;
      }
      const body = entry as Record<string, unknown>;
      if (!isFiniteNumber(body.id) || body.id < 1 || body.id > 0xffffffff || !Number.isInteger(body.id)) {
        errors.push(`Тело ${index}: некорректный id.`);
        return;
      }
      if (ids.has(body.id)) {
        errors.push(`Повторяющийся id тела ${body.id}.`);
      }
      ids.add(body.id);
      if (body.kind !== 'static' && body.kind !== 'dynamic') {
        errors.push(`Тело ${body.id}: неизвестный тип.`);
      }
      if (body.shape !== 'circle' && body.shape !== 'box' && body.shape !== 'polygon') {
        errors.push(`Тело ${body.id}: неизвестная форма.`);
      }
      const color = body.color as Record<string, unknown> | undefined;
      if (!color || !isByte(color.r) || !isByte(color.g) || !isByte(color.b)) {
        errors.push(`Тело ${body.id}: некорректный цвет.`);
      }
      const vertices: Array<{ x: number; y: number }> = [];
      if (!Array.isArray(body.vertices)) {
        errors.push(`Тело ${body.id}: нет вершин.`);
      } else {
        body.vertices.forEach((vertex, vertexIndex) => {
          const parsed = readVec(vertex, `Тело ${body.id} вершина ${vertexIndex}`, errors);
          if (parsed) {
            vertices.push(parsed);
          }
        });
      }
      const numbers = [
        'radius',
        'halfWidth',
        'halfHeight',
        'x',
        'y',
        'angle',
        'vx',
        'vy',
        'omega',
        'density',
        'friction',
        'restitution',
        'mass',
        'inertia',
        'linearDamping',
        'angularDamping',
      ] as const;
      for (const key of numbers) {
        if (!isFiniteNumber(body[key])) {
          errors.push(`Тело ${body.id}: поле ${key} должно быть конечным числом.`);
        }
      }
      if (typeof body.heavy !== 'boolean' || typeof body.awake !== 'boolean') {
        errors.push(`Тело ${body.id}: некорректные флаги.`);
      }
      if (body.showBorder !== undefined && typeof body.showBorder !== 'boolean') {
        errors.push(`Тело ${body.id}: некорректный флаг границ.`);
      }
      if (body.text !== undefined && typeof body.text !== 'string') {
        errors.push(`Тело ${body.id}: текст должен быть строкой.`);
      }
      if (body.limitRotation !== undefined && typeof body.limitRotation !== 'boolean') {
        errors.push(`Тело ${body.id}: некорректный флаг ограничения вращения.`);
      }
      if (body.collisionLayers !== undefined) {
        if (!isFiniteNumber(body.collisionLayers) || !Number.isInteger(body.collisionLayers) || body.collisionLayers < 0 || body.collisionLayers > 65535) {
          errors.push(`Тело ${body.id}: слои столкновений должны быть целым числом от 0 до 65535.`);
        }
      }
      if (body.shape === 'circle' && isFiniteNumber(body.radius) && !(body.radius > 0)) {
        errors.push(`Тело ${body.id}: радиус должен быть положительным.`);
      }
      if (body.shape === 'box' && isFiniteNumber(body.halfWidth) && isFiniteNumber(body.halfHeight)) {
        if (!(body.halfWidth > 0) || !(body.halfHeight > 0)) {
          errors.push(`Тело ${body.id}: размеры коробки должны быть положительными.`);
        }
      }
      if (body.shape === 'polygon' && (vertices.length < 3 || vertices.length > 128)) {
        errors.push(`Тело ${body.id}: полигон должен иметь 3–128 вершин.`);
      }
      if (body.shape === 'polygon' && body.contour !== undefined && typeof body.contour !== 'boolean') {
        errors.push(`Тело ${body.id}: некорректный признак контура.`);
      }
      const figures: SceneFigureDocument[] = [];
      const figureIds = new Set<number>();
      if (Array.isArray(body.figures) && body.figures.length > 0) {
        body.figures.forEach((entry, figureIndex) => {
          if (!entry || typeof entry !== 'object') {
            errors.push(`Тело ${body.id}: фигура ${figureIndex} повреждена.`);
            return;
          }
          const figure = entry as Record<string, unknown>;
          if (!isFiniteNumber(figure.id) || figure.id < 1 || !Number.isInteger(figure.id) || figureIds.has(figure.id) || sceneFigureIds.has(figure.id)) {
            errors.push(`Тело ${body.id}: некорректный id фигуры.`);
            return;
          }
          figureIds.add(figure.id);
          sceneFigureIds.add(figure.id);
          if (figure.bodyId !== undefined && figure.bodyId !== body.id) {
            errors.push(`Тело ${body.id}: фигура принадлежит другому телу.`);
          }
          if (figure.shape !== 'circle' && figure.shape !== 'box' && figure.shape !== 'polygon') {
            errors.push(`Тело ${body.id}: неизвестная форма фигуры.`);
            return;
          }
          const figureVertices: Array<{ x: number; y: number }> = [];
          if (Array.isArray(figure.vertices)) {
            figure.vertices.forEach((vertex, vertexIndex) => {
              const parsed = readVec(vertex, `Тело ${body.id} фигура ${figure.id} вершина ${vertexIndex}`, errors);
              if (parsed) {
                figureVertices.push(parsed);
              }
            });
          }
          if (figure.shape === 'circle' && isFiniteNumber(figure.radius) && !(figure.radius > 0)) {
            errors.push(`Тело ${body.id}: радиус фигуры должен быть положительным.`);
          }
          if (figure.shape === 'polygon' && (figureVertices.length < 3 || figureVertices.length > 128)) {
            errors.push(`Тело ${body.id}: полигон фигуры должен иметь 3–128 вершин.`);
          }
          if (!isFiniteNumber(figure.localX) || !isFiniteNumber(figure.localY) || !isFiniteNumber(figure.localAngle) ||
              !isFiniteNumber(figure.density) || !(Number(figure.density) > 0) ||
              !isFiniteNumber(figure.friction) || Number(figure.friction) < 0 ||
              !isFiniteNumber(figure.restitution) || Number(figure.restitution) < 0) {
            errors.push(`Тело ${body.id}: некорректные свойства фигуры.`);
          }
          const figureColor = figure.color as Record<string, unknown> | undefined;
          figures.push({
            id: figure.id,
            bodyId: body.id as number,
            shape: figure.shape,
            color: {
              r: Number(figureColor?.r ?? color?.r ?? 200),
              g: Number(figureColor?.g ?? color?.g ?? 200),
              b: Number(figureColor?.b ?? color?.b ?? 200),
            },
            showBorder: figure.showBorder !== false,
            text: typeof figure.text === 'string' ? figure.text.slice(0, 512) : '',
            radius: Number(figure.radius ?? 0),
            halfWidth: Number(figure.halfWidth ?? 0),
            halfHeight: Number(figure.halfHeight ?? 0),
            vertices: figureVertices,
            density: Number(figure.density ?? body.density),
            friction: Number(figure.friction ?? body.friction),
            restitution: Number(figure.restitution ?? body.restitution),
            limitRotation: figure.shape === 'circle' ? figure.limitRotation !== false : true,
            collisionLayers: figure.collisionLayers === undefined ? 1 : Number(figure.collisionLayers),
            localX: Number(figure.localX ?? 0),
            localY: Number(figure.localY ?? 0),
            localAngle: Number(figure.localAngle ?? 0),
            contour: figure.shape === 'polygon' ? figure.contour === true : undefined,
          });
        });
        if (figures.length > 32) {
          errors.push(`Тело ${body.id}: слишком много фигур.`);
        }
      } else if (raw.formatVersion === SCENE_FORMAT_VERSION) {
        errors.push(`Тело ${body.id}: нет списка фигур.`);
      }
      if (errors.length === 0 || bodies.length < 100000) {
        if (figures.length === 0) {
          if (sceneFigureIds.has(body.id as number)) {
            errors.push(`Тело ${body.id}: некорректный id фигуры.`);
          }
          sceneFigureIds.add(body.id as number);
        }
        const migratedFigures = figures.length > 0 ? figures : [{
          id: body.id as number,
          bodyId: body.id as number,
          shape: body.shape as SceneFigureDocument['shape'],
          color: {
            r: Number(color?.r ?? 200),
            g: Number(color?.g ?? 200),
            b: Number(color?.b ?? 200),
          },
          showBorder: body.showBorder !== false,
          text: typeof body.text === 'string' ? body.text.slice(0, 512) : '',
          radius: Number(body.radius),
          halfWidth: Number(body.halfWidth),
          halfHeight: Number(body.halfHeight),
          vertices,
          density: Number(body.density),
          friction: Number(body.friction),
          restitution: Number(body.restitution),
          limitRotation: body.shape === 'circle' ? body.limitRotation !== false : true,
          collisionLayers: body.collisionLayers === undefined ? 1 : Number(body.collisionLayers),
          localX: 0,
          localY: 0,
          localAngle: 0,
          contour: body.shape === 'polygon' ? body.contour === true : undefined,
        }];
        bodies.push({
          id: body.id as number,
          kind: body.kind as SceneBodyDocument['kind'],
          shape: body.shape as SceneBodyDocument['shape'],
          heavy: Boolean(body.heavy),
          color: {
            r: Number(color?.r ?? 200),
            g: Number(color?.g ?? 200),
            b: Number(color?.b ?? 200),
          },
          showBorder: body.showBorder !== false,
          text: typeof body.text === 'string' ? body.text.slice(0, 512) : '',
          radius: Number(body.radius),
          halfWidth: Number(body.halfWidth),
          halfHeight: Number(body.halfHeight),
          vertices,
          x: Number(body.x),
          y: Number(body.y),
          angle: Number(body.angle),
          vx: Number(body.vx),
          vy: Number(body.vy),
          omega: Number(body.omega),
          density: Number(body.density),
          friction: Number(body.friction),
          restitution: Number(body.restitution),
          mass: Number(body.mass),
          inertia: Number(body.inertia),
          linearDamping: Number(body.linearDamping),
          angularDamping: Number(body.angularDamping),
          awake: Boolean(body.awake),
          limitRotation: body.shape === 'circle' ? body.limitRotation !== false : true,
          collisionLayers: body.collisionLayers === undefined ? 1 : Number(body.collisionLayers),
          contour: body.shape === 'polygon' ? body.contour === true : undefined,
          figures: migratedFigures,
        });
      }
    });
  }
  const joints: SceneJointDocument[] = [];
  const jointIds = new Set<number>();
  const rawJoints = raw.joints === undefined ? [] : raw.joints;
  if (!Array.isArray(rawJoints)) {
    errors.push('Список соединений повреждён.');
  } else {
    rawJoints.forEach((entry, index) => {
      if (!entry || typeof entry !== 'object') {
        errors.push(`Соединение ${index} повреждено.`);
        return;
      }
      const joint = entry as Record<string, unknown>;
      if (!isFiniteNumber(joint.id) || joint.id < 1 || !Number.isInteger(joint.id)) {
        errors.push(`Соединение ${index}: некорректный id.`);
        return;
      }
      if (jointIds.has(joint.id)) {
        errors.push(`Повторяющийся id соединения ${joint.id}.`);
      }
      jointIds.add(joint.id);
      if (
        joint.type !== 'revolute' &&
        joint.type !== 'weld' &&
        joint.type !== 'distance' &&
        joint.type !== 'prismatic' &&
        joint.type !== 'wheel' &&
        joint.type !== 'coupling' &&
        joint.type !== 'belt'
      ) {
        errors.push(`Соединение ${joint.id}: неизвестный тип.`);
      }
      const worldA = joint.worldA === true || joint.bodyA === 0;
      const worldB = joint.worldB === true || joint.bodyB === 0;
      const bodyA = worldA ? 0 : Number(joint.bodyA);
      const bodyB = worldB ? 0 : Number(joint.bodyB);
      if ((!worldA && (!ids.has(bodyA) || !Number.isInteger(bodyA))) || (!worldB && (!ids.has(bodyB) || !Number.isInteger(bodyB)))) {
        errors.push(`Соединение ${joint.id}: ссылка на отсутствующее тело.`);
      }
      if (bodyA === bodyB) {
        errors.push(`Соединение ${joint.id}: нельзя соединить тело с самим собой.`);
      }
      if ((joint.type === 'coupling' || joint.type === 'belt') && (worldA || worldB)) {
        errors.push(`Соединение ${joint.id}: передача соединяет только пользовательские тела.`);
      }
      const figureOwner = (figureId: number): number | undefined => {
        for (const body of bodies) {
          if (body.figures?.some((figure) => figure.id === figureId)) {
            return body.id;
          }
        }
        return undefined;
      };
      if (isFiniteNumber(joint.figureA) && Number(joint.figureA) > 0 && figureOwner(Number(joint.figureA)) !== bodyA) {
        errors.push(`Соединение ${joint.id}: фигура A не принадлежит телу A.`);
      }
      if (isFiniteNumber(joint.figureB) && Number(joint.figureB) > 0 && figureOwner(Number(joint.figureB)) !== bodyB) {
        errors.push(`Соединение ${joint.id}: фигура B не принадлежит телу B.`);
      }
      if (joint.type === 'belt') {
        const pulley = (bodyId: number, figureId: unknown) => {
          const body = bodies.find((item) => item.id === bodyId);
          const figures = body?.figures ?? [];
          if (isFiniteNumber(figureId) && Number(figureId) > 0) {
            return figures.find((figure) => figure.id === Number(figureId) && figure.shape === 'circle' && Math.hypot(figure.localX, figure.localY) <= 1e-3);
          }
          const circles = figures.filter((figure) => figure.shape === 'circle' && Math.hypot(figure.localX, figure.localY) <= 1e-3);
          return circles.length === 1 ? circles[0] : undefined;
        };
        if (!pulley(bodyA, joint.figureA) || !pulley(bodyB, joint.figureB)) {
          errors.push(`Соединение ${joint.id}: ремень можно закрепить только на круге в центре тела.`);
        }
      }
      const anchorA = readVec(joint.localAnchorA, `Соединение ${joint.id} точка A`, errors);
      const anchorB = readVec(joint.localAnchorB, `Соединение ${joint.id} точка B`, errors);
      const numbers = [
        'localAngleA',
        'localAngleB',
        'restLength',
        'lowerLimit',
        'upperLimit',
        'motorSpeed',
        'maxMotorForce',
        'hertz',
        'dampingRatio',
        'linearHertz',
        'linearDampingRatio',
        'angularHertz',
        'angularDampingRatio',
        'target',
      ] as const;
      for (const key of numbers) {
        if (joint[key] !== undefined && !isFiniteNumber(joint[key])) {
          errors.push(`Соединение ${joint.id}: поле ${key} должно быть конечным числом.`);
        }
      }
      if (joint.rigidSync !== undefined && typeof joint.rigidSync !== 'boolean') {
        errors.push(`Соединение ${joint.id}: поле rigidSync должно быть логическим.`);
      }
      for (const key of ['phaseA', 'phaseB', 'phaseTarget'] as const) {
        if (joint[key] !== undefined && !isFiniteNumber(joint[key])) {
          errors.push(`Соединение ${joint.id}: поле ${key} должно быть конечным числом.`);
        }
      }
      if (joint.lowerSpringForce !== undefined && !isFiniteNumber(joint.lowerSpringForce)) {
        errors.push(`Соединение ${joint.id}: поле lowerSpringForce должно быть конечным числом.`);
      }
      if (joint.upperSpringForce !== undefined && !isFiniteNumber(joint.upperSpringForce)) {
        errors.push(`Соединение ${joint.id}: поле upperSpringForce должно быть конечным числом.`);
      }
      if (joint.displayWidth !== undefined && !isFiniteNumber(joint.displayWidth)) {
        errors.push(`Соединение ${joint.id}: поле displayWidth должно быть конечным числом.`);
      }
      if (isFiniteNumber(joint.lowerLimit) && isFiniteNumber(joint.upperLimit) && joint.lowerLimit > joint.upperLimit) {
        errors.push(`Соединение ${joint.id}: нижний предел больше верхнего.`);
      }
      if (joint.type === 'distance' && isFiniteNumber(joint.restLength) && !(joint.restLength > 0)) {
        errors.push(`Соединение ${joint.id}: длина покоя должна быть положительной.`);
      }
      joints.push({
        id: joint.id,
        type: joint.type as SceneJointType,
        bodyA,
        bodyB,
        figureA: isFiniteNumber(joint.figureA) ? Number(joint.figureA) : undefined,
        figureB: isFiniteNumber(joint.figureB) ? Number(joint.figureB) : undefined,
        worldA,
        worldB,
        collideConnected: Boolean(joint.collideConnected),
        localAnchorA: anchorA ?? { x: 0, y: 0 },
        localAnchorB: anchorB ?? { x: 0, y: 0 },
        localAngleA: Number(joint.localAngleA ?? 0),
        localAngleB: Number(joint.localAngleB ?? 0),
        enableLimit: Boolean(joint.enableLimit),
        enableMotor: joint.type === 'coupling' || joint.type === 'belt' ? joint.enableMotor !== false : Boolean(joint.enableMotor),
        enableSpring: Boolean(joint.enableSpring),
        restLength: Number(joint.restLength ?? 1),
        lowerLimit: Number(joint.lowerLimit ?? 0),
        upperLimit: Number(joint.upperLimit ?? 0),
        motorSpeed: Number(joint.motorSpeed ?? 0),
        maxMotorForce: Number(joint.maxMotorForce ?? 0),
        hertz: Number(joint.hertz ?? 0),
        dampingRatio: Number(joint.dampingRatio ?? 0),
        linearHertz: Number(joint.linearHertz ?? 0),
        linearDampingRatio: Number(joint.linearDampingRatio ?? 0),
        angularHertz: Number(joint.angularHertz ?? 0),
        angularDampingRatio: Number(joint.angularDampingRatio ?? 0),
        target: Number(joint.target ?? 0),
        brake: Boolean(joint.brake),
        rigidSync: joint.rigidSync === true,
        ...(isFiniteNumber(joint.phaseA) && isFiniteNumber(joint.phaseB) && isFiniteNumber(joint.phaseTarget)
          ? { phaseA: Number(joint.phaseA), phaseB: Number(joint.phaseB), phaseTarget: Number(joint.phaseTarget) }
          : {}),
        lowerSpringForce: Number(joint.lowerSpringForce ?? -1e30),
        upperSpringForce: Number(joint.upperSpringForce ?? 1e30),
        color: readJointColor(joint.color),
        displayWidth: Number(joint.displayWidth ?? 1.6),
      });
    });
  }
  if (errors.length > 0) {
    return { ok: false, error: errors[0] };
  }
  return {
    ok: true,
    document: {
      format: SCENE_FORMAT,
      formatVersion: SCENE_FORMAT_VERSION,
      id: raw.id as string,
      name: raw.name as string,
      bounds: {
        minX: Number(bounds?.minX),
        minY: Number(bounds?.minY),
        maxX: Number(bounds?.maxX),
        maxY: Number(bounds?.maxY),
      },
      walls,
      simulation: {
        physicsHz: Number(simulation?.physicsHz),
        timeScale: Number(simulation?.timeScale),
        substeps: Number(simulation?.substeps),
        gravity: Number(simulation?.gravity),
        ccd: Boolean(simulation?.ccd),
        sleeping: Boolean(simulation?.sleeping),
        workerAuto: Boolean(simulation?.workerAuto),
        workerCount: Number(simulation?.workerCount),
        seed: Number(simulation?.seed),
      },
      camera: {
        x: Number(camera?.x),
        y: Number(camera?.y),
        pixelsPerMeter: Number(camera?.pixelsPerMeter),
      },
      bodies,
      joints,
      materials: Array.isArray(raw.materials) ? raw.materials : [],
      scripts: Array.isArray(raw.scripts) ? raw.scripts : [],
    },
  };
}

export function loadSceneText(text: string): { ok: true; document: SceneDocument } | { ok: false; error: string } {
  try {
    return validateScene(parseSceneText(text));
  } catch {
    return { ok: false, error: 'Файл сцены повреждён или не является JSON.' };
  }
}
