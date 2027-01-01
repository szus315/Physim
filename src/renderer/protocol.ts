export const SNAPSHOT_MAGIC = 0x4d595350;
export const STATIC_MAGIC = 0x54415453;
export const STATIC_SCENE_VERSION = 10;
export const SNAPSHOT_VERSION = 3;
export const SNAPSHOT_HEADER_SIZE = 132;
export const SNAPSHOT_BODY_SIZE = 32;

export const FlagSleeping = 1 << 0;
export const FlagHeavy = 1 << 1;
export const FlagStatic = 1 << 2;
export const FlagGrabbed = 1 << 3;

export type ShapeKind = 0 | 1 | 2;

export type JointKind = 0 | 1 | 2 | 3 | 4 | 5 | 6;

export interface StaticJoint {
  id: number;
  kind: JointKind;
  bodyA: number;
  bodyB: number;
  figureA?: number;
  figureB?: number;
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
  lowerSpringForce: number;
  upperSpringForce: number;
  color: string;
  displayWidth: number;
}

export function ownerBodyId(body: StaticBody): number {
  return body.bodyId ?? body.id;
}

export function uniqueBodyIds(bodies: StaticBody[]): number[] {
  return [...new Set(bodies.map(ownerBodyId))];
}

export interface StaticBody {
  id: number;
  bodyId?: number;
  shape: ShapeKind;
  kind: number;
  heavy: boolean;
  localX?: number;
  localY?: number;
  localAngle?: number;
  color: string;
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
}

export interface SnapshotHeader {
  sequence: number;
  bodyCount: number;
  staticGeneration: number;
  paused: boolean;
  simTime: number;
  achievedSpeed: number;
  achievedHz: number;
  stepMs: number;
  lagMs: number;
  droppedSteps: number;
  contactCount: number;
  awakeCount: number;
  physicsHz: number;
  timeScale: number;
  substeps: number;
  workerCount: number;
  dragActive: boolean;
  dragBodyId: number;
  grabX: number;
  grabY: number;
  cursorX: number;
  cursorY: number;
  boundsMinX: number;
  boundsMinY: number;
  boundsMaxX: number;
  boundsMaxY: number;
  wallLeft: boolean;
  wallRight: boolean;
  wallBottom: boolean;
  wallTop: boolean;
  droppedStepsInterval: number;
  backlogSteps: number;
}

export interface DynamicBody {
  id: number;
  x: number;
  y: number;
  angle: number;
  flags: number;
  vx: number;
  vy: number;
  omega: number;
}

export interface Snapshot {
  header: SnapshotHeader;
  bodies: DynamicBody[];
}

function asBytes(data: ArrayBuffer | Uint8Array): Uint8Array {
  return data instanceof Uint8Array ? data : new Uint8Array(data);
}

export interface StaticEmitter {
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
  template: {
    shape: ShapeKind;
    kind: number;
    color: string;
    radius: number;
    halfWidth: number;
    halfHeight: number;
    vertices: Array<{ x: number; y: number }>;
    density: number;
    friction: number;
    restitution: number;
    limitRotation: boolean;
    collisionLayers: number;
    sensor: boolean;
    contactEvents: boolean;
    showBorder: boolean;
    text: string;
    bodyScriptId: number;
    bodyScriptEnabled: boolean;
    figureScriptId: number;
    figureScriptEnabled: boolean;
  };
}

export function parseStaticScene(data: ArrayBuffer | Uint8Array): {
  generation: number;
  bodies: StaticBody[];
  joints: StaticJoint[];
  emitters: StaticEmitter[];
} {
  const bytes = asBytes(data);
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (view.byteLength < 16) {
    throw new Error('static scene buffer is too small');
  }
  const magic = view.getUint32(0, true);
  if (magic !== STATIC_MAGIC) {
    throw new Error('invalid static scene magic');
  }
  const version = view.getUint32(4, true);
  if (version !== STATIC_SCENE_VERSION) {
    throw new Error('invalid static scene version');
  }
  const generation = view.getUint32(8, true);
  const figureCount = view.getUint32(12, true);
  const bodies: StaticBody[] = [];
  let offset = 16;
  if (offset + 4 > view.byteLength) {
    throw new Error('static scene body header is missing');
  }
  const physicsBodyCount = view.getUint32(offset, true);
  offset += 4;
  offset += physicsBodyCount * 7;
  if (offset > view.byteLength) {
    throw new Error('static scene body table is truncated');
  }
  for (let i = 0; i < figureCount; i += 1) {
    const id = view.getUint32(offset, true);
    const bodyId = view.getUint32(offset + 4, true);
    const shape = view.getUint8(offset + 8) as ShapeKind;
    const kind = view.getUint8(offset + 9);
    const heavy = view.getUint8(offset + 10) !== 0;
    const vertexCount = view.getUint8(offset + 11);
    if (vertexCount > 128) {
      throw new Error('static scene polygon has too many vertices');
    }
    const r = view.getUint8(offset + 12);
    const g = view.getUint8(offset + 13);
    const b = view.getUint8(offset + 14);
    const limitRotation = view.getUint8(offset + 15) !== 0;
    const radius = view.getFloat32(offset + 16, true);
    const halfWidth = view.getFloat32(offset + 20, true);
    const halfHeight = view.getFloat32(offset + 24, true);
    const localX = view.getFloat32(offset + 28, true);
    const localY = view.getFloat32(offset + 32, true);
    const localAngle = view.getFloat32(offset + 36, true);
    offset += 40;
    const vertices: Array<{ x: number; y: number }> = [];
    for (let v = 0; v < vertexCount; v += 1) {
      vertices.push({
        x: view.getFloat32(offset, true),
        y: view.getFloat32(offset + 4, true),
      });
      offset += 8;
    }
    const showBorder = view.getUint8(offset) !== 0;
    const textLen = view.getUint16(offset + 1, true);
    offset += 3;
    const textBytes = bytes.subarray(offset, offset + textLen);
    offset += textLen;
    const text = new TextDecoder().decode(textBytes);
    const density = view.getFloat32(offset, true);
    const friction = view.getFloat32(offset + 4, true);
    const restitution = view.getFloat32(offset + 8, true);
    const collisionLayers = view.getUint16(offset + 12, true);
    offset += 14;
    if (offset + 2 > view.byteLength) {
      throw new Error('static scene figure flags are truncated');
    }
    const sensor = view.getUint8(offset) !== 0;
    const contactEvents = view.getUint8(offset + 1) !== 0;
    offset += 2;
    bodies.push({
      id,
      bodyId,
      shape,
      kind,
      heavy,
      localX,
      localY,
      localAngle,
      color: `rgb(${r}, ${g}, ${b})`,
      radius,
      halfWidth,
      halfHeight,
      vertices,
      showBorder,
      text,
      density,
      friction,
      restitution,
      limitRotation: shape === 0 ? limitRotation : true,
      collisionLayers,
      sensor,
      contactEvents,
    });
  }
  const joints: StaticJoint[] = [];
  if (offset + 4 > view.byteLength) {
    throw new Error('static scene joints header is missing');
  }
  const jointCount = view.getUint32(offset, true);
  offset += 4;
  for (let i = 0; i < jointCount; i += 1) {
    if (offset + 112 > view.byteLength) {
      throw new Error('static scene joint is truncated');
    }
    const flags = view.getUint8(offset + 5);
    const kind = view.getUint8(offset + 4);
    if (kind > 6) {
      throw new Error('static scene joint kind is invalid');
    }
    joints.push({
      id: view.getUint32(offset, true),
      kind: kind as JointKind,
      collideConnected: (flags & 1) !== 0,
      enableLimit: (flags & 2) !== 0,
      enableMotor: (flags & 4) !== 0,
      enableSpring: (flags & 8) !== 0,
      bodyA: view.getUint32(offset + 8, true),
      bodyB: view.getUint32(offset + 12, true),
      figureA: view.getUint32(offset + 16, true),
      figureB: view.getUint32(offset + 20, true),
      localAnchorA: { x: view.getFloat32(offset + 24, true), y: view.getFloat32(offset + 28, true) },
      localAnchorB: { x: view.getFloat32(offset + 32, true), y: view.getFloat32(offset + 36, true) },
      localAngleA: view.getFloat32(offset + 40, true),
      localAngleB: view.getFloat32(offset + 44, true),
      restLength: view.getFloat32(offset + 48, true),
      lowerLimit: view.getFloat32(offset + 52, true),
      upperLimit: view.getFloat32(offset + 56, true),
      motorSpeed: view.getFloat32(offset + 60, true),
      maxMotorForce: view.getFloat32(offset + 64, true),
      hertz: view.getFloat32(offset + 68, true),
      dampingRatio: view.getFloat32(offset + 72, true),
      linearHertz: view.getFloat32(offset + 76, true),
      linearDampingRatio: view.getFloat32(offset + 80, true),
      angularHertz: view.getFloat32(offset + 84, true),
      angularDampingRatio: view.getFloat32(offset + 88, true),
      target: view.getFloat32(offset + 92, true),
      brake: (flags & 16) !== 0,
      rigidSync: (flags & 32) !== 0,
      lowerSpringForce: view.getFloat32(offset + 96, true),
      upperSpringForce: view.getFloat32(offset + 100, true),
      color: `rgb(${view.getUint8(offset + 104)}, ${view.getUint8(offset + 105)}, ${view.getUint8(offset + 106)})`,
      displayWidth: view.getFloat32(offset + 108, true),
    });
    offset += 112;
  }
  const emitters: StaticEmitter[] = [];
  if (offset + 4 > view.byteLength) {
    throw new Error('static scene emitters header is missing');
  }
  const emitterCount = view.getUint32(offset, true);
  offset += 4;
  for (let i = 0; i < emitterCount; i += 1) {
    if (offset + 64 > view.byteLength) {
      throw new Error('static scene emitter is truncated');
    }
    const id = view.getUint32(offset, true);
    const x = view.getFloat32(offset + 4, true);
    const y = view.getFloat32(offset + 8, true);
    const angle = view.getFloat32(offset + 12, true);
    const enabled = view.getUint8(offset + 16) !== 0;
    const rate = view.getFloat32(offset + 17, true);
    const burst = view.getInt32(offset + 21, true);
    const speed = view.getFloat32(offset + 25, true);
    const omega = view.getFloat32(offset + 29, true);
    const ttlEnabled = view.getUint8(offset + 33) !== 0;
    const ttlSeconds = view.getFloat32(offset + 34, true);
    const maxAlive = view.getInt32(offset + 38, true);
    const emitIntervalRemaining = view.getFloat32(offset + 42, true);
    const shape = view.getUint8(offset + 46) as ShapeKind;
    const kind = view.getUint8(offset + 47);
    const r = view.getUint8(offset + 48);
    const g = view.getUint8(offset + 49);
    const b = view.getUint8(offset + 50);
    const radius = view.getFloat32(offset + 51, true);
    const halfWidth = view.getFloat32(offset + 55, true);
    const halfHeight = view.getFloat32(offset + 59, true);
    const vertexCount = view.getUint8(offset + 63);
    offset += 64;
    const vertices: Array<{ x: number; y: number }> = [];
    for (let v = 0; v < vertexCount; v += 1) {
      vertices.push({ x: view.getFloat32(offset, true), y: view.getFloat32(offset + 4, true) });
      offset += 8;
    }
    if (offset + 17 > view.byteLength) {
      throw new Error('static scene emitter template is truncated');
    }
    const density = view.getFloat32(offset, true);
    const friction = view.getFloat32(offset + 4, true);
    const restitution = view.getFloat32(offset + 8, true);
    const limitRotation = view.getUint8(offset + 12) !== 0;
    const collisionLayers = view.getUint16(offset + 13, true);
    const sensor = view.getUint8(offset + 15) !== 0;
    const contactEvents = view.getUint8(offset + 16) !== 0;
    offset += 17;
    if (offset + 3 > view.byteLength) {
      throw new Error('static scene emitter template appearance is truncated');
    }
    const showBorder = view.getUint8(offset) !== 0;
    const textLen = view.getUint16(offset + 1, true);
    offset += 3;
    if (offset + textLen + 10 > view.byteLength) {
      throw new Error('static scene emitter template text is truncated');
    }
    const text = new TextDecoder().decode(bytes.subarray(offset, offset + textLen));
    offset += textLen;
    const bodyScriptId = view.getUint32(offset, true);
    const bodyScriptEnabled = view.getUint8(offset + 4) !== 0;
    const figureScriptId = view.getUint32(offset + 5, true);
    const figureScriptEnabled = view.getUint8(offset + 9) !== 0;
    offset += 10;
    emitters.push({
      id,
      x,
      y,
      angle,
      enabled,
      rate,
      burst,
      speed,
      omega,
      ttlEnabled,
      ttlSeconds,
      maxAlive,
      emitIntervalRemaining,
      template: {
        shape,
        kind,
        color: `rgb(${r}, ${g}, ${b})`,
        radius,
        halfWidth,
        halfHeight,
        vertices,
        density,
        friction,
        restitution,
        limitRotation,
        collisionLayers,
        sensor,
        contactEvents,
        showBorder,
        text,
        bodyScriptId,
        bodyScriptEnabled,
        figureScriptId,
        figureScriptEnabled,
      },
    });
  }
  return { generation, bodies, joints, emitters };
}

export function parseSnapshot(data: ArrayBuffer | Uint8Array): Snapshot {
  const bytes = asBytes(data);
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (view.byteLength < SNAPSHOT_HEADER_SIZE) {
    throw new Error('snapshot buffer is too small');
  }
  const magic = view.getUint32(0, true);
  if (magic !== SNAPSHOT_MAGIC) {
    throw new Error('invalid snapshot magic');
  }
  if (view.getUint32(4, true) !== SNAPSHOT_VERSION) {
    throw new Error('invalid snapshot version');
  }
  const wallFlags = view.getUint32(28, true);
  const header: SnapshotHeader = {
    sequence: Number(view.getBigUint64(8, true)),
    bodyCount: view.getUint32(16, true),
    staticGeneration: view.getUint32(20, true),
    paused: view.getUint32(24, true) !== 0,
    simTime: view.getFloat64(32, true),
    achievedSpeed: view.getFloat32(40, true),
    achievedHz: view.getFloat32(44, true),
    stepMs: view.getFloat32(48, true),
    lagMs: view.getFloat32(52, true),
    droppedSteps: view.getUint32(56, true),
    contactCount: view.getUint32(60, true),
    awakeCount: view.getUint32(64, true),
    physicsHz: view.getFloat32(68, true),
    timeScale: view.getFloat32(72, true),
    substeps: view.getInt32(76, true),
    workerCount: view.getInt32(80, true),
    dragActive: view.getUint32(84, true) !== 0,
    dragBodyId: view.getUint32(88, true),
    grabX: view.getFloat32(92, true),
    grabY: view.getFloat32(96, true),
    cursorX: view.getFloat32(100, true),
    cursorY: view.getFloat32(104, true),
    boundsMinX: view.getFloat32(108, true),
    boundsMinY: view.getFloat32(112, true),
    boundsMaxX: view.getFloat32(116, true),
    boundsMaxY: view.getFloat32(120, true),
    wallLeft: (wallFlags & 1) !== 0,
    wallRight: (wallFlags & 2) !== 0,
    wallBottom: (wallFlags & 4) !== 0,
    wallTop: (wallFlags & 8) !== 0,
    droppedStepsInterval: view.getUint32(124, true),
    backlogSteps: view.getUint32(128, true),
  };

  if (view.byteLength < SNAPSHOT_HEADER_SIZE + header.bodyCount * SNAPSHOT_BODY_SIZE) {
    throw new Error('snapshot body buffer is too small');
  }
  const bodies: DynamicBody[] = [];
  let offset = SNAPSHOT_HEADER_SIZE;
  for (let i = 0; i < header.bodyCount; i += 1) {
    bodies.push({
      id: view.getUint32(offset, true),
      x: view.getFloat32(offset + 4, true),
      y: view.getFloat32(offset + 8, true),
      angle: view.getFloat32(offset + 12, true),
      flags: view.getUint32(offset + 16, true),
      vx: view.getFloat32(offset + 20, true),
      vy: view.getFloat32(offset + 24, true),
      omega: view.getFloat32(offset + 28, true),
    });
    offset += SNAPSHOT_BODY_SIZE;
  }
  return { header, bodies };
}
