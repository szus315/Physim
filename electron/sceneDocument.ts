export const SCENE_FORMAT = 'physcene';
export const SCENE_FORMAT_VERSION = 6;
export const MIN_CIRCLE_RADIUS = 0.0078125;
export const MIN_BOX_HALF = 0.0078125;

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
  figures: SceneFigureDocument[];
  lifetimeEnabled: boolean;
  lifetimeDuration: number;
  lifetimeRemaining: number;
  emitterId: number;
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
  sensor: boolean;
  contactEvents: boolean;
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
  figureA: number;
  figureB: number;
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
  emitters: SceneEmitterDocument[];
  materials: unknown[];
  scripts: SceneScriptDocument[];
  scriptBindings: SceneScriptBindingDocument[];
  nextScriptId: number;
  scriptGlobals: SceneScriptGlobalDocument[];
}

export interface SceneScriptGlobalDocument {
  name: string;
  type: 'number' | 'boolean' | 'string' | 'null';
  value: string;
}

export const SCRIPT_OWNER_KINDS = [
  'scene',
  'body',
  'figure',
  'revolute',
  'weld',
  'distance',
  'prismatic',
  'wheel',
  'coupling',
  'belt',
  'emitter',
] as const;

export type ScriptOwnerKindName = (typeof SCRIPT_OWNER_KINDS)[number];

export interface SceneScriptDocument {
  id: number;
  name: string;
  ownerKind: ScriptOwnerKindName;
  source: string;
}

export interface SceneScriptBindingDocument {
  ownerKind: ScriptOwnerKindName;
  ownerId: number;
  scriptId: number;
  enabled: boolean;
}

export interface SceneEmitterTemplateDocument {
  shape: 'circle' | 'box' | 'polygon';
  kind: 'static' | 'dynamic';
  color: { r: number; g: number; b: number };
  radius: number;
  halfWidth: number;
  halfHeight: number;
  vertices: Array<{ x: number; y: number }>;
  showBorder: boolean;
  text: string;
  density: number;
  friction: number;
  restitution: number;
  limitRotation: boolean;
  collisionLayers: number;
  sensor: boolean;
  contactEvents: boolean;
  bodyScriptId: number;
  bodyScriptEnabled: boolean;
  figureScriptId: number;
  figureScriptEnabled: boolean;
}

export interface SceneEmitterDocument {
  id: number;
  x: number;
  y: number;
  angle: number;
  enabled: boolean;
  rate: number;
  burst: number;
  speed: number;
  omega: number;
  ttlEnabled: boolean;
  ttlSeconds: number;
  maxAlive: number;
  emitIntervalRemaining: number;
  template: SceneEmitterTemplateDocument;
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
      sensor?: boolean;
      contactEvents?: boolean;
      localX?: number;
      localY?: number;
      localAngle?: number;
    }>;
    lifetimeEnabled?: boolean;
    lifetimeDuration?: number;
    lifetimeRemaining?: number;
    emitterId?: number;
  }>;
  emitters?: Array<{
    id: number;
    x: number;
    y: number;
    angle: number;
    enabled: boolean;
    rate: number;
    burst: number;
    speed: number;
    omega: number;
    ttlEnabled: boolean;
    ttlSeconds: number;
    maxAlive: number;
    emitIntervalRemaining: number;
    template?: {
      shape: number;
      kind: number;
      color: { r: number; g: number; b: number };
      radius: number;
      halfWidth: number;
      halfHeight: number;
      vertices?: Array<{ x: number; y: number }>;
      showBorder?: boolean;
      text?: string;
      density: number;
      friction: number;
      restitution: number;
      limitRotation?: boolean;
      collisionLayers?: number;
      sensor?: boolean;
      contactEvents?: boolean;
      bodyScriptId?: number;
      bodyScriptEnabled?: boolean;
      figureScriptId?: number;
      figureScriptEnabled?: boolean;
    };
  }>;
  scripts?:
    | Array<{ id: number; name: string; ownerKind: string; source: string }>
    | {
        nextScriptId?: number;
        scripts?: Array<{ id: number; name: string; ownerKind: string; source: string }>;
        bindings?: Array<{ ownerKind: string; ownerId: number; scriptId: number; enabled?: boolean }>;
        globals?: Array<{ name: string; type: string; value: string }>;
      };
  scriptBindings?: Array<{ ownerKind: string; ownerId: number; scriptId: number; enabled?: boolean }>;
  nextScriptId?: number;
  scriptGlobals?: Array<{ name: string; type: string; value: string }>;
  joints?: Array<{
    id: number;
    kind: number;
    bodyA: number;
    bodyB: number;
    figureA: number;
    figureB: number;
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
      figures: (body.figures ?? []).map((figure) => ({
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
        sensor: figure.sensor === true,
        contactEvents: figure.sensor === true ? false : figure.contactEvents === true,
        localX: figure.localX ?? 0,
        localY: figure.localY ?? 0,
        localAngle: figure.localAngle ?? 0,
        ...(figure.shape === 2 ? { contour: true } : {}),
      })),
      lifetimeEnabled: body.lifetimeEnabled === true,
      lifetimeDuration: body.lifetimeDuration ?? 0,
      lifetimeRemaining: body.lifetimeRemaining ?? 0,
      emitterId: body.emitterId ?? 0,
    })),
    emitters: (capture.emitters ?? []).map((emitter) => ({
      id: emitter.id,
      x: emitter.x,
      y: emitter.y,
      angle: emitter.angle,
      enabled: emitter.enabled !== false,
      rate: emitter.rate,
      burst: emitter.burst,
      speed: emitter.speed,
      omega: emitter.omega,
      ttlEnabled: emitter.ttlEnabled === true,
      ttlSeconds: emitter.ttlSeconds,
      maxAlive: emitter.maxAlive,
      emitIntervalRemaining: emitter.emitIntervalRemaining,
      template: {
        shape: shapeName(emitter.template?.shape ?? 0),
        kind: (emitter.template?.kind ?? 0) === 1 ? 'static' : 'dynamic',
        color: { ...(emitter.template?.color ?? { r: 200, g: 200, b: 200 }) },
        radius: emitter.template?.radius ?? 0.2,
        halfWidth: emitter.template?.halfWidth ?? 0.25,
        halfHeight: emitter.template?.halfHeight ?? 0.25,
        vertices: (emitter.template?.vertices ?? []).map((vertex) => ({ ...vertex })),
        showBorder: emitter.template?.showBorder !== false,
        text: emitter.template?.text ?? '',
        density: emitter.template?.density ?? 1,
        friction: emitter.template?.friction ?? 0.4,
        restitution: emitter.template?.restitution ?? 0.1,
        limitRotation: emitter.template?.limitRotation !== false,
        collisionLayers: emitter.template?.collisionLayers ?? 1,
        sensor: emitter.template?.sensor === true,
        contactEvents: emitter.template?.sensor === true ? false : emitter.template?.contactEvents === true,
        bodyScriptId: emitter.template?.bodyScriptId ?? 0,
        bodyScriptEnabled: emitter.template?.bodyScriptEnabled !== false,
        figureScriptId: emitter.template?.figureScriptId ?? 0,
        figureScriptEnabled: emitter.template?.figureScriptEnabled !== false,
      },
    })),
    joints: (capture.joints ?? []).map((joint) => ({
      id: joint.id,
      type: jointTypeName(joint.kind),
      bodyA: joint.bodyA,
      bodyB: joint.bodyB,
      figureA: joint.bodyA === 0 ? 0 : Number(joint.figureA),
      figureB: joint.bodyB === 0 ? 0 : Number(joint.figureB),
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
    scripts: nativeScripts(capture).scripts,
    scriptBindings: nativeScripts(capture).bindings,
    nextScriptId: nativeScripts(capture).nextScriptId,
    scriptGlobals: nativeScripts(capture).globals,
  };
}

function isScriptOwnerKind(value: string): value is ScriptOwnerKindName {
  return (SCRIPT_OWNER_KINDS as readonly string[]).includes(value);
}

function nativeScripts(capture: NativeSceneCapture): {
  scripts: SceneScriptDocument[];
  bindings: SceneScriptBindingDocument[];
  nextScriptId: number;
  globals: SceneScriptGlobalDocument[];
} {
  const raw = capture.scripts;
  const resources = Array.isArray(raw) ? raw : raw?.scripts ?? [];
  const bindings = Array.isArray(raw) ? capture.scriptBindings ?? [] : raw?.bindings ?? capture.scriptBindings ?? [];
  const rawGlobals = !Array.isArray(raw) && raw?.globals ? raw.globals : capture.scriptGlobals ?? [];
  const scripts: SceneScriptDocument[] = [];
  for (const item of resources) {
    if (!isScriptOwnerKind(item.ownerKind)) {
      continue;
    }
    scripts.push({ id: item.id, name: item.name, ownerKind: item.ownerKind, source: item.source });
  }
  const parsedBindings: SceneScriptBindingDocument[] = [];
  for (const item of bindings) {
    if (!isScriptOwnerKind(item.ownerKind)) {
      continue;
    }
    parsedBindings.push({
      ownerKind: item.ownerKind,
      ownerId: item.ownerId,
      scriptId: item.scriptId,
      enabled: item.enabled !== false,
    });
  }
  const nextScriptId = (!Array.isArray(raw) && raw?.nextScriptId) || capture.nextScriptId || scripts.reduce((max, script) => Math.max(max, script.id + 1), 1);
  const globals: SceneScriptGlobalDocument[] = [];
  for (const item of rawGlobals) {
    if (item.type === 'number' || item.type === 'boolean' || item.type === 'string' || item.type === 'null') {
      globals.push({ name: item.name, type: item.type, value: item.value ?? '' });
    }
  }
  return { scripts, bindings: parsedBindings, nextScriptId, globals };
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
        sensor: figure.sensor === true,
        contactEvents: figure.sensor === true ? false : figure.contactEvents === true,
        localX: figure.localX,
        localY: figure.localY,
        localAngle: figure.localAngle,
      })),
      lifetimeEnabled: body.lifetimeEnabled === true,
      lifetimeDuration: body.lifetimeDuration ?? 0,
      lifetimeRemaining: body.lifetimeRemaining ?? 0,
      emitterId: body.emitterId ?? 0,
    })),
    emitters: (document.emitters ?? []).map((emitter) => ({
      id: emitter.id,
      x: emitter.x,
      y: emitter.y,
      angle: emitter.angle,
      enabled: emitter.enabled,
      rate: emitter.rate,
      burst: emitter.burst,
      speed: emitter.speed,
      omega: emitter.omega,
      ttlEnabled: emitter.ttlEnabled,
      ttlSeconds: emitter.ttlSeconds,
      maxAlive: emitter.maxAlive,
      emitIntervalRemaining: emitter.emitIntervalRemaining,
      template: {
        shape: shapeCode(emitter.template.shape),
        kind: emitter.template.kind === 'static' ? 1 : 0,
        color: { ...emitter.template.color },
        radius: emitter.template.radius,
        halfWidth: emitter.template.halfWidth,
        halfHeight: emitter.template.halfHeight,
        vertices: emitter.template.vertices.map((vertex) => ({ ...vertex })),
        showBorder: emitter.template.showBorder,
        text: emitter.template.text,
        density: emitter.template.density,
        friction: emitter.template.friction,
        restitution: emitter.template.restitution,
        limitRotation: emitter.template.limitRotation,
        collisionLayers: emitter.template.collisionLayers,
        sensor: emitter.template.sensor,
        contactEvents: emitter.template.sensor ? false : emitter.template.contactEvents,
        bodyScriptId: emitter.template.bodyScriptId ?? 0,
        bodyScriptEnabled: emitter.template.bodyScriptEnabled !== false,
        figureScriptId: emitter.template.figureScriptId ?? 0,
        figureScriptEnabled: emitter.template.figureScriptEnabled !== false,
      },
    })),
    joints: document.joints.map((joint) => ({
      id: joint.id,
      kind: jointTypeCode(joint.type),
      bodyA: joint.worldA ? 0 : joint.bodyA,
      bodyB: joint.worldB ? 0 : joint.bodyB,
      figureA: joint.worldA ? 0 : joint.figureA,
      figureB: joint.worldB ? 0 : joint.figureB,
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
    scripts: {
      nextScriptId: document.nextScriptId ?? 1,
      scripts: (document.scripts ?? []).map((script) => ({ ...script })),
      bindings: (document.scriptBindings ?? []).map((binding) => ({ ...binding })),
      globals: (document.scriptGlobals ?? []).map((item) => ({ ...item })),
    },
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
  if (raw.formatVersion !== SCENE_FORMAT_VERSION) {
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
      if (body.shape === 'circle' && isFiniteNumber(body.radius) && !(body.radius >= MIN_CIRCLE_RADIUS)) {
        errors.push(`Тело ${body.id}: радиус меньше допустимого минимума.`);
      }
      if (body.shape === 'box' && isFiniteNumber(body.halfWidth) && isFiniteNumber(body.halfHeight)) {
        if (!(body.halfWidth >= MIN_BOX_HALF) || !(body.halfHeight >= MIN_BOX_HALF)) {
          errors.push(`Тело ${body.id}: размеры коробки меньше допустимого минимума.`);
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
          if (figure.shape === 'circle' && isFiniteNumber(figure.radius) && !(figure.radius >= MIN_CIRCLE_RADIUS)) {
            errors.push(`Тело ${body.id}: радиус фигуры меньше допустимого минимума.`);
          }
          if (figure.shape === 'box' && isFiniteNumber(figure.halfWidth) && isFiniteNumber(figure.halfHeight)) {
            if (!(Number(figure.halfWidth) >= MIN_BOX_HALF) || !(Number(figure.halfHeight) >= MIN_BOX_HALF)) {
              errors.push(`Тело ${body.id}: размеры фигуры меньше допустимого минимума.`);
            }
          }
          if (typeof figure.sensor !== 'boolean' || typeof figure.contactEvents !== 'boolean') {
            errors.push(`Тело ${body.id}: у фигуры должны быть флаги sensor и contactEvents.`);
          }
          if (figure.sensor === true && figure.contactEvents === true) {
            errors.push(`Тело ${body.id}: сенсор не может включать события столкновений.`);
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
            sensor: figure.sensor === true,
            contactEvents: figure.sensor === true ? false : figure.contactEvents === true,
            localX: Number(figure.localX ?? 0),
            localY: Number(figure.localY ?? 0),
            localAngle: Number(figure.localAngle ?? 0),
            contour: figure.shape === 'polygon' ? figure.contour === true : undefined,
          });
        });
        if (figures.length > 32) {
          errors.push(`Тело ${body.id}: слишком много фигур.`);
        }
      } else {
        errors.push(`Тело ${body.id}: нет списка фигур.`);
      }
      if (figures.length > 0) {
        const primary = figures[0];
        bodies.push({
          id: body.id as number,
          kind: body.kind as SceneBodyDocument['kind'],
          shape: primary.shape,
          heavy: Boolean(body.heavy),
          color: { ...primary.color },
          showBorder: primary.showBorder,
          text: primary.text,
          radius: primary.radius,
          halfWidth: primary.halfWidth,
          halfHeight: primary.halfHeight,
          vertices: primary.vertices.map((vertex) => ({ ...vertex })),
          x: Number(body.x),
          y: Number(body.y),
          angle: Number(body.angle),
          vx: Number(body.vx),
          vy: Number(body.vy),
          omega: Number(body.omega),
          density: primary.density,
          friction: primary.friction,
          restitution: primary.restitution,
          mass: Number(body.mass),
          inertia: Number(body.inertia),
          linearDamping: Number(body.linearDamping),
          angularDamping: Number(body.angularDamping),
          awake: Boolean(body.awake),
          limitRotation: figures.length > 1 ? true : primary.limitRotation !== false,
          collisionLayers: primary.collisionLayers ?? 1,
          contour: primary.shape === 'polygon' ? true : undefined,
          figures,
          lifetimeEnabled: body.lifetimeEnabled === true,
          lifetimeDuration: isFiniteNumber(body.lifetimeDuration) ? Number(body.lifetimeDuration) : 0,
          lifetimeRemaining: isFiniteNumber(body.lifetimeRemaining) ? Number(body.lifetimeRemaining) : 0,
          emitterId: isFiniteNumber(body.emitterId) ? Number(body.emitterId) : 0,
        });
        if (body.lifetimeEnabled !== undefined && typeof body.lifetimeEnabled !== 'boolean') {
          errors.push(`Тело ${body.id}: некорректный флаг времени жизни.`);
        }
        if (body.lifetimeEnabled === true) {
          if (!isFiniteNumber(body.lifetimeDuration) || Number(body.lifetimeDuration) <= 0 || Number(body.lifetimeDuration) > 1e6) {
            errors.push(`Тело ${body.id}: некорректное время жизни.`);
          }
          if (
            !isFiniteNumber(body.lifetimeRemaining) ||
            Number(body.lifetimeRemaining) < 0 ||
            Number(body.lifetimeRemaining) > Number(body.lifetimeDuration) + 0.02
          ) {
            errors.push(`Тело ${body.id}: некорректный остаток времени жизни.`);
          }
        }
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
      const figureA = Number(joint.figureA);
      const figureB = Number(joint.figureB);
      if (!Number.isInteger(figureA) || !Number.isInteger(figureB) || figureA < 0 || figureB < 0 || figureA > 0xffffffff || figureB > 0xffffffff) {
        errors.push(`Соединение ${joint.id}: некорректный id фигуры.`);
      }
      if ((worldA && figureA !== 0) || (worldB && figureB !== 0) || (!worldA && figureA < 1) || (!worldB && figureB < 1)) {
        errors.push(`Соединение ${joint.id}: у стороны соединения должен быть корректный figureId.`);
      }
      if (!worldA && figureOwner(figureA) !== bodyA) {
        errors.push(`Соединение ${joint.id}: фигура A не принадлежит телу A.`);
      }
      if (!worldB && figureOwner(figureB) !== bodyB) {
        errors.push(`Соединение ${joint.id}: фигура B не принадлежит телу B.`);
      }
      if (joint.type === 'belt') {
        const pulley = (bodyId: number, figureId: number) => {
          const body = bodies.find((item) => item.id === bodyId);
          const figures = body?.figures ?? [];
          return figures.find((figure) => figure.id === figureId && figure.shape === 'circle' && Math.hypot(figure.localX, figure.localY) <= 1e-3);
        };
        if (!pulley(bodyA, figureA) || !pulley(bodyB, figureB)) {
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
        figureA: worldA ? 0 : Number(joint.figureA),
        figureB: worldB ? 0 : Number(joint.figureB),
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
  const emitters: SceneEmitterDocument[] = [];
  const emitterIds = new Set<number>();
  const rawEmitters = raw.emitters === undefined ? [] : raw.emitters;
  if (!Array.isArray(rawEmitters)) {
    errors.push('Список генераторов повреждён.');
  } else {
    rawEmitters.forEach((entry, index) => {
      if (!entry || typeof entry !== 'object') {
        errors.push(`Генератор ${index} повреждён.`);
        return;
      }
      const emitter = entry as Record<string, unknown>;
      if (!isFiniteNumber(emitter.id) || emitter.id < 1 || !Number.isInteger(emitter.id) || emitterIds.has(emitter.id)) {
        errors.push(`Генератор ${index}: некорректный id.`);
        return;
      }
      emitterIds.add(emitter.id);
      if (
        !isFiniteNumber(emitter.x) ||
        !isFiniteNumber(emitter.y) ||
        !isFiniteNumber(emitter.angle) ||
        !isFiniteNumber(emitter.rate) ||
        Number(emitter.rate) <= 0 ||
        Number(emitter.rate) > 1000 ||
        !isFiniteNumber(emitter.burst) ||
        !Number.isInteger(emitter.burst) ||
        Number(emitter.burst) < 1 ||
        Number(emitter.burst) > 32 ||
        !isFiniteNumber(emitter.speed) ||
        !isFiniteNumber(emitter.omega) ||
        !isFiniteNumber(emitter.maxAlive) ||
        !Number.isInteger(emitter.maxAlive) ||
        Number(emitter.maxAlive) < 1 ||
        Number(emitter.maxAlive) > 10000 ||
        !isFiniteNumber(emitter.emitIntervalRemaining) ||
        Number(emitter.emitIntervalRemaining) < 0
      ) {
        errors.push(`Генератор ${emitter.id}: некорректные параметры выпуска.`);
        return;
      }
      if (typeof emitter.enabled !== 'boolean' || typeof emitter.ttlEnabled !== 'boolean' || !isFiniteNumber(emitter.ttlSeconds)) {
        errors.push(`Генератор ${emitter.id}: некорректные флаги.`);
        return;
      }
      if (
        emitter.ttlEnabled &&
        (!isFiniteNumber(emitter.ttlSeconds) || Number(emitter.ttlSeconds) < 1.0e-6 || Number(emitter.ttlSeconds) > 1.0e6)
      ) {
        errors.push(`Генератор ${emitter.id}: некорректное время жизни экземпляров.`);
        return;
      }
      if (!Number.isFinite(1 / Number(emitter.rate))) {
        errors.push(`Генератор ${emitter.id}: период выпуска должен быть конечным.`);
        return;
      }
      if (!emitter.template || typeof emitter.template !== 'object') {
        errors.push(`Генератор ${emitter.id}: шаблон повреждён.`);
        return;
      }
      const templ = emitter.template as Record<string, unknown>;
      if (templ.shape !== 'box' && templ.shape !== 'polygon' && templ.shape !== 'circle') {
        errors.push(`Генератор ${emitter.id}: неизвестная форма шаблона.`);
        return;
      }
      if (templ.kind !== 'static' && templ.kind !== 'dynamic') {
        errors.push(`Генератор ${emitter.id}: неизвестный тип шаблона.`);
        return;
      }
      const color = templ.color as Record<string, unknown> | undefined;
      if (!color || !isByte(color.r) || !isByte(color.g) || !isByte(color.b)) {
        errors.push(`Генератор ${emitter.id}: некорректный цвет шаблона.`);
        return;
      }
      const vertices: Array<{ x: number; y: number }> = [];
      if (!Array.isArray(templ.vertices)) {
        errors.push(`Генератор ${emitter.id}: нет вершин шаблона.`);
        return;
      }
      templ.vertices.forEach((vertex, vertexIndex) => {
        const parsed = readVec(vertex, `Генератор ${emitter.id} вершина ${vertexIndex}`, errors);
        if (parsed) {
          vertices.push(parsed);
        }
      });
      if (
        !isFiniteNumber(templ.radius) ||
        !isFiniteNumber(templ.halfWidth) ||
        !isFiniteNumber(templ.halfHeight) ||
        !isFiniteNumber(templ.density) ||
        !(Number(templ.density) > 0) ||
        !isFiniteNumber(templ.friction) ||
        Number(templ.friction) < 0 ||
        !isFiniteNumber(templ.restitution) ||
        Number(templ.restitution) < 0
      ) {
        errors.push(`Генератор ${emitter.id}: некорректная геометрия или материал шаблона.`);
        return;
      }
      if (templ.shape === 'circle' && !(Number(templ.radius) >= MIN_CIRCLE_RADIUS && Number(templ.radius) <= 10000)) {
        errors.push(`Генератор ${emitter.id}: радиус шаблона вне допустимого диапазона.`);
        return;
      }
      if (
        templ.shape === 'box' &&
        (!(Number(templ.halfWidth) >= MIN_BOX_HALF && Number(templ.halfWidth) <= 10000) ||
          !(Number(templ.halfHeight) >= MIN_BOX_HALF && Number(templ.halfHeight) <= 10000))
      ) {
        errors.push(`Генератор ${emitter.id}: размеры шаблона вне допустимого диапазона.`);
        return;
      }
      if (templ.shape === 'polygon' && (vertices.length < 3 || vertices.length > 128)) {
        errors.push(`Генератор ${emitter.id}: полигон шаблона должен иметь 3–128 вершин.`);
        return;
      }
      if (typeof templ.sensor !== 'boolean' || typeof templ.contactEvents !== 'boolean') {
        errors.push(`Генератор ${emitter.id}: у шаблона должны быть флаги sensor и contactEvents.`);
        return;
      }
      if (typeof templ.showBorder !== 'boolean' || typeof templ.limitRotation !== 'boolean' || typeof templ.text !== 'string') {
        errors.push(`Генератор ${emitter.id}: шаблон повреждён.`);
        return;
      }
      if (templ.sensor === true && templ.contactEvents === true) {
        errors.push(`Генератор ${emitter.id}: сенсор не может включать события столкновений.`);
        return;
      }
      if (
        !isFiniteNumber(templ.collisionLayers) ||
        !Number.isInteger(templ.collisionLayers) ||
        Number(templ.collisionLayers) < 0 ||
        Number(templ.collisionLayers) > 65535
      ) {
        errors.push(`Генератор ${emitter.id}: слои столкновений шаблона должны быть целым числом от 0 до 65535.`);
        return;
      }
      emitters.push({
        id: Number(emitter.id),
        x: Number(emitter.x),
        y: Number(emitter.y),
        angle: Number(emitter.angle),
        enabled: Boolean(emitter.enabled),
        rate: Number(emitter.rate),
        burst: Number(emitter.burst),
        speed: Number(emitter.speed),
        omega: Number(emitter.omega),
        ttlEnabled: Boolean(emitter.ttlEnabled),
        ttlSeconds: Number(emitter.ttlSeconds),
        maxAlive: Number(emitter.maxAlive),
        emitIntervalRemaining: Number(emitter.emitIntervalRemaining),
        template: {
          shape: templ.shape,
          kind: templ.kind,
          color: { r: Number(color.r), g: Number(color.g), b: Number(color.b) },
          radius: Number(templ.radius),
          halfWidth: Number(templ.halfWidth),
          halfHeight: Number(templ.halfHeight),
          vertices,
          showBorder: templ.showBorder,
          text: templ.text,
          density: Number(templ.density),
          friction: Number(templ.friction),
          restitution: Number(templ.restitution),
          limitRotation: templ.limitRotation,
          collisionLayers: Number(templ.collisionLayers),
          sensor: templ.sensor,
          contactEvents: templ.sensor === true ? false : templ.contactEvents,
          bodyScriptId: Number.isInteger(templ.bodyScriptId) ? Number(templ.bodyScriptId) : 0,
          bodyScriptEnabled: templ.bodyScriptEnabled !== false,
          figureScriptId: Number.isInteger(templ.figureScriptId) ? Number(templ.figureScriptId) : 0,
          figureScriptEnabled: templ.figureScriptEnabled !== false,
        },
      });
    });
  }
  for (const body of bodies) {
    if (body.emitterId !== 0 && !emitterIds.has(body.emitterId)) {
      errors.push(`Тело ${body.id}: ссылка на отсутствующий генератор.`);
    }
  }
  const scripts: SceneScriptDocument[] = [];
  const scriptBindings: SceneScriptBindingDocument[] = [];
  const scriptIds = new Set<number>();
  const scriptNames = new Set<string>();
  if (raw.scripts !== undefined && !Array.isArray(raw.scripts)) {
    errors.push('Поле scripts должно быть массивом.');
  } else {
    for (const item of (raw.scripts ?? []) as unknown[]) {
      if (!item || typeof item !== 'object') {
        errors.push('Повреждённая запись скрипта.');
        continue;
      }
      const script = item as Record<string, unknown>;
      if (!Number.isInteger(script.id) || Number(script.id) <= 0 || scriptIds.has(Number(script.id))) {
        errors.push('Повторяющийся или пустой идентификатор скрипта.');
        continue;
      }
      if (typeof script.name !== 'string' || script.name.trim().length === 0 || script.name.length > 80 || scriptNames.has(script.name)) {
        errors.push('Имя скрипта пустое, слишком длинное или не уникально.');
        continue;
      }
      if (typeof script.ownerKind !== 'string' || !isScriptOwnerKind(script.ownerKind)) {
        errors.push(`Скрипт ${String(script.name)}: неизвестный тип владельца.`);
        continue;
      }
      if (typeof script.source !== 'string' || script.source.length > 256 * 1024) {
        errors.push(`Скрипт ${script.name}: исходник отсутствует или слишком большой.`);
        continue;
      }
      scriptIds.add(Number(script.id));
      scriptNames.add(script.name);
      scripts.push({
        id: Number(script.id),
        name: script.name,
        ownerKind: script.ownerKind,
        source: script.source,
      });
    }
  }
  const figureIds = new Set(bodies.flatMap((body) => body.figures.map((figure) => figure.id)));
  const jointById = new Map(joints.map((joint) => [joint.id, joint]));
  const bindingOwners = new Set<string>();
  if (raw.scriptBindings !== undefined && !Array.isArray(raw.scriptBindings)) {
    errors.push('Поле scriptBindings должно быть массивом.');
  } else {
    for (const item of (raw.scriptBindings ?? []) as unknown[]) {
      if (!item || typeof item !== 'object') {
        errors.push('Повреждённая привязка скрипта.');
        continue;
      }
      const binding = item as Record<string, unknown>;
      if (typeof binding.ownerKind !== 'string' || !isScriptOwnerKind(binding.ownerKind) || !Number.isInteger(binding.ownerId) || !Number.isInteger(binding.scriptId)) {
        errors.push('Повреждённая привязка скрипта.');
        continue;
      }
      const ownerKey = `${binding.ownerKind}:${String(binding.ownerId)}`;
      if (bindingOwners.has(ownerKey)) {
        errors.push('У сущности больше одной привязки скрипта.');
        continue;
      }
      const script = scripts.find((entry) => entry.id === Number(binding.scriptId));
      if (!script || script.ownerKind !== binding.ownerKind) {
        errors.push('Привязка ссылается на отсутствующий или несовместимый скрипт.');
        continue;
      }
      if (binding.ownerKind === 'scene') {
        if (Number(binding.ownerId) !== 0) {
          errors.push('Привязка сцены должна иметь нулевой идентификатор.');
          continue;
        }
      } else if (Number(binding.ownerId) <= 0) {
        errors.push('Привязка сущности должна иметь ненулевой идентификатор.');
        continue;
      } else if (binding.ownerKind === 'body' && !bodies.some((body) => body.id === Number(binding.ownerId))) {
        errors.push('Привязка ссылается на отсутствующее тело.');
        continue;
      } else if (binding.ownerKind === 'figure' && !figureIds.has(Number(binding.ownerId))) {
        errors.push('Привязка ссылается на отсутствующую фигуру.');
        continue;
      } else if (binding.ownerKind === 'emitter' && !emitterIds.has(Number(binding.ownerId))) {
        errors.push('Привязка ссылается на отсутствующий генератор.');
        continue;
      } else if (
        binding.ownerKind === 'revolute' ||
        binding.ownerKind === 'weld' ||
        binding.ownerKind === 'distance' ||
        binding.ownerKind === 'prismatic' ||
        binding.ownerKind === 'wheel' ||
        binding.ownerKind === 'coupling' ||
        binding.ownerKind === 'belt'
      ) {
        const joint = jointById.get(Number(binding.ownerId));
        if (!joint || joint.type !== binding.ownerKind) {
          errors.push('Привязка ссылается на отсутствующее или несовместимое соединение.');
          continue;
        }
      }
      if (typeof binding.enabled !== 'boolean') {
        errors.push('У привязки скрипта должен быть флаг enabled.');
        continue;
      }
      bindingOwners.add(ownerKey);
      scriptBindings.push({
        ownerKind: binding.ownerKind,
        ownerId: Number(binding.ownerId),
        scriptId: Number(binding.scriptId),
        enabled: binding.enabled,
      });
    }
  }
  for (const emitter of emitters) {
    if (emitter.template.bodyScriptId !== 0) {
      const script = scripts.find((entry) => entry.id === emitter.template.bodyScriptId);
      if (!script || script.ownerKind !== 'body') {
        errors.push(`Генератор ${emitter.id}: шаблон ссылается на несовместимый скрипт тела.`);
      }
    }
    if (emitter.template.figureScriptId !== 0) {
      const script = scripts.find((entry) => entry.id === emitter.template.figureScriptId);
      if (!script || script.ownerKind !== 'figure') {
        errors.push(`Генератор ${emitter.id}: шаблон ссылается на несовместимый скрипт фигуры.`);
      }
    }
  }
  const nextScriptId = raw.nextScriptId === undefined ? scripts.reduce((max, script) => Math.max(max, script.id + 1), 1) : Number(raw.nextScriptId);
  if (!Number.isInteger(nextScriptId) || nextScriptId <= 0) {
    errors.push('Некорректный nextScriptId.');
  }
  const scriptGlobals: SceneScriptGlobalDocument[] = [];
  const globalNames = new Set<string>();
  const reservedGlobals = new Set(['tick', 'dt', 'time', 'hz', 'timeScale', 'constructor', 'prototype', '__proto__', 'eval', 'arguments', 'undefined', 'NaN', 'Infinity']);
  if (raw.scriptGlobals !== undefined && !Array.isArray(raw.scriptGlobals)) {
    errors.push('Поле scriptGlobals должно быть массивом.');
  } else {
    for (const item of (raw.scriptGlobals ?? []) as unknown[]) {
      if (!item || typeof item !== 'object') {
        errors.push('Повреждённая глобальная переменная.');
        continue;
      }
      const decl = item as Record<string, unknown>;
      if (typeof decl.name !== 'string' || !/^[A-Za-z_$][A-Za-z0-9_$]*$/.test(decl.name) || reservedGlobals.has(decl.name) || globalNames.has(decl.name)) {
        errors.push('Имя глобальной переменной недопустимо или повторяется.');
        continue;
      }
      if (decl.type !== 'number' && decl.type !== 'boolean' && decl.type !== 'string' && decl.type !== 'null') {
        errors.push(`Глобальная переменная ${decl.name}: неизвестный тип.`);
        continue;
      }
      const value = typeof decl.value === 'string' ? decl.value : '';
      if (decl.type === 'number' && (!Number.isFinite(Number(value)) || value.trim() === '')) {
        errors.push(`Глобальная переменная ${decl.name}: ожидается конечное число.`);
        continue;
      }
      if (decl.type === 'boolean' && value !== 'true' && value !== 'false') {
        errors.push(`Глобальная переменная ${decl.name}: ожидается true или false.`);
        continue;
      }
      globalNames.add(decl.name);
      scriptGlobals.push({ name: decl.name, type: decl.type, value: decl.type === 'null' ? 'null' : value });
    }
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
      emitters,
      materials: Array.isArray(raw.materials) ? raw.materials : [],
      scripts,
      scriptBindings,
      nextScriptId,
      scriptGlobals,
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
