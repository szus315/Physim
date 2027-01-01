import type { Snapshot, StaticBody } from '../protocol';

export interface PreparedBody {
  desc: StaticBody;
  vx: number;
  vy: number;
  omega: number;
  x: number;
  y: number;
  angle: number;
}

export interface PreparedScene {
  bodies: PreparedBody[];
  staticBodies: StaticBody[];
  bounds: { minX: number; minY: number; maxX: number; maxY: number };
}

function mulberry32(seed: number): () => number {
  let state = seed >>> 0;
  return () => {
    state += 0x6d2b79f5;
    let t = state;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

function hsv(index: number, count: number): string {
  const hue = (index / Math.max(1, count)) * 360;
  const sat = 0.55;
  const val = 0.92;
  const c = val * sat;
  const x = c * (1 - Math.abs(((hue / 60) % 2) - 1));
  const m = val - c;
  let r = 0;
  let g = 0;
  let b = 0;
  if (hue < 60) {
    r = c;
    g = x;
  } else if (hue < 120) {
    r = x;
    g = c;
  } else if (hue < 180) {
    g = c;
    b = x;
  } else if (hue < 240) {
    g = x;
    b = c;
  } else if (hue < 300) {
    r = x;
    b = c;
  } else {
    r = c;
    b = x;
  }
  return `rgb(${Math.round((r + m) * 255)}, ${Math.round((g + m) * 255)}, ${Math.round((b + m) * 255)})`;
}

export function createPreparedScene(count: number, seed = 169217280, kind: 'mixed' | 'concave' | 'compound' = 'mixed'): PreparedScene {
  const random = mulberry32(seed + count);
  const cols = Math.ceil(Math.sqrt(count * 1.6));
  const spacing = kind === 'concave' ? 0.7 : 0.42;
  const bodies: PreparedBody[] = [];
  for (let i = 0; i < count; i += 1) {
    const col = i % cols;
    const row = Math.floor(i / cols);
    const kindRoll = i % 10;
    const x = (col - cols * 0.5) * spacing;
    const y = 1.2 + row * spacing;
    const color = hsv(i, count);
    let desc: StaticBody;
    if (kind === 'concave') {
      desc = {
        id: i + 1,
        shape: 2,
        kind: 0,
        heavy: false,
        color,
        radius: 0,
        halfWidth: 0,
        halfHeight: 0,
        vertices: [
          { x: -0.3, y: -0.22 },
          { x: 0.3, y: -0.22 },
          { x: 0.3, y: 0.22 },
          { x: 0.12, y: 0.22 },
          { x: 0.12, y: -0.04 },
          { x: -0.12, y: -0.04 },
          { x: -0.12, y: 0.22 },
          { x: -0.3, y: 0.22 },
        ],
        showBorder: true,
        text: '',
        density: 1,
        friction: 0.4,
        restitution: 0.1,
        limitRotation: true,
        collisionLayers: 1,
        sensor: false,
        contactEvents: false,
      };
    } else if (kindRoll < 6) {
      const radius = 0.12 + Math.round(random() * 4) * 0.02;
      desc = {
        id: i + 1,
        shape: 0,
        kind: 0,
        heavy: false,
        color,
        radius,
        halfWidth: 0,
        halfHeight: 0,
        vertices: [],
        showBorder: true,
        text: '',
        density: 1,
        friction: 0.4,
        restitution: 0.1,
        limitRotation: true,
        collisionLayers: 1,
        sensor: false,
        contactEvents: false,
      };
    } else if (kindRoll < 9) {
      const halfWidth = 0.12 + Math.round(random() * 3) * 0.02;
      const halfHeight = 0.1 + Math.round(random() * 3) * 0.02;
      desc = {
        id: i + 1,
        shape: 1,
        kind: 0,
        heavy: false,
        color,
        radius: 0,
        halfWidth,
        halfHeight,
        vertices: [
          { x: -halfWidth, y: -halfHeight },
          { x: halfWidth, y: -halfHeight },
          { x: halfWidth, y: halfHeight },
          { x: -halfWidth, y: halfHeight },
        ],
        showBorder: true,
        text: '',
        density: 1,
        friction: 0.4,
        restitution: 0.1,
        limitRotation: true,
        collisionLayers: 1,
        sensor: false,
        contactEvents: false,
      };
    } else {
      const radius = 0.14 + Math.round(random() * 3) * 0.02;
      const vertices = [0, 1, 2, 3, 4].map((corner) => {
        const angle = (corner / 5) * Math.PI * 2 - Math.PI / 2;
        return { x: Math.cos(angle) * radius, y: Math.sin(angle) * radius };
      });
      desc = {
        id: i + 1,
        shape: 2,
        kind: 0,
        heavy: false,
        color,
        radius,
        halfWidth: radius,
        halfHeight: radius,
        vertices,
        showBorder: true,
        text: '',
        density: 1,
        friction: 0.4,
        restitution: 0.1,
        limitRotation: true,
        collisionLayers: 1,
        sensor: false,
        contactEvents: false,
      };
    }
    bodies.push({
      desc,
      vx: (random() - 0.5) * 1.4,
      vy: (random() - 0.5) * 1.4,
      omega: (random() - 0.5) * 2.2,
      x,
      y,
      angle: random() * Math.PI * 2,
    });
  }
  const rows = Math.ceil(count / cols);
  const staticBodies = bodies.map((body) => body.desc);
  if (kind === 'compound') {
    for (const body of bodies) {
      body.desc.bodyId = body.desc.id;
      staticBodies.push({
        ...body.desc,
        id: body.desc.id + count,
        bodyId: body.desc.id,
        shape: 1,
        radius: 0,
        halfWidth: 0.1,
        halfHeight: 0.08,
        vertices: [
          { x: -0.1, y: -0.08 },
          { x: 0.1, y: -0.08 },
          { x: 0.1, y: 0.08 },
          { x: -0.1, y: 0.08 },
        ],
        localX: 0.22,
        localY: 0,
        localAngle: 0.3,
      });
    }
  }
  return {
    bodies,
    staticBodies,
    bounds: {
      minX: -cols * spacing * 0.5 - 1,
      minY: 0,
      maxX: cols * spacing * 0.5 + 1,
      maxY: 2 + rows * spacing,
    },
  };
}

export function snapshotAt(scene: PreparedScene, frame: number, dt: number): Snapshot {
  const time = frame * dt;
  const minX = scene.bounds.minX;
  const maxX = scene.bounds.maxX;
  const minY = scene.bounds.minY;
  const maxY = scene.bounds.maxY;
  return {
    header: {
      sequence: frame + 1,
      bodyCount: scene.bodies.length,
      staticGeneration: 1,
      paused: false,
      simTime: time,
      achievedSpeed: 1,
      achievedHz: 320,
      stepMs: 0,
      lagMs: 0,
      droppedSteps: 0,
      contactCount: 0,
      awakeCount: scene.bodies.length,
      physicsHz: 320,
      timeScale: 1,
      substeps: 4,
      workerCount: 1,
      dragActive: false,
      dragBodyId: 0,
      grabX: 0,
      grabY: 0,
      cursorX: 0,
      cursorY: 0,
      boundsMinX: minX,
      boundsMinY: minY,
      boundsMaxX: maxX,
      boundsMaxY: maxY,
      wallLeft: false,
      wallRight: false,
      wallBottom: false,
      wallTop: false,
      droppedStepsInterval: 0,
      backlogSteps: 0,
    },
    bodies: scene.bodies.map((body) => {
      const spanX = maxX - minX;
      const spanY = maxY - minY;
      let x = body.x + body.vx * time;
      let y = body.y + body.vy * time;
      x = minX + ((((x - minX) % spanX) + spanX) % spanX);
      y = minY + ((((y - minY) % spanY) + spanY) % spanY);
      return {
        id: body.desc.id,
        x,
        y,
        angle: body.angle + body.omega * time,
        flags: 0,
        vx: body.vx,
        vy: body.vy,
        omega: body.omega,
      };
    }),
  };
}
