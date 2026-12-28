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
}
