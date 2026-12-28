import type { SimulationCommands } from '../commands/SimulationCommands';
import type { SceneModel } from '../scene/SceneModel';
import { findBody, pickBody } from './hitTest';
import type { BodyKindUi, EditorOverlayState, EditorPreview, EditorTool } from './types';

const MIN_SIZE = 0.05;

export class EditorController {
  tool: EditorTool = 'select';
  createKind: BodyKindUi = 0;
  selectedId: number | null = null;
  preview: EditorPreview = null;
  previewLabel = '';
  paused = false;

  private drawing = false;
  private moving = false;
  private rotating = false;
  private startX = 0;
  private startY = 0;
  private grabOffsetX = 0;
  private grabOffsetY = 0;
  private rotateStartAngle = 0;
  private rotatePointerAngle = 0;
  private transformDirty = false;
  private pendingX = 0;
  private pendingY = 0;
  private pendingAngle = 0;

  constructor(
    private readonly scene: SceneModel,
    private readonly commands: SimulationCommands,
  ) {}

  overlay(): EditorOverlayState {
    return {
      selectedId: this.selectedId,
      preview: this.preview,
      previewLabel: this.previewLabel,
    };
  }

  setTool(tool: EditorTool): void {
    this.cancelAction();
    this.tool = tool;
  }

  setCreateKind(kind: BodyKindUi): void {
    this.createKind = kind;
  }

  select(id: number | null): void {
    this.selectedId = id;
  }

  cancelAction(): void {
    this.drawing = false;
    this.moving = false;
    this.rotating = false;
    this.preview = null;
    this.previewLabel = '';
    this.transformDirty = false;
    this.commands.cancelDrag();
  }

  pointerDown(worldX: number, worldY: number): void {
    if (this.tool === 'drag') {
      this.commands.pointerDown(worldX, worldY);
      return;
    }
    if (this.tool === 'circle' || this.tool === 'box') {
      this.drawing = true;
      this.startX = worldX;
      this.startY = worldY;
      this.updatePreview(worldX, worldY);
      return;
    }
    const hit = pickBody(this.scene, worldX, worldY);
    if (this.tool === 'delete') {
      if (hit !== null) {
        void this.deleteBody(hit);
      }
      return;
    }
    this.selectedId = hit;
    if (hit === null || !this.paused) {
      return;
    }
    const found = findBody(this.scene, hit);
    if (!found) {
      return;
    }
    if (this.tool === 'move') {
      this.moving = true;
      this.grabOffsetX = found.pose.x - worldX;
      this.grabOffsetY = found.pose.y - worldY;
      this.pendingX = found.pose.x;
      this.pendingY = found.pose.y;
      this.pendingAngle = found.pose.angle;
    } else if (this.tool === 'rotate') {
      this.rotating = true;
      this.rotateStartAngle = found.pose.angle;
      this.rotatePointerAngle = Math.atan2(worldY - found.pose.y, worldX - found.pose.x);
      this.pendingX = found.pose.x;
      this.pendingY = found.pose.y;
    }
  }

  pointerMove(worldX: number, worldY: number): void {
    if (this.tool === 'drag') {
      this.commands.pointerMove(worldX, worldY);
      return;
    }
    if (this.drawing) {
      this.updatePreview(worldX, worldY);
      return;
    }
    if (this.moving && this.selectedId !== null) {
      this.pendingX = worldX + this.grabOffsetX;
      this.pendingY = worldY + this.grabOffsetY;
      this.transformDirty = true;
      void this.flushTransform();
      return;
    }
    if (this.rotating && this.selectedId !== null) {
      const found = findBody(this.scene, this.selectedId);
      if (!found) {
        return;
      }
      const pointerAngle = Math.atan2(worldY - found.pose.y, worldX - found.pose.x);
      this.pendingAngle = this.rotateStartAngle + (pointerAngle - this.rotatePointerAngle);
      this.transformDirty = true;
      void this.flushTransform();
    }
  }

  pointerUp(worldX: number, worldY: number): void {
    if (this.tool === 'drag') {
      this.commands.pointerUp();
      return;
    }
    if (this.drawing) {
      this.updatePreview(worldX, worldY);
      void this.commitPreview();
      return;
    }
    this.moving = false;
    this.rotating = false;
    void this.flushTransform();
  }

  async deleteSelected(): Promise<void> {
    if (this.selectedId !== null) {
      await this.deleteBody(this.selectedId);
    }
  }

  async toggleSelectedKind(): Promise<void> {
    if (this.selectedId === null) {
      return;
    }
    const found = findBody(this.scene, this.selectedId);
    if (!found) {
      return;
    }
    await this.commands.setBodyKind(this.selectedId, found.desc.kind === 1 ? 0 : 1);
  }

  private async deleteBody(id: number): Promise<void> {
    const ok = await this.commands.destroyBody(id);
    if (ok && this.selectedId === id) {
      this.selectedId = null;
    }
  }

  private updatePreview(worldX: number, worldY: number): void {
    if (this.tool === 'circle') {
      const radius = Math.hypot(worldX - this.startX, worldY - this.startY);
      this.preview = { kind: 'circle', x: this.startX, y: this.startY, radius };
      this.previewLabel = `R ${radius.toFixed(2)} м`;
      return;
    }
    const halfWidth = Math.abs(worldX - this.startX) * 0.5;
    const halfHeight = Math.abs(worldY - this.startY) * 0.5;
    this.preview = {
      kind: 'box',
      x: (this.startX + worldX) * 0.5,
      y: (this.startY + worldY) * 0.5,
      halfWidth,
      halfHeight,
    };
    this.previewLabel = `${(halfWidth * 2).toFixed(2)} × ${(halfHeight * 2).toFixed(2)} м`;
  }

  private async commitPreview(): Promise<void> {
    const preview = this.preview;
    this.drawing = false;
    this.preview = null;
    this.previewLabel = '';
    if (!preview) {
      return;
    }
    if (preview.kind === 'circle') {
      if (preview.radius < MIN_SIZE) {
        return;
      }
      const id = await this.commands.spawnBody({
        shape: 0,
        kind: this.createKind,
        x: preview.x,
        y: preview.y,
        radius: preview.radius,
      });
      if (id > 0) {
        this.selectedId = id;
      }
      return;
    }
    if (preview.halfWidth < MIN_SIZE || preview.halfHeight < MIN_SIZE) {
      return;
    }
    const id = await this.commands.spawnBody({
      shape: 1,
      kind: this.createKind,
      x: preview.x,
      y: preview.y,
      halfWidth: preview.halfWidth,
      halfHeight: preview.halfHeight,
    });
    if (id > 0) {
      this.selectedId = id;
    }
  }

  private async flushTransform(): Promise<void> {
    if (!this.transformDirty || this.selectedId === null) {
      return;
    }
    this.transformDirty = false;
    await this.commands.setBodyTransform(this.selectedId, this.pendingX, this.pendingY, this.pendingAngle);
  }
}
