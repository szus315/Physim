import { Application, Container, Graphics, Rectangle } from 'pixi.js';
import type { Camera } from '../camera';
import { figureWorldPose, physicsLocalToWorld, worldContainerScale } from '../coords';
import { visibleGridStep } from '../editor/gridSnap';
import type { EditorOverlayState } from '../editor/types';
import { beltContour, beltPhaseOffset, buildBodyPoseIndex, jointRgb, jointWorldPose, springCoilCount } from '../editor/jointPose';
import type { Snapshot, StaticBody, StaticJoint } from '../protocol';
import { ShapeBatch } from './shapeBatch';

export interface RendererSize {
  width: number;
  height: number;
}

export interface RendererFrameStats {
  drawCalls: number | null;
  transformMs: number;
  rebuildCount: number;
  appearanceUpdates: number;
}

export class PixiWebglRenderer {
  canvas: HTMLCanvasElement;
  private app: Application | null = null;
  private readonly world = new Container();
  private readonly grid = new Graphics();
  private readonly worldFrame = new Graphics();
  private readonly overlay = new Graphics();
  private readonly shapes = new ShapeBatch();
  private cssWidth = 1;
  private cssHeight = 1;
  private dpr = 1;
  private staticGeneration = -1;
  private propertyRevision = -1;
  private structureKey = '';
  private appearanceKey = '';
  private lastTransformMs = 0;
  private lastDrawCalls: number | null = null;
  private rebuildCount = 0;
  private appearanceUpdates = 0;
  private cameraKey = '';
  private lastSnapshotSequence = -1;
  private lastOverlayKey = '';
  private lastDrawWidth = 0;
  private lastDrawHeight = 0;
  private drawCallCount = 0;
  private hookedGl: WebGL2RenderingContext | WebGLRenderingContext | null = null;
  private originalDrawElements: WebGLRenderingContext['drawElements'] | null = null;
  private originalDrawArrays: WebGLRenderingContext['drawArrays'] | null = null;

  constructor() {
    this.canvas = document.createElement('canvas');
  }

  async mount(host: HTMLElement): Promise<void> {
    const app = new Application();
    this.dpr = Math.max(1, window.devicePixelRatio || 1);
    await app.init({
      preference: ['webgl'],
      width: Math.max(1, host.clientWidth),
      height: Math.max(1, host.clientHeight),
      background: '#151922',
      antialias: true,
      autoDensity: true,
      resolution: this.dpr,
      autoStart: false,
      powerPreference: 'high-performance',
    });
    if (app.renderer.name !== 'webgl') {
      app.destroy(true);
      throw new Error('PixiJS WebGL renderer недоступен');
    }
    this.app = app;
    this.canvas = app.canvas as HTMLCanvasElement;
    host.replaceChildren(this.canvas);
    app.stage.addChild(this.grid);
    app.stage.addChild(this.worldFrame);
    app.stage.addChild(this.world);
    this.world.addChild(this.shapes.root);
    app.stage.addChild(this.overlay);
    this.hookDrawCalls();
    this.resize();
  }

  resize(): void {
    const parent = this.canvas.parentElement;
    const width = parent?.clientWidth ?? window.innerWidth;
    const height = parent?.clientHeight ?? window.innerHeight;
    this.cssWidth = Math.max(1, width);
    this.cssHeight = Math.max(1, height);
    this.dpr = Math.max(1, window.devicePixelRatio || 1);
    this.app?.renderer.resize(this.cssWidth, this.cssHeight, this.dpr);
    this.cameraKey = '';
    this.lastOverlayKey = '';
  }

  get size(): RendererSize {
    return { width: this.cssWidth, height: this.cssHeight };
  }

  draw(
    camera: Camera,
    staticBodies: StaticBody[],
    snapshot: Snapshot | null,
    editor?: EditorOverlayState,
    staticGeneration?: number,
    propertyRevision?: number,
  ): void {
    const started = performance.now();
    this.drawCallCount = 0;
    const bodiesGeneration = staticGeneration ?? snapshot?.header.staticGeneration ?? this.staticGeneration;
    if (snapshot && bodiesGeneration !== snapshot.header.staticGeneration) {
      this.lastTransformMs = performance.now() - started;
      this.app?.render();
      this.lastDrawCalls = this.hookedGl ? this.drawCallCount : null;
      return;
    }
    const overlayKey = this.overlayKey(snapshot, editor);
    const snapshotChanged = !snapshot || snapshot.header.sequence !== this.lastSnapshotSequence;
    const worldKey = snapshot
      ? `${snapshot.header.boundsMinX}:${snapshot.header.boundsMinY}:${snapshot.header.boundsMaxX}:${snapshot.header.boundsMaxY}:${snapshot.header.wallLeft ? 1 : 0}${snapshot.header.wallRight ? 1 : 0}${snapshot.header.wallBottom ? 1 : 0}${snapshot.header.wallTop ? 1 : 0}`
      : '';
    const cameraChanged =
      this.cameraKey !== `${camera.x}:${camera.y}:${camera.pixelsPerMeter}:${this.cssWidth}:${this.cssHeight}:${worldKey}`;
    const overlayChanged = overlayKey !== this.lastOverlayKey;
    const sizeChanged = this.cssWidth !== this.lastDrawWidth || this.cssHeight !== this.lastDrawHeight;
    const staticChanged =
      (propertyRevision !== undefined && propertyRevision !== this.propertyRevision) ||
      (staticGeneration !== undefined && staticGeneration !== this.staticGeneration);
    if (!snapshotChanged && !cameraChanged && !overlayChanged && !sizeChanged && !staticChanged && this.structureKey !== '') {
      this.lastTransformMs = performance.now() - started;
      return;
    }
    this.syncCamera(camera);
    this.shapes.setPixelsPerMeter(camera.pixelsPerMeter);
    this.syncGrid(camera, editor);
    this.syncWorldFrame(camera, snapshot);
    if (snapshot) {
      this.syncStaticBodies(staticBodies, snapshot.header.staticGeneration, propertyRevision);
    }
    if (snapshot) {
      if (snapshotChanged || staticChanged) {
        this.syncTransforms(snapshot);
      }
      this.syncOverlay(camera, staticBodies, snapshot, editor);
      this.lastSnapshotSequence = snapshot.header.sequence;
    } else {
      this.overlay.clear();
    }
    this.lastOverlayKey = overlayKey;
    this.lastDrawWidth = this.cssWidth;
    this.lastDrawHeight = this.cssHeight;
    this.lastTransformMs = performance.now() - started;
    this.app?.render();
    this.lastDrawCalls = this.hookedGl ? this.drawCallCount : null;
  }

  private overlayKey(snapshot: Snapshot | null, editor?: EditorOverlayState): string {
    const preview = editor?.preview;
    const previewKey = preview
      ? preview.kind === 'joint'
        ? `joint:${preview.jointKind}:${preview.ax}:${preview.ay}:${preview.bx}:${preview.by}:${preview.axisX}:${preview.axisY}:${preview.restLength}`
        : preview.kind === 'marquee'
          ? `marquee:${preview.x0}:${preview.y0}:${preview.x1}:${preview.y1}`
          : preview.kind === 'polygon'
            ? `polygon:${preview.points.map((point) => `${point.x}:${point.y}`).join(',')}:${preview.cursor ? `${preview.cursor.x}:${preview.cursor.y}` : ''}`
            : `${preview.kind}:${preview.x}:${preview.y}:${preview.kind === 'circle' ? preview.radius : `${preview.halfWidth}:${preview.halfHeight}`}`
      : '';
    const handle = editor?.springHandlePreview;
    const handleKey = handle ? `${handle.jointId}:${handle.ax}:${handle.ay}:${handle.bx}:${handle.by}` : '';
    const emitterKey = (editor?.emitters ?? []).map((emitter) => `${emitter.id}:${emitter.x}:${emitter.y}:${emitter.angle}`).join('|');
    return `${(editor?.selectedBodies ?? []).join(',')}:${(editor?.selectedJoints ?? []).join(',')}:${(editor?.selectedEmitters ?? []).join(',')}:${editor?.showJoints === false ? 0 : 1}:${editor?.joints.length ?? 0}:${previewKey}:${editor?.gridStep ?? 0}:${editor?.selectedSpringEnd ?? ''}:${handleKey}:${emitterKey}:${snapshot?.header.dragActive ? 1 : 0}:${snapshot?.header.grabX ?? 0}:${snapshot?.header.grabY ?? 0}:${snapshot?.header.cursorX ?? 0}:${snapshot?.header.cursorY ?? 0}`;
  }

  destroy(): void {
    this.unhookDrawCalls();
    this.shapes.destroy();
    this.app?.destroy(
      { removeView: true },
      { children: true, texture: true, textureSource: true, context: true },
    );
    this.app = null;
  }

  frameStats(): RendererFrameStats {
    return {
      drawCalls: this.lastDrawCalls,
      transformMs: this.lastTransformMs,
      rebuildCount: this.rebuildCount,
      appearanceUpdates: this.appearanceUpdates,
    };
  }

  extractPixels(): { pixels: Uint8ClampedArray; width: number; height: number } {
    if (!this.app) {
      throw new Error('renderer is not mounted');
    }
    return this.app.renderer.extract.pixels({
      target: this.app.stage,
      frame: new Rectangle(0, 0, this.cssWidth, this.cssHeight),
      resolution: 1,
    });
  }

  private hookDrawCalls(): void {
    const gl = (this.app?.renderer as { gl?: WebGL2RenderingContext } | undefined)?.gl;
    if (!gl) {
      return;
    }
    this.hookedGl = gl;
    this.originalDrawElements = gl.drawElements.bind(gl);
    this.originalDrawArrays = gl.drawArrays.bind(gl);
    gl.drawElements = ((...args: Parameters<WebGLRenderingContext['drawElements']>) => {
      this.drawCallCount += 1;
      return this.originalDrawElements?.(...args);
    }) as WebGLRenderingContext['drawElements'];
    gl.drawArrays = ((...args: Parameters<WebGLRenderingContext['drawArrays']>) => {
      this.drawCallCount += 1;
      return this.originalDrawArrays?.(...args);
    }) as WebGLRenderingContext['drawArrays'];
  }

  private unhookDrawCalls(): void {
    if (!this.hookedGl) {
      return;
    }
    if (this.originalDrawElements) {
      this.hookedGl.drawElements = this.originalDrawElements;
    }
    if (this.originalDrawArrays) {
      this.hookedGl.drawArrays = this.originalDrawArrays;
    }
    this.hookedGl = null;
  }

  private syncCamera(camera: Camera): void {
    const scale = worldContainerScale(camera.pixelsPerMeter);
    if (this.world.position.x !== this.cssWidth * 0.5 || this.world.position.y !== this.cssHeight * 0.5) {
      this.world.position.set(this.cssWidth * 0.5, this.cssHeight * 0.5);
    }
    if (this.world.scale.x !== scale.x || this.world.scale.y !== scale.y) {
      this.world.scale.set(scale.x, scale.y);
    }
    if (this.world.pivot.x !== camera.x || this.world.pivot.y !== camera.y) {
      this.world.pivot.set(camera.x, camera.y);
    }
  }

  private syncGrid(camera: Camera, editor?: EditorOverlayState): void {
    const width = this.cssWidth;
    const height = this.cssHeight;
    const topLeft = camera.screenToWorld(0, 0, width, height);
    const bottomRight = camera.screenToWorld(width, height, width, height);
    const minX = Math.min(topLeft.x, bottomRight.x);
    const maxX = Math.max(topLeft.x, bottomRight.x);
    const minY = Math.min(topLeft.y, bottomRight.y);
    const maxY = Math.max(topLeft.y, bottomRight.y);
    const step = editor?.gridStep && editor.gridStep > 0 ? editor.gridStep : visibleGridStep(camera.pixelsPerMeter);
    this.grid.clear();
    this.grid.setStrokeStyle({ width: 1, color: 0xffffff, alpha: 0.05 });
    const iMinX = Math.floor(minX / step);
    const iMaxX = Math.ceil(maxX / step);
    for (let i = iMinX; i <= iMaxX; i += 1) {
      const p = camera.worldToScreen(i * step, 0, width, height);
      this.grid.moveTo(p.x, 0);
      this.grid.lineTo(p.x, height);
    }
    const iMinY = Math.floor(minY / step);
    const iMaxY = Math.ceil(maxY / step);
    for (let i = iMinY; i <= iMaxY; i += 1) {
      const p = camera.worldToScreen(0, i * step, width, height);
      this.grid.moveTo(0, p.y);
      this.grid.lineTo(width, p.y);
    }
    this.grid.stroke();
    const origin = camera.worldToScreen(0, 0, width, height);
    this.grid.setStrokeStyle({ width: 1, color: 0x78aaff, alpha: 0.35 });
    this.grid.moveTo(0, origin.y);
    this.grid.lineTo(width, origin.y);
    this.grid.moveTo(origin.x, 0);
    this.grid.lineTo(origin.x, height);
    this.grid.stroke();
  }

  private syncWorldFrame(camera: Camera, snapshot: Snapshot | null): void {
    const worldKey = snapshot
      ? `${snapshot.header.boundsMinX}:${snapshot.header.boundsMinY}:${snapshot.header.boundsMaxX}:${snapshot.header.boundsMaxY}:${snapshot.header.wallLeft ? 1 : 0}${snapshot.header.wallRight ? 1 : 0}${snapshot.header.wallBottom ? 1 : 0}${snapshot.header.wallTop ? 1 : 0}`
      : '';
    this.cameraKey = `${camera.x}:${camera.y}:${camera.pixelsPerMeter}:${this.cssWidth}:${this.cssHeight}:${worldKey}`;
    this.worldFrame.clear();
    if (!snapshot) {
      return;
    }
    const width = this.cssWidth;
    const height = this.cssHeight;
    const header = snapshot.header;
    const topLeft = camera.worldToScreen(header.boundsMinX, header.boundsMaxY, width, height);
    const bottomRight = camera.worldToScreen(header.boundsMaxX, header.boundsMinY, width, height);
    const left = Math.min(topLeft.x, bottomRight.x);
    const right = Math.max(topLeft.x, bottomRight.x);
    const top = Math.min(topLeft.y, bottomRight.y);
    const bottom = Math.max(topLeft.y, bottomRight.y);
    this.worldFrame.rect(0, 0, width, Math.max(0, top));
    this.worldFrame.rect(0, Math.min(height, bottom), width, Math.max(0, height - bottom));
    this.worldFrame.rect(0, Math.max(0, top), Math.max(0, left), Math.max(0, Math.min(height, bottom) - Math.max(0, top)));
    this.worldFrame.rect(Math.min(width, right), Math.max(0, top), Math.max(0, width - right), Math.max(0, Math.min(height, bottom) - Math.max(0, top)));
    this.worldFrame.fill({ color: 0x07090d, alpha: 0.42 });
    this.worldFrame.setStrokeStyle({ width: 1, color: 0x8ea0b8, alpha: 0.45 });
    this.worldFrame.rect(left, top, Math.max(0, right - left), Math.max(0, bottom - top));
    this.worldFrame.stroke();
    const drawWall = (x1: number, y1: number, x2: number, y2: number): void => {
      this.worldFrame.moveTo(x1, y1);
      this.worldFrame.lineTo(x2, y2);
    };
    this.worldFrame.setStrokeStyle({ width: 3, color: 0x9ec8f0, alpha: 0.95 });
    if (header.wallLeft) {
      drawWall(left, top, left, bottom);
    }
    if (header.wallRight) {
      drawWall(right, top, right, bottom);
    }
    if (header.wallBottom) {
      drawWall(left, bottom, right, bottom);
    }
    if (header.wallTop) {
      drawWall(left, top, right, top);
    }
    if (header.wallLeft || header.wallRight || header.wallBottom || header.wallTop) {
      this.worldFrame.stroke();
    }
  }

  private syncStaticBodies(staticBodies: StaticBody[], generation: number, propertyRevision?: number): void {
    if (
      propertyRevision !== undefined &&
      generation === this.staticGeneration &&
      propertyRevision === this.propertyRevision &&
      this.structureKey !== ''
    ) {
      return;
    }
    const structure = this.shapes.structureKey(staticBodies);
    const appearance = this.shapes.appearanceKey(staticBodies);
    if (structure !== this.structureKey) {
      this.shapes.rebuild(staticBodies);
      this.structureKey = structure;
      this.appearanceKey = appearance;
      this.rebuildCount += 1;
    } else if (!this.shapes.applyCircleRadii(staticBodies)) {
      this.shapes.rebuild(staticBodies);
      this.structureKey = structure;
      this.appearanceKey = appearance;
      this.rebuildCount += 1;
    } else if (appearance !== this.appearanceKey) {
      this.shapes.applyAppearance(staticBodies);
      this.appearanceKey = appearance;
      this.appearanceUpdates += 1;
    }
    this.staticGeneration = generation;
    if (propertyRevision !== undefined) {
      this.propertyRevision = propertyRevision;
    }
  }

  private syncTransforms(snapshot: Snapshot): void {
    this.shapes.sync(snapshot);
  }

  private syncOverlay(
    camera: Camera,
    staticBodies: StaticBody[],
    snapshot: Snapshot,
    editor?: EditorOverlayState,
  ): void {
    this.overlay.clear();
    if (snapshot.header.dragActive) {
      const a = camera.worldToScreen(snapshot.header.grabX, snapshot.header.grabY, this.cssWidth, this.cssHeight);
      const b = camera.worldToScreen(snapshot.header.cursorX, snapshot.header.cursorY, this.cssWidth, this.cssHeight);
      this.overlay.setStrokeStyle({ width: 2, color: 0xffd666, alpha: 0.95 });
      this.overlay.moveTo(a.x, a.y);
      this.overlay.lineTo(b.x, b.y);
      this.overlay.stroke();
      this.overlay.circle(a.x, a.y, 4);
      this.overlay.fill({ color: 0xffe08a });
    }
    if (!editor) {
      return;
    }
    for (const emitter of editor.emitters ?? []) {
      const origin = camera.worldToScreen(emitter.x, emitter.y, this.cssWidth, this.cssHeight);
      const tip = camera.worldToScreen(
        emitter.x + Math.cos(emitter.angle) * 0.7,
        emitter.y + Math.sin(emitter.angle) * 0.7,
        this.cssWidth,
        this.cssHeight,
      );
      const selected = (editor.selectedEmitters ?? []).includes(emitter.id);
      this.overlay.setStrokeStyle({ width: selected ? 3 : 2, color: selected ? 0x7ee0c6 : 0x5ec8ff, alpha: 0.95 });
      this.overlay.circle(origin.x, origin.y, selected ? 8 : 6);
      this.overlay.stroke();
      this.overlay.moveTo(origin.x, origin.y);
      this.overlay.lineTo(tip.x, tip.y);
      this.overlay.stroke();
      this.overlay.circle(tip.x, tip.y, 3);
      this.overlay.fill({ color: selected ? 0x7ee0c6 : 0x5ec8ff });
    }
    const poses = buildBodyPoseIndex(snapshot);
    if (editor.showJoints !== false) {
      this.drawJoints(camera, snapshot, staticBodies, editor.joints ?? [], editor.selectedJoints ?? [], poses, editor.springHandlePreview);
      this.drawSpringHandles(camera, snapshot, editor, poses);
    }
    for (const id of editor.selectedBodies ?? []) {
      const pose = poses.get(id);
      if (!pose) {
        continue;
      }
      for (const desc of staticBodies.filter((body) => (body.bodyId ?? body.id) === id)) {
        if (editor.selectedFigureId && desc.id !== editor.selectedFigureId) {
          continue;
        }
        const world = figureWorldPose(pose.x, pose.y, pose.angle, desc.localX ?? 0, desc.localY ?? 0, desc.localAngle ?? 0);
        this.strokeBody(camera, desc, world.x, world.y, world.angle, 0xe7f2ff, 2.4);
      }
    }
    if (editor.preview?.kind === 'joint') {
      for (const id of editor.preview.highlightIds) {
        const pose = poses.get(id);
        if (!pose) {
          continue;
        }
        for (const desc of staticBodies.filter((body) => (body.bodyId ?? body.id) === id)) {
          const world = figureWorldPose(pose.x, pose.y, pose.angle, desc.localX ?? 0, desc.localY ?? 0, desc.localAngle ?? 0);
          this.strokeBody(camera, desc, world.x, world.y, world.angle, 0x9fd0ff, 1.6);
        }
      }
    }
    if (editor.preview) {
      if (editor.preview.kind === 'circle') {
        this.strokeCircle(camera, editor.preview.x, editor.preview.y, editor.preview.radius);
      } else if (editor.preview.kind === 'marquee') {
        const a = camera.worldToScreen(editor.preview.x0, editor.preview.y0, this.cssWidth, this.cssHeight);
        const b = camera.worldToScreen(editor.preview.x1, editor.preview.y1, this.cssWidth, this.cssHeight);
        const x = Math.min(a.x, b.x);
        const y = Math.min(a.y, b.y);
        this.overlay.rect(x, y, Math.abs(b.x - a.x), Math.abs(b.y - a.y));
        this.overlay.fill({ color: 0x8ec0ea, alpha: 0.12 });
        this.overlay.setStrokeStyle({ width: 1.2, color: 0xd7e7f7, alpha: 0.9 });
        this.overlay.stroke();
      } else if (editor.preview.kind === 'joint') {
        this.strokeJoint(
          camera,
          editor.preview.jointKind,
          editor.preview.ax,
          editor.preview.ay,
          editor.preview.bx,
          editor.preview.by,
          editor.preview.axisX,
          editor.preview.axisY,
          true,
          editor.preview.spring,
          editor.preview.restLength,
          0xd7e7f7,
          1.6,
          false,
          false,
        );
      } else if (editor.preview.kind === 'polygon') {
        const points = editor.preview.points;
        if (points.length > 0) {
          const first = camera.worldToScreen(points[0].x, points[0].y, this.cssWidth, this.cssHeight);
          this.overlay.moveTo(first.x, first.y);
          for (let i = 1; i < points.length; i += 1) {
            const screen = camera.worldToScreen(points[i].x, points[i].y, this.cssWidth, this.cssHeight);
            this.overlay.lineTo(screen.x, screen.y);
          }
          if (editor.preview.cursor) {
            const cursor = camera.worldToScreen(editor.preview.cursor.x, editor.preview.cursor.y, this.cssWidth, this.cssHeight);
            this.overlay.lineTo(cursor.x, cursor.y);
          }
          this.overlay.setStrokeStyle({ width: 1.6, color: 0xb1d6ff, alpha: 0.95 });
          this.overlay.stroke();
          for (const point of points) {
            const screen = camera.worldToScreen(point.x, point.y, this.cssWidth, this.cssHeight);
            this.overlay.circle(screen.x, screen.y, 3.5);
            this.overlay.fill({ color: 0xd7e7f7, alpha: 0.95 });
          }
        }
      } else if (editor.preview.kind === 'box') {
        this.strokeBody(
          camera,
          {
            id: 0,
            shape: 1,
            kind: 0,
            heavy: false,
            color: '',
            radius: 0,
            halfWidth: editor.preview.halfWidth,
            halfHeight: editor.preview.halfHeight,
            vertices: [
              { x: -editor.preview.halfWidth, y: -editor.preview.halfHeight },
              { x: editor.preview.halfWidth, y: -editor.preview.halfHeight },
              { x: editor.preview.halfWidth, y: editor.preview.halfHeight },
              { x: -editor.preview.halfWidth, y: editor.preview.halfHeight },
            ],
            showBorder: true,
            text: '',
            density: 1,
            friction: 0.4,
            restitution: 0.1,
            limitRotation: true,
            collisionLayers: 1,
            sensor: false,
            contactEvents: false,
          },
          editor.preview.x,
          editor.preview.y,
          0,
          0xb1d6ff,
          1.6,
          true,
        );
      }
    }
  }

  private drawJoints(
    camera: Camera,
    snapshot: Snapshot,
    staticBodies: StaticBody[],
    joints: StaticJoint[],
    selectedJoints: number[],
    poses: ReturnType<typeof buildBodyPoseIndex>,
    springHandlePreview?: EditorOverlayState['springHandlePreview'],
  ): void {
    const selected = new Set(selectedJoints);
    for (const joint of joints) {
      const live = jointWorldPose(joint, snapshot, poses);
      const pose =
        live && springHandlePreview?.jointId === joint.id
          ? { ...live, ax: springHandlePreview.ax, ay: springHandlePreview.ay, bx: springHandlePreview.bx, by: springHandlePreview.by }
          : live;
      if (!pose) {
        continue;
      }
      if (joint.kind === 5) {
        this.strokeCoupling(camera, pose.ax, pose.ay, pose.bx, pose.by, selected.has(joint.id), jointRgb(joint), joint.displayWidth, joint.enableMotor);
        continue;
      }
      if (joint.kind === 6) {
        const descA = staticBodies.find((body) => body.id === joint.figureA) ?? staticBodies.find((body) => (body.bodyId ?? body.id) === joint.bodyA);
        const descB = staticBodies.find((body) => body.id === joint.figureB) ?? staticBodies.find((body) => (body.bodyId ?? body.id) === joint.bodyB);
        const poseA = poses.get(joint.bodyA);
        this.strokeBelt(
          camera,
          pose.ax,
          pose.ay,
          descA?.shape === 0 ? descA.radius : 0,
          poseA?.angle ?? 0,
          pose.bx,
          pose.by,
          descB?.shape === 0 ? descB.radius : 0,
          selected.has(joint.id),
          jointRgb(joint),
          joint.displayWidth,
          joint.enableMotor,
        );
        continue;
      }
      const kind = joint.kind === 1 ? 'weld' : joint.kind === 2 ? 'distance' : joint.kind === 3 ? 'prismatic' : joint.kind === 4 ? 'wheel' : 'revolute';
      this.strokeJoint(
        camera,
        kind,
        pose.ax,
        pose.ay,
        pose.bx,
        pose.by,
        pose.axisX,
        pose.axisY,
        selected.has(joint.id),
        (joint.kind === 2 && joint.enableSpring) || (joint.kind === 4 && joint.enableSpring),
        joint.restLength,
        jointRgb(joint),
        joint.displayWidth,
        joint.enableMotor,
        joint.brake,
      );
    }
  }

  private drawSpringHandles(
    camera: Camera,
    snapshot: Snapshot,
    editor: EditorOverlayState,
    poses: ReturnType<typeof buildBodyPoseIndex>,
  ): void {
    if ((editor.selectedJoints ?? []).length !== 1 || (editor.selectedBodies ?? []).length !== 0) {
      return;
    }
    const jointId = editor.selectedJoints[0];
    const joint = (editor.joints ?? []).find((item) => item.id === jointId);
    if (!joint || joint.kind !== 2) {
      return;
    }
    const pose = editor.springHandlePreview?.jointId === jointId ? editor.springHandlePreview : jointWorldPose(joint, snapshot, poses);
    if (!pose) {
      return;
    }
    const drawHandle = (x: number, y: number, square: boolean, selected: boolean) => {
      const screen = camera.worldToScreen(x, y, this.cssWidth, this.cssHeight);
      const size = selected ? 7.5 : 6;
      if (square) {
        this.overlay.rect(screen.x - size, screen.y - size, size * 2, size * 2);
      } else {
        this.overlay.circle(screen.x, screen.y, size);
      }
      this.overlay.fill({ color: selected ? 0xffe08a : square ? 0xf0c27a : 0xd7e7f7, alpha: 0.95 });
      this.overlay.setStrokeStyle({ width: 1.4, color: 0x1b2430, alpha: 0.95 });
      this.overlay.stroke();
    };
    drawHandle(pose.ax, pose.ay, false, editor.selectedSpringEnd === 'A');
    drawHandle(pose.bx, pose.by, true, editor.selectedSpringEnd === 'B');
  }

  private strokeJoint(
    camera: Camera,
    kind: 'revolute' | 'weld' | 'distance' | 'prismatic' | 'wheel',
    ax: number,
    ay: number,
    bx: number,
    by: number,
    axisX: number,
    axisY: number,
    selected: boolean,
    spring: boolean,
    restLength: number,
    baseColor: number,
    displayWidth: number,
    motor: boolean,
    brake: boolean,
  ): void {
    const a = camera.worldToScreen(ax, ay, this.cssWidth, this.cssHeight);
    const b = camera.worldToScreen(bx, by, this.cssWidth, this.cssHeight);
    const color = baseColor;
    const width = Math.max(1.2, displayWidth);
    this.overlay.setStrokeStyle({ width, color, alpha: 0.95 });
    if (kind === 'distance' || kind === 'wheel') {
      if (spring) {
        this.strokeSpring(camera, ax, ay, bx, by, restLength, color, width);
      } else {
        this.overlay.moveTo(a.x, a.y);
        this.overlay.lineTo(b.x, b.y);
        this.overlay.stroke();
      }
    }
    if (kind === 'prismatic' || kind === 'wheel') {
      const axisEnd = camera.worldToScreen(ax + axisX * 0.8, ay + axisY * 0.8, this.cssWidth, this.cssHeight);
      this.overlay.setStrokeStyle({ width, color, alpha: 0.85 });
      this.overlay.moveTo(a.x, a.y);
      this.overlay.lineTo(axisEnd.x, axisEnd.y);
      this.overlay.stroke();
      this.overlay.circle(axisEnd.x, axisEnd.y, 2.4);
      this.overlay.stroke();
    }
    if (kind === 'revolute') {
      const mx = (a.x + b.x) * 0.5;
      const my = (a.y + b.y) * 0.5;
      this.overlay.circle(mx, my, selected ? 7 : 5.5);
      this.overlay.setStrokeStyle({ width, color, alpha: 0.95 });
      this.overlay.stroke();
      this.overlay.circle(mx, my, 1.8);
      this.overlay.fill({ color });
      if (motor || brake) {
        this.overlay.circle(mx, my, selected ? 10 : 8.5);
        this.overlay.setStrokeStyle({ width: 1.4, color: brake ? 0xff9b7a : 0x8ee0a8, alpha: 0.95 });
        this.overlay.stroke();
      }
    } else if (kind === 'weld') {
      const mx = (a.x + b.x) * 0.5;
      const my = (a.y + b.y) * 0.5;
      this.overlay.rect(mx - 4.5, my - 4.5, 9, 9);
      this.overlay.setStrokeStyle({ width, color, alpha: 0.95 });
      this.overlay.stroke();
    }
    if (kind === 'distance' || kind === 'prismatic' || kind === 'wheel') {
      this.overlay.circle(a.x, a.y, 3.2);
      this.overlay.stroke();
      this.overlay.circle(b.x, b.y, 3.2);
      this.overlay.stroke();
    }
    if (selected) {
      this.overlay.circle((a.x + b.x) * 0.5, (a.y + b.y) * 0.5, 11);
      this.overlay.setStrokeStyle({ width: 1.2, color: 0xffe08a, alpha: 0.7 });
      this.overlay.stroke();
    }
  }

  private strokeCoupling(
    camera: Camera,
    ax: number,
    ay: number,
    bx: number,
    by: number,
    selected: boolean,
    color: number,
    displayWidth: number,
    enabled: boolean,
  ): void {
    const a = camera.worldToScreen(ax, ay, this.cssWidth, this.cssHeight);
    const b = camera.worldToScreen(bx, by, this.cssWidth, this.cssHeight);
    const width = Math.max(1.2, displayWidth);
    const alpha = enabled ? 0.95 : 0.4;
    this.overlay.setStrokeStyle({ width, color, alpha });
    this.overlay.moveTo(a.x, a.y);
    this.overlay.lineTo(b.x, b.y);
    this.overlay.stroke();
    this.overlay.circle(a.x, a.y, 3.4);
    this.overlay.stroke();
    this.overlay.circle(b.x, b.y, 3.4);
    this.overlay.stroke();
    const mx = (a.x + b.x) * 0.5;
    const my = (a.y + b.y) * 0.5;
    this.overlay.rect(mx - 5, my - 3.2, 10, 6.4);
    this.overlay.setStrokeStyle({ width, color, alpha });
    this.overlay.stroke();
    this.overlay.moveTo(mx - 2.2, my);
    this.overlay.lineTo(mx + 2.2, my);
    this.overlay.stroke();
    if (selected) {
      this.overlay.circle(mx, my, 11);
      this.overlay.setStrokeStyle({ width: 1.2, color: 0xffe08a, alpha: 0.7 });
      this.overlay.stroke();
    }
  }

  private strokeBelt(
    camera: Camera,
    ax: number,
    ay: number,
    radiusA: number,
    angleA: number,
    bx: number,
    by: number,
    radiusB: number,
    selected: boolean,
    color: number,
    displayWidth: number,
    enabled: boolean,
  ): void {
    const a = camera.worldToScreen(ax, ay, this.cssWidth, this.cssHeight);
    const b = camera.worldToScreen(bx, by, this.cssWidth, this.cssHeight);
    const width = Math.max(2.2, displayWidth + 1.2);
    const alpha = enabled ? 0.95 : 0.38;
    const contour = beltContour(ax, ay, radiusA, bx, by, radiusB);
    this.overlay.setStrokeStyle({ width, color, alpha });
    if (!contour) {
      this.overlay.moveTo(a.x, a.y);
      this.overlay.lineTo(b.x, b.y);
      this.overlay.stroke();
      this.overlay.circle(a.x, a.y, 3.2);
      this.overlay.stroke();
      this.overlay.circle(b.x, b.y, 3.2);
      this.overlay.stroke();
    } else {
      const p1a = camera.worldToScreen(contour.t1a.x, contour.t1a.y, this.cssWidth, this.cssHeight);
      const p1b = camera.worldToScreen(contour.t1b.x, contour.t1b.y, this.cssWidth, this.cssHeight);
      const p2a = camera.worldToScreen(contour.t2a.x, contour.t2a.y, this.cssWidth, this.cssHeight);
      const p2b = camera.worldToScreen(contour.t2b.x, contour.t2b.y, this.cssWidth, this.cssHeight);
      this.overlay.moveTo(p1a.x, p1a.y);
      this.overlay.lineTo(p1b.x, p1b.y);
      this.overlay.stroke();
      this.overlay.moveTo(p2a.x, p2a.y);
      this.overlay.lineTo(p2b.x, p2b.y);
      this.overlay.stroke();
      this.strokeBeltArc(camera, ax, ay, radiusA, contour.t2a, contour.t1a, bx - ax, by - ay, width, color, alpha);
      this.strokeBeltArc(camera, bx, by, radiusB, contour.t1b, contour.t2b, ax - bx, ay - by, width, color, alpha);
      const phase = beltPhaseOffset(angleA, radiusA);
      this.strokeBeltMarks(camera, contour, phase, color, alpha);
    }
    if (selected) {
      this.overlay.circle((a.x + b.x) * 0.5, (a.y + b.y) * 0.5, 11);
      this.overlay.setStrokeStyle({ width: 1.2, color: 0xffe08a, alpha: 0.7 });
      this.overlay.stroke();
    }
  }

  private strokeBeltArc(
    camera: Camera,
    cx: number,
    cy: number,
    radius: number,
    from: { x: number; y: number },
    to: { x: number; y: number },
    towardX: number,
    towardY: number,
    width: number,
    color: number,
    alpha: number,
  ): void {
    const a0 = Math.atan2(from.y - cy, from.x - cx);
    const a1 = Math.atan2(to.y - cy, to.x - cx);
    let delta = a1 - a0;
    while (delta <= -Math.PI) {
      delta += Math.PI * 2;
    }
    while (delta > Math.PI) {
      delta -= Math.PI * 2;
    }
    const mid = a0 + delta * 0.5;
    if (Math.cos(mid) * towardX + Math.sin(mid) * towardY > 0) {
      delta += delta > 0 ? -Math.PI * 2 : Math.PI * 2;
    }
    const steps = Math.max(8, Math.min(28, Math.ceil(Math.abs(delta) * radius * camera.pixelsPerMeter * 0.2)));
    this.overlay.setStrokeStyle({ width, color, alpha });
    const start = camera.worldToScreen(cx + Math.cos(a0) * radius, cy + Math.sin(a0) * radius, this.cssWidth, this.cssHeight);
    this.overlay.moveTo(start.x, start.y);
    for (let i = 1; i <= steps; i += 1) {
      const angle = a0 + (delta * i) / steps;
      const point = camera.worldToScreen(cx + Math.cos(angle) * radius, cy + Math.sin(angle) * radius, this.cssWidth, this.cssHeight);
      this.overlay.lineTo(point.x, point.y);
    }
    this.overlay.stroke();
  }

  private strokeBeltMarks(
    camera: Camera,
    contour: NonNullable<ReturnType<typeof beltContour>>,
    phase: number,
    color: number,
    alpha: number,
  ): void {
    const segments = [
      { ax: contour.t1a.x, ay: contour.t1a.y, bx: contour.t1b.x, by: contour.t1b.y },
      { ax: contour.t2b.x, ay: contour.t2b.y, bx: contour.t2a.x, by: contour.t2a.y },
    ];
    const spacing = 0.28;
    let traveled = ((phase % spacing) + spacing) % spacing;
    for (const segment of segments) {
      const dx = segment.bx - segment.ax;
      const dy = segment.by - segment.ay;
      const length = Math.hypot(dx, dy);
      if (!(length > 1e-4)) {
        continue;
      }
      const nx = -dy / length;
      const ny = dx / length;
      for (let dist = spacing - traveled; dist < length; dist += spacing) {
        const x = segment.ax + (dx * dist) / length;
        const y = segment.ay + (dy * dist) / length;
        const p0 = camera.worldToScreen(x - nx * 0.06, y - ny * 0.06, this.cssWidth, this.cssHeight);
        const p1 = camera.worldToScreen(x + nx * 0.06, y + ny * 0.06, this.cssWidth, this.cssHeight);
        this.overlay.setStrokeStyle({ width: 1.3, color, alpha });
        this.overlay.moveTo(p0.x, p0.y);
        this.overlay.lineTo(p1.x, p1.y);
        this.overlay.stroke();
      }
      traveled = (traveled + length) % spacing;
    }
  }

  private strokeSpring(
    camera: Camera,
    ax: number,
    ay: number,
    bx: number,
    by: number,
    restLength: number,
    color: number,
    width: number,
  ): void {
    const a = camera.worldToScreen(ax, ay, this.cssWidth, this.cssHeight);
    const b = camera.worldToScreen(bx, by, this.cssWidth, this.cssHeight);
    const dx = b.x - a.x;
    const dy = b.y - a.y;
    const length = Math.hypot(dx, dy);
    if (!Number.isFinite(length) || length < 1) {
      this.overlay.circle(a.x, a.y, 3);
      this.overlay.stroke();
      return;
    }
    const nx = -dy / length;
    const ny = dx / length;
    const coils = springCoilCount(restLength);
    const ampWorld = Math.min(0.12, Math.max(0.05, restLength * 0.08));
    const amp = Math.max(4, Math.min(14, ampWorld * camera.pixelsPerMeter));
    const lead = Math.min(10, length * 0.12);
    const ux = dx / length;
    const uy = dy / length;
    this.overlay.setStrokeStyle({ width, color, alpha: 0.95 });
    this.overlay.moveTo(a.x, a.y);
    this.overlay.lineTo(a.x + ux * lead, a.y + uy * lead);
    for (let i = 1; i <= coils; i += 1) {
      const t = lead / length + ((length - 2 * lead) / length) * (i / (coils + 1));
      const offset = (i % 2 === 0 ? 1 : -1) * amp;
      this.overlay.lineTo(a.x + dx * t + nx * offset, a.y + dy * t + ny * offset);
    }
    this.overlay.lineTo(b.x - ux * lead, b.y - uy * lead);
    this.overlay.lineTo(b.x, b.y);
    this.overlay.stroke();
  }

  private strokeCircle(camera: Camera, x: number, y: number, radius: number): void {
    const center = camera.worldToScreen(x, y, this.cssWidth, this.cssHeight);
    this.overlay.circle(center.x, center.y, Math.max(1, radius * camera.pixelsPerMeter));
    this.overlay.fill({ color: 0x86b7e5, alpha: 0.28 });
    this.overlay.setStrokeStyle({ width: 1.6, color: 0xb1d6ff, alpha: 0.95 });
    this.overlay.stroke();
  }

  private strokeBody(
    camera: Camera,
    desc: StaticBody,
    x: number,
    y: number,
    angle: number,
    color: number,
    width: number,
    fill = false,
  ): void {
    if (desc.shape === 0) {
      const center = camera.worldToScreen(x, y, this.cssWidth, this.cssHeight);
      this.overlay.circle(center.x, center.y, Math.max(1, desc.radius * camera.pixelsPerMeter));
      if (fill) {
        this.overlay.fill({ color: 0x86b7e5, alpha: 0.28 });
      }
      this.overlay.setStrokeStyle({ width, color, alpha: 0.95 });
      this.overlay.stroke();
      return;
    }
    const vertices =
      desc.vertices.length >= 3
        ? desc.vertices
        : [
            { x: -desc.halfWidth, y: -desc.halfHeight },
            { x: desc.halfWidth, y: -desc.halfHeight },
            { x: desc.halfWidth, y: desc.halfHeight },
            { x: -desc.halfWidth, y: desc.halfHeight },
          ];
    const first = physicsLocalToWorld(x, y, angle, vertices[0].x, vertices[0].y);
    const start = camera.worldToScreen(first.x, first.y, this.cssWidth, this.cssHeight);
    this.overlay.moveTo(start.x, start.y);
    for (let i = 1; i < vertices.length; i += 1) {
      const world = physicsLocalToWorld(x, y, angle, vertices[i].x, vertices[i].y);
      const screen = camera.worldToScreen(world.x, world.y, this.cssWidth, this.cssHeight);
      this.overlay.lineTo(screen.x, screen.y);
    }
    this.overlay.closePath();
    if (fill) {
      this.overlay.fill({ color: 0x86b7e5, alpha: 0.28 });
    }
    this.overlay.setStrokeStyle({ width, color, alpha: 0.95 });
    this.overlay.stroke();
  }

}
