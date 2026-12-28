import { Application, Container, Graphics, Particle, ParticleContainer, Rectangle } from 'pixi.js';
import type { Camera } from '../camera';
import { physicsAngleToParticleRotation, physicsLocalToWorld, worldContainerScale } from '../coords';
import type { EditorOverlayState } from '../editor/types';
import { FlagSleeping, type Snapshot, type StaticBody } from '../protocol';
import { parseRgb, ShapeAtlasSet } from './shapeAtlas';

export interface RendererSize {
  width: number;
  height: number;
}

export interface RendererFrameStats {
  drawCalls: number | null;
  transformMs: number;
}

interface BodyVisual {
  particle: Particle;
  lastX: number;
  lastY: number;
  lastAngle: number;
  lastFlags: number;
}

export class PixiWebglRenderer {
  canvas: HTMLCanvasElement;
  private app: Application | null = null;
  private readonly world = new Container();
  private readonly grid = new Graphics();
  private readonly overlay = new Graphics();
  private readonly particleLayers: ParticleContainer[] = [];
  private atlas: ShapeAtlasSet | null = null;
  private readonly visuals = new Map<number, BodyVisual>();
  private cssWidth = 1;
  private cssHeight = 1;
  private dpr = 1;
  private staticGeneration = -1;
  private lastTransformMs = 0;
  private lastDrawCalls: number | null = null;
  private cameraKey = '';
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
    app.stage.addChild(this.world);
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
  }

  get size(): RendererSize {
    return { width: this.cssWidth, height: this.cssHeight };
  }

  draw(camera: Camera, staticBodies: StaticBody[], snapshot: Snapshot | null, editor?: EditorOverlayState): void {
    const started = performance.now();
    this.drawCallCount = 0;
    this.syncCamera(camera);
    this.syncGrid(camera);
    if (snapshot && snapshot.header.staticGeneration !== this.staticGeneration) {
      this.rebuildBodies(staticBodies, snapshot.header.staticGeneration);
    }
    if (snapshot) {
      this.syncTransforms(snapshot);
      this.syncOverlay(camera, staticBodies, snapshot, editor);
    } else {
      this.overlay.clear();
    }
    this.lastTransformMs = performance.now() - started;
    this.app?.render();
    this.lastDrawCalls = this.hookedGl ? this.drawCallCount : null;
  }

  destroy(): void {
    this.unhookDrawCalls();
    this.clearBodies();
    this.app?.destroy(
      { removeView: true },
      { children: true, texture: true, textureSource: true, context: true },
    );
    this.app = null;
    this.atlas?.destroy();
    this.atlas = null;
  }

  frameStats(): RendererFrameStats {
    return { drawCalls: this.lastDrawCalls, transformMs: this.lastTransformMs };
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

  private syncGrid(camera: Camera): void {
    const key = `${camera.x}:${camera.y}:${camera.pixelsPerMeter}:${this.cssWidth}:${this.cssHeight}`;
    if (key === this.cameraKey) {
      return;
    }
    this.cameraKey = key;
    const width = this.cssWidth;
    const height = this.cssHeight;
    const topLeft = camera.screenToWorld(0, 0, width, height);
    const bottomRight = camera.screenToWorld(width, height, width, height);
    const minX = Math.min(topLeft.x, bottomRight.x);
    const maxX = Math.max(topLeft.x, bottomRight.x);
    const minY = Math.min(topLeft.y, bottomRight.y);
    const maxY = Math.max(topLeft.y, bottomRight.y);
    let step = 1;
    if (camera.pixelsPerMeter < 18) {
      step = 2;
    }
    if (camera.pixelsPerMeter < 10) {
      step = 5;
    }
    this.grid.clear();
    this.grid.setStrokeStyle({ width: 1, color: 0xffffff, alpha: 0.05 });
    const startX = Math.floor(minX / step) * step;
    for (let x = startX; x <= maxX; x += step) {
      const p = camera.worldToScreen(x, 0, width, height);
      this.grid.moveTo(p.x, 0);
      this.grid.lineTo(p.x, height);
    }
    const startY = Math.floor(minY / step) * step;
    for (let y = startY; y <= maxY; y += step) {
      const p = camera.worldToScreen(0, y, width, height);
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

  private rebuildBodies(staticBodies: StaticBody[], generation: number): void {
    this.clearBodies();
    this.atlas?.destroy();
    this.atlas = ShapeAtlasSet.fromBodies(staticBodies);
    const layers = this.atlas.pages.map(
      (page) =>
        new ParticleContainer({
          texture: page.source,
          dynamicProperties: {
            position: true,
            rotation: true,
            color: true,
            vertex: false,
            uvs: false,
          },
        }),
    );
    for (const desc of staticBodies) {
      const sprite = this.atlas.spriteFor(desc);
      const particle = new Particle({
        texture: sprite.texture,
        anchorX: 0.5,
        anchorY: 0.5,
        scaleX: sprite.width / sprite.texture.frame.width,
        scaleY: sprite.height / sprite.texture.frame.height,
        tint: parseRgb(desc.color),
      });
      layers[sprite.page].addParticle(particle);
      this.visuals.set(desc.id, {
        particle,
        lastX: Number.NaN,
        lastY: Number.NaN,
        lastAngle: Number.NaN,
        lastFlags: -1,
      });
    }
    for (const layer of layers) {
      layer.update();
      this.world.addChild(layer);
      this.particleLayers.push(layer);
    }
    this.staticGeneration = generation;
  }

  private syncTransforms(snapshot: Snapshot): void {
    for (const body of snapshot.bodies) {
      const visual = this.visuals.get(body.id);
      if (!visual) {
        continue;
      }
      if (visual.lastX !== body.x) {
        visual.particle.x = body.x;
        visual.lastX = body.x;
      }
      if (visual.lastY !== body.y) {
        visual.particle.y = body.y;
        visual.lastY = body.y;
      }
      const rotation = physicsAngleToParticleRotation(body.angle);
      if (visual.lastAngle !== rotation) {
        visual.particle.rotation = rotation;
        visual.lastAngle = rotation;
      }
      if (visual.lastFlags !== body.flags) {
        visual.particle.alpha = (body.flags & FlagSleeping) !== 0 ? 0.72 : 1;
        visual.lastFlags = body.flags;
      }
    }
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
    if (editor.selectedId !== null) {
      const desc = staticBodies.find((body) => body.id === editor.selectedId);
      const pose = snapshot.bodies.find((body) => body.id === editor.selectedId);
      if (desc && pose) {
        this.strokeBody(camera, desc, pose.x, pose.y, pose.angle, 0xe7f2ff, 2.4);
      }
    }
    if (editor.preview) {
      if (editor.preview.kind === 'circle') {
        this.strokeCircle(camera, editor.preview.x, editor.preview.y, editor.preview.radius);
      } else {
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

  private clearBodies(): void {
    for (const layer of this.particleLayers) {
      this.world.removeChild(layer);
      layer.destroy();
    }
    this.particleLayers.length = 0;
    this.visuals.clear();
  }
}
