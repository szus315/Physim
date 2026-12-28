export class Camera {
  x = 0;
  y = 6.4;
  pixelsPerMeter = 42;

  worldToScreen(wx: number, wy: number, width: number, height: number): { x: number; y: number } {
    return {
      x: (wx - this.x) * this.pixelsPerMeter + width * 0.5,
      y: height * 0.5 - (wy - this.y) * this.pixelsPerMeter,
    };
  }

  screenToWorld(sx: number, sy: number, width: number, height: number): { x: number; y: number } {
    return {
      x: (sx - width * 0.5) / this.pixelsPerMeter + this.x,
      y: (height * 0.5 - sy) / this.pixelsPerMeter + this.y,
    };
  }

  panPixels(dx: number, dy: number): void {
    this.x -= dx / this.pixelsPerMeter;
    this.y += dy / this.pixelsPerMeter;
  }

  zoomAt(screenX: number, screenY: number, width: number, height: number, factor: number): void {
    const before = this.screenToWorld(screenX, screenY, width, height);
    this.pixelsPerMeter = Math.min(220, Math.max(8, this.pixelsPerMeter * factor));
    const after = this.screenToWorld(screenX, screenY, width, height);
    this.x += before.x - after.x;
    this.y += before.y - after.y;
  }

  fitBounds(minX: number, minY: number, maxX: number, maxY: number, width: number, height: number): void {
    const pad = 1.2;
    const worldW = Math.max(1, maxX - minX + pad * 2);
    const worldH = Math.max(1, maxY - minY + pad * 2);
    this.x = (minX + maxX) * 0.5;
    this.y = (minY + maxY) * 0.5;
    this.pixelsPerMeter = Math.min(width / worldW, height / worldH);
  }
}
