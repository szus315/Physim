import type { SimulationCommands } from '../commands/SimulationCommands';
import { physicsLocalToWorld, worldToBodyLocal } from '../coords';
import type { SceneModel } from '../scene/SceneModel';
import {
  bodyIntersectsRect,
  findBody,
  pickBodies,
  pickBody,
  pickJoint,
  jointIntersectsRect,
} from './hitTest';
import { buildBodyPoseIndex, jointWorldPose } from './jointPose';
import { formatUiNumber } from '../ui/formatNumber';
import { isJointTool, type BodyKindUi, type EditorOverlayState, type EditorPreview, type EditorTool } from './types';

const MIN_SIZE = 0.05;
const DRAG_THRESHOLD_PX = 4;

export interface PointerMods {
  shift: boolean;
  ctrl: boolean;
  screenX: number;
  screenY: number;
}

function jointKindFromTool(tool: EditorTool): 'revolute' | 'weld' | 'distance' | 'prismatic' | 'wheel' | null {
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

function unique(ids: number[]): number[] {
  return [...new Set(ids)];
}

export class EditorController {
  tool: EditorTool = 'drag';
  createKind: BodyKindUi = 0;
  selectedBodies: number[] = [];
  selectedJoints: number[] = [];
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
  private transformDirty = false;
  private pendingTransforms: Array<{ id: number; x: number; y: number; angle: number }> = [];
  private moveOrigin: Array<{ id: number; x: number; y: number; angle: number }> = [];
  private grabOffsetX = 0;
  private grabOffsetY = 0;
  private rotateStart: Array<{ id: number; x: number; y: number; angle: number }> = [];
  private rotateCenterX = 0;
  private rotateCenterY = 0;
  private rotatePointerAngle = 0;
  private jointStep = 0;
  private jointBodyA = 0;
  private jointBodyB = 0;
  private jointAx = 0;
  private jointAy = 0;
  private jointBx = 0;
  private jointBy = 0;
  private jointLocalAx = 0;
  private jointLocalAy = 0;
  private jointLocalBx = 0;
  private jointLocalBy = 0;
  private jointAxisX = 1;
  private jointAxisY = 0;
  private jointAxisDragging = false;
  private pointerActive = false;
  private pointerMoved = false;
  private pointerScreenX = 0;
  private pointerScreenY = 0;
  private pointerWorldX = 0;
  private pointerWorldY = 0;
  private pointerMods: PointerMods = { shift: false, ctrl: false, screenX: 0, screenY: 0 };
  private pressBody: number | null = null;
  private pressJoint: number | null = null;
  private pressPreferJoint = false;
  private marquee = false;
  private physicsDrag = false;
  private additive = false;

  constructor(
    private readonly scene: SceneModel,
    private readonly commands: SimulationCommands,
  ) {}

  get selectedId(): number | null {
    return this.selectedBodies.length === 1 && this.selectedJoints.length === 0 ? this.selectedBodies[0] : null;
  }

  get selectedJointId(): number | null {
    return this.selectedJoints.length === 1 && this.selectedBodies.length === 0 ? this.selectedJoints[0] : null;
  }

  overlay(): EditorOverlayState {
    return {
      selectedBodies: this.selectedBodies,
      selectedJoints: this.selectedJoints,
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

  setShowJoints(show: boolean): void {
    this.showJoints = show;
    if (!show) {
      this.selectedJoints = [];
    }
  }

  setCreateKind(kind: BodyKindUi): void {
    this.createKind = kind;
  }

  select(id: number | null): void {
    this.selectedBodies = id === null ? [] : [id];
    this.selectedJoints = [];
  }

  selectJoint(id: number | null): void {
    this.selectedJoints = id === null ? [] : [id];
    this.selectedBodies = [];
  }

  setSelection(bodies: number[], joints: number[]): void {
    this.selectedBodies = unique(bodies);
    this.selectedJoints = unique(joints);
  }

  clearSelection(): void {
    this.selectedBodies = [];
    this.selectedJoints = [];
  }

  isSelectedBody(id: number): boolean {
    return this.selectedBodies.includes(id);
  }

  isSelectedJoint(id: number): boolean {
    return this.selectedJoints.includes(id);
  }

  syncMissingSelection(): void {
    const bodies = new Set(this.scene.staticBodies.map((body) => body.id));
    const joints = new Set(this.scene.staticJoints.map((joint) => joint.id));
    this.selectedBodies = this.selectedBodies.filter((id) => bodies.has(id));
    this.selectedJoints = this.selectedJoints.filter((id) => joints.has(id) && this.showJoints);
    if (this.jointStep > 0) {
      if ((this.jointBodyA !== 0 && !bodies.has(this.jointBodyA)) || (this.jointBodyB !== 0 && !bodies.has(this.jointBodyB))) {
        this.cancelAction();
      }
    }
  }

  cancelAction(): void {
    this.drawing = false;
    this.moving = false;
    this.rotating = false;
    this.preview = null;
    this.previewLabel = '';
    this.transformDirty = false;
    this.pendingTransforms = [];
    this.jointStep = 0;
    this.jointAxisDragging = false;
    this.pointerActive = false;
    this.pointerMoved = false;
    this.marquee = false;
    this.physicsDrag = false;
    this.commands.cancelDrag();
  }

  pointerDown(worldX: number, worldY: number, mods: PointerMods = { shift: false, ctrl: false, screenX: 0, screenY: 0 }): void {
    this.pointerActive = true;
    this.pointerMoved = false;
    this.pointerScreenX = mods.screenX;
    this.pointerScreenY = mods.screenY;
    this.pointerWorldX = worldX;
    this.pointerWorldY = worldY;
    this.pointerMods = mods;
    this.additive = mods.shift || mods.ctrl;
    const jointHit = this.showJoints ? pickJoint(this.scene, worldX, worldY, this.pixelsPerMeter) : null;
    const bodyHit = pickBody(this.scene, worldX, worldY);
    this.pressJoint = jointHit;
    this.pressBody = bodyHit;
    this.pressPreferJoint = this.preferJointTarget(bodyHit, jointHit);
    if (this.tool === 'circle' || this.tool === 'box') {
      this.startX = worldX;
      this.startY = worldY;
      return;
    }
    if (isJointTool(this.tool)) {
      this.beginJoint(worldX, worldY);
      return;
    }
    if (this.tool === 'delete') {
      return;
    }
    if (this.tool === 'move' || this.tool === 'rotate') {
      if (bodyHit === null) {
        return;
      }
      if (!this.additive && !this.isSelectedBody(bodyHit)) {
        this.select(bodyHit);
      }
    }
  }

  pointerMove(worldX: number, worldY: number, mods: PointerMods = this.pointerMods): void {
    if (this.drawing) {
      this.updatePreview(worldX, worldY);
      return;
    }
    if (isJointTool(this.tool)) {
      if (this.jointStep === 0) {
        this.updateJointHover(worldX, worldY);
        return;
      }
      if (this.jointStep === 2 && !this.jointAxisDragging) {
        this.updateJointPreview(worldX, worldY);
        return;
      }
      this.updateJointPreview(worldX, worldY);
      return;
    }
    if (this.pointerActive && !this.pointerMoved) {
      const dx = mods.screenX - this.pointerScreenX;
      const dy = mods.screenY - this.pointerScreenY;
      if (Math.hypot(dx, dy) >= DRAG_THRESHOLD_PX) {
        this.pointerMoved = true;
        if (this.tool === 'circle' || this.tool === 'box') {
          this.drawing = true;
          this.updatePreview(worldX, worldY);
          return;
        }
        if (this.tool === 'move' || this.tool === 'rotate') {
          this.beginPausedTransform(worldX, worldY);
          return;
        }
        this.beginDragGesture(worldX, worldY);
      }
    }
    if (this.marquee) {
      this.preview = { kind: 'marquee', x0: this.pointerWorldX, y0: this.pointerWorldY, x1: worldX, y1: worldY };
      this.previewLabel = 'Рамка выделения';
      return;
    }
    if (this.physicsDrag) {
      this.commands.pointerMove(worldX, worldY);
      return;
    }
    if (this.moving) {
      const dx = worldX - this.grabOffsetX;
      const dy = worldY - this.grabOffsetY;
      this.pendingTransforms = this.moveOrigin.map((item) => ({
        id: item.id,
        x: item.x + dx,
        y: item.y + dy,
        angle: item.angle,
      }));
      this.transformDirty = true;
      this.flushTransform();
      return;
    }
    if (this.rotating) {
      const pointerAngle = Math.atan2(worldY - this.rotateCenterY, worldX - this.rotateCenterX);
      const delta = pointerAngle - this.rotatePointerAngle;
      const c = Math.cos(delta);
      const s = Math.sin(delta);
      this.pendingTransforms = this.rotateStart.map((item) => {
        const rx = item.x - this.rotateCenterX;
        const ry = item.y - this.rotateCenterY;
        return {
          id: item.id,
          x: this.rotateCenterX + rx * c - ry * s,
          y: this.rotateCenterY + rx * s + ry * c,
          angle: item.angle + delta,
        };
      });
      this.transformDirty = true;
      this.flushTransform();
    }
  }

  pointerUp(worldX: number, worldY: number): void {
    if ((this.tool === 'circle' || this.tool === 'box') && !this.pointerMoved) {
      this.applyClickSelection();
      this.pointerActive = false;
      return;
    }
    if (this.drawing) {
      this.updatePreview(worldX, worldY);
      void this.commitPreview();
      this.pointerActive = false;
      return;
    }
    if ((this.tool === 'move' || this.tool === 'rotate') && !this.pointerMoved) {
      if (this.pressBody === null && this.pressJoint === null) {
        if (!this.additive) {
          this.clearSelection();
        }
      } else {
        this.applyClickSelection();
      }
      this.pointerActive = false;
      return;
    }
    if (isJointTool(this.tool) && this.jointStep === 2 && this.jointAxisDragging) {
      this.updateJointPreview(worldX, worldY);
      this.jointAxisDragging = false;
      void this.commitJoint();
      this.pointerActive = false;
      return;
    }
    if (this.tool === 'delete' && !this.pointerMoved) {
      if (this.pressPreferJoint && this.pressJoint !== null) {
        void this.commands.editorOp({ kind: 'destroy', jointIds: [this.pressJoint] });
      } else if (this.pressBody !== null) {
        void this.commands.editorOp({ kind: 'destroy', bodyIds: [this.pressBody] });
      } else if (this.pressJoint !== null) {
        void this.commands.editorOp({ kind: 'destroy', jointIds: [this.pressJoint] });
      }
    } else if (this.marquee) {
      this.applyMarquee(worldX, worldY);
    } else if (this.tool === 'drag' && !this.pointerMoved && !this.physicsDrag) {
      this.applyClickSelection();
    }
    if (this.physicsDrag) {
      this.commands.pointerUp();
    }
    this.moving = false;
    this.rotating = false;
    this.flushTransform();
    this.pointerActive = false;
    this.marquee = false;
    this.physicsDrag = false;
    if (this.preview?.kind === 'marquee') {
      this.preview = null;
      this.previewLabel = '';
    }
  }

  async deleteSelected(): Promise<void> {
    if (this.selectedBodies.length === 0 && this.selectedJoints.length === 0) {
      return;
    }
    const result = await this.commands.editorOp({
      kind: 'destroy',
      bodyIds: this.selectedBodies,
      jointIds: this.selectedJoints,
    });
    if (result.ok) {
      this.clearSelection();
    }
  }

  selectAll(): void {
    this.selectedBodies = this.scene.staticBodies.map((body) => body.id);
    this.selectedJoints = this.showJoints ? this.scene.staticJoints.map((joint) => joint.id) : [];
  }

  invertSelection(): void {
    const bodies = new Set(this.selectedBodies);
    const joints = new Set(this.selectedJoints);
    this.selectedBodies = this.scene.staticBodies.map((body) => body.id).filter((id) => !bodies.has(id));
    this.selectedJoints = this.showJoints ? this.scene.staticJoints.map((joint) => joint.id).filter((id) => !joints.has(id)) : [];
  }

  ensureContextTarget(worldX: number, worldY: number): void {
    const jointHit = this.showJoints ? pickJoint(this.scene, worldX, worldY, this.pixelsPerMeter) : null;
    const bodyHit = pickBody(this.scene, worldX, worldY);
    if (bodyHit !== null && this.isSelectedBody(bodyHit)) {
      return;
    }
    if (jointHit !== null && this.isSelectedJoint(jointHit) && bodyHit === null) {
      return;
    }
    if (this.preferJointTarget(bodyHit, jointHit) && jointHit !== null) {
      this.selectJoint(jointHit);
      return;
    }
    if (bodyHit !== null) {
      this.select(bodyHit);
    }
  }

  private beginPausedTransform(worldX: number, worldY: number): void {
    if (!this.paused || this.pressBody === null) {
      return;
    }
    if (this.additive) {
      if (!this.isSelectedBody(this.pressBody)) {
        this.selectedBodies = unique([...this.selectedBodies, this.pressBody]);
        this.selectedJoints = [];
      }
    } else if (!this.isSelectedBody(this.pressBody)) {
      this.select(this.pressBody);
    }
    this.captureGroup();
    if (this.tool === 'move') {
      this.moving = true;
      this.grabOffsetX = this.pointerWorldX;
      this.grabOffsetY = this.pointerWorldY;
      const dx = worldX - this.grabOffsetX;
      const dy = worldY - this.grabOffsetY;
      this.pendingTransforms = this.moveOrigin.map((item) => ({
        id: item.id,
        x: item.x + dx,
        y: item.y + dy,
        angle: item.angle,
      }));
      this.transformDirty = true;
      this.flushTransform();
      return;
    }
    this.rotating = true;
    this.rotatePointerAngle = Math.atan2(this.pointerWorldY - this.rotateCenterY, this.pointerWorldX - this.rotateCenterX);
    const pointerAngle = Math.atan2(worldY - this.rotateCenterY, worldX - this.rotateCenterX);
    const delta = pointerAngle - this.rotatePointerAngle;
    const c = Math.cos(delta);
    const s = Math.sin(delta);
    this.pendingTransforms = this.rotateStart.map((item) => {
      const rx = item.x - this.rotateCenterX;
      const ry = item.y - this.rotateCenterY;
      return {
        id: item.id,
        x: this.rotateCenterX + rx * c - ry * s,
        y: this.rotateCenterY + rx * s + ry * c,
        angle: item.angle + delta,
      };
    });
    this.transformDirty = true;
    this.flushTransform();
  }

  private beginDragGesture(worldX: number, worldY: number): void {
    if (this.tool !== 'drag') {
      return;
    }
    if (this.additive) {
      if (this.pressBody === null && this.pressJoint === null) {
        this.marquee = true;
        this.preview = { kind: 'marquee', x0: this.pointerWorldX, y0: this.pointerWorldY, x1: worldX, y1: worldY };
      }
      return;
    }
    if (this.pressBody !== null) {
      if (!this.isSelectedBody(this.pressBody)) {
        this.select(this.pressBody);
      }
      this.physicsDrag = true;
      this.commands.pointerDown(worldX, worldY);
      return;
    }
    this.marquee = true;
    this.preview = { kind: 'marquee', x0: this.pointerWorldX, y0: this.pointerWorldY, x1: worldX, y1: worldY };
  }

  private applyClickSelection(): void {
    if (this.pressPreferJoint && this.pressJoint !== null) {
      if (this.additive) {
        this.toggleJoint(this.pressJoint);
      } else {
        this.selectJoint(this.pressJoint);
      }
      return;
    }
    if (this.pressBody !== null) {
      if (this.additive) {
        this.toggleBody(this.pressBody);
      } else {
        this.select(this.pressBody);
      }
      return;
    }
    if (this.pressJoint !== null) {
      if (this.additive) {
        this.toggleJoint(this.pressJoint);
      } else {
        this.selectJoint(this.pressJoint);
      }
      return;
    }
    if (!this.additive) {
      this.clearSelection();
    }
  }

  private preferJointTarget(bodyHit: number | null, jointHit: number | null): boolean {
    if (jointHit === null) {
      return false;
    }
    if (bodyHit === null) {
      return true;
    }
    const found = findBody(this.scene, bodyHit);
    if (!found) {
      return true;
    }
    const span =
      found.desc.shape === 0
        ? found.desc.radius * 2
        : Math.max(found.desc.halfWidth, found.desc.halfHeight) * 2;
    return span * this.pixelsPerMeter >= 14;
  }

  private toggleBody(id: number): void {
    this.selectedBodies = this.selectedBodies.includes(id) ? this.selectedBodies.filter((item) => item !== id) : [...this.selectedBodies, id];
  }

  private toggleJoint(id: number): void {
    this.selectedJoints = this.selectedJoints.includes(id) ? this.selectedJoints.filter((item) => item !== id) : [...this.selectedJoints, id];
  }

  private applyMarquee(worldX: number, worldY: number): void {
    const minX = Math.min(this.pointerWorldX, worldX);
    const maxX = Math.max(this.pointerWorldX, worldX);
    const minY = Math.min(this.pointerWorldY, worldY);
    const maxY = Math.max(this.pointerWorldY, worldY);
    const snapshot = this.scene.snapshot;
    if (!snapshot) {
      return;
    }
    const poses = buildBodyPoseIndex(snapshot);
    const bodies: number[] = [];
    for (const desc of this.scene.staticBodies) {
      const pose = poses.get(desc.id);
      if (pose && bodyIntersectsRect(desc, pose, minX, minY, maxX, maxY)) {
        bodies.push(desc.id);
      }
    }
    const joints: number[] = [];
    if (this.showJoints) {
      for (const joint of this.scene.staticJoints) {
        const pose = jointWorldPose(joint, snapshot, poses);
        if (pose && jointIntersectsRect(joint, this.scene, pose, minX, minY, maxX, maxY)) {
          joints.push(joint.id);
        }
      }
    }
    if (this.additive) {
      this.selectedBodies = unique([...this.selectedBodies, ...bodies]);
      this.selectedJoints = unique([...this.selectedJoints, ...joints]);
    } else {
      this.selectedBodies = bodies;
      this.selectedJoints = joints;
    }
  }

  private captureGroup(): void {
    this.moveOrigin = [];
    this.rotateStart = [];
    let cx = 0;
    let cy = 0;
    for (const id of this.selectedBodies) {
      const found = findBody(this.scene, id);
      if (!found) {
        continue;
      }
      const item = { id, x: found.pose.x, y: found.pose.y, angle: found.pose.angle };
      this.moveOrigin.push(item);
      this.rotateStart.push(item);
      cx += found.pose.x;
      cy += found.pose.y;
    }
    const count = Math.max(1, this.rotateStart.length);
    this.rotateCenterX = cx / count;
    this.rotateCenterY = cy / count;
  }

  private beginJoint(worldX: number, worldY: number): void {
    const kind = jointKindFromTool(this.tool);
    if (!kind) {
      return;
    }
    const hits = pickBodies(this.scene, worldX, worldY);
    if (kind === 'revolute' || kind === 'weld') {
      if (hits.length === 0) {
        return;
      }
      if (hits.length === 1) {
        this.jointBodyA = 0;
        this.jointBodyB = hits[0];
      } else {
        this.jointBodyA = hits[1];
        this.jointBodyB = hits[0];
      }
      this.jointAx = worldX;
      this.jointAy = worldY;
      this.jointBx = worldX;
      this.jointBy = worldY;
      void this.commitJoint();
      return;
    }
    if (this.jointStep === 0) {
      this.jointStep = 1;
      this.jointBodyA = hits[0] ?? 0;
      this.storeLocal(true, worldX, worldY);
      this.jointBx = worldX;
      this.jointBy = worldY;
      this.updateJointPreview(worldX, worldY);
      return;
    }
    if (this.jointStep === 1) {
      this.jointBodyB = hits[0] ?? 0;
      if (this.jointBodyA === 0 && this.jointBodyB === 0) {
        return;
      }
      if (this.jointBodyA !== 0 && this.jointBodyA === this.jointBodyB) {
        return;
      }
      this.storeLocal(false, worldX, worldY);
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

  private storeLocal(first: boolean, worldX: number, worldY: number): void {
    const bodyId = first ? this.jointBodyA : this.jointBodyB;
    const found = bodyId === 0 ? null : findBody(this.scene, bodyId);
    if (!found) {
      if (first) {
        this.jointAx = worldX;
        this.jointAy = worldY;
        this.jointLocalAx = worldX;
        this.jointLocalAy = worldY;
      } else {
        this.jointBx = worldX;
        this.jointBy = worldY;
        this.jointLocalBx = worldX;
        this.jointLocalBy = worldY;
      }
      return;
    }
    const local = worldToBodyLocal(found.pose.x, found.pose.y, found.pose.angle, worldX, worldY);
    if (first) {
      this.jointLocalAx = local.x;
      this.jointLocalAy = local.y;
      this.jointAx = worldX;
      this.jointAy = worldY;
    } else {
      this.jointLocalBx = local.x;
      this.jointLocalBy = local.y;
      this.jointBx = worldX;
      this.jointBy = worldY;
    }
  }

  private refreshAnchoredPoints(): void {
    const refresh = (bodyId: number, localX: number, localY: number, first: boolean) => {
      if (bodyId === 0) {
        return;
      }
      const found = findBody(this.scene, bodyId);
      if (!found) {
        this.cancelAction();
        return;
      }
      const world = physicsLocalToWorld(found.pose.x, found.pose.y, found.pose.angle, localX, localY);
      if (first) {
        this.jointAx = world.x;
        this.jointAy = world.y;
      } else {
        this.jointBx = world.x;
        this.jointBy = world.y;
      }
    };
    refresh(this.jointBodyA, this.jointLocalAx, this.jointLocalAy, true);
    if (this.jointStep >= 1 && (this.jointBodyB !== 0 || this.tool === 'spring')) {
      refresh(this.jointBodyB, this.jointLocalBx, this.jointLocalBy, false);
    }
  }

  private updateJointHover(worldX: number, worldY: number): void {
    const kind = jointKindFromTool(this.tool);
    if (!kind) {
      return;
    }
    const hits = pickBodies(this.scene, worldX, worldY);
    if ((kind === 'revolute' || kind === 'weld') && hits.length === 0) {
      this.preview = null;
      this.previewLabel = '';
      return;
    }
    this.preview = {
      kind: 'joint',
      jointKind: kind,
      ax: worldX,
      ay: worldY,
      bx: worldX,
      by: worldY,
      axisX: 1,
      axisY: 0,
      restLength: kind === 'distance' ? 1 : 0.2,
      spring: kind === 'distance' || kind === 'wheel',
      highlightIds: hits.slice(0, 2),
    };
    this.previewLabel = hits.length === 0 ? 'Мир' : hits.length === 1 ? 'Тело и мир' : 'Два тела';
  }

  private updateJointPreview(worldX: number, worldY: number): void {
    const kind = jointKindFromTool(this.tool);
    if (!kind) {
      return;
    }
    this.refreshAnchoredPoints();
    if (this.jointStep === 2 && this.jointAxisDragging) {
      const dx = worldX - this.jointAx;
      const dy = worldY - this.jointAy;
      const length = Math.hypot(dx, dy);
      this.jointAxisX = length > 1e-4 ? dx / length : 1;
      this.jointAxisY = length > 1e-4 ? dy / length : 0;
    } else if (this.jointStep === 1) {
      this.jointBx = worldX;
      this.jointBy = worldY;
    }
    const restLength = Math.hypot(this.jointBx - this.jointAx, this.jointBy - this.jointAy);
    this.preview = {
      kind: 'joint',
      jointKind: kind,
      ax: this.jointAx,
      ay: this.jointAy,
      bx: this.jointBx,
      by: this.jointBy,
      axisX: this.jointAxisX,
      axisY: this.jointAxisY,
      restLength,
      spring: kind === 'distance' || kind === 'wheel',
      highlightIds: [this.jointBodyA, this.jointBodyB].filter((id) => id !== 0),
    };
    if (this.jointStep === 2) {
      this.previewLabel = 'Потяните, чтобы задать ось';
    } else if (kind === 'distance') {
      this.previewLabel = this.jointBodyA === 0 ? 'Вторая точка на теле' : 'Вторая точка · тело или мир';
    } else {
      this.previewLabel = 'Вторая точка, затем ось';
    }
  }

  private async commitJoint(): Promise<void> {
    const kind = jointKindFromTool(this.tool);
    this.refreshAnchoredPoints();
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
    if (!kind || bodyA === bodyB || (bodyA === 0 && bodyB === 0)) {
      return;
    }
    const epoch = this.commands.sceneEpoch;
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
    if (id > 0 && this.commands.sceneEpoch === epoch) {
      this.selectJoint(id);
    }
  }

  private updatePreview(worldX: number, worldY: number): void {
    if (this.tool === 'circle') {
      const radius = Math.hypot(worldX - this.startX, worldY - this.startY);
      this.preview = { kind: 'circle', x: this.startX, y: this.startY, radius };
      this.previewLabel = `R ${formatUiNumber(radius)} м`;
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
    this.previewLabel = `${formatUiNumber(halfWidth * 2)} × ${formatUiNumber(halfHeight * 2)} м`;
  }

  private async commitPreview(): Promise<void> {
    const preview = this.preview;
    this.drawing = false;
    this.preview = null;
    this.previewLabel = '';
    if (!preview || preview.kind === 'joint' || preview.kind === 'marquee') {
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
    if (!this.transformDirty || this.pendingTransforms.length === 0) {
      return;
    }
    this.transformDirty = false;
    void this.commands.editorOp({ kind: 'transform', transforms: this.pendingTransforms });
  }
}
