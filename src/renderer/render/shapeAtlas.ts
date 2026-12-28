import { Rectangle, Texture } from 'pixi.js';
import { atlasBakeScale } from '../coords';
import type { StaticBody } from '../protocol';

export interface AtlasSprite {
  texture: Texture;
  width: number;
  height: number;
}

interface PackedShape {
  key: string;
  canvas: HTMLCanvasElement;
  width: number;
  height: number;
}

const CELL_PAD = 2;
const MAX_ATLAS = 4096;

function shapeKey(body: StaticBody): string {
  if (body.shape === 0) {
    return `c:${body.radius.toFixed(3)}:${body.heavy ? 1 : 0}:${body.kind}`;
  }
  const verts = body.vertices.map((vertex) => `${vertex.x.toFixed(3)},${vertex.y.toFixed(3)}`).join(';');
  return `p:${body.halfWidth.toFixed(3)}:${body.halfHeight.toFixed(3)}:${verts}:${body.heavy ? 1 : 0}:${body.kind}`;
}

function shapeBounds(body: StaticBody): { minX: number; minY: number; maxX: number; maxY: number } {
  if (body.shape === 0) {
    return { minX: -body.radius, minY: -body.radius, maxX: body.radius, maxY: body.radius };
  }
  if (body.vertices.length === 0) {
    return { minX: -body.halfWidth, minY: -body.halfHeight, maxX: body.halfWidth, maxY: body.halfHeight };
  }
  let minX = body.vertices[0].x;
  let minY = body.vertices[0].y;
  let maxX = minX;
  let maxY = minY;
  for (const vertex of body.vertices) {
    minX = Math.min(minX, vertex.x);
    minY = Math.min(minY, vertex.y);
    maxX = Math.max(maxX, vertex.x);
    maxY = Math.max(maxY, vertex.y);
  }
  return { minX, minY, maxX, maxY };
}

function bakeShape(body: StaticBody): PackedShape {
  const bounds = shapeBounds(body);
  const extentX = Math.max(0.02, Math.abs(bounds.minX), Math.abs(bounds.maxX));
  const extentY = Math.max(0.02, Math.abs(bounds.minY), Math.abs(bounds.maxY));
  const worldW = extentX * 2;
  const worldH = extentY * 2;
  const pixels = 96;
  const scale = pixels / Math.max(worldW, worldH);
  const pad = 6;
  const canvas = document.createElement('canvas');
  canvas.width = Math.max(8, Math.ceil(worldW * scale) + pad * 2);
  canvas.height = Math.max(8, Math.ceil(worldH * scale) + pad * 2);
  const ctx = canvas.getContext('2d');
  if (!ctx) {
    throw new Error('Не удалось создать canvas для атласа фигур');
  }
  const bakeScale = atlasBakeScale(scale);
  ctx.translate(canvas.width * 0.5, canvas.height * 0.5);
  ctx.scale(bakeScale.x, bakeScale.y);
  ctx.fillStyle = '#ffffff';
  ctx.strokeStyle = body.heavy ? '#ffe08a' : body.kind === 1 ? 'rgba(255,255,255,0.7)' : 'rgba(0,0,0,0.55)';
  ctx.lineWidth = (body.heavy ? 2.4 : 1.2) / scale;
  if (body.shape === 0) {
    ctx.beginPath();
    ctx.arc(0, 0, body.radius, 0, Math.PI * 2);
    ctx.fill();
    ctx.stroke();
    ctx.beginPath();
    ctx.moveTo(0, 0);
    ctx.lineTo(body.radius * 0.92, 0);
    ctx.strokeStyle = 'rgba(10, 12, 16, 0.7)';
    ctx.lineWidth = 1.6 / scale;
    ctx.stroke();
  } else if (body.vertices.length > 0) {
    ctx.beginPath();
    ctx.moveTo(body.vertices[0].x, body.vertices[0].y);
    for (let i = 1; i < body.vertices.length; i += 1) {
      ctx.lineTo(body.vertices[i].x, body.vertices[i].y);
    }
    ctx.closePath();
    ctx.fill();
    ctx.stroke();
  }
  return {
    key: shapeKey(body),
    canvas,
    width: canvas.width / scale,
    height: canvas.height / scale,
  };
}

export class ShapeAtlas {
  readonly source: Texture;
  readonly page: number;
  private readonly sprites = new Map<string, AtlasSprite>();

  constructor(source: Texture, sprites: Map<string, AtlasSprite>, page: number) {
    this.source = source;
    this.sprites = sprites;
    this.page = page;
  }

  spriteForKey(key: string): AtlasSprite | undefined {
    return this.sprites.get(key);
  }

  destroy(): void {
    for (const sprite of this.sprites.values()) {
      sprite.texture.destroy();
    }
    this.sprites.clear();
    this.source.destroy(true);
  }
}

export class ShapeAtlasSet {
  readonly pages: ShapeAtlas[];
  private readonly pageByKey = new Map<string, number>();

  private constructor(pages: ShapeAtlas[], pageByKey: Map<string, number>) {
    this.pages = pages;
    this.pageByKey = pageByKey;
  }

  static fromBodies(bodies: StaticBody[]): ShapeAtlasSet {
    const unique = new Map<string, PackedShape>();
    for (const body of bodies) {
      const key = shapeKey(body);
      if (!unique.has(key)) {
        unique.set(key, bakeShape(body));
      }
    }
    const packed = [...unique.values()];
    const pages: ShapeAtlas[] = [];
    const pageByKey = new Map<string, number>();
    let remaining = packed;
    while (remaining.length > 0) {
      const page = packPage(remaining, pages.length);
      pages.push(page.atlas);
      for (const key of page.keys) {
        pageByKey.set(key, page.atlas.page);
      }
      remaining = remaining.filter((shape) => !page.keys.has(shape.key));
      if (page.keys.size === 0) {
        throw new Error('Не удалось упаковать фигуру в атлас');
      }
    }
    return new ShapeAtlasSet(pages, pageByKey);
  }

  spriteFor(body: StaticBody): AtlasSprite & { page: number } {
    const key = shapeKey(body);
    const pageIndex = this.pageByKey.get(key);
    if (pageIndex === undefined) {
      throw new Error(`Нет спрайта для тела ${body.id}`);
    }
    const sprite = this.pages[pageIndex].spriteForKey(key);
    if (!sprite) {
      throw new Error(`Нет спрайта для тела ${body.id}`);
    }
    return { ...sprite, page: pageIndex };
  }

  destroy(): void {
    for (const page of this.pages) {
      page.destroy();
    }
  }
}

function packPage(shapes: PackedShape[], page: number): { atlas: ShapeAtlas; keys: Set<string> } {
  let atlasW = 64;
  let atlasH = 64;
  let cursorX = CELL_PAD;
  let cursorY = CELL_PAD;
  let rowH = 0;
  const placements: Array<{ shape: PackedShape; x: number; y: number }> = [];
  const keys = new Set<string>();
  for (const shape of shapes) {
    let nextX = cursorX;
    let nextY = cursorY;
    let nextRowH = rowH;
    if (nextX + shape.canvas.width + CELL_PAD > MAX_ATLAS) {
      nextX = CELL_PAD;
      nextY += nextRowH + CELL_PAD;
      nextRowH = 0;
    }
    if (nextY + shape.canvas.height + CELL_PAD > MAX_ATLAS) {
      break;
    }
    placements.push({ shape, x: nextX, y: nextY });
    keys.add(shape.key);
    cursorX = nextX + shape.canvas.width + CELL_PAD;
    cursorY = nextY;
    rowH = Math.max(nextRowH, shape.canvas.height);
    atlasW = Math.max(atlasW, cursorX);
    atlasH = Math.max(atlasH, cursorY + rowH + CELL_PAD);
  }
  const canvas = document.createElement('canvas');
  canvas.width = atlasW;
  canvas.height = atlasH;
  const ctx = canvas.getContext('2d');
  if (!ctx) {
    throw new Error('Не удалось создать атлас фигур');
  }
  for (const item of placements) {
    ctx.drawImage(item.shape.canvas, item.x, item.y);
  }
  const source = Texture.from(canvas);
  const sprites = new Map<string, AtlasSprite>();
  for (const item of placements) {
    sprites.set(item.shape.key, {
      texture: new Texture({
        source: source.source,
        frame: new Rectangle(item.x, item.y, item.shape.canvas.width, item.shape.canvas.height),
      }),
      width: item.shape.width,
      height: item.shape.height,
    });
  }
  return { atlas: new ShapeAtlas(source, sprites, page), keys };
}

export function parseRgb(color: string): number {
  const match = /rgb\((\d+),\s*(\d+),\s*(\d+)\)/.exec(color);
  if (!match) {
    return 0xffffff;
  }
  return (Number(match[1]) << 16) | (Number(match[2]) << 8) | Number(match[3]);
}
