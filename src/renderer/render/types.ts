import type { Camera } from '../camera';
import type { Snapshot, StaticBody } from '../protocol';

export type RendererKind = 'canvas2d' | 'pixi-webgl';

export interface RendererSize {
  width: number;
  height: number;
}

export interface RendererFrameStats {
  drawCalls: number | null;
  transformMs: number;
}

export interface SceneRenderer {
  readonly kind: RendererKind;
  readonly canvas: HTMLCanvasElement;
  readonly size: RendererSize;
  mount(host: HTMLElement): Promise<void> | void;
  resize(): void;
  draw(camera: Camera, staticBodies: StaticBody[], snapshot: Snapshot | null): void;
  destroy(): void;
  frameStats(): RendererFrameStats;
}
