import fs from 'node:fs';
import path from 'node:path';
import { captureFromDocument, loadSceneText, serializeScene, type NativeSceneCapture, type SceneDocument } from './sceneDocument';
import type { SceneSession } from './sceneSession';

interface NativeLike {
  captureScene: () => {
    bodies: Array<{
      id: number;
      x: number;
      y: number;
      vx: number;
      vy: number;
      kind: number;
      density: number;
      friction: number;
      restitution: number;
      showBorder?: boolean;
      text?: string;
      color: { r: number; g: number; b: number };
    }>;
    simulation: { gravity: number; physicsHz: number };
  };
  loadScene: (capture: NativeSceneCapture) => boolean;
  setPaused: (paused: boolean) => void;
  setBodyMaterial: (id: number, density: number, friction: number, restitution: number) => boolean;
  setBodyAppearance: (id: number, color: { r: number; g: number; b: number }, showBorder: boolean, text: string) => boolean;
  setBodyKind: (id: number, kind: number) => boolean;
  getSnapshot: () => Buffer;
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function cloneDocument(document: SceneDocument): SceneDocument {
  return JSON.parse(serializeScene(document)) as SceneDocument;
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
    const opened = await session.openFile(savePath);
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
    const failed = await session.openFile(badPath);
    if (failed.ok) {
      throw new Error('corrupt file loaded');
    }
    const unchanged = native.captureScene().bodies.find((body) => body.id === moving.id);
    if (!unchanged || Math.abs(unchanged.x - currentX) > 1e-4) {
      throw new Error('corrupt load mutated the scene');
    }

    native.setPaused(true);
    await sleep(40);
    const beforeProps = native.captureScene();
    const target = beforeProps.bodies.find((body) => body.id === moving.id);
    if (!target) {
      throw new Error('paused body missing');
    }
    await session.autosave({ x: 1.25, y: 2.5, pixelsPerMeter: 36 }, true);
    if (!native.setBodyMaterial(target.id, 3.1, 0.77, 0.22)) {
      throw new Error('paused material edit failed');
    }
    const densitySave = await session.autosave({ x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    if (!densitySave.wrote) {
      throw new Error('paused density change was not autosaved');
    }
    const densityDoc = loadSceneText(fs.readFileSync(session.autosavePath(), 'utf8'));
    const densityBody = densityDoc.ok ? densityDoc.document.bodies.find((body) => body.id === target.id) : null;
    if (!densityBody || Math.abs(densityBody.density - 3.1) > 1e-4) {
      throw new Error('autosave missing paused density');
    }

    if (!native.setBodyMaterial(target.id, 3.1, 0.18, 0.41)) {
      throw new Error('friction/restitution edit failed');
    }
    if (!native.setBodyAppearance(target.id, { r: 9, g: 8, b: 7 }, false, 'mark')) {
      throw new Error('appearance edit failed');
    }
    if (!native.setBodyKind(target.id, 1)) {
      throw new Error('kind edit failed');
    }
    const propsSave = await session.autosave({ x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    if (!propsSave.wrote) {
      throw new Error('property-only edits were not autosaved');
    }
    const propsDoc = loadSceneText(fs.readFileSync(session.autosavePath(), 'utf8'));
    const propsBody = propsDoc.ok ? propsDoc.document.bodies.find((body) => body.id === target.id) : null;
    if (
      !propsBody ||
      Math.abs(propsBody.friction - 0.18) > 1e-4 ||
      Math.abs(propsBody.restitution - 0.41) > 1e-4 ||
      propsBody.showBorder !== false ||
      propsBody.text !== 'mark' ||
      propsBody.kind !== 'static' ||
      propsBody.color.r !== 9
    ) {
      throw new Error('autosave missing property edits');
    }
    const unchangedSave = await session.autosave({ x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    if (unchangedSave.wrote) {
      throw new Error('unchanged scene was autosaved again');
    }

    const beforeManual = fs.readFileSync(session.autosavePath(), 'utf8');
    await session.saveManual(path.join(userData, 'manual-after-auto.physcene'), { x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    if (!native.setBodyMaterial(target.id, 1.7, 0.18, 0.41)) {
      throw new Error('post-manual density edit failed');
    }
    const afterManual = await session.autosave({ x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    if (!afterManual.wrote) {
      throw new Error('manual save blocked later autosave');
    }
    const afterManualDoc = loadSceneText(fs.readFileSync(session.autosavePath(), 'utf8'));
    const afterManualBody = afterManualDoc.ok ? afterManualDoc.document.bodies.find((body) => body.id === target.id) : null;
    if (!afterManualBody || Math.abs(afterManualBody.density - 1.7) > 1e-4) {
      throw new Error('autosave after manual save missed density');
    }
    if (beforeManual === fs.readFileSync(session.autosavePath(), 'utf8')) {
      throw new Error('autosave file was not updated after manual save');
    }

    const liveBeforeInvalid = native.captureScene();
    const invalidDoc = cloneDocument(saved.document);
    const invalidBody = invalidDoc.bodies[0];
    if (!invalidBody) {
      throw new Error('saved document has no bodies');
    }

    const rejectLoad = async (mutate: (document: SceneDocument) => void, label: string): Promise<void> => {
      const document = cloneDocument(saved.document);
      mutate(document);
      const filePath = path.join(userData, `${label}.physcene`);
      fs.writeFileSync(filePath, serializeScene(document));
      const stateBefore = session.currentState();
      const rejected = await session.openFile(filePath);
      if (rejected.ok) {
        throw new Error(`${label} loaded`);
      }
      const now = native.captureScene();
      if (now.bodies.length !== liveBeforeInvalid.bodies.length) {
        throw new Error(`${label} changed body count`);
      }
      const same = now.bodies.find((body) => body.id === liveBeforeInvalid.bodies[0]?.id);
      const prev = liveBeforeInvalid.bodies[0];
      if (!same || !prev || Math.abs(same.x - prev.x) > 1e-4 || Math.abs(same.density - prev.density) > 1e-4) {
        throw new Error(`${label} mutated live bodies`);
      }
      const stateAfter = session.currentState();
      if (stateAfter.sceneId !== stateBefore.sceneId || stateAfter.filePath !== stateBefore.filePath) {
        throw new Error(`${label} mutated session metadata`);
      }
    };

    await rejectLoad((document) => {
      document.bodies[0].id = 4294967296;
    }, 'overflow-id');
    await rejectLoad((document) => {
      document.bodies[0].density = -1;
    }, 'negative-density');
    await rejectLoad((document) => {
      document.bodies[0].friction = -0.2;
      document.bodies[0].restitution = -0.1;
      document.bodies[0].linearDamping = -1;
    }, 'bad-material');
    await rejectLoad((document) => {
      document.bodies[0].shape = 'polygon';
      document.bodies[0].vertices = [
        { x: 0, y: 0 },
        { x: 1, y: 0 },
        { x: 2, y: 0 },
      ];
    }, 'degenerate-polygon');
    await rejectLoad((document) => {
      document.bodies[0].x = 1e40;
    }, 'float-overflow');

    const nativeRejected = native.loadScene(
      captureFromDocument({
        ...saved.document,
        bodies: saved.document.bodies.map((body, index) => (index === 0 ? { ...body, density: -2 } : body)),
      }),
    );
    if (nativeRejected) {
      throw new Error('native accepted negative density');
    }
    if (native.captureScene().bodies.length !== liveBeforeInvalid.bodies.length) {
      throw new Error('native invalid load changed body count');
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
