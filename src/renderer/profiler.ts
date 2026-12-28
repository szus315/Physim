export class PerformanceProfiler {
  frames = 0;
  fps = 0;
  frameMs = 0;
  private lastFpsStamp = performance.now();
  private lastFrame = performance.now();

  beginFrame(): void {
    const now = performance.now();
    this.frameMs = now - this.lastFrame;
    this.lastFrame = now;
    this.frames += 1;
    if (now - this.lastFpsStamp >= 400) {
      this.fps = (this.frames * 1000) / (now - this.lastFpsStamp);
      this.frames = 0;
      this.lastFpsStamp = now;
    }
  }
}
