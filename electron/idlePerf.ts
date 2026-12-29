import fs from 'node:fs';
import path from 'node:path';
import { app } from 'electron';

interface NativeLike {
  newEmptyScene: () => void;
  setPaused: (paused: boolean) => void;
  spawnBody: (desc: Record<string, unknown>) => number;
  getSnapshot: () => Buffer;
  getCommandStats: () => { frameCopies: number; frameCopyMs: number };
  setBodyMaterial: (id: number, patch: { density?: number }) => boolean;
}

interface IdleSample {
  fps: number;
  frameMs: number;
  p95: number;
  p99: number;
  snapshotHz: number;
  frameCopies: number;
  getFrameMs: number;
  achievedHz: number;
  droppedStepsInterval: number;
  backlogSteps: number;
  cpuPercent: number;
  gpuCpuPercent: number;
  rendererCpuPercent: number;
  rafSamples: number;
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function percentile(values: number[], p: number): number {
  if (values.length === 0) {
    return 0;
  }
  const sorted = [...values].sort((a, b) => a - b);
  const index = Math.min(sorted.length - 1, Math.max(0, Math.ceil((p / 100) * sorted.length) - 1));
  return sorted[index];
}

function processCpu(type: string): number {
  return app
    .getAppMetrics()
    .filter((item) => item.type === type)
    .reduce((sum, item) => sum + item.cpu.percentCPUUsage, 0);
}

function snapshotView(native: NativeLike): DataView {
  const bytes = native.getSnapshot();
  return new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
}

async function spawnGrid(native: NativeLike, count: number): Promise<number[]> {
  native.newEmptyScene();
  native.setPaused(true);
  await sleep(40);
  const ids: number[] = [];
  const cols = Math.ceil(Math.sqrt(Math.max(1, count)));
  for (let i = 0; i < count; i += 1) {
    const id = native.spawnBody({
      shape: 1,
      kind: 0,
      x: (i % cols) * 0.7 - 8,
      y: Math.floor(i / cols) * 0.7 + 1,
      halfWidth: 0.28,
      halfHeight: 0.22,
    });
    if (id <= 0) {
      throw new Error(`spawn failed at ${i} of ${count}`);
    }
    ids.push(id);
  }
  await sleep(240);
  return ids;
}

export async function runIdlePerf(
  native: NativeLike,
  execute: (script: string) => Promise<unknown>,
  outputDir: string,
): Promise<void> {
  const scenarios: Array<{ name: string; bodies: number; paused: boolean; edit: boolean }> = [
    { name: 'empty-paused', bodies: 0, paused: true, edit: false },
    { name: 'large-paused', bodies: 5000, paused: true, edit: false },
    { name: 'active-sim', bodies: 1000, paused: false, edit: false },
    { name: 'editing', bodies: 100, paused: true, edit: true },
  ];
  const results: Array<{ scenario: string; bodies: number; sample: IdleSample }> = [];

  for (const scenario of scenarios) {
    const ids = await spawnGrid(native, scenario.bodies);
    native.setPaused(scenario.paused);
    await sleep(500);
    const target = ids[0] ?? 0;
    const framesPromise = execute(`
      (async () => {
        const frames = [];
        let active = true;
        const loop = (stamp) => {
          frames.push(stamp);
          if (active) requestAnimationFrame(loop);
        };
        requestAnimationFrame(loop);
        await new Promise((resolve) => setTimeout(resolve, 1600));
        active = false;
        await new Promise((resolve) => setTimeout(resolve, 20));
        const dts = [];
        for (let i = 1; i < frames.length; i += 1) dts.push(frames[i] - frames[i - 1]);
        return dts;
      })()
    `) as Promise<number[]>;

    await sleep(200);
    const cpuBefore = process.cpuUsage();
    const gpuBefore = processCpu('GPU');
    const rendererBefore = processCpu('Tab');
    const statsBefore = native.getCommandStats();
    const before = snapshotView(native);
    const sequenceBefore = Number(before.getBigUint64(8, true));
    const started = Date.now();
    if (scenario.edit) {
      for (let i = 0; i < 40; i += 1) {
        native.setBodyMaterial(target, { density: 1 + i * 0.05 });
        await sleep(20);
      }
      const remain = 1600 - (Date.now() - started);
      if (remain > 0) {
        await sleep(remain);
      }
    } else {
      await sleep(1600);
    }
    const elapsed = Date.now() - started;
    const after = snapshotView(native);
    const statsAfter = native.getCommandStats();
    const cpu = process.cpuUsage(cpuBefore);
    const frames = await framesPromise;
    const frameMs = frames.length > 0 ? frames.reduce((sum, value) => sum + value, 0) / frames.length : 0;
    results.push({
      scenario: scenario.name,
      bodies: scenario.bodies,
      sample: {
        fps: frameMs > 0 ? 1000 / frameMs : 0,
        frameMs,
        p95: percentile(frames, 95),
        p99: percentile(frames, 99),
        snapshotHz: elapsed > 0 ? ((Number(after.getBigUint64(8, true)) - sequenceBefore) * 1000) / elapsed : 0,
        frameCopies: statsAfter.frameCopies - statsBefore.frameCopies,
        getFrameMs: statsAfter.frameCopyMs - statsBefore.frameCopyMs,
        achievedHz: after.getFloat32(44, true),
        droppedStepsInterval: after.getUint32(124, true),
        backlogSteps: after.getUint32(128, true),
        cpuPercent: ((cpu.user + cpu.system) / 1000 / elapsed) * 100,
        gpuCpuPercent: (gpuBefore + processCpu('GPU')) / 2,
        rendererCpuPercent: (rendererBefore + processCpu('Tab')) / 2,
        rafSamples: frames.length,
      },
    });
  }

  fs.mkdirSync(outputDir, { recursive: true });
  fs.writeFileSync(path.join(outputDir, 'summary.json'), JSON.stringify({ ok: true, results }, null, 2));
}
