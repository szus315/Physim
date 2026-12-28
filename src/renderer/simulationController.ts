export interface SimulationUiParams {
  physicsHz: number;
  timeScale: number;
  substeps: number;
  gravity: number;
  ccd: boolean;
  workerAuto: boolean;
  workerCount: number;
}

export class SimulationController {
  paused = false;

  async setPaused(paused: boolean): Promise<void> {
    this.paused = paused;
    await window.physim.setPaused(paused);
  }

  async togglePaused(): Promise<void> {
    await this.setPaused(!this.paused);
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
