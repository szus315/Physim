export interface SimulationUiParams {
  physicsHz: number;
  timeScale: number;
  substeps: number;
  gravity: number;
  ccd: boolean;
  workerAuto: boolean;
  workerCount: number;
}

// All physics mutations go through this command facade. The renderer, React state
// and input handlers must not touch the native world directly.
export class SimulationCommands {
  paused = false;

  async setPaused(paused: boolean): Promise<void> {
    this.paused = paused;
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
    void window.physim.pointerDown(x, y);
  }

  pointerMove(x: number, y: number): void {
    void window.physim.pointerMove(x, y);
  }

  pointerUp(): void {
    void window.physim.pointerUp();
  }

  cancelDrag(): void {
    void window.physim.cancelDrag();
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
    return window.physim.spawnBody(desc);
  }

  destroyBody(id: number): Promise<boolean> {
    return window.physim.destroyBody(id);
  }

  setBodyTransform(id: number, x: number, y: number, angle: number): Promise<boolean> {
    return window.physim.setBodyTransform(id, x, y, angle);
  }

  setBodyKind(id: number, kind: number): Promise<boolean> {
    return window.physim.setBodyKind(id, kind);
  }

  setBodyMaterial(id: number, density: number, friction: number, restitution: number): Promise<boolean> {
    return window.physim.setBodyMaterial(id, density, friction, restitution);
  }

  setBodyAppearance(
    id: number,
    color: { r: number; g: number; b: number },
    showBorder: boolean,
    text: string,
  ): Promise<boolean> {
    return window.physim.setBodyAppearance(id, color, showBorder, text);
  }
}
