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
}
