import { Camera } from '../camera';
import { SimulationCommands } from '../commands/SimulationCommands';
import { EditorController } from '../editor/EditorController';
import { selectionExtents } from '../editor/focusExtents';
import { findBody } from '../editor/hitTest';
import type { BodyKindUi, EditorTool } from '../editor/types';
import { NativePhysicsGateway } from '../gateway/PhysicsGateway';
import { ViewportInput } from '../input/ViewportInput';
import { PerformanceProfiler } from '../profiler';
import type { SnapshotHeader, StaticBody } from '../protocol';
import { PixiWebglRenderer } from '../render/PixiWebglRenderer';
import { SceneModel } from '../scene/SceneModel';

export interface SelectedBodyView {
  id: number;
  kind: number;
  shape: number;
  x: number;
  y: number;
  angle: number;
  radius: number;
  halfWidth: number;
  halfHeight: number;
}

export interface SandboxHudState {
  fps: number;
  frameMs: number;
  header: SnapshotHeader | null;
  error: string;
  notice: string;
  paused: boolean;
  selected: SelectedBodyView | null;
  pixelsPerMeter: number;
  selectionKey: string;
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
  readonly editor: EditorController;
  private readonly gateway = new NativePhysicsGateway();
  private readonly renderer = new PixiWebglRenderer();
  private input: ViewportInput | null = null;
  private running = false;
  private fitted = false;
  private cameraPolicyReady = false;
  private hudStamp = 0;
  private lastSelectionKey = '';
  private visualStamp = 0;
  private visualNote = '';
  private paused = false;
  private visualMode = false;
  private onHud: ((state: SandboxHudState) => void) | null = null;
  private onSceneReplace: (() => void) | null = null;
  private previewLabelEl: HTMLElement | null = null;

  constructor() {
    this.editor = new EditorController(this.scene, this.commands);
  }

  async start(
    host: HTMLElement,
    onHud: (state: SandboxHudState) => void,
    sessionHandlers: {
      onNewScene: () => void;
      onOpenScene: () => void;
      onSaveScene: () => void;
      onSaveSceneAs: () => void;
      onContextMenu: (clientX: number, clientY: number, worldX: number, worldY: number) => void;
      onSceneReplace?: () => void;
    },
  ): Promise<void> {
    this.onHud = onHud;
    try {
      const launch = await window.physim.getLaunchMode();
      this.visualMode = Boolean(launch.visual);
    } catch {
      this.visualMode = false;
    }
    await this.renderer.mount(host);
    this.camera.setViewport(this.renderer.size.width, this.renderer.size.height);
    this.previewLabelEl = document.createElement('div');
    this.previewLabelEl.className = 'preview-label';
    host.appendChild(this.previewLabelEl);
    this.input = new ViewportInput(this.renderer.canvas, this.camera, this.renderer, this.editor, {
      onTogglePause: () => {
        const next = !this.paused;
        this.paused = next;
        this.editor.setPaused(next);
        void this.commands.setPaused(next);
      },
      onReset: () => {
        void this.commands.resetScene();
      },
      onStep: () => {
        void this.commands.stepOnce();
      },
      onFit: () => this.applyFit(),
      onDelete: () => {
        void this.editor.deleteSelected();
      },
      onEscape: () => {
        if (this.editor.pendingEmitterTemplateTarget !== null) {
          this.editor.pendingEmitterTemplateTarget = null;
        } else if (this.editor.selectedFigureId !== null) {
          this.editor.selectFigure(null);
        } else if (this.editor.preview || this.editor.tool !== 'drag') {
          this.editor.cancelAction();
        } else {
          this.editor.clearSelection();
        }
        sessionHandlers.onContextMenu(-1, -1, 0, 0);
      },
      onSelectAll: () => {
        this.editor.selectAll();
      },
      onContextMenu: sessionHandlers.onContextMenu,
      onPreviewLabel: (text, clientX, clientY) => this.showPreviewLabel(text, clientX, clientY),
      onNewScene: sessionHandlers.onNewScene,
      onOpenScene: sessionHandlers.onOpenScene,
      onSaveScene: sessionHandlers.onSaveScene,
      onSaveSceneAs: sessionHandlers.onSaveSceneAs,
      onResize: () => this.handleResize(),
    });
    this.onSceneReplace = sessionHandlers.onSceneReplace ?? null;
    this.input.attach();
    (window as unknown as {
      physimDebug?: {
        rendererStats: () => ReturnType<PixiWebglRenderer['frameStats']>;
        camera: () => CameraState;
        sceneInfo: () => { bodies: number; joints: number; emitters: number; snapshotBodies: number; error: string };
        selection: () => { bodies: number[]; joints: number[]; emitters: number[]; figureId: number | null };
        polygonDraft: () => { points: Array<{ x: number; y: number }>; notice: string; active: boolean };
      };
    }).physimDebug = {
      rendererStats: () => this.renderer.frameStats(),
      camera: () => this.cameraState(),
      sceneInfo: () => ({
        bodies: this.scene.staticBodies.length,
        joints: this.scene.staticJoints.length,
        emitters: this.scene.staticEmitters.length,
        snapshotBodies: this.scene.snapshot?.bodies.length ?? 0,
        error: this.visualNote,
      }),
      selection: () => ({
        bodies: [...this.editor.selectedBodies],
        joints: [...this.editor.selectedJoints],
        emitters: [...this.editor.selectedEmitters],
        figureId: this.editor.selectedFigureId,
      }),
      polygonDraft: () => ({
        points: this.editor.polygonDraftPoints(),
        notice: this.editor.notice,
        active: this.editor.polygonDraftActive(),
      }),
    };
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
    this.previewLabelEl?.remove();
    this.previewLabelEl = null;
    this.renderer.destroy();
  }

  setPaused(paused: boolean): void {
    this.paused = paused;
    this.editor.setPaused(paused);
    void this.commands.setPaused(paused);
  }

  setTool(tool: EditorTool): void {
    this.editor.setTool(tool);
  }

  setCreateKind(kind: BodyKindUi): void {
    this.editor.setCreateKind(kind);
  }

  selectAt(worldX: number, worldY: number): number | null {
    this.editor.pixelsPerMeter = this.camera.pixelsPerMeter;
    this.editor.ensureContextTarget(worldX, worldY);
    return this.editor.selectedId;
  }

  cameraState(): CameraState {
    return { x: this.camera.x, y: this.camera.y, pixelsPerMeter: this.camera.pixelsPerMeter };
  }

  applyCamera(camera: CameraState): void {
    this.camera.x = camera.x;
    this.camera.y = camera.y;
    this.camera.pixelsPerMeter = camera.pixelsPerMeter;
    this.syncCameraLimits();
    this.fitted = true;
    this.cameraPolicyReady = true;
  }

  handleResize(): void {
    this.renderer.resize();
    this.syncCameraLimits();
  }

  requestFit(): void {
    this.fitted = false;
    this.cameraPolicyReady = true;
  }

  fitScene(): void {
    this.cameraPolicyReady = true;
    this.applyFit();
  }

  setSnapGrid(enabled: boolean): void {
    this.editor.snapEnabled = enabled;
  }

  focusTargets(bodyIds: number[], jointIds: number[], sceneEpoch: number): boolean {
    if (sceneEpoch !== this.scene.sceneEpoch) {
      return false;
    }
    const bodies = bodyIds.filter((id) => this.scene.staticBodies.some((body) => (body.bodyId ?? body.id) === id));
    const joints = jointIds.filter((id) => this.scene.staticJoints.some((joint) => joint.id === id));
    if (bodies.length === 0 && joints.length === 0) {
      return false;
    }
    this.editor.setSelection(bodies, joints);
    const extents = selectionExtents(this.scene, bodies, joints);
    if (!extents) {
      return false;
    }
    const size = this.renderer.size;
    this.camera.focusExtents(extents.minX, extents.minY, extents.maxX, extents.maxY, size.width, size.height);
    this.fitted = true;
    this.cameraPolicyReady = true;
    return true;
  }

  staticBody(id: number): StaticBody | undefined {
    return this.scene.staticBodies.find((body) => (body.bodyId ?? body.id) === id);
  }

  staticFigure(id: number): StaticBody | undefined {
    return this.scene.staticBodies.find((body) => body.id === id);
  }

  private selectedView(): SelectedBodyView | null {
    this.editor.syncMissingSelection();
    if (this.editor.selectedId === null) {
      return null;
    }
    const found = findBody(this.scene, this.editor.selectedId);
    if (!found) {
      return null;
    }
    return {
      id: found.desc.id,
      kind: found.desc.kind,
      shape: found.desc.shape,
      x: found.pose.x,
      y: found.pose.y,
      angle: found.pose.angle,
      radius: found.desc.radius,
      halfWidth: found.desc.halfWidth,
      halfHeight: found.desc.halfHeight,
    };
  }

  private showPreviewLabel(text: string, clientX: number, clientY: number): void {
    if (!this.previewLabelEl) {
      return;
    }
    if (!text) {
      this.previewLabelEl.style.display = 'none';
      return;
    }
    const host = this.previewLabelEl.parentElement;
    const rect = host?.getBoundingClientRect();
    this.previewLabelEl.style.display = 'block';
    this.previewLabelEl.textContent = text;
    this.previewLabelEl.style.left = `${clientX - (rect?.left ?? 0) + 12}px`;
    this.previewLabelEl.style.top = `${clientY - (rect?.top ?? 0) + 12}px`;
  }

  private syncCameraLimits(): void {
    const header = this.scene.snapshot?.header;
    const size = this.renderer.size;
    this.camera.setViewport(size.width, size.height);
    if (header) {
      this.camera.setWorldBounds(header.boundsMinX, header.boundsMinY, header.boundsMaxX, header.boundsMaxY);
    } else {
      this.camera.constrain();
    }
  }

  private applyFit(): void {
    const header = this.scene.snapshot?.header;
    const size = this.renderer.size;
    if (header) {
      this.camera.fitBounds(header.boundsMinX, header.boundsMinY, header.boundsMaxX, header.boundsMaxY, size.width, size.height);
    } else {
      this.camera.fitBounds(-50, 0, 50, 60, size.width, size.height);
    }
    this.fitted = true;
  }

  private emitHud(): void {
    this.onHud?.({
      fps: this.profiler.fps,
      frameMs: this.profiler.frameMs,
      header: this.scene.snapshot?.header ?? null,
      error: this.visualNote,
      notice: this.editor.notice,
      paused: this.paused,
      selected: this.selectedView(),
      pixelsPerMeter: this.camera.pixelsPerMeter,
      selectionKey: `${this.editor.selectedBodies.join(',')}|${this.editor.selectedJoints.join(',')}|${this.editor.selectedEmitters.join(',')}`,
    });
  }

  private async tick(): Promise<void> {
    if (!this.running) {
      return;
    }
    this.profiler.beginFrame();
    try {
      this.editor.pixelsPerMeter = this.camera.pixelsPerMeter;
      const previousGeneration = this.scene.staticGeneration;
      const previousEpoch = this.scene.sceneEpoch;
      const frame = await this.gateway.loadFrame(
        this.scene.staticGeneration < 0 ? 0 : this.scene.staticGeneration,
        this.scene.propertyRevision,
        this.scene.snapshot?.header.sequence ?? 0,
      );
      const applied = this.scene.applyFrame(
        frame.snapshot,
        frame.staticScene,
        frame.sceneEpoch,
        frame.propertyRevision,
        frame.propertyUpdates,
        frame.jointUpdates,
        frame.eventSequence,
        frame.eventOverflow,
        frame.events,
        frame.sensors,
        frame.lifetimes,
        frame.emitters,
      );
      const visualNow = performance.now();
      if (this.visualMode && visualNow - this.visualStamp > 120) {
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
      if (!applied || !this.scene.snapshot) {
        this.syncCameraLimits();
        this.renderer.draw(
          this.camera,
          this.scene.staticBodies,
          this.scene.snapshot,
          this.editor.overlay(),
          this.scene.staticGeneration,
          this.scene.propertyRevision,
        );
      } else {
        this.commands.sceneEpoch = this.scene.sceneEpoch;
        if (previousEpoch !== 0 && this.scene.sceneEpoch !== previousEpoch) {
          this.editor.select(null);
          this.editor.abandonAction();
          this.onSceneReplace?.();
        }
        const staticChanged =
          previousGeneration !== this.scene.staticGeneration ||
          frame.staticScene !== null ||
          frame.propertyUpdates.length > 0 ||
          frame.jointUpdates.length > 0;
        const snapshot = this.scene.snapshot;
        this.editor.syncMissingSelection();
        this.editor.setPaused(snapshot.header.paused);
        this.paused = snapshot.header.paused;
        this.syncCameraLimits();
        if (!this.fitted && this.cameraPolicyReady) {
          this.applyFit();
        }
        this.renderer.draw(
          this.camera,
          this.scene.staticBodies,
          snapshot,
          this.editor.overlay(),
          this.scene.staticGeneration,
          this.scene.propertyRevision,
        );
        const now = performance.now();
        const selectionKey = `${this.editor.selectedBodies.join(',')}|${this.editor.selectedJoints.join(',')}|${this.editor.selectedEmitters.join(',')}`;
        if (staticChanged || selectionKey !== this.lastSelectionKey || now - this.hudStamp > 120) {
          this.hudStamp = now;
          this.lastSelectionKey = selectionKey;
          this.emitHud();
        }
      }
    } catch (error) {
      const message = error instanceof Error ? error.message : String(error);
      this.visualNote = message;
      this.emitHud();
    }
    requestAnimationFrame(() => {
      void this.tick();
    });
  }
}
