export const SCENE_FORMAT = 'physcene';
export const SCENE_FORMAT_VERSION = 1;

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
}

export interface SceneWalls {
  left: boolean;
  right: boolean;
  bottom: boolean;
  top: boolean;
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
  joints: unknown[];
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
  }>;
}

export const DEFAULT_CAMERA: SceneCamera = { x: 0, y: 6.4, pixelsPerMeter: 42 };

function isFiniteNumber(value: unknown): value is number {
  return typeof value === 'number' && Number.isFinite(value);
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
    })),
    joints: [],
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
      if (body.shape === 'circle' && isFiniteNumber(body.radius) && !(body.radius > 0)) {
        errors.push(`Тело ${body.id}: радиус должен быть положительным.`);
      }
      if (body.shape === 'box' && isFiniteNumber(body.halfWidth) && isFiniteNumber(body.halfHeight)) {
        if (!(body.halfWidth > 0) || !(body.halfHeight > 0)) {
          errors.push(`Тело ${body.id}: размеры коробки должны быть положительными.`);
        }
      }
      if (body.shape === 'polygon' && (vertices.length < 3 || vertices.length > 8)) {
        errors.push(`Тело ${body.id}: полигон должен иметь 3–8 вершин.`);
      }
      if (errors.length === 0 || bodies.length < 100000) {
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
        });
      }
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
      joints: Array.isArray(raw.joints) ? raw.joints : [],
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
