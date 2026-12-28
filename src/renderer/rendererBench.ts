import { Camera } from './camera';
import { createSceneRenderer, resolveRendererKind } from './render/createRenderer';
import { createPreparedScene, snapshotAt } from './render/preparedScene';
import type { RendererKind } from './render/types';

interface SampleStats {
  median: number;
  p95: number;
  mean: number;
}

interface CaseResult {
  renderer: RendererKind;
  bodies: number;
  repeats: number;
  frames: number;
  fps: SampleStats;
  cpuFrameMs: SampleStats;
  transformMs: SampleStats;
  drawCalls: number | null;
  jsHeapBytes: number | null;
  vsyncCapped: boolean;
}

interface BenchReport {
  monitorRefreshHz: number;
  devicePixelRatio: number;
  viewport: { width: number; height: number };
  results: CaseResult[];
}

declare global {
  interface Window {
    __PHYSIM_RENDER_BENCH__?: {
      done: boolean;
      error?: string;
      progress?: string;
      report?: BenchReport;
    };
  }
}

const BODY_COUNTS = [600, 2500, 5000, 10000, 50000];
const RENDERERS: RendererKind[] = ['canvas2d', 'pixi-webgl'];

function percentile(values: number[], p: number): number {
  const sorted = [...values].sort((a, b) => a - b);
  if (sorted.length === 0) {
    return 0;
  }
  const idx = p * (sorted.length - 1);
  const lo = Math.floor(idx);
  const hi = Math.min(sorted.length - 1, lo + 1);
  const t = idx - lo;
  return sorted[lo] * (1 - t) + sorted[hi] * t;
}

function stats(values: number[]): SampleStats {
  const mean = values.reduce((sum, value) => sum + value, 0) / Math.max(1, values.length);
  return { median: percentile(values, 0.5), p95: percentile(values, 0.95), mean };
}

function nextFrame(): Promise<number> {
  return new Promise((resolve) => {
    requestAnimationFrame((stamp) => resolve(stamp));
  });
}

async function measureRefreshHz(): Promise<number> {
  const stamps: number[] = [];
  let last = await nextFrame();
  for (let i = 0; i < 45; i += 1) {
    const now = await nextFrame();
    stamps.push(now - last);
    last = now;
  }
  const median = percentile(stamps.slice(5), 0.5);
  return median > 0 ? 1000 / median : 60;
}

function heapBytes(): number | null {
  const memory = (performance as Performance & { memory?: { usedJSHeapSize: number } }).memory;
  return memory ? memory.usedJSHeapSize : null;
}

async function runCase(kind: RendererKind, bodies: number, refreshHz: number): Promise<CaseResult> {
  const host = document.getElementById('host');
  if (!host) {
    throw new Error('host is missing');
  }
  const renderer = createSceneRenderer(kind);
  await renderer.mount(host);
  renderer.resize();
  const camera = new Camera();
  const scene = createPreparedScene(bodies);
  camera.fitBounds(scene.bounds.minX, scene.bounds.minY, scene.bounds.maxX, scene.bounds.maxY, renderer.size.width, renderer.size.height);

  const warmup = bodies >= 10000 ? 20 : 40;
  const frames = bodies >= 10000 ? 60 : 90;
  const repeats = 3;
  const fpsValues: number[] = [];
  const cpuValues: number[] = [];
  const transformValues: number[] = [];
  let drawCalls: number | null = null;
  let heap: number | null = null;

  for (let repeat = 0; repeat < repeats; repeat += 1) {
    for (let frame = 0; frame < warmup; frame += 1) {
      renderer.draw(camera, scene.staticBodies, snapshotAt(scene, frame, 1 / 60));
      await nextFrame();
    }
    const cpu: number[] = [];
    const transform: number[] = [];
    const start = performance.now();
    for (let frame = 0; frame < frames; frame += 1) {
      const snapshot = snapshotAt(scene, warmup + frame, 1 / 60);
      const t0 = performance.now();
      renderer.draw(camera, scene.staticBodies, snapshot);
      const t1 = performance.now();
      cpu.push(t1 - t0);
      transform.push(renderer.frameStats().transformMs);
      drawCalls = renderer.frameStats().drawCalls;
      await nextFrame();
    }
    const elapsed = performance.now() - start;
    fpsValues.push((frames * 1000) / elapsed);
    cpuValues.push(...cpu);
    transformValues.push(...transform);
    heap = heapBytes();
  }

  renderer.destroy();
  host.replaceChildren();
  const fps = stats(fpsValues);
  return {
    renderer: kind,
    bodies,
    repeats,
    frames,
    fps,
    cpuFrameMs: stats(cpuValues),
    transformMs: stats(transformValues),
    drawCalls,
    jsHeapBytes: heap,
    vsyncCapped: fps.median >= refreshHz * 0.92,
  };
}

async function main(): Promise<void> {
  window.__PHYSIM_RENDER_BENCH__ = { done: false };
  try {
    const refreshHz = await measureRefreshHz();
    const host = document.getElementById('host');
    const results: CaseResult[] = [];
    const requested = new URLSearchParams(window.location.search).get('renderer');
    const counts = new URLSearchParams(window.location.search).get('bodies');
    const bodyCounts = counts ? counts.split(',').map((value) => Number(value)).filter((value) => value > 0) : BODY_COUNTS;
    const renderers = requested ? [resolveRendererKind(requested)] : RENDERERS;
    for (const bodies of bodyCounts) {
      for (const kind of renderers) {
        window.__PHYSIM_RENDER_BENCH__ = { done: false, progress: `${kind}:${bodies}` };
        results.push(await runCase(kind, bodies, refreshHz));
      }
    }
    window.__PHYSIM_RENDER_BENCH__ = {
      done: true,
      report: {
        monitorRefreshHz: refreshHz,
        devicePixelRatio: window.devicePixelRatio || 1,
        viewport: { width: host?.clientWidth ?? 0, height: host?.clientHeight ?? 0 },
        results,
      },
    };
  } catch (error) {
    window.__PHYSIM_RENDER_BENCH__ = {
      done: true,
      error: error instanceof Error ? error.message : String(error),
    };
  }
}

void main();
