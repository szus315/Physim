import fs from 'node:fs';
import path from 'node:path';
import { loadSceneText } from './sceneDocument';
import type { SceneSession } from './sceneSession';

interface NativeLike {
  newEmptyScene: () => void;
  setPaused: (paused: boolean) => void;
  spawnBody: (desc: Record<string, unknown>) => number;
  setBodyMaterial: (id: number, patch: { density?: number; friction?: number; restitution?: number }) => boolean;
  setBodyAppearance: (
    id: number,
    patch: { color?: { r: number; g: number; b: number }; showBorder?: boolean; text?: string },
  ) => boolean;
  setBodyKind: (id: number, kind: number) => boolean;
  captureScene: () => {
    bodies: Array<{
      id: number;
      density: number;
      friction: number;
      restitution: number;
      kind: number;
      showBorder?: boolean;
      text?: string;
      color: { r: number; g: number; b: number };
    }>;
  };
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export async function runSessionIntegrityTest(
  mode: string,
  session: SceneSession,
  native: NativeLike,
  userData: string,
  execute: (script: string) => Promise<unknown>,
): Promise<boolean> {
  const markerPath = path.join(userData, 'session-integrity.json');
  if (mode === 'restore') {
    const marker = JSON.parse(fs.readFileSync(markerPath, 'utf8')) as {
      ids: number[];
      density: number;
    };
    const capture = native.captureScene();
    if (capture.bodies.length !== marker.ids.length) {
      throw new Error(`restore body count ${capture.bodies.length}`);
    }
    for (const id of marker.ids) {
      const body = capture.bodies.find((item) => item.id === id);
      if (!body) {
        throw new Error(`restore missing body ${id}`);
      }
    }
    const circle = capture.bodies.find((item) => item.id === marker.ids[0]);
    if (!circle || Math.abs(circle.density - marker.density) > 1e-4) {
      throw new Error('restore density mismatch');
    }
    const saved = loadSceneText(fs.readFileSync(session.autosavePath(), 'utf8'));
    if (!saved.ok) {
      throw new Error(saved.error);
    }
    const restoredCamera = session.currentState().camera;
    if (Math.abs(saved.document.camera.pixelsPerMeter - restoredCamera.pixelsPerMeter) > 0.2) {
      throw new Error('restore camera mismatch');
    }
    if (saved.document.bodies.length !== marker.ids.length) {
      throw new Error('autosave body count mismatch');
    }
    return false;
  }

  native.newEmptyScene();
  native.setPaused(true);
  await sleep(80);
  const circleId = native.spawnBody({ shape: 0, kind: 0, x: 0.2, y: 2.2, radius: 0.35 });
  const boxId = native.spawnBody({ shape: 1, kind: 0, x: -1.1, y: 1.6, halfWidth: 0.4, halfHeight: 0.25 });
  if (circleId <= 0 || boxId <= 0) {
    throw new Error('session integrity spawn failed');
  }
  if (!native.setBodyMaterial(circleId, { density: 2.4, friction: 0.33, restitution: 0.12 })) {
    throw new Error('session integrity material failed');
  }
  if (!native.setBodyAppearance(boxId, { color: { r: 12, g: 34, b: 56 }, showBorder: false, text: 'bin' })) {
    throw new Error('session integrity appearance failed');
  }
  if (!native.setBodyKind(boxId, 1)) {
    throw new Error('session integrity kind failed');
  }

  const camera = (await execute(`
    (() => {
      const canvas = document.querySelector('canvas');
      if (!(canvas instanceof HTMLCanvasElement)) return null;
      canvas.dispatchEvent(new WheelEvent('wheel', { bubbles: true, deltaY: -120, clientX: 400, clientY: 300 }));
      return true;
    })()
  `)) as boolean | null;
  if (!camera) {
    throw new Error('session integrity camera zoom failed');
  }
  await sleep(80);
  const liveCamera = (await execute(`
    (() => {
      const canvas = document.querySelector('canvas');
      return canvas ? true : false;
    })()
  `)) as boolean;
  if (!liveCamera) {
    throw new Error('canvas missing before quit');
  }

  const capture = native.captureScene();
  fs.writeFileSync(
    markerPath,
    JSON.stringify({
      ids: capture.bodies.map((body) => body.id),
      density: 2.4,
    }),
  );
  return true;
}
