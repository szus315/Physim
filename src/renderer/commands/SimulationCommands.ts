export interface SimulationUiParams {
  physicsHz: number;
  timeScale: number;
  substeps: number;
  gravity: number;
  ccd: boolean;
  workerAuto: boolean;
  workerCount: number;
}

export interface MaterialPatch {
  density?: number;
  friction?: number;
  restitution?: number;
}

export interface AppearancePatch {
  color?: { r: number; g: number; b: number };
  showBorder?: boolean;
  text?: string;
}

export type JointKindName = 'revolute' | 'weld' | 'distance' | 'prismatic' | 'wheel' | 'coupling' | 'belt';

export interface JointCreateDesc {
  kind: JointKindName;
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
}

export interface JointPatch {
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
  rigidSync?: boolean;
  lowerSpringForce?: number;
  upperSpringForce?: number;
  stiffnessNm?: number;
  color?: { r: number; g: number; b: number };
  displayWidth?: number;
}

export interface EditorOpRequest {
  kind:
    | 'destroy'
    | 'clone'
    | 'transform'
    | 'velocity'
    | 'bodyKind'
    | 'convert'
    | 'flip'
    | 'createJoints'
    | 'material'
    | 'appearance'
    | 'joints'
    | 'circle'
    | 'collisionLayers'
    | 'merge'
    | 'split'
    | 'sensor'
    | 'lifetime'
    | 'restartLifetime'
    | 'createEmitter'
    | 'destroyEmitter'
    | 'emitterTransform'
    | 'emitterProps'
    | 'emitterTemplate'
    | 'fireEmitter';
  bodyIds?: number[];
  figureIds?: number[];
  primaryId?: number;
  jointIds?: number[];
  jointPatchIds?: number[];
  transforms?: Array<{ id: number; x: number; y: number; angle: number }>;
  velocities?: Array<{ id: number; vx?: number; vy?: number; omega?: number; speed?: number; heading?: number }>;
  joints?: JointCreateDesc[];
  jointPatch?: JointPatch;
  material?: MaterialPatch;
  appearance?: AppearancePatch;
  circle?: { radius?: number; limitRotation?: boolean };
  collision?: { mask?: number; layer?: number; enabled?: boolean };
  sensor?: { sensor?: boolean; contactEvents?: boolean };
  emitterIds?: number[];
  lifetimeEnabled?: boolean;
  lifetimeDuration?: number;
  lifetimeRestart?: boolean;
  templateBodyId?: number;
  emitter?: Record<string, unknown>;
  bodyKind?: number;
  shape?: number;
  dx?: number;
  dy?: number;
  horizontal?: boolean;
}

export interface EditorOpResult {
  ok: boolean;
  createdIds: number[];
  error?: string;
}

// All physics mutations go through this command facade. The renderer, React state
// and input handlers must not touch the native world directly.
export class SimulationCommands {
  sceneEpoch = 0;

  async setPaused(paused: boolean): Promise<void> {
    await window.physim.setPaused(paused);
  }

  async stepOnce(): Promise<void> {
    await window.physim.stepOnce();
  }

  async resetScene(): Promise<void> {
    await window.physim.resetScene();
  }

  async applyParams(params: SimulationUiParams): Promise<void> {
    await window.physim.setParams(params);
  }

  pointerDown(x: number, y: number): void {
    void window.physim.pointerDown(x, y, this.sceneEpoch);
  }

  pointerMove(x: number, y: number): void {
    void window.physim.pointerMove(x, y, this.sceneEpoch);
  }

  pointerUp(): void {
    void window.physim.pointerUp(this.sceneEpoch);
  }

  cancelDrag(): void {
    void window.physim.cancelDrag(this.sceneEpoch);
  }

  spawnBody(desc: {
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
  }): Promise<number> {
    return window.physim.spawnBody(desc, this.sceneEpoch);
  }

  destroyBody(id: number): Promise<boolean> {
    return window.physim.destroyBody(id, this.sceneEpoch);
  }

  setBodyTransform(id: number, x: number, y: number, angle: number): Promise<boolean> {
    return window.physim.setBodyTransform(id, x, y, angle, this.sceneEpoch);
  }

  setBodyKind(id: number, kind: number): Promise<boolean> {
    return window.physim.setBodyKind(id, kind, this.sceneEpoch);
  }

  setBodyMaterial(id: number, patch: MaterialPatch): Promise<boolean> {
    return window.physim.setBodyMaterial(id, patch, this.sceneEpoch);
  }

  setBodyAppearance(id: number, patch: AppearancePatch): Promise<boolean> {
    return window.physim.setBodyAppearance(id, patch, this.sceneEpoch);
  }

  setBodyCircle(id: number, patch: { radius?: number; limitRotation?: boolean }): Promise<boolean> {
    return window.physim.setBodyCircle(id, patch, this.sceneEpoch);
  }

  createJoint(desc: JointCreateDesc): Promise<number> {
    return window.physim.createJoint(desc, this.sceneEpoch);
  }

  destroyJoint(id: number): Promise<boolean> {
    return window.physim.destroyJoint(id, this.sceneEpoch);
  }

  setJointProperties(id: number, patch: JointPatch): Promise<boolean> {
    return window.physim.setJointProperties(id, patch, this.sceneEpoch);
  }

  setJointWorldAnchor(id: number, first: boolean, x: number, y: number, sceneEpoch = this.sceneEpoch): Promise<boolean> {
    return window.physim.setJointWorldAnchor(id, first, x, y, sceneEpoch);
  }

  editorOp(op: EditorOpRequest): Promise<EditorOpResult> {
    return window.physim.editorOp({ ...op }, this.sceneEpoch);
  }
}
