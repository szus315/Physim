import type { JointKindName, SimulationCommands } from '../commands/SimulationCommands';
import type { SceneModel } from '../scene/SceneModel';
import { findBody, pickBody, pickJoint } from './hitTest';
import { isJointTool, type BodyKindUi, type EditorOverlayState, type EditorPreview, type EditorTool } from './types';

const MIN_SIZE = 0.05;

function jointKindFromTool(tool: EditorTool): JointKindName | null {
  if (tool === 'hinge') {
    return 'revolute';
  }
  if (tool === 'weld') {
    return 'weld';
  }
  if (tool === 'spring') {
    return 'distance';
  }
  if (tool === 'guide') {
    return 'prismatic';
  }
  if (tool === 'suspension') {
    return 'wheel';
  }
  return null;
}

export class EditorController {
  tool: EditorTool = 'select';
  createKind: BodyKindUi = 0;
  selectedId: number | null = null;
  selectedJointId: number | null = null;
  preview: EditorPreview = null;
  previewLabel = '';
  paused = false;
  showJoints = true;
  pixelsPerMeter = 42;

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
  private jointStep = 0;
  private jointBodyA = 0;
  private jointBodyB = 0;
  private jointAx = 0;
  private jointAy = 0;
  private jointBx = 0;
  private jointBy = 0;
  private jointAxisX = 1;
  private jointAxisY = 0;
  private jointAxisDragging = false;

  constructor(
    private readonly scene: SceneModel,
    private readonly commands: SimulationCommands,
  ) {}

  overlay(): EditorOverlayState {
    return {
      selectedId: this.selectedId,
      selectedJointId: this.selectedJointId,
      preview: this.preview,
      previewLabel: this.previewLabel,
      joints: this.scene.staticJoints,
      showJoints: this.showJoints,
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
    this.selectedJointId = null;
  }

  selectJoint(id: number | null): void {
    this.selectedJointId = id;
    this.selectedId = null;
  }

  syncMissingSelection(): void {
    if (this.selectedId !== null && !this.scene.staticBodies.some((body) => body.id === this.selectedId)) {
      this.select(null);
    }
    if (this.selectedJointId !== null && !this.scene.staticJoints.some((joint) => joint.id === this.selectedJointId)) {
      this.selectJoint(null);
    }
  }

  cancelAction(): void {
    this.drawing = false;
    this.moving = false;
    this.rotating = false;
    this.preview = null;
    this.previewLabel = '';
    this.transformDirty = false;
    this.jointStep = 0;
    this.jointAxisDragging = false;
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
    if (isJointTool(this.tool)) {
      this.beginJoint(worldX, worldY);
      return;
    }
    const jointHit = this.showJoints ? pickJoint(this.scene, worldX, worldY, this.pixelsPerMeter) : null;
    const hit = jointHit === null ? pickBody(this.scene, worldX, worldY) : null;
    if (this.tool === 'delete') {
      if (jointHit !== null) {
        void this.deleteJoint(jointHit);
      } else if (hit !== null) {
        void this.deleteBody(hit);
      }
      return;
    }
    if (jointHit !== null) {
      this.selectJoint(jointHit);
      return;
    }
    this.select(hit);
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
    if (isJointTool(this.tool) && this.jointStep > 0) {
      if (this.jointStep === 2 && !this.jointAxisDragging) {
        return;
      }
      this.updateJointPreview(worldX, worldY);
      return;
    }
    if (this.moving && this.selectedId !== null) {
      this.pendingX = worldX + this.grabOffsetX;
      this.pendingY = worldY + this.grabOffsetY;
      this.transformDirty = true;
      this.flushTransform();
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
      this.flushTransform();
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
    if (isJointTool(this.tool) && this.jointStep === 2 && this.jointAxisDragging) {
      this.updateJointPreview(worldX, worldY);
      this.jointAxisDragging = false;
      void this.commitJoint();
      return;
    }
    this.moving = false;
    this.rotating = false;
    this.flushTransform();
  }

  async deleteSelected(): Promise<void> {
    if (this.selectedJointId !== null) {
      await this.deleteJoint(this.selectedJointId);
      return;
    }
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

  private beginJoint(worldX: number, worldY: number): void {
    const hit = pickBody(this.scene, worldX, worldY);
    if (this.jointStep === 0) {
      if (hit === null) {
        return;
      }
      this.jointStep = 1;
      this.jointBodyA = hit;
      this.jointAx = worldX;
      this.jointAy = worldY;
      this.jointBx = worldX;
      this.jointBy = worldY;
      this.updateJointPreview(worldX, worldY);
      return;
    }
    if (this.jointStep === 1) {
      const kind = jointKindFromTool(this.tool);
      if (!kind) {
        return;
      }
      if (hit !== null && hit === this.jointBodyA) {
        return;
      }
      this.jointBodyB = hit ?? 0;
      if (kind === 'revolute' || kind === 'weld') {
        this.jointBx = this.jointAx;
        this.jointBy = this.jointAy;
        void this.commitJoint();
        return;
      }
      this.jointBx = worldX;
      this.jointBy = worldY;
      if (kind === 'distance') {
        void this.commitJoint();
        return;
      }
      this.jointStep = 2;
      this.jointAxisDragging = false;
      this.jointAxisX = 1;
      this.jointAxisY = 0;
      this.updateJointPreview(this.jointBx, this.jointBy);
      return;
    }
    if (this.jointStep === 2) {
      this.jointAxisDragging = true;
      this.updateJointPreview(worldX, worldY);
    }
  }

  private updateJointPreview(worldX: number, worldY: number): void {
    const kind = jointKindFromTool(this.tool);
    if (!kind) {
      return;
    }
    if (this.jointStep === 2) {
      const dx = worldX - this.jointAx;
      const dy = worldY - this.jointAy;
      const length = Math.hypot(dx, dy);
      this.jointAxisX = length > 1e-4 ? dx / length : 1;
      this.jointAxisY = length > 1e-4 ? dy / length : 0;
    } else if (kind === 'distance' || kind === 'prismatic' || kind === 'wheel') {
      this.jointBx = worldX;
      this.jointBy = worldY;
    } else {
      this.jointBx = this.jointAx;
      this.jointBy = this.jointAy;
    }
    this.preview = {
      kind: 'joint',
      jointKind: kind,
      ax: this.jointAx,
      ay: this.jointAy,
      bx: this.jointBx,
      by: this.jointBy,
      axisX: this.jointAxisX,
      axisY: this.jointAxisY,
    };
    this.previewLabel = this.jointStep === 2 ? 'Ось соединения' : 'Вторая точка';
  }

  private async commitJoint(): Promise<void> {
    const kind = jointKindFromTool(this.tool);
    const bodyA = this.jointBodyA;
    const bodyB = this.jointBodyB;
    const ax = this.jointAx;
    const ay = this.jointAy;
    const bx = this.jointBx;
    const by = this.jointBy;
    const axisX = this.jointAxisX;
    const axisY = this.jointAxisY;
    this.jointStep = 0;
    this.preview = null;
    this.previewLabel = '';
    if (!kind || bodyA === 0 || bodyA === bodyB) {
      return;
    }
    const id = await this.commands.createJoint({
      kind,
      bodyA,
      bodyB,
      anchorAx: ax,
      anchorAy: ay,
      anchorBx: bx,
      anchorBy: by,
      axisX,
      axisY,
    });
    if (id > 0) {
      this.selectJoint(id);
    }
  }

  private async deleteBody(id: number): Promise<void> {
    const ok = await this.commands.destroyBody(id);
    if (ok && this.selectedId === id) {
      this.selectedId = null;
    }
    if (ok && this.selectedJointId !== null && !this.scene.staticJoints.some((joint) => joint.id === this.selectedJointId)) {
      this.selectedJointId = null;
    }
  }

  private async deleteJoint(id: number): Promise<void> {
    const ok = await this.commands.destroyJoint(id);
    if (ok && this.selectedJointId === id) {
      this.selectedJointId = null;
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
    if (!preview || preview.kind === 'joint') {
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
        this.select(id);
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
      this.select(id);
    }
  }

  private flushTransform(): void {
    if (!this.transformDirty || this.selectedId === null) {
      return;
    }
    this.transformDirty = false;
    void this.commands.setBodyTransform(this.selectedId, this.pendingX, this.pendingY, this.pendingAngle);
  }
}
