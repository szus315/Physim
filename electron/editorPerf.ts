import fs from 'node:fs';
import path from 'node:path';

interface NativeLike {
  newEmptyScene: () => void;
  setPaused: (paused: boolean) => void;
  spawnBody: (desc: Record<string, unknown>) => number;
  editorOp: (op: Record<string, unknown>) => { ok: boolean; createdIds: number[] };
  captureScene: () => {
    bodies: Array<{ id: number; figures?: Array<{ id: number }> }>;
  };
}

interface PerfSample {
  fps: number;
  frameMs: number;
  p95: number;
  p99: number;
  commandMs: number;
  ipcCalls: number;
  commandsSent: number;
  commandsExecuted: number;
  rebuilds: number;
  generationDelta: number;
  achievedHz: number;
  droppedStepsInterval: number;
  backlogSteps: number;
  getFrameMs: number;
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

function summarize(frames: number[], extra: Omit<PerfSample, 'fps' | 'frameMs' | 'p95' | 'p99'>): PerfSample {
  const frameMs = frames.length > 0 ? frames.reduce((sum, value) => sum + value, 0) / frames.length : 0;
  return {
    fps: frameMs > 0 ? 1000 / frameMs : 0,
    frameMs,
    p95: percentile(frames, 95),
    p99: percentile(frames, 99),
    ...extra,
  };
}

export async function runEditorPerf(
  native: NativeLike,
  execute: (script: string) => Promise<unknown>,
  outputDir: string,
): Promise<void> {
  const counts = [1, 100, 1000, 5000];
  const results: Array<{ bodies: number; figures?: number; shapes?: number; operation: string; sample: PerfSample }> = [];

  for (const count of counts) {
    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const ids: number[] = [];
    const cols = Math.ceil(Math.sqrt(count));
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
    await sleep(120);
    const target = ids[0];
    const operations = [
      {
        name: 'density',
        script: `for (let i = 0; i < 40; i += 1) await window.physim.setBodyMaterial(${target}, { density: 1 + i * 0.05 });`,
      },
      {
        name: 'mass',
        script: `for (let i = 0; i < 40; i += 1) await window.physim.setBodyMaterial(${target}, { density: 0.8 + i * 0.04 });`,
      },
      {
        name: 'friction-restitution',
        script: `for (let i = 0; i < 40; i += 1) await window.physim.setBodyMaterial(${target}, { friction: (i % 20) * 0.05, restitution: (i % 10) * 0.05 });`,
      },
      {
        name: 'color',
        script: `for (let i = 0; i < 40; i += 1) await window.physim.setBodyAppearance(${target}, { color: { r: 40 + i, g: 80, b: 120 } });`,
      },
      {
        name: 'text',
        script: `for (let i = 0; i < 24; i += 1) await window.physim.setBodyAppearance(${target}, { text: 't' + i });`,
      },
      {
        name: 'move-rotate',
        script: `await window.physim.setPaused(true); for (let i = 0; i < 40; i += 1) await window.physim.setBodyTransform(${target}, 0.05 * i, 1.2 + 0.02 * i, 0.03 * i);`,
      },
      {
        name: 'drag',
        script: `await window.physim.setPaused(false); await sleep(30); await window.physim.pointerDown(-8, 1); for (let i = 0; i < 40; i += 1) { await window.physim.pointerMove(-8 + i * 0.05, 1 + i * 0.02); await sleep(4); } await window.physim.pointerUp(); await window.physim.setPaused(true);`,
      },
    ];

    for (const operation of operations) {
      const raw = (await execute(`
        (async () => {
          const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
          const frames = [];
          let active = true;
          const loop = (stamp) => {
            frames.push(stamp);
            if (active) requestAnimationFrame(loop);
          };
          requestAnimationFrame(loop);
          await sleep(120);
          const statsBefore = window.physimDebug?.rendererStats?.() ?? { rebuildCount: 0 };
          const genBefore = await window.physim.getStaticGeneration();
          const commandsBefore = await window.physim.getCommandStats();
          const started = performance.now();
          ${operation.script}
          const commandMs = performance.now() - started;
          await sleep(180);
          active = false;
          await sleep(20);
          const dts = [];
          for (let i = 1; i < frames.length; i += 1) dts.push(frames[i] - frames[i - 1]);
          const statsAfter = window.physimDebug?.rendererStats?.() ?? { rebuildCount: 0 };
          const genAfter = await window.physim.getStaticGeneration();
          const commandsAfter = await window.physim.getCommandStats();
          const snap = await window.physim.getSnapshot();
          const bytes = snap instanceof Uint8Array ? snap : new Uint8Array(snap);
          const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
          return {
            frames: dts,
            commandMs,
            ipcCalls: commandsAfter.frameCopies - commandsBefore.frameCopies,
            commandsSent: commandsAfter.enqueued - commandsBefore.enqueued,
            commandsExecuted: commandsAfter.executed - commandsBefore.executed,
            rebuilds: statsAfter.rebuildCount - statsBefore.rebuildCount,
            generationDelta: genAfter - genBefore,
            achievedHz: view.getFloat32(44, true),
            droppedStepsInterval: view.getUint32(124, true),
            backlogSteps: view.getUint32(128, true),
            getFrameMs: commandsAfter.frameCopyMs - commandsBefore.frameCopyMs,
          };
        })()
      `)) as {
        frames: number[];
        commandMs: number;
        ipcCalls: number;
        commandsSent: number;
        commandsExecuted: number;
        rebuilds: number;
        generationDelta: number;
        achievedHz: number;
        droppedStepsInterval: number;
        backlogSteps: number;
        getFrameMs: number;
      };

      results.push({
        bodies: count,
        figures: count,
        shapes: count,
        operation: operation.name,
        sample: summarize(raw.frames, {
          commandMs: raw.commandMs,
          ipcCalls: raw.ipcCalls,
          commandsSent: raw.commandsSent,
          commandsExecuted: raw.commandsExecuted,
          rebuilds: raw.rebuilds,
          generationDelta: raw.generationDelta,
          achievedHz: raw.achievedHz,
          droppedStepsInterval: raw.droppedStepsInterval,
          backlogSteps: raw.backlogSteps,
          getFrameMs: raw.getFrameMs,
        }),
      });
    }
  }

  native.newEmptyScene();
  native.setPaused(true);
  await sleep(40);
  const compoundIds: number[] = [];
  const compoundCount = 300;
  for (let i = 0; i < compoundCount; i += 1) {
    const left = native.spawnBody({
      shape: 1,
      kind: 0,
      x: (i % 20) * 0.9 - 8,
      y: Math.floor(i / 20) * 0.9 + 1,
      halfWidth: 0.22,
      halfHeight: 0.16,
    });
    const right = native.spawnBody({
      shape: 0,
      kind: 0,
      x: (i % 20) * 0.9 - 7.55,
      y: Math.floor(i / 20) * 0.9 + 1,
      radius: 0.16,
    });
    if (left <= 0 || right <= 0) {
      throw new Error(`compound spawn failed at ${i}`);
    }
    const merged = native.editorOp({ kind: 'merge', bodyIds: [left, right], primaryId: left });
    if (!merged.ok) {
      throw new Error(`compound merge failed at ${i}`);
    }
    compoundIds.push(left);
  }
  await sleep(120);
  const captured = native.captureScene();
  const figureCount = captured.bodies.reduce((sum, body) => sum + (body.figures?.length ?? 1), 0);
  const shapeCount = figureCount;
  const compoundTarget = captured.bodies.find((body) => body.id === compoundIds[0]);
  const compoundFigure = compoundTarget?.figures?.[1]?.id ?? compoundTarget?.figures?.[0]?.id ?? 0;
  if (compoundIds.length !== compoundCount || figureCount !== compoundCount * 2 || compoundFigure <= 0) {
    throw new Error('compound editor perf scene is incomplete');
  }
  const compoundOperations = [
    {
      name: 'compound-density',
      script: `for (let i = 0; i < 40; i += 1) await window.physim.editorOp({ kind: 'material', figureIds: [${compoundFigure}], material: { density: 1 + i * 0.05 } });`,
    },
    {
      name: 'compound-move-rotate',
      script: `await window.physim.setPaused(true); for (let i = 0; i < 40; i += 1) await window.physim.setBodyTransform(${compoundIds[0]}, 0.05 * i, 1.2 + 0.02 * i, 0.03 * i);`,
    },
  ];
  for (const operation of compoundOperations) {
    const raw = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const frames = [];
        let active = true;
        const loop = (stamp) => {
          frames.push(stamp);
          if (active) requestAnimationFrame(loop);
        };
        requestAnimationFrame(loop);
        await sleep(120);
        const statsBefore = window.physimDebug?.rendererStats?.() ?? { rebuildCount: 0 };
        const genBefore = await window.physim.getStaticGeneration();
        const commandsBefore = await window.physim.getCommandStats();
        const started = performance.now();
        ${operation.script}
        const commandMs = performance.now() - started;
        await sleep(180);
        active = false;
        await sleep(20);
        const dts = [];
        for (let i = 1; i < frames.length; i += 1) dts.push(frames[i] - frames[i - 1]);
        const statsAfter = window.physimDebug?.rendererStats?.() ?? { rebuildCount: 0 };
        const genAfter = await window.physim.getStaticGeneration();
        const commandsAfter = await window.physim.getCommandStats();
        const snap = await window.physim.getSnapshot();
        const bytes = snap instanceof Uint8Array ? snap : new Uint8Array(snap);
        const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
        return {
          frames: dts,
          commandMs,
          ipcCalls: commandsAfter.frameCopies - commandsBefore.frameCopies,
          commandsSent: commandsAfter.enqueued - commandsBefore.enqueued,
          commandsExecuted: commandsAfter.executed - commandsBefore.executed,
          rebuilds: statsAfter.rebuildCount - statsBefore.rebuildCount,
          generationDelta: genAfter - genBefore,
          achievedHz: view.getFloat32(44, true),
          droppedStepsInterval: view.getUint32(124, true),
          backlogSteps: view.getUint32(128, true),
          getFrameMs: commandsAfter.frameCopyMs - commandsBefore.frameCopyMs,
        };
      })()
    `)) as {
      frames: number[];
      commandMs: number;
      ipcCalls: number;
      commandsSent: number;
      commandsExecuted: number;
      rebuilds: number;
      generationDelta: number;
      achievedHz: number;
      droppedStepsInterval: number;
      backlogSteps: number;
      getFrameMs: number;
    };
    results.push({
      bodies: compoundCount,
      figures: figureCount,
      shapes: shapeCount,
      operation: operation.name,
      sample: summarize(raw.frames, {
        commandMs: raw.commandMs,
        ipcCalls: raw.ipcCalls,
        commandsSent: raw.commandsSent,
        commandsExecuted: raw.commandsExecuted,
        rebuilds: raw.rebuilds,
        generationDelta: raw.generationDelta,
        achievedHz: raw.achievedHz,
        droppedStepsInterval: raw.droppedStepsInterval,
        backlogSteps: raw.backlogSteps,
        getFrameMs: raw.getFrameMs,
      }),
    });
  }

  fs.mkdirSync(outputDir, { recursive: true });
  fs.writeFileSync(path.join(outputDir, 'summary.json'), JSON.stringify({ ok: true, results }, null, 2));
}
