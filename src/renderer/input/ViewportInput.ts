import type { Camera } from '../camera';
import type { EditorController } from '../editor/EditorController';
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
  onDelete: () => void;
  onEscape: () => void;
  onSelectAll: () => void;
  onContextMenu: (clientX: number, clientY: number, worldX: number, worldY: number) => void;
  onPreviewLabel: (text: string, clientX: number, clientY: number) => void;
  onResize?: () => void;
}

export class ViewportInput {
  private panning = false;
  private rotatingRight = false;
  private lastPanX = 0;
  private lastPanY = 0;
  private readonly canvas: HTMLCanvasElement;
  private readonly camera: Camera;
  private readonly renderer: PixiWebglRenderer;
  private readonly editor: EditorController;
  private readonly handlers: ViewportInputHandlers;

  constructor(
    canvas: HTMLCanvasElement,
    camera: Camera,
    renderer: PixiWebglRenderer,
    editor: EditorController,
    handlers: ViewportInputHandlers,
  ) {
    this.canvas = canvas;
    this.camera = camera;
    this.renderer = renderer;
    this.editor = editor;
    this.handlers = handlers;
  }

  attach(): void {
    this.canvas.addEventListener('pointerdown', this.onPointerDown);
    this.canvas.addEventListener('pointermove', this.onPointerMove);
    this.canvas.addEventListener('pointerup', this.endPointer);
    this.canvas.addEventListener('pointercancel', this.onPointerCancel);
    this.canvas.addEventListener('wheel', this.onWheel, { passive: false });
    this.canvas.addEventListener('auxclick', this.onAuxClick);
    this.canvas.addEventListener('contextmenu', this.onContextMenu);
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
    this.canvas.removeEventListener('contextmenu', this.onContextMenu);
    window.removeEventListener('keydown', this.onKeyDown);
    window.removeEventListener('blur', this.onBlur);
    window.removeEventListener('resize', this.onResize);
  }

  private worldFromEvent(event: PointerEvent | WheelEvent | MouseEvent): { x: number; y: number } {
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
      if (this.rotatingRight) {
        this.finishRightRotate();
      }
      const world = this.worldFromEvent(event);
      const rect = this.canvas.getBoundingClientRect();
      this.editor.pointerDown(world.x, world.y, {
        shift: event.shiftKey,
        ctrl: event.ctrlKey || event.metaKey,
        alt: event.altKey,
        screenX: event.clientX - rect.left,
        screenY: event.clientY - rect.top,
      });
      return;
    }
    if (event.button === 2) {
      const world = this.worldFromEvent(event);
      const rect = this.canvas.getBoundingClientRect();
      this.rotatingRight = true;
      this.editor.pointerRightDown(world.x, world.y, {
        shift: event.shiftKey,
        ctrl: event.ctrlKey || event.metaKey,
        alt: event.altKey,
        screenX: event.clientX - rect.left,
        screenY: event.clientY - rect.top,
      });
    }
  };

  private readonly onPointerMove = (event: PointerEvent): void => {
    if (this.panning) {
      this.camera.panPixels(event.clientX - this.lastPanX, event.clientY - this.lastPanY);
      this.lastPanX = event.clientX;
      this.lastPanY = event.clientY;
      return;
    }
    const world = this.worldFromEvent(event);
    const rect = this.canvas.getBoundingClientRect();
    const mods = {
      shift: event.shiftKey,
      ctrl: event.ctrlKey || event.metaKey,
      alt: event.altKey,
      screenX: event.clientX - rect.left,
      screenY: event.clientY - rect.top,
    };
    if (this.rotatingRight) {
      if ((event.buttons & 2) !== 0) {
        this.editor.pointerRightMove(world.x, world.y, mods);
        return;
      }
      this.finishRightRotate();
    }
    this.editor.pointerMove(world.x, world.y, mods);
    this.handlers.onPreviewLabel(this.editor.previewLabel, event.clientX, event.clientY);
  };

  private readonly endPointer = (event: PointerEvent): void => {
    if (this.panning) {
      this.panning = false;
      return;
    }
    if (event.button === 2) {
      this.finishRightRotate();
      this.handlers.onPreviewLabel('', event.clientX, event.clientY);
      return;
    }
    if (this.rotatingRight) {
      this.finishRightRotate();
    }
    const world = this.worldFromEvent(event);
    this.editor.pointerUp(world.x, world.y);
    this.handlers.onPreviewLabel('', event.clientX, event.clientY);
  };

  private finishRightRotate(): void {
    if (!this.rotatingRight) {
      return;
    }
    this.rotatingRight = false;
    this.editor.pointerRightUp();
  }

  private readonly onPointerCancel = (): void => {
    this.editor.cancelAction();
    this.panning = false;
    this.rotatingRight = false;
    this.handlers.onPreviewLabel('', 0, 0);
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

  private readonly onContextMenu = (event: MouseEvent): void => {
    event.preventDefault();
    if (this.editor.consumeContextMenuSuppression()) {
      return;
    }
    const world = this.worldFromEvent(event);
    this.handlers.onContextMenu(event.clientX, event.clientY, world.x, world.y);
  };

  private readonly onKeyDown = (event: KeyboardEvent): void => {
    if (event.repeat) {
      return;
    }
    const target = event.target instanceof HTMLElement ? event.target : null;
    const typing =
      target &&
      (target.tagName === 'INPUT' ||
        target.tagName === 'SELECT' ||
        target.tagName === 'TEXTAREA' ||
        target.isContentEditable ||
        Boolean(target.closest('.cm-editor, .scripts-panel, .scripts-menu, .scripts-form, .float-dialog[data-window-id="scripts"]')));
    if (typing) {
      return;
    }
    if (event.ctrlKey || event.metaKey) {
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
      if (event.code === 'KeyA') {
        event.preventDefault();
        this.handlers.onSelectAll();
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
    } else if (event.code === 'Enter' && this.editor.polygonDraftActive()) {
      event.preventDefault();
      this.editor.finishPolygon();
    } else if ((event.code === 'Delete' || event.code === 'Backspace') && this.editor.undoPolygonVertex()) {
      event.preventDefault();
    } else if (event.code === 'Delete' || event.code === 'Backspace') {
      this.handlers.onDelete();
    } else if (event.code === 'Escape') {
      this.handlers.onEscape();
    }
  };

  private readonly onBlur = (): void => {
    this.editor.cancelAction();
    this.panning = false;
    this.rotatingRight = false;
  };

  private readonly onResize = (): void => {
    this.handlers.onResize?.();
  };
}
