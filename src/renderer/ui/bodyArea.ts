import type { StaticBody } from '../protocol';

export function bodyArea(body: StaticBody): number {
  if (body.shape === 0) {
    return Math.PI * body.radius * body.radius;
  }
  if (body.shape === 1) {
    return 4 * body.halfWidth * body.halfHeight;
  }
  const vertices = body.vertices;
  if (vertices.length < 3) {
    return 0;
  }
  let sum = 0;
  for (let i = 0; i < vertices.length; i += 1) {
    const a = vertices[i];
    const b = vertices[(i + 1) % vertices.length];
    sum += a.x * b.y - b.x * a.y;
  }
  return Math.abs(sum) * 0.5;
}

export function materialMass(body: StaticBody): number {
  return body.density * bodyArea(body);
}

export function rgbToHex(color: string): string {
  const match = /rgba?\((\d+),\s*(\d+),\s*(\d+)/.exec(color);
  if (!match) {
    return '#79a9bd';
  }
  return `#${[match[1], match[2], match[3]].map((part) => Number(part).toString(16).padStart(2, '0')).join('')}`;
}

export function hexToRgb(hex: string): { r: number; g: number; b: number } {
  const value = hex.replace('#', '');
  return {
    r: Number.parseInt(value.slice(0, 2), 16) || 0,
    g: Number.parseInt(value.slice(2, 4), 16) || 0,
    b: Number.parseInt(value.slice(4, 6), 16) || 0,
  };
}
