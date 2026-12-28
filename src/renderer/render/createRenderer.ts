import { Canvas2dRenderer } from './Canvas2dRenderer';
import { PixiWebglRenderer } from './PixiWebglRenderer';
import type { RendererKind, SceneRenderer } from './types';

export const DEFAULT_RENDERER: RendererKind = 'pixi-webgl';

export function resolveRendererKind(requested?: string | null): RendererKind {
  if (requested === 'pixi-webgl' || requested === 'canvas2d') {
    return requested;
  }
  return DEFAULT_RENDERER;
}

export function createSceneRenderer(kind: RendererKind = DEFAULT_RENDERER): SceneRenderer {
  return kind === 'pixi-webgl' ? new PixiWebglRenderer() : new Canvas2dRenderer();
}
