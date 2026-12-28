import fs from 'node:fs';
import path from 'node:path';
import { loadSceneText } from './sceneDocument';
import type { SceneSession } from './sceneSession';

interface NativeLike {
  captureScene: () => {
    bodies: Array<{ id: number; x: number; y: number; vx: number; vy: number; kind: number }>;
    simulation: { gravity: number; physicsHz: number };
  };
  setPaused: (paused: boolean) => void;
  getSnapshot: () => Buffer;
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export async function runSceneTest(session: SceneSession, native: NativeLike, userData: string): Promise<void> {
  const result: Record<string, unknown> = { ok: false };
  try {
    native.setPaused(false);
    await sleep(250);
    const before = native.captureScene();
    const moving = before.bodies.find((body) => body.kind === 0);
    if (!moving) {
      throw new Error('no dynamic body');
    }
    const savePath = path.join(userData, 'live-save.physcene');
    await session.saveManual(savePath, { x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    const saved = loadSceneText(fs.readFileSync(savePath, 'utf8'));
    if (!saved.ok) {
      throw new Error(saved.error);
    }
    await sleep(250);
    const opened = session.openFile(savePath);
    if (!opened.ok) {
      throw new Error(opened.error);
    }
    const after = native.captureScene();
    const restored = after.bodies.find((body) => body.id === moving.id);
    if (!restored) {
      throw new Error('restored body missing');
    }
    const savedBody = saved.document.bodies.find((body) => body.id === moving.id);
    if (!savedBody) {
      throw new Error('saved body missing');
    }
    if (Math.hypot(restored.x - savedBody.x, restored.y - savedBody.y) > 1e-3) {
      throw new Error('save during simulation did not restore coordinates');
    }
    if (Math.hypot(restored.vx - savedBody.vx, restored.vy - savedBody.vy) > 1e-3) {
      throw new Error('save during simulation did not restore velocities');
    }
    if (saved.document.camera.pixelsPerMeter !== 36 || saved.document.simulation.physicsHz !== before.simulation.physicsHz) {
      throw new Error('camera or simulation settings mismatch');
    }
    if (savedBody.showBorder !== true && savedBody.showBorder !== false) {
      throw new Error('saved body is missing border flag');
    }
    if (typeof savedBody.text !== 'string' || typeof savedBody.density !== 'number') {
      throw new Error('saved body is missing appearance or material');
    }

    const badPath = path.join(userData, 'broken.physcene');
    fs.writeFileSync(badPath, '{');
    const currentX = restored.x;
    const failed = session.openFile(badPath);
    if (failed.ok) {
      throw new Error('corrupt file loaded');
    }
    const unchanged = native.captureScene().bodies.find((body) => body.id === moving.id);
    if (!unchanged || Math.abs(unchanged.x - currentX) > 1e-4) {
      throw new Error('corrupt load mutated the scene');
    }

    result.ok = true;
    result.bodyCount = after.bodies.length;
    result.savedX = savedBody.x;
    result.restoredX = restored.x;
  } catch (error) {
    result.error = error instanceof Error ? error.message : String(error);
  }
  fs.writeFileSync(path.join(__dirname, '..', 'scene-test-result.json'), JSON.stringify(result, null, 2));
  if (!result.ok) {
    throw new Error(String(result.error ?? 'scene test failed'));
  }
}
