import { screenToWorld, worldToScreen, type CameraPose } from './coords';

const kMaxZoomIn = 2560;
const kViewMargin = 0.15;

export class Camera implements CameraPose {
  x = 0;
  y = 6.4;
  pixelsPerMeter = 42;
  private minX = -16;
  private minY = -2;
  private maxX = 16;
  private maxY = 16;
  private viewportWidth = 1;
  private viewportHeight = 1;

  worldToScreen(wx: number, wy: number, width: number, height: number): { x: number; y: number } {
    return worldToScreen(wx, wy, this, width, height);
  }

  screenToWorld(sx: number, sy: number, width: number, height: number): { x: number; y: number } {
    return screenToWorld(sx, sy, this, width, height);
  }

  setWorldBounds(minX: number, minY: number, maxX: number, maxY: number): void {
    if (!(minX < maxX) || !(minY < maxY)) {
      return;
    }
    this.minX = minX;
    this.minY = minY;
    this.maxX = maxX;
    this.maxY = maxY;
    this.constrain();
  }

  setViewport(width: number, height: number): void {
    this.viewportWidth = Math.max(1, width);
    this.viewportHeight = Math.max(1, height);
    this.constrain();
  }

  panPixels(dx: number, dy: number): void {
    this.x -= dx / this.pixelsPerMeter;
    this.y += dy / this.pixelsPerMeter;
    this.constrain();
  }

  zoomAt(screenX: number, screenY: number, width: number, height: number, factor: number): void {
    this.viewportWidth = Math.max(1, width);
    this.viewportHeight = Math.max(1, height);
    const before = this.screenToWorld(screenX, screenY, width, height);
    const minPpm = this.minPixelsPerMeter();
    const maxPpm = Math.max(kMaxZoomIn, minPpm);
    this.pixelsPerMeter = Math.min(maxPpm, Math.max(minPpm, this.pixelsPerMeter * factor));
    const after = this.screenToWorld(screenX, screenY, width, height);
    this.x += before.x - after.x;
    this.y += before.y - after.y;
    this.constrain();
  }

  fitBounds(minX: number, minY: number, maxX: number, maxY: number, width: number, height: number): void {
    this.minX = minX;
    this.minY = minY;
    this.maxX = maxX;
    this.maxY = maxY;
    this.viewportWidth = Math.max(1, width);
    this.viewportHeight = Math.max(1, height);
    this.x = (minX + maxX) * 0.5;
    this.y = (minY + maxY) * 0.5;
    this.pixelsPerMeter = this.minPixelsPerMeter();
    this.constrain();
  }

  focusExtents(minX: number, minY: number, maxX: number, maxY: number, width: number, height: number): void {
    this.viewportWidth = Math.max(1, width);
    this.viewportHeight = Math.max(1, height);
    let left = minX;
    let right = maxX;
    let bottom = minY;
    let top = maxY;
    const minSpan = 2;
    if (!(right > left)) {
      left -= minSpan * 0.5;
      right += minSpan * 0.5;
    }
    if (!(top > bottom)) {
      bottom -= minSpan * 0.5;
      top += minSpan * 0.5;
    }
    if (right - left < minSpan) {
      const pad = (minSpan - (right - left)) * 0.5;
      left -= pad;
      right += pad;
    }
    if (top - bottom < minSpan) {
      const pad = (minSpan - (top - bottom)) * 0.5;
      bottom -= pad;
      top += pad;
    }
    const margin = 0.12;
    const ppmX = (this.viewportWidth * (1 - 2 * margin)) / Math.max(1e-6, right - left);
    const ppmY = (this.viewportHeight * (1 - 2 * margin)) / Math.max(1e-6, top - bottom);
    this.x = (left + right) * 0.5;
    this.y = (bottom + top) * 0.5;
    this.pixelsPerMeter = Math.min(ppmX, ppmY);
    this.constrain();
  }

  constrain(): void {
    const minPpm = this.minPixelsPerMeter();
    const maxPpm = Math.max(kMaxZoomIn, minPpm);
    this.pixelsPerMeter = Math.min(maxPpm, Math.max(minPpm, this.pixelsPerMeter));
    const viewportWorldWidth = this.viewportWidth / this.pixelsPerMeter;
    const viewportWorldHeight = this.viewportHeight / this.pixelsPerMeter;
    const marginX = viewportWorldWidth * kViewMargin;
    const marginY = viewportWorldHeight * kViewMargin;
    const minCameraX = this.minX + viewportWorldWidth * 0.5 - marginX;
    const maxCameraX = this.maxX - viewportWorldWidth * 0.5 + marginX;
    const minCameraY = this.minY + viewportWorldHeight * 0.5 - marginY;
    const maxCameraY = this.maxY - viewportWorldHeight * 0.5 + marginY;
    this.x = minCameraX > maxCameraX ? (this.minX + this.maxX) * 0.5 : Math.min(maxCameraX, Math.max(minCameraX, this.x));
    this.y = minCameraY > maxCameraY ? (this.minY + this.maxY) * 0.5 : Math.min(maxCameraY, Math.max(minCameraY, this.y));
  }

  minPixelsPerMeter(): number {
    const worldW = Math.max(1e-6, this.maxX - this.minX);
    const worldH = Math.max(1e-6, this.maxY - this.minY);
    return Math.min((this.viewportWidth * (1 - 2 * kViewMargin)) / worldW, (this.viewportHeight * (1 - 2 * kViewMargin)) / worldH);
  }
}
