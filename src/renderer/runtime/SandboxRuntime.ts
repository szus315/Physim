import { Camera } from '../camera';
import { SimulationCommands } from '../commands/SimulationCommands';
import { NativePhysicsGateway } from '../gateway/PhysicsGateway';
import { ViewportInput } from '../input/ViewportInput';
import { PerformanceProfiler } from '../profiler';
import type { SnapshotHeader } from '../protocol';
import { PixiWebglRenderer } from '../render/PixiWebglRenderer';
import { SceneModel } from '../scene/SceneModel';

export interface SandboxHudState {
  fps: number;
  frameMs: number;
  header: SnapshotHeader | null;
  error: string;
  paused: boolean;
}

export interface CameraState {
  x: number;
  y: number;
  pixelsPerMeter: number;
}

export class SandboxRuntime {
  readonly camera = new Camera();
  readonly commands = new SimulationCommands();
  readonly profiler = new PerformanceProfiler();
  readonly scene = new SceneModel();
  private readonly gateway = new NativePhysicsGateway();
  private readonly renderer = new PixiWebglRenderer();
  private input: ViewportInput | null = null;
  private running = false;
  private fitted = false;
  private hudStamp = 0;
  private visualStamp = 0;
  private visualNote = '';
  private paused = false;
  private onHud: ((state: SandboxHudState) => void) | null = null;

  async start(
    host: HTMLElement,
    onHud: (state: SandboxHudState) => void,
    sessionHandlers: {
      onNewScene: () => void;
      onOpenScene: () => void;
      onSaveScene: () => void;
      onSaveSceneAs: () => void;
    },
  ): Promise<void> {
    this.onHud = onHud;
    await this.renderer.mount(host);
    this.input = new ViewportInput(this.renderer.canvas, this.camera, this.renderer, this.commands, {
      onTogglePause: () => {
        const next = !this.paused;
        this.paused = next;
        void this.commands.setPaused(next);
      },
      onReset: () => {
        void this.commands.resetScene();
      },
      onStep: () => {
        void this.commands.stepOnce();
      },
      onFit: () => this.applyFit(),
      ...sessionHandlers,
    });
    this.input.attach();
    this.running = true;
    requestAnimationFrame(() => {
      void this.tick();
    });
  }

  stop(): void {
    this.running = false;
    this.input?.detach();
    this.input = null;
    this.commands.cancelDrag();
    this.renderer.destroy();
  }

  setPaused(paused: boolean): void {
    this.paused = paused;
    void this.commands.setPaused(paused);
  }

  cameraState(): CameraState {
    return { x: this.camera.x, y: this.camera.y, pixelsPerMeter: this.camera.pixelsPerMeter };
  }

  applyCamera(camera: CameraState): void {
    this.camera.x = camera.x;
    this.camera.y = camera.y;
    this.camera.pixelsPerMeter = camera.pixelsPerMeter;
    this.fitted = true;
  }

  requestFit(): void {
    this.fitted = false;
  }

  private applyFit(): void {
    const header = this.scene.snapshot?.header;
    const size = this.renderer.size;
    if (header) {
      this.camera.fitBounds(header.boundsMinX, header.boundsMinY, header.boundsMaxX, header.boundsMaxY, size.width, size.height);
    } else {
      this.camera.fitBounds(-13.5, -1.6, 13.5, 15, size.width, size.height);
    }
    this.fitted = true;
  }

  private async tick(): Promise<void> {
    if (!this.running) {
      return;
    }
    this.profiler.beginFrame();
    try {
      const generation = await this.gateway.staticGeneration();
      if (generation !== this.scene.staticGeneration) {
        const scene = await this.gateway.loadStaticScene();
        this.scene.replaceStaticScene(scene.generation, scene.bodies);
        this.fitted = false;
      }
      const visualNow = performance.now();
      if (visualNow - this.visualStamp > 120) {
        this.visualStamp = visualNow;
        try {
          const visual = JSON.parse(await window.physim.getVisualStatus()) as {
            active?: boolean;
            finished?: boolean;
            scenario?: string;
            index?: number;
            count?: number;
            outputDir?: string;
            correctness?: boolean;
          };
          if (visual.active) {
            this.visualNote = `Визуальный тест ${visual.index ?? 0}/${visual.count ?? 0}: ${visual.scenario ?? ''}`;
          } else if (visual.finished) {
            this.visualNote = `Тесты завершены (${visual.correctness ? 'PASS' : 'FAIL'}). ${visual.outputDir ?? ''}`;
          }
        } catch {
          // Visual status is optional outside benchmark mode.
        }
      }
      const snapshot = await this.gateway.loadSnapshot();
      this.scene.replaceSnapshot(snapshot);
      if (!this.fitted && snapshot.header.bodyCount > 0) {
        this.applyFit();
      }
      this.renderer.draw(this.camera, this.scene.staticBodies, snapshot);
      const now = performance.now();
      if (now - this.hudStamp > 120) {
        this.hudStamp = now;
        this.paused = snapshot.header.paused;
        this.onHud?.({
          fps: this.profiler.fps,
          frameMs: this.profiler.frameMs,
          header: snapshot.header,
          error: this.visualNote,
          paused: snapshot.header.paused,
        });
      }
    } catch (error) {
      const message = error instanceof Error ? error.message : String(error);
      this.onHud?.({
        fps: this.profiler.fps,
        frameMs: this.profiler.frameMs,
        header: this.scene.snapshot?.header ?? null,
        error: message,
        paused: this.paused,
      });
    }
    requestAnimationFrame(() => {
      void this.tick();
    });
  }
}
