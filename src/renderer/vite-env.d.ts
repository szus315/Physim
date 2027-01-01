/// <reference types="vite/client" />

interface PhysimApi {
  getSnapshot: () => Promise<ArrayBuffer | Uint8Array>;
  getStaticScene: () => Promise<ArrayBuffer | Uint8Array>;
  getStaticGeneration: () => Promise<number>;
  getFrame: (
    knownGeneration: number,
    knownPropertyRevision?: number,
    knownSequence?: number,
  ) => Promise<{
    snapshot: ArrayBuffer | Uint8Array | null;
    staticScene: ArrayBuffer | Uint8Array | null;
    sceneEpoch: number;
    propertyRevision: number;
    snapshotSequence: number;
    propertyUpdates: Array<{
      id: number;
      density?: number;
      friction?: number;
      restitution?: number;
      color?: { r: number; g: number; b: number };
      showBorder?: boolean;
      text?: string;
      radius?: number;
      limitRotation?: boolean;
      collisionLayers?: number;
    }>;
    jointUpdates: Array<{
      id: number;
      kind: number;
      bodyA: number;
      bodyB: number;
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
      lowerSpringForce?: number;
      upperSpringForce?: number;
      colorR?: number;
      colorG?: number;
      colorB?: number;
      displayWidth?: number;
    }>;
    eventSequence?: number;
    eventOverflow?: boolean;
    events?: Array<{
      kind: number;
      figureA: number;
      figureB: number;
      bodyA: number;
      bodyB: number;
      stepIndex: number;
      sequence: number;
    }>;
    sensors?: Array<{ figureId: number; visitorCount: number }>;
    lifetimes?: Array<{ bodyId: number; remaining: number; duration: number }>;
    emitters?: Array<{ emitterId: number; liveCount: number; atLimit: boolean; enabled: boolean }>;
  }>;
  getSceneEpoch: () => Promise<number>;
  getCommandStats: () => Promise<{
    enqueued: number;
    executed: number;
    coalesced: number;
    queueSize: number;
    maxQueueSize: number;
    frameCopies: number;
    frameCopyMs: number;
  }>;
  setPaused: (paused: boolean) => Promise<void>;
  stepOnce: () => Promise<void>;
  resetScene: () => Promise<void>;
  setParams: (params: {
    physicsHz: number;
    timeScale: number;
    substeps: number;
    gravity: number;
    ccd: boolean;
    workerAuto: boolean;
    workerCount: number;
  }) => Promise<void>;
  pointerDown: (x: number, y: number, sceneEpoch?: number) => Promise<void>;
  pointerMove: (x: number, y: number, sceneEpoch?: number) => Promise<void>;
  pointerUp: (sceneEpoch?: number) => Promise<void>;
  cancelDrag: (sceneEpoch?: number) => Promise<void>;
  spawnBody: (
    desc: {
      shape: number;
      kind: number;
      x: number;
      y: number;
      angle?: number;
      radius?: number;
      halfWidth?: number;
      halfHeight?: number;
      vertices?: Array<{ x: number; y: number }>;
      worldVertices?: boolean;
    },
    sceneEpoch?: number,
  ) => Promise<number>;
  destroyBody: (id: number, sceneEpoch?: number) => Promise<boolean>;
  setBodyTransform: (id: number, x: number, y: number, angle: number, sceneEpoch?: number) => Promise<boolean>;
  setBodyKind: (id: number, kind: number, sceneEpoch?: number) => Promise<boolean>;
  setBodyMaterial: (
    id: number,
    patch: { density?: number; friction?: number; restitution?: number },
    sceneEpoch?: number,
  ) => Promise<boolean>;
  setBodyAppearance: (
    id: number,
    patch: { color?: { r: number; g: number; b: number }; showBorder?: boolean; text?: string },
    sceneEpoch?: number,
  ) => Promise<boolean>;
  setBodyCircle: (
    id: number,
    patch: { radius?: number; limitRotation?: boolean },
    sceneEpoch?: number,
  ) => Promise<boolean>;
  createJoint: (
    desc: {
      kind: string;
      bodyA: number;
      bodyB: number;
      anchorAx: number;
      anchorAy: number;
      anchorBx: number;
      anchorBy: number;
      axisX?: number;
      axisY?: number;
      collideConnected?: boolean;
      figureA?: number;
      figureB?: number;
    },
    sceneEpoch?: number,
  ) => Promise<number>;
  destroyJoint: (id: number, sceneEpoch?: number) => Promise<boolean>;
  setJointWorldAnchor: (id: number, first: boolean, x: number, y: number, sceneEpoch?: number) => Promise<boolean>;
  setJointProperties: (
    id: number,
    patch: {
      collideConnected?: boolean;
      enableLimit?: boolean;
      enableMotor?: boolean;
      enableSpring?: boolean;
      restLength?: number;
      lowerLimit?: number;
      upperLimit?: number;
      motorSpeed?: number;
      maxMotorForce?: number;
      hertz?: number;
      dampingRatio?: number;
      linearHertz?: number;
      linearDampingRatio?: number;
      angularHertz?: number;
      angularDampingRatio?: number;
      target?: number;
      brake?: boolean;
      lowerSpringForce?: number;
      upperSpringForce?: number;
      stiffnessNm?: number;
      color?: { r: number; g: number; b: number };
      displayWidth?: number;
    },
    sceneEpoch?: number,
  ) => Promise<boolean>;
  editorOp: (
    op: Record<string, unknown>,
    sceneEpoch?: number,
  ) => Promise<{ ok: boolean; createdIds: number[]; error?: string }>;
  getJointProperties: (id: number) => Promise<unknown>;
  captureScene: () => Promise<unknown>;
  getScriptState: () => Promise<import('./scripts/types').ScriptStateUi>;
  applyScriptCatalog: (
    catalog: import('./scripts/types').ScriptCatalogUi,
    sceneEpoch?: number,
  ) => Promise<{ ok: boolean; error: string }>;
  setScriptsEnabled: (enabled: boolean, sceneEpoch?: number) => Promise<boolean>;
  setScriptGlobal: (name: string, value: string) => Promise<{ ok: boolean; error: string }>;
  clearScriptLogs: () => Promise<void>;
  startVisualSuite: (suite: string, outputRoot: string) => Promise<void>;
  getVisualStatus: () => Promise<string>;
  getLaunchMode: () => Promise<{ visual: boolean; suite: string }>;
  getSession: () => Promise<SessionBootstrap>;
  newScene: (config?: {
    width: number;
    height: number;
    left: boolean;
    right: boolean;
    bottom: boolean;
    top: boolean;
  }) => Promise<SessionBootstrap>;
  openDemoScene: () => Promise<SessionBootstrap>;
  openScene: (filePath?: string) => Promise<{
    ok: boolean;
    canceled: boolean;
    error: string;
    session?: SessionBootstrap;
    camera?: { x: number; y: number; pixelsPerMeter: number };
  }>;
  saveScene: (
    camera: { x: number; y: number; pixelsPerMeter: number },
    saveAs: boolean,
    currentPath: string | null,
  ) => Promise<{ ok: boolean; canceled: boolean; error: string; filePath: string | null; session?: SessionBootstrap }>;
  autosave: (
    camera: { x: number; y: number; pixelsPerMeter: number },
    force?: boolean,
  ) => Promise<{ wrote: boolean }>;
  setAutosaveInterval: (seconds: number) => Promise<number>;
  getUiSettings: () => Promise<{
    dialogs: Record<string, { x: number; y: number; open: boolean; collapsed: boolean }>;
    snapGrid: boolean;
  }>;
  setUiSettings: (settings: {
    dialogs: Record<string, { x: number; y: number; open: boolean; collapsed: boolean }>;
    snapGrid: boolean;
  }) => Promise<{
    dialogs: Record<string, { x: number; y: number; open: boolean; collapsed: boolean }>;
    snapGrid: boolean;
  }>;
  onQueryCamera: (handler: () => { x: number; y: number; pixelsPerMeter: number }) => void;
}

interface SessionBootstrap {
  firstLaunch: boolean;
  restored: boolean;
  paused: boolean;
  error: string;
  origin: 'demo' | 'empty' | 'file' | 'untitled';
  sceneId: string;
  sceneName: string;
  filePath: string | null;
  camera: { x: number; y: number; pixelsPerMeter: number };
  simulation: {
    physicsHz: number;
    timeScale: number;
    substeps: number;
    gravity: number;
    ccd: boolean;
    sleeping: boolean;
    workerAuto: boolean;
    workerCount: number;
    seed: number;
  } | null;
  recentScenes: string[];
  autosaveIntervalSec: number;
  lastManualSavePath: string | null;
}

interface Window {
  physim: PhysimApi;
}
