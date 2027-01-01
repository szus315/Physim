import type { SimulationCommands } from '../commands/SimulationCommands';
import { physicsLocalToWorld, worldToBodyLocal } from '../coords';
import { uniqueBodyIds } from '../protocol';
import type { SceneModel } from '../scene/SceneModel';
import {
  bodyContainsPoint,
  bodyIntersectsRect,
  findBody,
  pickBodies,
  pickBody,
  pickFigure,
  pickEmitter,
  pickJoint,
  pickSpringAnchor,
  jointIntersectsRect,
} from './hitTest';
import { buildBodyPoseIndex, jointWorldPose } from './jointPose';
import { formatLength, formatLengthSize, MIN_BOX_HALF_M, MIN_CIRCLE_RADIUS_M } from '../ui/formatNumber';
import { nearestMoveSnapLocal, snapPoint, visibleGridStep } from './gridSnap';
import { isJointTool, type BodyKindUi, type EditorOverlayState, type EditorPreview, type EditorTool } from './types';

const DRAG_THRESHOLD_PX = 4;

export interface PointerMods {
  shift: boolean;
  ctrl: boolean;
  alt: boolean;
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
  selectedFigureId: number | null = null;
  selectedJoints: number[] = [];
  selectedEmitters: number[] = [];
  pendingEmitterTemplateBody: number | null = null;
  pendingEmitterTemplateTarget: number | null = null;
  selectedSpringEnd: 'A' | 'B' | null = null;
  preview: EditorPreview = null;
  previewLabel = '';
  notice = '';
  paused = false;

  setPaused(paused: boolean): void {
    if (this.paused && !paused && this.springAnchorDragging) {
      this.springAnchorDragging = false;
      this.springAnchorJointId = 0;
      this.springHandlePreview = null;
      this.pointerActive = false;
    }
    this.paused = paused;
  }

  abandonAction(): void {
    this.springAnchorDragging = false;
    this.springAnchorJointId = 0;
    this.springHandlePreview = null;
    this.cancelAction();
  }
  showJoints = true;
  pixelsPerMeter = 42;
  snapEnabled = false;

  private lastClickAt = 0;
  private lastClickScreenX = 0;
  private lastClickScreenY = 0;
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
  private moveAnchorLocalX = 0;
  private moveAnchorLocalY = 0;
  private rotateStart: Array<{ id: number; x: number; y: number; angle: number }> = [];
  private rotateCenterX = 0;
  private rotateCenterY = 0;
  private rotatePointerAngle = 0;
  private jointStep = 0;
  private jointBodyA = 0;
  private jointBodyB = 0;
  private jointFigureA = 0;
  private jointFigureB = 0;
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
  private pointerMods: PointerMods = { shift: false, ctrl: false, alt: false, screenX: 0, screenY: 0 };
  private polygonPoints: Array<{ x: number; y: number }> = [];
  private polygonCursor: { x: number; y: number } | null = null;
  private polygonFinishing = false;
  private polygonFinishToken = 0;
  private pressBody: number | null = null;
  private pressEmitter: number | null = null;
  private pressJoint: number | null = null;
  private movingEmitter: { id: number; x: number; y: number; angle: number } | null = null;
  private pressPreferJoint = false;
  private marquee = false;
  private physicsDrag = false;
  private additive = false;
  private snapStep = 1;
  private pausedSelectedEdit = false;
  private rmbArmed = false;
  private rmbRotated = false;
  private suppressContextMenu = false;
  private pressSpringAnchor: 'A' | 'B' | null = null;
  private springAnchorDragging = false;
  private springAnchorJointId = 0;
  private springAnchorEpoch = 0;
  private springAnchorOriginA = { x: 0, y: 0 };
  private springAnchorOriginB = { x: 0, y: 0 };
  private springHandlePreview: { jointId: number; ax: number; ay: number; bx: number; by: number } | null = null;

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
      selectedFigureId: this.selectedFigureId,
      selectedJoints: this.selectedJoints,
      preview: this.preview,
      previewLabel: this.previewLabel,
      joints: this.scene.staticJoints,
      showJoints: this.showJoints,
      gridStep: this.snapEnabled && this.snapGestureActive() ? this.snapStep : undefined,
      selectedSpringEnd: this.selectedSpringEnd,
      springHandlePreview: this.springHandlePreview,
      emitters: this.scene.staticEmitters,
      selectedEmitters: this.selectedEmitters,
    };
  }

  private snapGestureActive(): boolean {
    return (
      this.drawing ||
      this.moving ||
      this.pointerActive ||
      this.jointStep > 0 ||
      this.springAnchorDragging ||
      this.polygonPoints.length > 0
    );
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
    this.selectedFigureId = null;
    this.selectedJoints = [];
    this.selectedEmitters = [];
    this.selectedSpringEnd = null;
  }

  selectEmitter(id: number | null): void {
    this.selectedEmitters = id === null ? [] : [id];
    this.selectedBodies = [];
    this.selectedFigureId = null;
    this.selectedJoints = [];
    this.selectedSpringEnd = null;
  }

  selectFigure(figureId: number | null): void {
    this.selectedFigureId = figureId;
  }

  setNotice(text: string): void {
    this.notice = text;
  }

  selectJoint(id: number | null): void {
    this.selectedJoints = id === null ? [] : [id];
    this.selectedBodies = [];
    this.selectedEmitters = [];
    this.selectedSpringEnd = null;
  }

  setSelection(bodies: number[], joints: number[]): void {
    this.selectedBodies = unique(bodies);
    this.selectedFigureId = null;
    this.selectedJoints = unique(joints);
    this.selectedEmitters = [];
    this.selectedSpringEnd = null;
  }

  clearSelection(): void {
    this.selectedBodies = [];
    this.selectedFigureId = null;
    this.selectedJoints = [];
    this.selectedEmitters = [];
    this.selectedSpringEnd = null;
  }

  isSelectedBody(id: number): boolean {
    return this.selectedBodies.includes(id);
  }

  isSelectedJoint(id: number): boolean {
    return this.selectedJoints.includes(id);
  }

  syncMissingSelection(): void {
    const bodies = new Set(uniqueBodyIds(this.scene.staticBodies));
    const joints = new Set(this.scene.staticJoints.map((joint) => joint.id));
    this.selectedBodies = this.selectedBodies.filter((id) => bodies.has(id));
    if (this.selectedFigureId !== null && !this.scene.staticBodies.some((figure) => figure.id === this.selectedFigureId)) {
      this.selectedFigureId = null;
    }
    this.selectedJoints = this.selectedJoints.filter((id) => joints.has(id) && this.showJoints);
    const emitters = new Set(this.scene.staticEmitters.map((emitter) => emitter.id));
    this.selectedEmitters = this.selectedEmitters.filter((id) => emitters.has(id));
    if (this.selectedJoints.length !== 1 || !this.isSelectedSpring()) {
      this.selectedSpringEnd = null;
    }
    if (this.springAnchorDragging && !joints.has(this.springAnchorJointId)) {
      this.cancelAction();
    }
    if (this.jointStep > 0) {
      if ((this.jointBodyA !== 0 && !bodies.has(this.jointBodyA)) || (this.jointBodyB !== 0 && !bodies.has(this.jointBodyB))) {
        this.cancelAction();
      }
    }
  }

  cancelAction(): void {
    this.pendingEmitterTemplateTarget = null;
    this.drawing = false;
    this.moving = false;
    this.rotating = false;
    this.preview = null;
    this.previewLabel = '';
    this.transformDirty = false;
    this.pendingTransforms = [];
    this.jointStep = 0;
    this.jointBodyA = 0;
    this.jointBodyB = 0;
    this.jointFigureA = 0;
    this.jointFigureB = 0;
    this.jointAxisDragging = false;
    this.polygonPoints = [];
    this.polygonCursor = null;
    this.polygonFinishing = false;
    this.polygonFinishToken += 1;
    this.notice = '';
    this.pointerActive = false;
    this.pointerMoved = false;
    this.marquee = false;
    this.physicsDrag = false;
    this.pausedSelectedEdit = false;
    this.rmbArmed = false;
    this.rmbRotated = false;
    this.suppressContextMenu = false;
    if (this.springAnchorDragging && this.springAnchorJointId !== 0) {
      void this.commands.setJointWorldAnchor(
        this.springAnchorJointId,
        true,
        this.springAnchorOriginA.x,
        this.springAnchorOriginA.y,
        this.springAnchorEpoch,
      );
      void this.commands.setJointWorldAnchor(
        this.springAnchorJointId,
        false,
        this.springAnchorOriginB.x,
        this.springAnchorOriginB.y,
        this.springAnchorEpoch,
      );
    }
    this.pressSpringAnchor = null;
    this.springAnchorDragging = false;
    this.springAnchorJointId = 0;
    this.springHandlePreview = null;
    this.commands.cancelDrag();
  }

  private pausedEditTool(): boolean {
    return (
      this.paused &&
      (this.tool === 'drag' ||
        this.tool === 'move' ||
        this.tool === 'circle' ||
        this.tool === 'box' ||
        (this.tool === 'polygon' && this.polygonPoints.length === 0 && !this.polygonFinishing))
    );
  }

  private snap(x: number, y: number): { x: number; y: number } {
    return this.snapEnabled ? snapPoint(x, y, this.snapStep) : { x, y };
  }

  pointerDown(worldX: number, worldY: number, mods: PointerMods = { shift: false, ctrl: false, alt: false, screenX: 0, screenY: 0 }): void {
    this.pointerActive = true;
    this.pointerMoved = false;
    this.pointerScreenX = mods.screenX;
    this.pointerScreenY = mods.screenY;
    this.pointerWorldX = worldX;
    this.pointerWorldY = worldY;
    this.pointerMods = mods;
    this.additive = mods.shift || mods.ctrl;
    const springAnchor = isJointTool(this.tool) || this.tool === 'polygon' ? null : this.pickSelectedSpringAnchor(worldX, worldY);
    const emitterHit = pickEmitter(this.scene, worldX, worldY, this.pixelsPerMeter);
    const jointHit = this.showJoints ? pickJoint(this.scene, worldX, worldY, this.pixelsPerMeter) : null;
    const bodyHit = emitterHit !== null ? null : pickBody(this.scene, worldX, worldY);
    this.pressEmitter = emitterHit;
    this.pressSpringAnchor = springAnchor;
    this.pressJoint = springAnchor !== null ? this.selectedJointId : jointHit;
    this.pressBody = springAnchor !== null ? null : bodyHit;
    this.pressPreferJoint = springAnchor !== null || this.preferJointTarget(bodyHit, jointHit);
    if (!(isJointTool(this.tool) && this.jointStep > 0)) {
      this.snapStep = visibleGridStep(this.pixelsPerMeter);
    }
    this.pausedSelectedEdit =
      springAnchor === null &&
      this.pausedEditTool() &&
      ((bodyHit !== null && this.isSelectedBody(bodyHit)) || (emitterHit !== null && this.selectedEmitters.includes(emitterHit))) &&
      !this.additive &&
      !this.pressPreferJoint;
    if (this.pendingEmitterTemplateTarget !== null) {
      const hit = pickBody(this.scene, worldX, worldY);
      if (hit !== null) {
        void this.commands.editorOp({
          kind: 'emitterTemplate',
          emitterIds: [this.pendingEmitterTemplateTarget],
          templateBodyId: hit,
        });
      }
      this.pendingEmitterTemplateTarget = null;
      this.pointerActive = false;
      return;
    }
    if (this.tool === 'generator') {
      const start = this.snap(worldX, worldY);
      void this.placeEmitter(start.x, start.y);
      this.pointerActive = false;
      return;
    }
    if (this.tool === 'circle' || this.tool === 'box') {
      const start = this.snap(worldX, worldY);
      this.startX = start.x;
      this.startY = start.y;
      return;
    }
    if (this.tool === 'polygon') {
      this.snapStep = visibleGridStep(this.pixelsPerMeter);
      if (this.polygonPoints.length === 0 && !this.polygonFinishing) {
        this.pressBody = bodyHit;
      } else {
        this.pressBody = null;
        this.pausedSelectedEdit = false;
      }
      return;
    }
    if (this.pressSpringAnchor !== null) {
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
      if (this.pressEmitter !== null) {
        if (!this.paused) {
          return;
        }
        if (!this.additive) {
          this.selectEmitter(this.pressEmitter);
        }
        return;
      }
      if (bodyHit === null) {
        return;
      }
      if (!this.additive && !this.isSelectedBody(bodyHit)) {
        this.select(bodyHit);
      }
    }
  }

  pointerMove(worldX: number, worldY: number, mods: PointerMods = this.pointerMods): void {
    if (this.tool === 'polygon' && (this.polygonPoints.length > 0 || this.polygonFinishing)) {
      if (this.polygonPoints.length > 0) {
        const snapped = this.snap(worldX, worldY);
        this.polygonCursor = snapped;
        this.preview = { kind: 'polygon', points: this.polygonPoints.map((point) => ({ ...point })), cursor: snapped };
        this.previewLabel = this.polygonFinishing ? 'Создание полигона…' : `${this.polygonPoints.length} верш.`;
      }
      return;
    }
    if (this.drawing) {
      this.updatePreview(worldX, worldY);
      return;
    }
    if (isJointTool(this.tool)) {
      if (this.pointerActive && !this.pointerMoved) {
        const dx = mods.screenX - this.pointerScreenX;
        const dy = mods.screenY - this.pointerScreenY;
        if (Math.hypot(dx, dy) >= DRAG_THRESHOLD_PX) {
          this.pointerMoved = true;
        }
      }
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
        if (this.pressSpringAnchor !== null) {
          if (this.paused) {
            this.beginSpringAnchorDrag();
            this.applySpringAnchorDrag(worldX, worldY);
          }
          return;
        }
        if (this.pausedSelectedEdit) {
          if (this.pressEmitter !== null) {
            this.beginEmitterMove(worldX, worldY);
            return;
          }
          this.beginPausedMove(worldX, worldY);
          return;
        }
        if (this.tool === 'circle' || this.tool === 'box') {
          this.drawing = true;
          this.updatePreview(worldX, worldY);
          return;
        }
        if (this.tool === 'move' || this.tool === 'rotate') {
          if (this.pressEmitter !== null) {
            this.beginEmitterMove(worldX, worldY);
            return;
          }
          this.beginPausedTransform(worldX, worldY);
          return;
        }
        if (this.pressEmitter !== null) {
          this.selectEmitter(this.pressEmitter);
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
    if (this.springAnchorDragging) {
      this.applySpringAnchorDrag(worldX, worldY);
      return;
    }
    if (this.movingEmitter) {
      this.applyEmitterMove(worldX, worldY);
      return;
    }
    if (this.moving) {
      this.applyPausedMove(worldX, worldY);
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
    if (this.tool === 'polygon') {
      if (!this.pointerMoved && !this.moving) {
        this.handlePolygonClick(worldX, worldY);
      }
      this.moving = false;
      this.flushTransform();
      this.pointerActive = false;
      this.pausedSelectedEdit = false;
      return;
    }
    if ((this.tool === 'circle' || this.tool === 'box') && !this.pointerMoved) {
      this.applyClickSelection();
      this.pointerActive = false;
      this.pausedSelectedEdit = false;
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
    if (isJointTool(this.tool) && this.jointStep === 1 && this.pointerMoved) {
      this.beginJoint(worldX, worldY);
      this.pointerActive = false;
      this.pointerMoved = false;
      return;
    }
    if (this.springAnchorDragging) {
      this.applySpringAnchorDrag(worldX, worldY);
      this.springAnchorDragging = false;
      this.springHandlePreview = null;
      this.pointerActive = false;
      this.pointerMoved = false;
      this.pressSpringAnchor = null;
      return;
    }
    if (this.pressSpringAnchor !== null && !this.pointerMoved) {
      this.selectedSpringEnd = this.pressSpringAnchor;
      this.pressSpringAnchor = null;
      this.pointerActive = false;
      return;
    }
    if (this.tool === 'delete' && !this.pointerMoved) {
      if (this.pressEmitter !== null) {
        void this.commands.editorOp({ kind: 'destroyEmitter', emitterIds: [this.pressEmitter] });
      } else if (this.pressPreferJoint && this.pressJoint !== null) {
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
    this.flushEmitterMove();
    this.flushTransform();
    this.pointerActive = false;
    this.marquee = false;
    this.physicsDrag = false;
    this.pausedSelectedEdit = false;
    this.pressSpringAnchor = null;
    if (this.preview?.kind === 'marquee') {
      this.preview = null;
      this.previewLabel = '';
    }
  }

  async deleteSelected(): Promise<void> {
    if (this.selectedBodies.length === 0 && this.selectedJoints.length === 0 && this.selectedEmitters.length === 0) {
      return;
    }
    if (this.selectedEmitters.length > 0) {
      await this.commands.editorOp({ kind: 'destroyEmitter', emitterIds: this.selectedEmitters });
    }
    if (this.selectedBodies.length === 0 && this.selectedJoints.length === 0) {
      this.clearSelection();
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
    this.selectedBodies = uniqueBodyIds(this.scene.staticBodies);
    this.selectedJoints = this.showJoints ? this.scene.staticJoints.map((joint) => joint.id) : [];
    this.selectedEmitters = this.scene.staticEmitters.map((emitter) => emitter.id);
    this.selectedSpringEnd = null;
  }

  invertSelection(): void {
    const bodies = new Set(this.selectedBodies);
    const joints = new Set(this.selectedJoints);
    this.selectedBodies = uniqueBodyIds(this.scene.staticBodies).filter((id) => !bodies.has(id));
    this.selectedJoints = this.showJoints ? this.scene.staticJoints.map((joint) => joint.id).filter((id) => !joints.has(id)) : [];
    this.selectedSpringEnd = null;
  }

  ensureContextTarget(worldX: number, worldY: number): void {
    const emitterHit = pickEmitter(this.scene, worldX, worldY, this.pixelsPerMeter);
    if (emitterHit !== null) {
      if (!this.selectedEmitters.includes(emitterHit)) {
        this.selectEmitter(emitterHit);
      }
      return;
    }
    const jointHit = this.showJoints ? pickJoint(this.scene, worldX, worldY, this.pixelsPerMeter) : null;
    const bodyHit = pickBody(this.scene, worldX, worldY);
    if (bodyHit !== null && this.isSelectedBody(bodyHit)) {
      return;
    }
    if (jointHit !== null && this.selectedJoints.includes(jointHit) && (this.selectedBodies.length > 0 || this.selectedJoints.length > 1)) {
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

  pointerRightDown(worldX: number, worldY: number, mods: PointerMods = { shift: false, ctrl: false, alt: false, screenX: 0, screenY: 0 }): void {
    this.rmbArmed = false;
    this.rmbRotated = false;
    if (!this.pausedEditTool() || this.polygonPoints.length > 0 || this.polygonFinishing) {
      return;
    }
    const bodyHit = pickBody(this.scene, worldX, worldY);
    if (bodyHit === null || !this.isSelectedBody(bodyHit)) {
      return;
    }
    this.pointerActive = true;
    this.pointerMoved = false;
    this.pointerScreenX = mods.screenX;
    this.pointerScreenY = mods.screenY;
    this.pointerWorldX = worldX;
    this.pointerWorldY = worldY;
    this.pointerMods = mods;
    this.pressBody = bodyHit;
    this.rmbArmed = true;
    this.snapStep = visibleGridStep(this.pixelsPerMeter);
  }

  pointerRightMove(worldX: number, worldY: number, mods: PointerMods = this.pointerMods): void {
    if (!this.rmbArmed) {
      return;
    }
    if (!this.pointerMoved) {
      const dx = mods.screenX - this.pointerScreenX;
      const dy = mods.screenY - this.pointerScreenY;
      if (Math.hypot(dx, dy) >= DRAG_THRESHOLD_PX) {
        this.pointerMoved = true;
        this.rmbRotated = true;
        this.beginPausedRotate(worldX, worldY);
      }
      return;
    }
    if (this.rotating) {
      this.pointerMove(worldX, worldY, mods);
    }
  }

  pointerRightUp(): boolean {
    const rotated = this.rmbRotated;
    if (this.rotating) {
      this.rotating = false;
      this.flushTransform();
    }
    this.rmbArmed = false;
    this.rmbRotated = false;
    this.pointerActive = false;
    this.pointerMoved = false;
    if (rotated) {
      this.suppressContextMenu = true;
    }
    return rotated;
  }

  consumeContextMenuSuppression(): boolean {
    const suppress = this.suppressContextMenu;
    this.suppressContextMenu = false;
    return suppress;
  }

  private async placeEmitter(x: number, y: number): Promise<void> {
    const emitter: Record<string, unknown> = {
      x,
      y,
      angle: 0,
      enabled: true,
      rate: 1,
      burst: 1,
      speed: 0,
      omega: 0,
      ttlEnabled: false,
      ttlSeconds: 0,
      maxAlive: 1000,
      emitIntervalRemaining: 1,
    };
    if (this.pendingEmitterTemplateBody !== null) {
      const created = await this.commands.editorOp({ kind: 'createEmitter', emitter });
      if (created.ok && created.createdIds[0]) {
        await this.commands.editorOp({
          kind: 'emitterTemplate',
          emitterIds: created.createdIds,
          templateBodyId: this.pendingEmitterTemplateBody,
        });
        this.selectEmitter(created.createdIds[0]);
      }
      this.pendingEmitterTemplateBody = null;
      return;
    }
    const created = await this.commands.editorOp({ kind: 'createEmitter', emitter });
    if (created.ok && created.createdIds[0]) {
      this.selectEmitter(created.createdIds[0]);
    }
  }

  private beginEmitterMove(worldX: number, worldY: number): void {
    if (!this.paused || this.pressEmitter === null) {
      return;
    }
    const emitter = this.scene.staticEmitters.find((item) => item.id === this.pressEmitter);
    if (!emitter) {
      return;
    }
    this.selectEmitter(emitter.id);
    this.movingEmitter = { id: emitter.id, x: emitter.x, y: emitter.y, angle: emitter.angle };
    this.grabOffsetX = worldX - emitter.x;
    this.grabOffsetY = worldY - emitter.y;
    this.applyEmitterMove(worldX, worldY);
  }

  private applyEmitterMove(worldX: number, worldY: number): void {
    if (!this.movingEmitter) {
      return;
    }
    const snapped = this.snap(worldX - this.grabOffsetX, worldY - this.grabOffsetY);
    this.movingEmitter.x = snapped.x;
    this.movingEmitter.y = snapped.y;
    if (this.tool === 'rotate') {
      const emitter = this.scene.staticEmitters.find((item) => item.id === this.movingEmitter?.id);
      if (emitter) {
        this.movingEmitter.angle = Math.atan2(worldY - emitter.y, worldX - emitter.x);
      }
    }
    void this.commands.editorOp({
      kind: 'emitterTransform',
      emitterIds: [this.movingEmitter.id],
      emitter: { x: this.movingEmitter.x, y: this.movingEmitter.y, angle: this.movingEmitter.angle },
    });
  }

  private flushEmitterMove(): void {
    this.movingEmitter = null;
  }

  private beginPausedMove(worldX: number, worldY: number): void {
    if (!this.paused || this.pressBody === null || !this.isSelectedBody(this.pressBody)) {
      return;
    }
    this.captureGroup();
    this.captureMoveAnchor();
    this.moving = true;
    this.grabOffsetX = this.pointerWorldX;
    this.grabOffsetY = this.pointerWorldY;
    this.applyPausedMove(worldX, worldY);
  }

  private beginPausedRotate(worldX: number, worldY: number): void {
    if (!this.paused || this.pressBody === null || !this.isSelectedBody(this.pressBody)) {
      return;
    }
    this.captureGroup();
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
      this.captureMoveAnchor();
      this.moving = true;
      this.grabOffsetX = this.pointerWorldX;
      this.grabOffsetY = this.pointerWorldY;
      this.applyPausedMove(worldX, worldY);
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
    if (this.pressEmitter !== null) {
      this.selectEmitter(this.pressEmitter);
      return;
    }
    if (this.pressPreferJoint && this.pressJoint !== null) {
      if (this.additive) {
        this.toggleJoint(this.pressJoint);
      } else {
        this.selectJoint(this.pressJoint);
      }
      return;
    }
    if (this.pressBody !== null) {
      const now = performance.now();
      const doubled =
        now - this.lastClickAt < 350 &&
        Math.hypot(this.pointerScreenX - this.lastClickScreenX, this.pointerScreenY - this.lastClickScreenY) < 6;
      this.lastClickAt = now;
      this.lastClickScreenX = this.pointerScreenX;
      this.lastClickScreenY = this.pointerScreenY;
      if (!this.additive && (this.pointerMods.alt || doubled)) {
        const figureHit = pickFigure(this.scene, this.pointerWorldX, this.pointerWorldY);
        if (figureHit && figureHit.bodyId === this.pressBody) {
          this.select(figureHit.bodyId);
          this.selectFigure(figureHit.figureId);
          return;
        }
      }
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

  private isSelectedSpring(): boolean {
    const id = this.selectedJointId;
    if (id === null) {
      return false;
    }
    const joint = this.scene.staticJoints.find((item) => item.id === id);
    return Boolean(joint && joint.kind === 2);
  }

  private selectedSpringPose(): { jointId: number; ax: number; ay: number; bx: number; by: number } | null {
    const id = this.selectedJointId;
    const snapshot = this.scene.snapshot;
    if (id === null || !snapshot) {
      return null;
    }
    const joint = this.scene.staticJoints.find((item) => item.id === id);
    if (!joint || joint.kind !== 2) {
      return null;
    }
    const pose = jointWorldPose(joint, snapshot);
    if (!pose) {
      return null;
    }
    return { jointId: id, ax: pose.ax, ay: pose.ay, bx: pose.bx, by: pose.by };
  }

  private pickSelectedSpringAnchor(worldX: number, worldY: number): 'A' | 'B' | null {
    if (!this.showJoints) {
      return null;
    }
    const pose = this.selectedSpringPose();
    const joint = pose ? this.scene.staticJoints.find((item) => item.id === pose.jointId) : null;
    if (!pose || !joint) {
      return null;
    }
    return pickSpringAnchor(joint, pose, worldX, worldY, this.pixelsPerMeter);
  }

  private beginSpringAnchorDrag(): void {
    const pose = this.selectedSpringPose();
    if (!pose || this.pressSpringAnchor === null) {
      return;
    }
    this.springAnchorDragging = true;
    this.springAnchorJointId = pose.jointId;
    this.springAnchorEpoch = this.commands.sceneEpoch;
    this.springAnchorOriginA = { x: pose.ax, y: pose.ay };
    this.springAnchorOriginB = { x: pose.bx, y: pose.by };
    this.selectedSpringEnd = this.pressSpringAnchor;
    this.springHandlePreview = { ...pose };
  }

  private applySpringAnchorDrag(worldX: number, worldY: number): void {
    if (!this.springAnchorDragging || this.selectedSpringEnd === null || this.springAnchorJointId === 0) {
      return;
    }
    const snapped = this.snap(worldX, worldY);
    const first = this.selectedSpringEnd === 'A';
    if (this.springHandlePreview) {
      if (first) {
        this.springHandlePreview = { ...this.springHandlePreview, ax: snapped.x, ay: snapped.y };
      } else {
        this.springHandlePreview = { ...this.springHandlePreview, bx: snapped.x, by: snapped.y };
      }
    }
    void this.commands.setJointWorldAnchor(this.springAnchorJointId, first, snapped.x, snapped.y, this.springAnchorEpoch);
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
      const owner = desc.bodyId ?? desc.id;
      const pose = poses.get(owner);
      if (pose && bodyIntersectsRect(desc, pose, minX, minY, maxX, maxY) && !bodies.includes(owner)) {
        bodies.push(owner);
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

  private captureMoveAnchor(): void {
    this.moveAnchorLocalX = 0;
    this.moveAnchorLocalY = 0;
    if (this.pressBody === null) {
      return;
    }
    const found = findBody(this.scene, this.pressBody);
    if (!found) {
      return;
    }
    const local = nearestMoveSnapLocal(found.desc, found.pose, this.pointerWorldX, this.pointerWorldY);
    this.moveAnchorLocalX = local.x;
    this.moveAnchorLocalY = local.y;
  }

  private applyPausedMove(worldX: number, worldY: number): void {
    const rawDx = worldX - this.grabOffsetX;
    const rawDy = worldY - this.grabOffsetY;
    const reference = this.moveOrigin.find((item) => item.id === this.pressBody) ?? this.moveOrigin[0];
    let dx = rawDx;
    let dy = rawDy;
    if (reference) {
      const start = physicsLocalToWorld(
        reference.x,
        reference.y,
        reference.angle,
        this.moveAnchorLocalX,
        this.moveAnchorLocalY,
      );
      const snapped = this.snap(start.x + rawDx, start.y + rawDy);
      dx = snapped.x - start.x;
      dy = snapped.y - start.y;
    }
    this.pendingTransforms = this.moveOrigin.map((item) => ({
      id: item.id,
      x: item.x + dx,
      y: item.y + dy,
      angle: item.angle,
    }));
    this.transformDirty = true;
    this.flushTransform();
  }

  private beginJoint(worldX: number, worldY: number): void {
    const kind = jointKindFromTool(this.tool);
    if (!kind) {
      return;
    }
    const hits = pickBodies(this.scene, worldX, worldY);
    const figureHits: Array<{ bodyId: number; figureId: number }> = [];
    for (let i = this.scene.staticBodies.length - 1; i >= 0; i -= 1) {
      const desc = this.scene.staticBodies[i];
      const owner = desc.bodyId ?? desc.id;
      const found = findBody(this.scene, owner);
      if (found && bodyContainsPoint(desc, found.pose, worldX, worldY) && !figureHits.some((hit) => hit.figureId === desc.id)) {
        figureHits.push({ bodyId: owner, figureId: desc.id });
      }
    }
    const snapped = this.snap(worldX, worldY);
    worldX = snapped.x;
    worldY = snapped.y;
    if (kind === 'revolute' || kind === 'weld') {
      if (hits.length === 0) {
        return;
      }
      if (hits.length === 1) {
        this.jointBodyA = 0;
        this.jointFigureA = 0;
        this.jointBodyB = hits[0];
        this.jointFigureB = figureHits.find((hit) => hit.bodyId === hits[0])?.figureId ?? 0;
      } else {
        this.jointBodyA = hits[1];
        this.jointFigureA = figureHits.find((hit) => hit.bodyId === hits[1])?.figureId ?? 0;
        this.jointBodyB = hits[0];
        this.jointFigureB = figureHits.find((hit) => hit.bodyId === hits[0])?.figureId ?? 0;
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
      this.jointFigureA = figureHits.find((hit) => hit.bodyId === this.jointBodyA)?.figureId ?? 0;
      this.jointBodyB = 0;
      this.jointFigureB = 0;
      this.storeLocal(true, worldX, worldY);
      this.jointBx = worldX;
      this.jointBy = worldY;
      this.updateJointPreview(worldX, worldY);
      return;
    }
    if (this.jointStep === 1) {
      this.jointBodyB = hits[0] ?? 0;
      this.jointFigureB = figureHits.find((hit) => hit.bodyId === this.jointBodyB)?.figureId ?? 0;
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

  private refreshAnchoredPoints(includeSecond = this.jointStep >= 2): void {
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
    if (includeSecond) {
      refresh(this.jointBodyB, this.jointLocalBx, this.jointLocalBy, false);
    }
  }

  private updateJointHover(worldX: number, worldY: number): void {
    const kind = jointKindFromTool(this.tool);
    if (!kind) {
      return;
    }
    const hits = pickBodies(this.scene, worldX, worldY);
    const snapped = this.snap(worldX, worldY);
    if ((kind === 'revolute' || kind === 'weld') && hits.length === 0) {
      this.preview = null;
      this.previewLabel = '';
      return;
    }
    this.preview = {
      kind: 'joint',
      jointKind: kind,
      ax: snapped.x,
      ay: snapped.y,
      bx: snapped.x,
      by: snapped.y,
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
    const snapped = this.snap(worldX, worldY);
    worldX = snapped.x;
    worldY = snapped.y;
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
    this.refreshAnchoredPoints(true);
    const bodyA = this.jointBodyA;
    const bodyB = this.jointBodyB;
    const figureA = this.jointFigureA;
    const figureB = this.jointFigureB;
    const ax = this.jointAx;
    const ay = this.jointAy;
    const bx = this.jointBx;
    const by = this.jointBy;
    const axisX = this.jointAxisX;
    const axisY = this.jointAxisY;
    this.jointStep = 0;
    this.jointBodyA = 0;
    this.jointBodyB = 0;
    this.jointFigureA = 0;
    this.jointFigureB = 0;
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
      ...(figureA > 0 ? { figureA } : {}),
      ...(figureB > 0 ? { figureB } : {}),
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
    const snapped = this.snap(worldX, worldY);
    worldX = snapped.x;
    worldY = snapped.y;
    if (this.tool === 'circle') {
      const radius = Math.hypot(worldX - this.startX, worldY - this.startY);
      this.preview = { kind: 'circle', x: this.startX, y: this.startY, radius };
      this.previewLabel = radius < MIN_CIRCLE_RADIUS_M
        ? `R ${formatLength(radius)} · меньше минимума ${formatLength(MIN_CIRCLE_RADIUS_M)}`
        : `R ${formatLength(radius)}`;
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
    const sizeLabel = formatLengthSize(halfWidth * 2, halfHeight * 2);
    this.previewLabel = halfWidth < MIN_BOX_HALF_M || halfHeight < MIN_BOX_HALF_M
      ? `${sizeLabel} · сторона меньше ${formatLength(MIN_BOX_HALF_M * 2)}`
      : sizeLabel;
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
      if (preview.radius < MIN_CIRCLE_RADIUS_M) {
        this.notice = `Круг не создан: радиус меньше ${formatLength(MIN_CIRCLE_RADIUS_M)}.`;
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
        this.notice = '';
        this.select(id);
        return;
      }
      this.notice = 'Круг не создан: геометрия отклонена.';
      return;
    }
    if (preview.kind !== 'box') {
      return;
    }
    if (preview.halfWidth < MIN_BOX_HALF_M || preview.halfHeight < MIN_BOX_HALF_M) {
      this.notice = `Прямоугольник не создан: сторона меньше ${formatLength(MIN_BOX_HALF_M * 2)}.`;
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
      this.notice = '';
      this.select(id);
      return;
    }
    this.notice = 'Прямоугольник не создан: геометрия отклонена.';
  }

  polygonDraftActive(): boolean {
    return this.polygonPoints.length > 0 || this.polygonFinishing;
  }

  polygonDraftPoints(): Array<{ x: number; y: number }> {
    return this.polygonPoints.map((point) => ({ ...point }));
  }

  undoPolygonVertex(): boolean {
    if (this.polygonFinishing || this.polygonPoints.length === 0) {
      return false;
    }
    this.polygonPoints.pop();
    if (this.polygonPoints.length === 0) {
      this.preview = null;
      this.previewLabel = '';
      this.polygonCursor = null;
    } else {
      this.preview = {
        kind: 'polygon',
        points: this.polygonPoints.map((point) => ({ ...point })),
        cursor: this.polygonCursor,
      };
      this.previewLabel = `${this.polygonPoints.length} верш.`;
    }
    return true;
  }

  finishPolygon(): boolean {
    if (this.polygonFinishing || this.polygonPoints.length < 3) {
      return false;
    }
    const points = this.polygonPoints.map((point) => ({ ...point }));
    const epoch = this.commands.sceneEpoch;
    const token = this.polygonFinishToken + 1;
    this.polygonFinishToken = token;
    this.polygonFinishing = true;
    this.notice = '';
    this.preview = { kind: 'polygon', points, cursor: null };
    this.previewLabel = 'Создание полигона…';
    void this.commands
      .spawnBody({
        shape: 2,
        kind: this.createKind,
        x: 0,
        y: 0,
        vertices: points,
        worldVertices: true,
      })
      .then(async (id) => {
        if (token !== this.polygonFinishToken) {
          if (id > 0 && this.commands.sceneEpoch === epoch) {
            await this.commands.destroyBody(id);
          }
          return;
        }
        this.polygonFinishing = false;
        if (this.commands.sceneEpoch !== epoch) {
          return;
        }
        if (id > 0) {
          this.polygonPoints = [];
          this.polygonCursor = null;
          this.preview = null;
          this.previewLabel = '';
          this.notice = '';
          this.select(id);
          return;
        }
        this.polygonPoints = points;
        this.polygonCursor = null;
        this.preview = { kind: 'polygon', points: points.map((point) => ({ ...point })), cursor: null };
        this.previewLabel = `${points.length} верш.`;
        this.notice = 'Не удалось создать полигон: контур отклонён. Исправьте вершины или нажмите Esc.';
      });
    return true;
  }

  private handlePolygonClick(worldX: number, worldY: number): void {
    if (this.polygonFinishing) {
      return;
    }
    this.notice = '';
    const snapped = this.snap(worldX, worldY);
    if (this.polygonPoints.length === 0) {
      const bodyHit = pickBody(this.scene, worldX, worldY);
      if (bodyHit !== null && !this.pointerMods.alt) {
        this.applyClickSelection();
        return;
      }
      this.polygonPoints = [snapped];
      this.polygonCursor = snapped;
      this.preview = { kind: 'polygon', points: [{ ...snapped }], cursor: snapped };
      this.previewLabel = '1 верш.';
      return;
    }
    const first = this.polygonPoints[0];
    const closeDistance = 10 / Math.max(this.pixelsPerMeter, 1);
    if (this.polygonPoints.length >= 3 && Math.hypot(snapped.x - first.x, snapped.y - first.y) <= closeDistance) {
      this.finishPolygon();
      return;
    }
    const last = this.polygonPoints[this.polygonPoints.length - 1];
    if (Math.hypot(snapped.x - last.x, snapped.y - last.y) < 1.0e-5) {
      return;
    }
    if (this.polygonPoints.length >= 128) {
      return;
    }
    this.polygonPoints.push(snapped);
    this.preview = {
      kind: 'polygon',
      points: this.polygonPoints.map((point) => ({ ...point })),
      cursor: snapped,
    };
    this.previewLabel = `${this.polygonPoints.length} верш.`;
  }

  private flushTransform(): void {
    if (!this.transformDirty || this.pendingTransforms.length === 0) {
      return;
    }
    this.transformDirty = false;
    void this.commands.editorOp({ kind: 'transform', transforms: this.pendingTransforms });
  }
}
