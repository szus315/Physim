import type { Camera } from '../camera';
import { FlagHeavy, FlagSleeping, FlagStatic, type DynamicBody, type Snapshot, type StaticBody } from '../protocol';
import type { RendererFrameStats, RendererSize, SceneRenderer } from './types';

export class Canvas2dRenderer implements SceneRenderer {
  readonly kind = 'canvas2d' as const;
  readonly canvas: HTMLCanvasElement;
  private readonly ctx: CanvasRenderingContext2D;
  private cssWidth = 1;
  private cssHeight = 1;
  private dpr = 1;
  private lastTransformMs = 0;
  private readonly dynamicById = new Map<number, DynamicBody>();

  constructor(canvas?: HTMLCanvasElement) {
    this.canvas = canvas ?? document.createElement('canvas');
    const ctx = this.canvas.getContext('2d', { alpha: false });
    if (!ctx) {
      throw new Error('Canvas 2D недоступен');
    }
    this.ctx = ctx;
  }

  mount(host: HTMLElement): void {
    if (this.canvas.parentElement !== host) {
      host.replaceChildren(this.canvas);
    }
    this.resize();
  }

  resize(): void {
    const parent = this.canvas.parentElement;
    const width = parent?.clientWidth ?? window.innerWidth;
    const height = parent?.clientHeight ?? window.innerHeight;
    this.cssWidth = Math.max(1, width);
    this.cssHeight = Math.max(1, height);
    this.dpr = Math.max(1, window.devicePixelRatio || 1);
    this.canvas.width = Math.round(this.cssWidth * this.dpr);
    this.canvas.height = Math.round(this.cssHeight * this.dpr);
    this.canvas.style.width = `${this.cssWidth}px`;
    this.canvas.style.height = `${this.cssHeight}px`;
  }

  get size(): RendererSize {
    return { width: this.cssWidth, height: this.cssHeight };
  }

  draw(camera: Camera, staticBodies: StaticBody[], snapshot: Snapshot | null): void {
    const started = performance.now();
    const ctx = this.ctx;
    ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    ctx.fillStyle = '#151922';
    ctx.fillRect(0, 0, this.cssWidth, this.cssHeight);
    this.drawGrid(camera);

    if (!snapshot) {
      this.lastTransformMs = performance.now() - started;
      return;
    }

    const transformStarted = performance.now();
    this.dynamicById.clear();
    for (const body of snapshot.bodies) {
      this.dynamicById.set(body.id, body);
    }
    this.lastTransformMs = performance.now() - transformStarted;

    for (const desc of staticBodies) {
      const state = this.dynamicById.get(desc.id);
      if (!state) {
        continue;
      }
      this.drawBody(camera, desc, state);
    }

    if (snapshot.header.dragActive) {
      const a = camera.worldToScreen(snapshot.header.grabX, snapshot.header.grabY, this.cssWidth, this.cssHeight);
      const b = camera.worldToScreen(snapshot.header.cursorX, snapshot.header.cursorY, this.cssWidth, this.cssHeight);
      ctx.strokeStyle = 'rgba(255, 214, 102, 0.95)';
      ctx.lineWidth = 2;
      ctx.beginPath();
      ctx.moveTo(a.x, a.y);
      ctx.lineTo(b.x, b.y);
      ctx.stroke();
      ctx.fillStyle = '#ffe08a';
      ctx.beginPath();
      ctx.arc(a.x, a.y, 4, 0, Math.PI * 2);
      ctx.fill();
    }
    void started;
  }

  destroy(): void {
    this.canvas.remove();
  }

  frameStats(): RendererFrameStats {
    return { drawCalls: null, transformMs: this.lastTransformMs };
  }

  private drawGrid(camera: Camera): void {
    const ctx = this.ctx;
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

    ctx.lineWidth = 1;
    ctx.strokeStyle = 'rgba(255,255,255,0.05)';
    ctx.beginPath();
    const startX = Math.floor(minX / step) * step;
    for (let x = startX; x <= maxX; x += step) {
      const p = camera.worldToScreen(x, 0, width, height);
      ctx.moveTo(p.x, 0);
      ctx.lineTo(p.x, height);
    }
    const startY = Math.floor(minY / step) * step;
    for (let y = startY; y <= maxY; y += step) {
      const p = camera.worldToScreen(0, y, width, height);
      ctx.moveTo(0, p.y);
      ctx.lineTo(width, p.y);
    }
    ctx.stroke();

    const origin = camera.worldToScreen(0, 0, width, height);
    ctx.strokeStyle = 'rgba(120, 170, 255, 0.35)';
    ctx.beginPath();
    ctx.moveTo(0, origin.y);
    ctx.lineTo(width, origin.y);
    ctx.moveTo(origin.x, 0);
    ctx.lineTo(origin.x, height);
    ctx.stroke();
  }

  private drawBody(camera: Camera, desc: StaticBody, state: DynamicBody): void {
    const ctx = this.ctx;
    const origin = camera.worldToScreen(state.x, state.y, this.cssWidth, this.cssHeight);
    const scale = camera.pixelsPerMeter;
    ctx.save();
    ctx.translate(origin.x, origin.y);
    ctx.rotate(-state.angle);
    ctx.scale(scale, -scale);

    const sleeping = (state.flags & FlagSleeping) !== 0;
    const heavy = (state.flags & FlagHeavy) !== 0 || desc.heavy;
    const isStatic = (state.flags & FlagStatic) !== 0;
    ctx.fillStyle = desc.color;
    ctx.globalAlpha = sleeping ? 0.72 : 1;
    ctx.strokeStyle = heavy ? '#ffe08a' : isStatic ? 'rgba(255,255,255,0.18)' : 'rgba(0,0,0,0.28)';
    ctx.lineWidth = (heavy ? 2.4 : 1.1) / scale;

    if (desc.shape === 0) {
      ctx.beginPath();
      ctx.arc(0, 0, desc.radius, 0, Math.PI * 2);
      ctx.fill();
      ctx.stroke();
      ctx.beginPath();
      ctx.moveTo(0, 0);
      ctx.lineTo(desc.radius * 0.92, 0);
      ctx.strokeStyle = 'rgba(10, 12, 16, 0.7)';
      ctx.lineWidth = 1.6 / scale;
      ctx.stroke();
    } else {
      ctx.beginPath();
      const verts = desc.vertices;
      if (verts.length > 0) {
        ctx.moveTo(verts[0].x, verts[0].y);
        for (let i = 1; i < verts.length; i += 1) {
          ctx.lineTo(verts[i].x, verts[i].y);
        }
        ctx.closePath();
        ctx.fill();
        ctx.stroke();
      }
    }
    ctx.restore();
  }
}
