import type { Camera } from '../camera';
import type { SimulationCommands } from '../commands/SimulationCommands';
import type { PixiWebglRenderer } from '../render/PixiWebglRenderer';

export interface ViewportInputHandlers {
  onTogglePause: () => void;
  onReset: () => void;
  onStep: () => void;
  onFit: () => void;
  onNewScene: () => void;
  onOpenScene: () => void;
  onSaveScene: () => void;
  onSaveSceneAs: () => void;
}

export class ViewportInput {
  private dragging = false;
  private panning = false;
  private lastPanX = 0;
  private lastPanY = 0;
  private readonly canvas: HTMLCanvasElement;
  private readonly camera: Camera;
  private readonly renderer: PixiWebglRenderer;
  private readonly commands: SimulationCommands;
  private readonly handlers: ViewportInputHandlers;

  constructor(
    canvas: HTMLCanvasElement,
    camera: Camera,
    renderer: PixiWebglRenderer,
    commands: SimulationCommands,
    handlers: ViewportInputHandlers,
  ) {
    this.canvas = canvas;
    this.camera = camera;
    this.renderer = renderer;
    this.commands = commands;
    this.handlers = handlers;
  }

  attach(): void {
    this.canvas.addEventListener('pointerdown', this.onPointerDown);
    this.canvas.addEventListener('pointermove', this.onPointerMove);
    this.canvas.addEventListener('pointerup', this.endPointer);
    this.canvas.addEventListener('pointercancel', this.onPointerCancel);
    this.canvas.addEventListener('wheel', this.onWheel, { passive: false });
    this.canvas.addEventListener('auxclick', this.onAuxClick);
    window.addEventListener('keydown', this.onKeyDown);
    window.addEventListener('blur', this.onBlur);
    window.addEventListener('resize', this.onResize);
  }

  detach(): void {
    this.canvas.removeEventListener('pointerdown', this.onPointerDown);
    this.canvas.removeEventListener('pointermove', this.onPointerMove);
    this.canvas.removeEventListener('pointerup', this.endPointer);
    this.canvas.removeEventListener('pointercancel', this.onPointerCancel);
    this.canvas.removeEventListener('wheel', this.onWheel);
    this.canvas.removeEventListener('auxclick', this.onAuxClick);
    window.removeEventListener('keydown', this.onKeyDown);
    window.removeEventListener('blur', this.onBlur);
    window.removeEventListener('resize', this.onResize);
  }

  private worldFromEvent(event: PointerEvent | WheelEvent): { x: number; y: number } {
    const rect = this.canvas.getBoundingClientRect();
    const size = this.renderer.size;
    return this.camera.screenToWorld(event.clientX - rect.left, event.clientY - rect.top, size.width, size.height);
  }

  private readonly onPointerDown = (event: PointerEvent): void => {
    try {
      this.canvas.setPointerCapture(event.pointerId);
    } catch {
      // Synthetic or already-released pointers may not support capture.
    }
    if (event.button === 1) {
      this.panning = true;
      this.lastPanX = event.clientX;
      this.lastPanY = event.clientY;
      event.preventDefault();
      return;
    }
    if (event.button === 0) {
      const world = this.worldFromEvent(event);
      this.dragging = true;
      this.commands.pointerDown(world.x, world.y);
    }
  };

  private readonly onPointerMove = (event: PointerEvent): void => {
    if (this.panning) {
      this.camera.panPixels(event.clientX - this.lastPanX, event.clientY - this.lastPanY);
      this.lastPanX = event.clientX;
      this.lastPanY = event.clientY;
      return;
    }
    if (this.dragging) {
      const world = this.worldFromEvent(event);
      this.commands.pointerMove(world.x, world.y);
    }
  };

  private readonly endPointer = (): void => {
    if (this.dragging) {
      this.commands.pointerUp();
    }
    this.dragging = false;
    this.panning = false;
  };

  private readonly onPointerCancel = (): void => {
    this.commands.cancelDrag();
    this.dragging = false;
    this.panning = false;
  };

  private readonly onWheel = (event: WheelEvent): void => {
    event.preventDefault();
    const rect = this.canvas.getBoundingClientRect();
    const size = this.renderer.size;
    const factor = event.deltaY < 0 ? 1.12 : 1 / 1.12;
    this.camera.zoomAt(event.clientX - rect.left, event.clientY - rect.top, size.width, size.height, factor);
  };

  private readonly onAuxClick = (event: MouseEvent): void => {
    event.preventDefault();
  };

  private readonly onKeyDown = (event: KeyboardEvent): void => {
    if (event.repeat) {
      return;
    }
    const target = event.target as HTMLElement | null;
    const typing = target && (target.tagName === 'INPUT' || target.tagName === 'SELECT' || target.tagName === 'TEXTAREA');
    if (!typing && (event.ctrlKey || event.metaKey)) {
      if (event.code === 'KeyN') {
        event.preventDefault();
        this.handlers.onNewScene();
        return;
      }
      if (event.code === 'KeyO') {
        event.preventDefault();
        this.handlers.onOpenScene();
        return;
      }
      if (event.code === 'KeyS') {
        event.preventDefault();
        if (event.shiftKey) {
          this.handlers.onSaveSceneAs();
        } else {
          this.handlers.onSaveScene();
        }
        return;
      }
    }
    if (event.code === 'Space') {
      event.preventDefault();
      this.handlers.onTogglePause();
    } else if (event.code === 'KeyR') {
      this.handlers.onReset();
    } else if (event.code === 'KeyN') {
      this.handlers.onStep();
    } else if (event.code === 'KeyF') {
      this.handlers.onFit();
    }
  };

  private readonly onBlur = (): void => {
    this.commands.cancelDrag();
    this.dragging = false;
    this.panning = false;
  };

  private readonly onResize = (): void => {
    this.renderer.resize();
  };
}
