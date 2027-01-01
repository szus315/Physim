import fs from 'node:fs';
import path from 'node:path';
import type { SceneSession } from './sceneSession';

interface NativeLike {
  newEmptyScene: () => void;
  setPaused: (paused: boolean) => void;
  spawnBody: (desc: Record<string, unknown>) => number;
  createJoint: (desc: Record<string, unknown>) => number;
  destroyBody: (id: number) => boolean;
  setBodyTransform: (id: number, x: number, y: number, angle: number) => boolean;
  setBodyKind: (id: number, kind: number) => boolean;
  setBodyMaterial: (id: number, patch: { density?: number; friction?: number; restitution?: number }) => boolean;
  setBodyAppearance: (
    id: number,
    patch: { color?: { r: number; g: number; b: number }; showBorder?: boolean; text?: string },
  ) => boolean;
  getFrame: (knownGeneration: number) => { snapshot: Buffer | null; staticScene: Buffer | null; sceneEpoch: number };
  getSceneEpoch: () => number;
  isPaused: () => boolean;
  captureScene: () => {
    bodies: Array<{
      id: number;
      kind: number;
      x: number;
      y: number;
      angle: number;
      shape: number;
      density: number;
      friction: number;
      restitution: number;
      mass: number;
      halfWidth: number;
      halfHeight: number;
      showBorder?: boolean;
      text?: string;
      color: { r: number; g: number; b: number };
    }>;
  };
  getSnapshot: () => Buffer;
  setJointProperties: (id: number, patch: Record<string, unknown>) => boolean;
  editorOp: (op: Record<string, unknown>) => { ok: boolean; createdIds: number[] };
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export async function runEditorTest(
  session: SceneSession,
  native: NativeLike,
  userData: string,
  execute: (script: string) => Promise<unknown>,
): Promise<void> {
  const result: Record<string, unknown> = { ok: false };
  try {
    native.newEmptyScene();
    native.setPaused(true);
    await sleep(200);

    const tools = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (!(button instanceof HTMLElement)) throw new Error('missing ' + title);
          button.click();
        };
        const canvas = document.querySelector('canvas');
        if (!(canvas instanceof HTMLCanvasElement)) return { error: 'canvas missing' };
        const pointer = (type, x, y, button = 0) => {
          canvas.dispatchEvent(new PointerEvent(type, {
            bubbles: true,
            clientX: x,
            clientY: y,
            button,
            buttons: type === 'pointerup' ? 0 : button === 2 ? 2 : 1,
            pointerId: 1,
            pointerType: 'mouse',
          }));
        };
        const drag = async (x0, y0, x1, y1) => {
          pointer('pointerdown', x0, y0);
          await sleep(30);
          pointer('pointermove', x1, y1);
          await sleep(30);
          pointer('pointerup', x1, y1);
          await sleep(120);
        };
        const snapshot = async () => {
          const snap = await window.physim.getSnapshot();
          return new DataView(snap instanceof ArrayBuffer ? snap : snap.buffer);
        };
        const bodyCount = async () => (await snapshot()).getUint32(16, true);
        const firstBody = async () => {
          const view = await snapshot();
          if (view.getUint32(16, true) < 1) return null;
          return {
            id: view.getUint32(132, true),
            x: view.getFloat32(136, true),
            y: view.getFloat32(140, true),
            angle: view.getFloat32(144, true),
          };
        };
        const fittedCamera = async () => {
          clickTitle('Вписать сцену');
          await sleep(80);
          for (let wait = 0; wait < 20 && !window.physimDebug?.camera; wait += 1) {
            await sleep(25);
          }
          const rect = canvas.getBoundingClientRect();
          const camera = window.physimDebug?.camera?.() ?? { x: 0, y: 30, pixelsPerMeter: 10 };
          return { rect, camera };
        };
        const toClient = (wx, wy, camera, rect) => ({
          x: rect.left + (wx - camera.x) * camera.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (wy - camera.y) * camera.pixelsPerMeter,
        });

        for (let wait = 0; wait < 40 && !window.physimDebug?.sceneInfo; wait += 1) {
          await sleep(50);
        }
        clickTitle('Круг');
        let fitted = await fittedCamera();
        let center = toClient(fitted.camera.x, fitted.camera.y, fitted.camera, fitted.rect);
        pointer('pointerdown', center.x, center.y);
        await sleep(20);
        pointer('pointermove', center.x + 36, center.y);
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', bubbles: true }));
        pointer('pointerup', center.x + 36, center.y);
        await sleep(120);
        if ((await bodyCount()) !== 0) return { error: 'escape did not cancel drawing' };

        clickTitle('Полигон');
        fitted = await fittedCamera();
        const cameraBefore = { ...fitted.camera };
        const poly = [
          toClient(fitted.camera.x - 1.2, fitted.camera.y - 0.6, fitted.camera, fitted.rect),
          toClient(fitted.camera.x + 1.2, fitted.camera.y - 0.6, fitted.camera, fitted.rect),
          toClient(fitted.camera.x + 1.2, fitted.camera.y + 0.8, fitted.camera, fitted.rect),
          toClient(fitted.camera.x - 1.2, fitted.camera.y + 0.8, fitted.camera, fitted.rect),
        ];
        for (const point of poly) {
          pointer('pointerdown', point.x, point.y);
          pointer('pointerup', point.x, point.y);
          await sleep(30);
        }
        pointer('pointerdown', poly[0].x, poly[0].y);
        pointer('pointerup', poly[0].x, poly[0].y);
        await sleep(120);
        if ((await bodyCount()) !== 1) return { error: 'polygon tool did not create a body' };
        const cameraAfter = window.physimDebug?.camera?.() ?? cameraBefore;
        if (Math.abs(cameraAfter.x - cameraBefore.x) > 1e-4 || Math.abs(cameraAfter.y - cameraBefore.y) > 1e-4 || Math.abs(cameraAfter.pixelsPerMeter - cameraBefore.pixelsPerMeter) > 1e-4) {
          return { error: 'polygon creation changed the camera' };
        }
        const createdPolygon = (await window.physim.captureScene()).bodies.find((item) => item.shape === 2);
        if (!createdPolygon || createdPolygon.vertices.length < 3) return { error: 'created polygon missing contour' };
        clickTitle('Полигон');
        pointer('pointerdown', poly[1].x, poly[1].y);
        pointer('pointerup', poly[1].x, poly[1].y);
        await sleep(40);
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', bubbles: true }));
        await sleep(40);
        if ((await bodyCount()) !== 1) return { error: 'escape did not cancel polygon draft' };
        const selectPoint = toClient(createdPolygon.x, createdPolygon.y, cameraAfter, fitted.rect);
        pointer('pointerdown', selectPoint.x, selectPoint.y);
        pointer('pointerup', selectPoint.x, selectPoint.y);
        await sleep(60);
        const selected = window.physimDebug?.selection?.().bodies ?? [];
        if (selected.length !== 1 || selected[0] !== createdPolygon.id) return { error: 'short polygon click did not select the body' };
        const enterPoly = [
          toClient(fitted.camera.x + 2.6, fitted.camera.y - 0.4, fitted.camera, fitted.rect),
          toClient(fitted.camera.x + 3.8, fitted.camera.y - 0.4, fitted.camera, fitted.rect),
          toClient(fitted.camera.x + 3.2, fitted.camera.y + 0.7, fitted.camera, fitted.rect),
        ];
        for (const point of enterPoly) {
          pointer('pointerdown', point.x, point.y);
          pointer('pointerup', point.x, point.y);
          await sleep(30);
        }
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Enter', bubbles: true }));
        await sleep(120);
        if ((await bodyCount()) !== 2) return { error: 'enter did not close polygon contour' };
        clickTitle('Полигон');
        const snapButton = document.querySelector('button[title="Привязка к сетке"]');
        if (!(snapButton instanceof HTMLElement)) throw new Error('missing snap');
        if (!snapButton.classList.contains('active')) snapButton.click();
        await sleep(40);
        const snapStep = 2 ** Math.ceil(Math.log2(40 / Math.max(cameraAfter.pixelsPerMeter, 1)));
        const snapWorld = [
          { x: fitted.camera.x - snapStep * 2, y: fitted.camera.y - snapStep },
          { x: fitted.camera.x + snapStep * 2, y: fitted.camera.y - snapStep },
          { x: fitted.camera.x, y: fitted.camera.y - snapStep * 3 },
        ];
        const snappedWorld = snapWorld.map((point) => ({
          x: Math.round((point.x + snapStep * 0.2) / snapStep) * snapStep,
          y: Math.round((point.y - snapStep * 0.2) / snapStep) * snapStep,
        }));
        for (const point of snapWorld) {
          const screen = toClient(point.x + snapStep * 0.2, point.y - snapStep * 0.2, fitted.camera, fitted.rect);
          pointer('pointerdown', screen.x, screen.y);
          pointer('pointerup', screen.x, screen.y);
          await sleep(30);
        }
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Enter', bubbles: true }));
        await sleep(160);
        if ((await bodyCount()) !== 3) return { error: 'snapped polygon was not created' };
        const snappedPolygon = (await window.physim.captureScene()).bodies.find((item) => item.shape === 2 && item.vertices.length === 3 && Math.abs(item.y - fitted.camera.y) > 1);
        const snappedOk = snappedPolygon && snappedWorld.every((point) =>
          snappedPolygon.vertices.some((vertex) => Math.hypot(snappedPolygon.x + vertex.x - point.x, snappedPolygon.y + vertex.y - point.y) < 1e-3),
        );
        if (!snappedOk) return { error: 'polygon vertices did not snap to the world grid' };
        pointer('pointerdown', enterPoly[0].x, enterPoly[0].y);
        pointer('pointerup', enterPoly[0].x, enterPoly[0].y);
        await sleep(30);
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Backspace', bubbles: true }));
        await sleep(30);
        clickTitle('Круг');
        await sleep(40);
        if ((await bodyCount()) !== 3) return { error: 'tool change did not cancel polygon draft' };
        if (snapButton.classList.contains('active')) snapButton.click();
        const createdIds = (await window.physim.captureScene()).bodies.map((item) => item.id);
        for (const id of createdIds) {
          await window.physim.destroyBody(id);
        }
        await sleep(60);
        if ((await bodyCount()) !== 0) return { error: 'polygon fixture was not removed' };

        clickTitle('Полигон');
        fitted = await fittedCamera();
        const bad = [
          toClient(fitted.camera.x - 1.1, fitted.camera.y - 0.8, fitted.camera, fitted.rect),
          toClient(fitted.camera.x + 1.1, fitted.camera.y + 0.8, fitted.camera, fitted.rect),
          toClient(fitted.camera.x - 1.1, fitted.camera.y + 0.8, fitted.camera, fitted.rect),
          toClient(fitted.camera.x + 1.1, fitted.camera.y - 0.8, fitted.camera, fitted.rect),
        ];
        for (const point of bad) {
          pointer('pointerdown', point.x, point.y);
          pointer('pointerup', point.x, point.y);
          await sleep(30);
        }
        pointer('pointerdown', bad[0].x, bad[0].y);
        pointer('pointerup', bad[0].x, bad[0].y);
        pointer('pointerdown', bad[0].x, bad[0].y);
        pointer('pointerup', bad[0].x, bad[0].y);
        await sleep(160);
        if ((await bodyCount()) !== 0) return { error: 'invalid polygon was created' };
        const failedDraft = window.physimDebug?.polygonDraft?.();
        if (!failedDraft || failedDraft.points.length < 3 || !failedDraft.notice) {
          return { error: 'rejected polygon draft was not kept for editing' };
        }
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', bubbles: true }));
        await sleep(40);
        if (window.physimDebug?.polygonDraft?.().points.length) return { error: 'escape did not clear rejected polygon draft' };

        const movePoly = [
          toClient(fitted.camera.x - 0.7, fitted.camera.y - 0.4, fitted.camera, fitted.rect),
          toClient(fitted.camera.x + 0.7, fitted.camera.y - 0.4, fitted.camera, fitted.rect),
          toClient(fitted.camera.x, fitted.camera.y + 0.7, fitted.camera, fitted.rect),
        ];
        for (const point of movePoly) {
          pointer('pointerdown', point.x, point.y);
          pointer('pointerup', point.x, point.y);
          await sleep(30);
        }
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Enter', bubbles: true }));
        await sleep(140);
        if ((await bodyCount()) !== 1) return { error: 'polygon for paused edit was not created' };
        const beforePolyMove = (await window.physim.captureScene()).bodies.find((item) => item.shape === 2);
        if (!beforePolyMove) return { error: 'polygon body missing before paused move' };
        const polyCenter = toClient(beforePolyMove.x, beforePolyMove.y, fitted.camera, fitted.rect);
        pointer('pointerdown', polyCenter.x, polyCenter.y);
        pointer('pointerup', polyCenter.x, polyCenter.y);
        await sleep(40);
        pointer('pointerdown', polyCenter.x, polyCenter.y);
        pointer('pointermove', polyCenter.x + 32, polyCenter.y);
        pointer('pointerup', polyCenter.x + 32, polyCenter.y);
        await sleep(100);
        const afterPolyMove = (await window.physim.captureScene()).bodies.find((item) => item.id === beforePolyMove.id);
        if (!afterPolyMove || Math.hypot(afterPolyMove.x - beforePolyMove.x, afterPolyMove.y - beforePolyMove.y) < 0.05) {
          return { error: 'paused polygon tool did not move the selected body' };
        }
        const polyAngleBefore = afterPolyMove.angle;
        const movedCenter = toClient(afterPolyMove.x, afterPolyMove.y, fitted.camera, fitted.rect);
        pointer('pointerdown', movedCenter.x, movedCenter.y, 2);
        pointer('pointermove', movedCenter.x + 22, movedCenter.y - 18, 2);
        pointer('pointerup', movedCenter.x + 22, movedCenter.y - 18, 2);
        await sleep(100);
        const afterPolyRotate = (await window.physim.captureScene()).bodies.find((item) => item.id === beforePolyMove.id);
        if (!afterPolyRotate || Math.abs(afterPolyRotate.angle - polyAngleBefore) < 0.01) {
          return { error: 'paused polygon tool did not rotate the selected body' };
        }
        pointer('pointerdown', movedCenter.x, movedCenter.y);
        pointer('pointerup', movedCenter.x, movedCenter.y);
        await sleep(30);
        pointer('pointerdown', movedCenter.x + 48, movedCenter.y + 20);
        pointer('pointerup', movedCenter.x + 48, movedCenter.y + 20);
        await sleep(30);
        if ((await bodyCount()) !== 1 || !window.physimDebug?.polygonDraft?.().points.length) {
          return { error: 'polygon click after paused edit started a move instead of a draft' };
        }
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', bubbles: true }));
        await sleep(40);
        await window.physim.destroyBody(beforePolyMove.id);
        await sleep(60);
        if ((await bodyCount()) !== 0) return { error: 'paused polygon fixture was not removed' };

        clickTitle('Круг');
        fitted = await fittedCamera();
        center = toClient(fitted.camera.x, fitted.camera.y, fitted.camera, fitted.rect);
        await drag(center.x, center.y, center.x + 40, center.y);
        if ((await bodyCount()) !== 1) return { error: 'circle tool did not create a body' };
        let body = await firstBody();
        if (!body) return { error: 'created circle missing' };

        clickTitle('Перетаскивание');
        fitted = await fittedCamera();
        center = toClient(body.x, body.y, fitted.camera, fitted.rect);
        pointer('pointerdown', center.x, center.y);
        pointer('pointerup', center.x, center.y);
        await sleep(80);
        canvas.dispatchEvent(new MouseEvent('contextmenu', {
          bubbles: true,
          clientX: center.x,
          clientY: center.y,
          button: 2,
        }));
        let materialItem;
        for (let attempt = 0; attempt < 10; attempt += 1) {
          await sleep(40);
          materialItem = [...document.querySelectorAll('.menu-item')].find((button) =>
            (button.textContent || '').includes('Материал'),
          );
          if (materialItem instanceof HTMLElement) break;
        }
        if (!(materialItem instanceof HTMLElement)) {
          return { error: 'select context menu missing' };
        }
        if ([...document.querySelectorAll('.menu-item')].some((button) => (button.textContent || '').includes('Выделить'))) {
          return { error: 'context menu still has select item' };
        }
        if ([...document.querySelectorAll('.menu-item')].some((button) => (button.textContent || '').includes('Свойства'))) {
          return { error: 'context menu still has properties section' };
        }
        materialItem.dispatchEvent(new PointerEvent('pointerover', { bubbles: true, pointerType: 'mouse' }));
        materialItem.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
        await sleep(80);
        const materialDialog = [...document.querySelectorAll('.float-dialog')].find((dialog) =>
          (dialog.textContent || '').includes('Материал'),
        );
        if (!(materialDialog instanceof HTMLElement)) {
          return { error: 'hover did not open material dialog' };
        }
        if ((materialDialog.querySelector('strong')?.textContent || '').trim() !== 'Материал') {
          return { error: 'material dialog title still contains object id' };
        }
        const close = materialDialog.querySelector('button[title="Закрыть"]');
        if (close instanceof HTMLElement) close.click();
        window.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: 8, clientY: 8, pointerId: 1 }));
        await sleep(40);

        clickTitle('Перемещение');
        const beforeMove = await firstBody();
        if (!beforeMove) return { error: 'body missing before move' };
        fitted = await fittedCamera();
        center = toClient(beforeMove.x, beforeMove.y, fitted.camera, fitted.rect);
        await drag(center.x, center.y, center.x + 28, center.y);
        let afterMove = await firstBody();
        for (let wait = 0; wait < 12 && (!afterMove || Math.abs(afterMove.x - beforeMove.x) < 0.05); wait += 1) {
          await sleep(40);
          afterMove = await firstBody();
        }
        if (!afterMove || Math.abs(afterMove.x - beforeMove.x) < 0.05) {
          return { error: 'move tool did not change pose' };
        }

        clickTitle('Вращение');
        const beforeRotate = await firstBody();
        if (!beforeRotate) return { error: 'body missing before rotate' };
        fitted = await fittedCamera();
        center = toClient(beforeRotate.x, beforeRotate.y, fitted.camera, fitted.rect);
        await drag(center.x + 24, center.y, center.x, center.y - 24);
        let afterRotate = await firstBody();
        for (let wait = 0; wait < 12 && (!afterRotate || Math.abs(afterRotate.angle - beforeRotate.angle) < 0.05); wait += 1) {
          await sleep(40);
          afterRotate = await firstBody();
        }
        if (!afterRotate || Math.abs(afterRotate.angle - beforeRotate.angle) < 0.05) {
          return { error: 'rotate tool did not change angle' };
        }

        clickTitle('Перетаскивание');
        fitted = await fittedCamera();
        center = toClient(afterRotate.x, afterRotate.y, fitted.camera, fitted.rect);
        pointer('pointerdown', center.x, center.y);
        pointer('pointerup', center.x, center.y);
        await sleep(80);
        clickTitle('Удалить');
        await sleep(120);
        if ((await bodyCount()) !== 0) return { error: 'delete tool did not remove the body' };

        await window.physim.setPaused(false);
        clickTitle('Прямоугольник');
        fitted = await fittedCamera();
        center = toClient(fitted.camera.x, fitted.camera.y, fitted.camera, fitted.rect);
        await drag(center.x - 24, center.y - 16, center.x + 24, center.y + 16);
        if ((await bodyCount()) !== 1) return { error: 'create while running failed' };
        await window.physim.setPaused(true);
        await sleep(80);
        body = await firstBody();
        if (!body) return { error: 'running create body missing' };
        clickTitle('Удалить');
        await sleep(120);
        if ((await bodyCount()) !== 0) return { error: 'delete after running create failed' };

        return { ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (tools.error || !tools.ok) {
      throw new Error(tools.error || 'editor tools failed');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(80);
    const hingeBody = native.spawnBody({ shape: 0, kind: 0, x: 0, y: 4, radius: 0.5 });
    const overlapA = native.spawnBody({ shape: 0, kind: 0, x: 3, y: 4, radius: 0.7 });
    const overlapB = native.spawnBody({ shape: 0, kind: 0, x: 3.1, y: 4, radius: 0.45 });
    const overlapC = native.spawnBody({ shape: 0, kind: 0, x: 3.15, y: 4, radius: 0.3 });
    if (hingeBody <= 0 || overlapA <= 0 || overlapB <= 0 || overlapC <= 0) {
      throw new Error('joint editor spawn failed');
    }

    const jointsUi = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (!(button instanceof HTMLElement)) throw new Error('missing ' + title);
          button.click();
        };
        const canvas = document.querySelector('canvas');
        if (!(canvas instanceof HTMLCanvasElement)) return { error: 'canvas missing' };
        const pointer = (type, x, y, mods = {}) => {
          canvas.dispatchEvent(new PointerEvent(type, {
            bubbles: true,
            clientX: x,
            clientY: y,
            button: 0,
            buttons: type === 'pointerup' ? 0 : 1,
            pointerId: 1,
            pointerType: 'mouse',
            shiftKey: Boolean(mods.shift),
            ctrlKey: Boolean(mods.ctrl),
          }));
        };
        const snapshot = async () => {
          const snap = await window.physim.getSnapshot();
          return new DataView(snap instanceof ArrayBuffer ? snap : snap.buffer);
        };
        const fittedCamera = async () => {
          clickTitle('Вписать сцену');
          await sleep(80);
          for (let wait = 0; wait < 20 && !window.physimDebug?.camera; wait += 1) {
            await sleep(25);
          }
          const rect = canvas.getBoundingClientRect();
          const camera = window.physimDebug?.camera?.() ?? { x: 0, y: 30, pixelsPerMeter: 10 };
          return { rect, camera };
        };
        const toClient = (wx, wy, camera, rect) => ({
          x: rect.left + (wx - camera.x) * camera.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (wy - camera.y) * camera.pixelsPerMeter,
        });
        const clickWorld = async (wx, wy, mods = {}) => {
          const fitted = await fittedCamera();
          const point = toClient(wx, wy, fitted.camera, fitted.rect);
          pointer('pointerdown', point.x, point.y, mods);
          pointer('pointerup', point.x, point.y, mods);
          await sleep(80);
        };

        for (let wait = 0; wait < 40 && (window.physimDebug?.sceneInfo?.().bodies ?? 0) < 4; wait += 1) {
          await sleep(50);
        }
        if ((window.physimDebug?.sceneInfo?.().bodies ?? 0) < 4) return { error: 'renderer scene bodies missing' };
        if (document.querySelector('button[title="Выделение"]')) return { error: 'select tool still present' };

        clickTitle('Перетаскивание');
        const beforeDrag = (await window.physim.captureScene()).bodies.find((body) => body.id === ${hingeBody});
        const fitted = await fittedCamera();
        const start = toClient(beforeDrag.x, beforeDrag.y, fitted.camera, fitted.rect);
        pointer('pointerdown', start.x, start.y);
        pointer('pointerup', start.x, start.y);
        await sleep(80);
        const afterClick = (await window.physim.captureScene()).bodies.find((body) => body.id === ${hingeBody});
        if (!beforeDrag || !afterClick || Math.hypot(afterClick.x - beforeDrag.x, afterClick.y - beforeDrag.y) > 0.02) {
          return { error: 'plain click started physics drag' };
        }

        await window.physim.setPaused(false);
        await sleep(40);
        pointer('pointerdown', start.x, start.y);
        pointer('pointermove', start.x + 24, start.y);
        await sleep(80);
        pointer('pointerup', start.x + 24, start.y);
        await sleep(80);
        await window.physim.setPaused(true);
        const afterMove = (await window.physim.captureScene()).bodies.find((body) => body.id === ${hingeBody});
        if (!afterMove || Math.hypot(afterMove.x - afterClick.x, afterMove.y - afterClick.y) < 0.05) {
          return { error: 'body move did not start physics drag' };
        }
        await window.physim.setBodyTransform(${hingeBody}, 0, 4, 0);
        await window.physim.setBodyTransform(${overlapA}, 3, 4, 0);
        await window.physim.setBodyTransform(${overlapB}, 3.1, 4, 0);
        await window.physim.setBodyTransform(${overlapC}, 3.15, 4, 0);
        await window.physim.setPaused(true);
        await sleep(80);

        clickTitle('Шарнир');
        await clickWorld(0, 4);
        let capture = await window.physim.captureScene();
        if ((capture.joints || []).length !== 1) return { error: 'one-click hinge was not created' };
        const worldHinge = capture.joints[0];
        if (worldHinge.bodyA !== 0 || worldHinge.bodyB !== ${hingeBody}) return { error: 'world hinge direction is wrong' };

        clickTitle('Шарнир');
        await clickWorld(3.15, 4);
        capture = await window.physim.captureScene();
        if ((capture.joints || []).length !== 2) return { error: 'overlap hinge was not created' };
        const overlap = capture.joints[1];
        const topTwo = [${overlapC}, ${overlapB}];
        if (!topTwo.includes(overlap.bodyA) || !topTwo.includes(overlap.bodyB) || overlap.bodyA === overlap.bodyB) {
          return { error: 'three-body hinge pick is not the two top bodies' };
        }

        clickTitle('Шарнир');
        await clickWorld(-8, 8);
        capture = await window.physim.captureScene();
        if ((capture.joints || []).length !== 2) return { error: 'empty hinge click created a joint' };

        clickTitle('Пружина');
        await clickWorld(-6, 2);
        await clickWorld(0, 4);
        capture = await window.physim.captureScene();
        const worldSpring = (capture.joints || []).find((joint) => joint.kind === 2 && (joint.bodyA === 0 || joint.bodyB === 0));
        if (!worldSpring) return { error: 'world-to-body spring missing' };

        clickTitle('Пружина');
        await clickWorld(0, 4);
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', bubbles: true }));
        await clickWorld(-6, 2);
        capture = await window.physim.captureScene();
        if ((capture.joints || []).filter((joint) => joint.kind === 2).length !== 1) return { error: 'escape did not cancel spring' };

        clickTitle('Пружина');
        const dragFitted = await fittedCamera();
        const dragFrom = toClient(0, 4, dragFitted.camera, dragFitted.rect);
        const dragTo = toClient(3, 4, dragFitted.camera, dragFitted.rect);
        pointer('pointerdown', dragFrom.x, dragFrom.y);
        pointer('pointermove', dragTo.x, dragTo.y);
        pointer('pointerup', dragTo.x, dragTo.y);
        await sleep(160);
        capture = await window.physim.captureScene();
        const draggedSpring = (capture.joints || []).find((joint) => joint.kind === 2 && joint.bodyA !== 0 && joint.bodyB !== 0);
        if (!draggedSpring) return { error: 'drag spring was not created' };

        clickTitle('Перетаскивание');
        await clickWorld(3, 4);
        await clickWorld(0, 4, { ctrl: true });
        const groupFitted = await fittedCamera();
        const groupPoint = toClient(0, 4, groupFitted.camera, groupFitted.rect);
        canvas.dispatchEvent(new MouseEvent('contextmenu', {
          bubbles: true,
          clientX: groupPoint.x,
          clientY: groupPoint.y,
          button: 2,
        }));
        await sleep(80);
        if (![...document.querySelectorAll('.menu-item')].some((button) => (button.textContent || '').includes('Клонировать'))) {
          return { error: 'group context menu missing clone' };
        }
        window.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: 8, clientY: 8, pointerId: 1 }));
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyA', ctrlKey: true, bubbles: true }));
        await sleep(40);
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Delete', bubbles: true }));
        await sleep(120);
        capture = await window.physim.captureScene();
        if (capture.bodies.length !== 0) return { error: 'ctrl+a delete did not clear the scene' };
        return { ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (jointsUi.error || !jointsUi.ok) {
      throw new Error(jointsUi.error || 'joint editor tests failed');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(80);
    const selectA = native.spawnBody({ shape: 1, kind: 0, x: -1.6, y: 2.2, halfWidth: 0.4, halfHeight: 0.3 });
    const selectB = native.spawnBody({ shape: 1, kind: 0, x: 1.6, y: 2.2, halfWidth: 0.4, halfHeight: 0.3 });
    if (selectA <= 0 || selectB <= 0) {
      throw new Error('selection fixture spawn failed');
    }
    const springId = native.createJoint({
      kind: 'distance',
      bodyA: selectA,
      bodyB: selectB,
      anchorAx: -1.6,
      anchorAy: 2.2,
      anchorBx: 1.6,
      anchorBy: 2.2,
    });
    if (springId <= 0) {
      throw new Error('selection spring failed');
    }

    const selectionUi = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (!(button instanceof HTMLElement)) throw new Error('missing ' + title);
          button.click();
        };
        const canvas = document.querySelector('canvas');
        if (!(canvas instanceof HTMLCanvasElement)) return { error: 'canvas missing' };
        const pointer = (type, x, y, mods = {}) => {
          canvas.dispatchEvent(new PointerEvent(type, {
            bubbles: true,
            clientX: x,
            clientY: y,
            button: 0,
            buttons: type === 'pointerup' ? 0 : 1,
            pointerId: 1,
            pointerType: 'mouse',
            shiftKey: Boolean(mods.shift),
            ctrlKey: Boolean(mods.ctrl),
          }));
        };
        const fittedCamera = async () => {
          clickTitle('Вписать сцену');
          await sleep(80);
          for (let wait = 0; wait < 20 && !window.physimDebug?.camera; wait += 1) {
            await sleep(25);
          }
          const rect = canvas.getBoundingClientRect();
          const camera = window.physimDebug?.camera?.() ?? { x: 0, y: 30, pixelsPerMeter: 10 };
          return { rect, camera };
        };
        const toClient = (wx, wy, camera, rect) => ({
          x: rect.left + (wx - camera.x) * camera.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (wy - camera.y) * camera.pixelsPerMeter,
        });
        for (let wait = 0; wait < 40 && (window.physimDebug?.sceneInfo?.().bodies ?? 0) < 2; wait += 1) {
          await sleep(50);
        }
        if ((window.physimDebug?.sceneInfo?.().bodies ?? 0) < 2) return { error: 'selection bodies missing' };
        clickTitle('Перетаскивание');
        let fitted = await fittedCamera();
        const a = toClient(-1.6, 2.2, fitted.camera, fitted.rect);
        const b = toClient(1.6, 2.2, fitted.camera, fitted.rect);
        pointer('pointerdown', a.x, a.y);
        pointer('pointerup', a.x, a.y);
        await sleep(60);
        pointer('pointerdown', b.x, b.y, { shift: true });
        pointer('pointerup', b.x, b.y, { shift: true });
        await sleep(60);
        let selected = window.physimDebug?.selection?.();
        if (!selected || selected.bodies.length !== 2) return { error: 'shift click did not add the second body' };

        const empty = toClient(-6, 8, fitted.camera, fitted.rect);
        pointer('pointerdown', empty.x, empty.y);
        pointer('pointerup', empty.x, empty.y);
        await sleep(40);
        selected = window.physimDebug?.selection?.();
        if (!selected || selected.bodies.length !== 0 || selected.joints.length !== 0) return { error: 'empty click did not clear selection' };

        const m0 = toClient(-3.2, 0.8, fitted.camera, fitted.rect);
        const m1 = toClient(3.2, 3.6, fitted.camera, fitted.rect);
        pointer('pointerdown', m0.x, m0.y);
        pointer('pointermove', m1.x, m1.y);
        pointer('pointerup', m1.x, m1.y);
        await sleep(60);
        selected = window.physimDebug?.selection?.();
        if (!selected || selected.bodies.length !== 2 || selected.joints.length !== 1) {
          return { error: 'marquee missed bodies or visible joint' };
        }

        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', bubbles: true }));
        await sleep(40);
        selected = window.physimDebug?.selection?.();
        if (!selected || selected.bodies.length !== 0) return { error: 'escape did not clear selection' };

        pointer('pointerdown', a.x, a.y);
        pointer('pointerup', a.x, a.y);
        await sleep(40);
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: a.x, clientY: a.y, button: 2 }));
        await sleep(50);
        const materialItem = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Материал'));
        if (!(materialItem instanceof HTMLElement)) return { error: 'selection material menu missing' };
        materialItem.dispatchEvent(new PointerEvent('pointerover', { bubbles: true, pointerType: 'mouse' }));
        materialItem.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
        await sleep(80);
        const density = document.querySelector('[data-field="density"] input');
        if (!(density instanceof HTMLInputElement)) return { error: 'density field missing for focus test' };
        density.focus();
        density.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyA', ctrlKey: true, bubbles: true }));
        await sleep(40);
        selected = window.physimDebug?.selection?.();
        if (!selected || selected.bodies.length !== 1 || selected.bodies[0] !== ${selectA}) {
          return { error: 'ctrl+a while typing changed selection' };
        }
        density.blur();
        window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', bubbles: true }));
        await sleep(40);

        const view = [...document.querySelectorAll('button')].find((button) => (button.textContent || '').trim() === 'Вид');
        if (!(view instanceof HTMLElement)) return { error: 'view menu missing' };
        view.click();
        await sleep(40);
        const hide = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Скрыть соединения'));
        if (!(hide instanceof HTMLElement)) return { error: 'hide joints item missing' };
        hide.click();
        await sleep(40);
        fitted = await fittedCamera();
        const h0 = toClient(-3.2, 0.8, fitted.camera, fitted.rect);
        const h1 = toClient(3.2, 3.6, fitted.camera, fitted.rect);
        pointer('pointerdown', h0.x, h0.y);
        pointer('pointermove', h1.x, h1.y);
        pointer('pointerup', h1.x, h1.y);
        await sleep(60);
        selected = window.physimDebug?.selection?.();
        if (!selected || selected.bodies.length !== 2 || selected.joints.length !== 0) {
          return { error: 'hidden joints entered marquee selection' };
        }

        view.click();
        await sleep(40);
        const show = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Показать соединения'));
        if (show instanceof HTMLElement) show.click();
        await sleep(40);

        clickTitle('Перетаскивание');
        fitted = await fittedCamera();
        const moveA = toClient(-1.6, 2.2, fitted.camera, fitted.rect);
        const moveB = toClient(1.6, 2.2, fitted.camera, fitted.rect);
        pointer('pointerdown', moveA.x, moveA.y);
        pointer('pointerup', moveA.x, moveA.y);
        await sleep(40);
        pointer('pointerdown', moveB.x, moveB.y, { shift: true });
        pointer('pointerup', moveB.x, moveB.y, { shift: true });
        await sleep(40);
        clickTitle('Перемещение');
        const beforeA = (await window.physim.captureScene()).bodies.find((body) => body.id === ${selectA});
        const beforeB = (await window.physim.captureScene()).bodies.find((body) => body.id === ${selectB});
        pointer('pointerdown', moveA.x, moveA.y);
        pointer('pointermove', moveA.x + 24, moveA.y);
        pointer('pointerup', moveA.x + 24, moveA.y);
        await sleep(80);
        const afterA = (await window.physim.captureScene()).bodies.find((body) => body.id === ${selectA});
        const afterB = (await window.physim.captureScene()).bodies.find((body) => body.id === ${selectB});
        if (!beforeA || !beforeB || !afterA || !afterB) return { error: 'group move bodies missing' };
        const dxA = afterA.x - beforeA.x;
        const dxB = afterB.x - beforeB.x;
        if (Math.abs(dxA) < 0.05 || Math.abs(dxA - dxB) > 0.02 || Math.abs((afterB.x - afterA.x) - (beforeB.x - beforeA.x)) > 0.02) {
          return { error: 'group move did not keep relative layout' };
        }
        return { ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (selectionUi.error || !selectionUi.ok) {
      throw new Error(selectionUi.error || 'selection editor tests failed');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(80);
    const coupleA = native.spawnBody({ shape: 1, kind: 0, x: -1.8, y: 3.2, halfWidth: 0.35, halfHeight: 0.3 });
    const coupleB = native.spawnBody({ shape: 0, kind: 0, x: 1.8, y: 3.2, radius: 0.4 });
    const beltA = native.spawnBody({ shape: 0, kind: 0, x: -1.8, y: 6.2, radius: 0.45 });
    const beltB = native.spawnBody({ shape: 0, kind: 0, x: 1.8, y: 6.2, radius: 0.7 });
    if (coupleA <= 0 || coupleB <= 0 || beltA <= 0 || beltB <= 0) {
      throw new Error('transmission editor spawn failed');
    }
    const transmissionUi = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (!(button instanceof HTMLElement)) throw new Error('missing ' + title);
          button.click();
        };
        const fittedCamera = async () => {
          for (let i = 0; i < 20; i += 1) {
            const camera = window.physimDebug?.camera?.();
            const canvas = document.querySelector('canvas');
            if (camera && canvas) return { camera, rect: canvas.getBoundingClientRect() };
            await sleep(40);
          }
          throw new Error('camera missing');
        };
        const toClient = (wx, wy, camera, rect) => ({
          x: rect.left + rect.width * 0.5 + (wx - camera.x) * camera.pixelsPerMeter,
          y: rect.top + rect.height * 0.5 - (wy - camera.y) * camera.pixelsPerMeter,
        });
        const pointer = (type, x, y, mods = {}) => {
          const canvas = document.querySelector('canvas');
          canvas.dispatchEvent(new PointerEvent(type, { bubbles: true, clientX: x, clientY: y, button: 0, buttons: type === 'pointerdown' ? 1 : 0, shiftKey: !!mods.shift, ctrlKey: !!mods.ctrl }));
        };
        const clickWorld = async (wx, wy, mods = {}) => {
          const fitted = await fittedCamera();
          const point = toClient(wx, wy, fitted.camera, fitted.rect);
          pointer('pointerdown', point.x, point.y, mods);
          pointer('pointerup', point.x, point.y, mods);
          await sleep(90);
        };
        for (let wait = 0; wait < 40 && (window.physimDebug?.sceneInfo?.().bodies ?? 0) < 4; wait += 1) {
          await sleep(50);
        }
        const coupleButton = document.querySelector('button[title="Муфта"]');
        const beltButton = document.querySelector('button[title="Ременная передача"]');
        if (!(coupleButton instanceof HTMLButtonElement) || !(beltButton instanceof HTMLButtonElement)) return { error: 'transmission buttons missing' };
        if (!coupleButton.disabled || !beltButton.disabled) return { error: 'transmission buttons enabled without selection' };
        clickTitle('Перетаскивание');
        await clickWorld(-1.8, 3.2);
        await clickWorld(1.8, 3.2, { ctrl: true });
        await sleep(160);
        if (coupleButton.disabled) return { error: 'coupling button stayed disabled for two bodies' };
        if (!beltButton.disabled) return { error: 'belt button enabled for a box' };
        coupleButton.click();
        await sleep(160);
        let capture = await window.physim.captureScene();
        const coupling = (capture.joints || []).find((joint) => joint.kind === 5);
        if (!coupling) return { error: 'coupling was not created from selection' };
        const ids = [coupling.bodyA, coupling.bodyB].sort((a, b) => a - b);
        if (ids[0] !== ${coupleA} || ids[1] !== ${coupleB}) return { error: 'coupling connected the wrong bodies' };
        await clickWorld(-1.8, 3.2);
        await clickWorld(1.8, 3.2, { ctrl: true });
        await sleep(160);
        coupleButton.click();
        await sleep(80);
        capture = await window.physim.captureScene();
        if ((capture.joints || []).filter((joint) => joint.kind === 5).length !== 1) return { error: 'duplicate coupling created' };

        await clickWorld(-1.8, 6.2);
        await clickWorld(1.8, 6.2, { ctrl: true });
        await sleep(160);
        if (beltButton.disabled) return { error: 'belt button stayed disabled for two circles' };
        beltButton.click();
        await sleep(160);
        capture = await window.physim.captureScene();
        const createdBelt = (capture.joints || []).find((joint) => joint.kind === 6);
        if (!createdBelt) return { error: 'belt was not created from selection' };
        const selected = window.physimDebug?.selection?.();
        if (!selected || !(selected.joints || []).includes(createdBelt.id)) return { error: 'created belt was not selected' };
        const fitted = await fittedCamera();
        const menuPoint = toClient(0, 6.2, fitted.camera, fitted.rect);
        document.querySelector('canvas')?.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: menuPoint.x, clientY: menuPoint.y, button: 2 }));
        await sleep(80);
        const labels = [...document.querySelectorAll('.menu-item')].map((button) => (button.textContent || '').trim());
        const props = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Свойства'));
        if (!(props instanceof HTMLElement)) return { error: 'belt properties missing: ' + labels.join('|') };
        props.click();
        await sleep(120);
        const rigidBox = [...document.querySelectorAll('label, .checkbox, button, span')].find((node) => (node.textContent || '').includes('Жёсткая синхронизация'));
        if (!rigidBox) return { error: 'rigid sync checkbox missing' };
        const limit = document.querySelector('[data-field="transmissionLimit"] input');
        if (!(limit instanceof HTMLInputElement) || limit.disabled) return { error: 'ordinary transmission limit was disabled' };
        const clickable = rigidBox instanceof HTMLElement ? rigidBox : null;
        clickable?.click();
        await sleep(160);
        capture = await window.physim.captureScene();
        const rigidBelt = (capture.joints || []).find((joint) => joint.id === createdBelt.id);
        if (!rigidBelt?.rigidSync) return { error: 'rigid sync checkbox did not enable the belt' };
        const disabledLimit = document.querySelector('[data-field="transmissionLimit"] input');
        if (!(disabledLimit instanceof HTMLInputElement) || !disabledLimit.disabled) return { error: 'rigid transmission limit stayed editable' };
        if (Math.abs((rigidBelt.maxMotorForce ?? 0) - (createdBelt.maxMotorForce ?? 0)) > 1e-4) return { error: 'rigid sync reset the force limit' };
        return { ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (transmissionUi.error || !transmissionUi.ok) {
      throw new Error(transmissionUi.error || 'transmission editor tests failed');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(80);

    const circleId = native.spawnBody({ shape: 0, kind: 0, x: 1.2, y: 2.4, radius: 0.45 });
    const boxId = native.spawnBody({
      shape: 1,
      kind: 1,
      x: -1.4,
      y: 0.8,
      angle: 0.3,
      halfWidth: 0.9,
      halfHeight: 0.25,
    });
    if (circleId <= 0 || boxId <= 0) {
      throw new Error('spawn failed');
    }

    let capture = native.captureScene();
    if (capture.bodies.length !== 2) {
      throw new Error('spawn body count');
    }

    if (!native.setBodyTransform(circleId, 1.6, 2.1, 0.4)) {
      throw new Error('move/rotate failed');
    }
    if (!native.setBodyKind(boxId, 0)) {
      throw new Error('kind change failed');
    }
    if (!native.setBodyMaterial(boxId, { density: 2.5, friction: 0.2, restitution: 0.15 })) {
      throw new Error('material change failed');
    }
    if (!native.setBodyAppearance(boxId, { color: { r: 10, g: 20, b: 30 }, showBorder: false, text: 'crate' })) {
      throw new Error('appearance change failed');
    }
    capture = native.captureScene();
    const circle = capture.bodies.find((body) => body.id === circleId);
    const box = capture.bodies.find((body) => body.id === boxId);
    if (!circle || Math.abs(circle.x - 1.6) > 1e-3 || Math.abs(circle.angle - 0.4) > 2e-3) {
      throw new Error('circle transform mismatch');
    }
    if (!box || box.kind !== 0) {
      throw new Error('box kind mismatch');
    }
    if (!box || Math.abs(box.density - 2.5) > 1e-4 || Math.abs(box.friction - 0.2) > 1e-4) {
      throw new Error('box material mismatch');
    }
    const area = box.halfWidth * box.halfHeight * 4;
    if (!(box.mass > 0) || Math.abs(box.mass - 2.5 * area) > 1e-3) {
      throw new Error('mass density relation mismatch');
    }
    if (box.showBorder !== false || box.text !== 'crate' || box.color.r !== 10) {
      throw new Error('box appearance mismatch');
    }

    const savePath = path.join(userData, 'edited.physcene');
    await session.saveManual(savePath, { x: 0, y: 4, pixelsPerMeter: 48 });
    native.newEmptyScene();
    await sleep(40);
    if (native.captureScene().bodies.length !== 0) {
      throw new Error('empty scene after edit');
    }
    const opened = await session.openFile(savePath);
    if (!opened.ok) {
      throw new Error(opened.error);
    }
    capture = native.captureScene();
    if (capture.bodies.length !== 2) {
      throw new Error('restored edited scene body count');
    }
    const restored = capture.bodies.find((body) => body.id === circleId);
    if (!restored || Math.abs(restored.x - 1.6) > 1e-3 || Math.abs(restored.y - 2.1) > 1e-3) {
      throw new Error('restored circle pose');
    }
    const restoredBox = capture.bodies.find((body) => body.id === boxId);
    if (!restoredBox || restoredBox.showBorder !== false || restoredBox.text !== 'crate' || Math.abs(restoredBox.density - 2.5) > 1e-4) {
      throw new Error('restored material or appearance');
    }

    if (!native.destroyBody(boxId) || native.captureScene().bodies.length !== 1) {
      throw new Error('delete failed');
    }

    const ui = (await execute(`
      (async () => {
        const settings = document.querySelector('button[title="Настройки симуляции"]');
        if (!(settings instanceof HTMLElement)) return { error: 'settings button missing' };
        settings.click();
        await new Promise((resolve) => setTimeout(resolve, 80));
        const dialog = document.querySelector('.float-dialog');
        const canvas = document.querySelector('canvas');
        if (!(dialog instanceof HTMLElement) || !canvas) return { error: 'dialog or canvas missing' };
        const before = await window.physim.getSnapshot();
        const view = new DataView(before instanceof ArrayBuffer ? before : before.buffer);
        const bodiesBefore = view.getUint32(16, true);
        const rect = dialog.getBoundingClientRect();
        dialog.dispatchEvent(new PointerEvent('pointerdown', {
          bubbles: true,
          clientX: rect.left + 20,
          clientY: rect.top + 12,
          button: 0,
          pointerId: 1,
          pointerType: 'mouse',
        }));
        await new Promise((resolve) => setTimeout(resolve, 80));
        const after = await window.physim.getSnapshot();
        const afterView = new DataView(after instanceof ArrayBuffer ? after : after.buffer);
        return {
          bodiesBefore,
          bodiesAfter: afterView.getUint32(16, true),
          dragActive: afterView.getUint32(84, true) !== 0,
          dialogVisible: dialog.getClientRects().length > 0,
        };
      })()
    `)) as {
      error?: string;
      bodiesBefore: number;
      bodiesAfter: number;
      dragActive: boolean;
      dialogVisible: boolean;
    };

    if (ui.error) {
      throw new Error(ui.error);
    }
    if (!ui.dialogVisible || ui.dragActive || ui.bodiesBefore !== ui.bodiesAfter) {
      throw new Error('dialog pointer leaked into the scene');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(80);
    const boxA = native.spawnBody({ shape: 1, kind: 0, x: 0.2, y: 1.4, halfWidth: 0.8, halfHeight: 0.35 });
    const boxB = native.spawnBody({ shape: 1, kind: 0, x: -1.6, y: 1.1, halfWidth: 0.55, halfHeight: 0.28 });
    if (boxA <= 0 || boxB <= 0) {
      throw new Error('dialog bodies spawn failed');
    }
    await sleep(220);

    const dialogs = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const canvas = document.querySelector('canvas');
        if (!(canvas instanceof HTMLCanvasElement)) return { error: 'canvas missing' };
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (button instanceof HTMLElement) button.click();
        };
        clickTitle('Вписать сцену');
        await sleep(120);
        const rect = canvas.getBoundingClientRect();
        const camera = window.physimDebug?.camera?.() ?? { x: 0, y: 30, pixelsPerMeter: 10 };
        const toClient = (wx, wy) => ({
          x: rect.left + (wx - camera.x) * camera.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (wy - camera.y) * camera.pixelsPerMeter,
        });
        const capture = await window.physim.captureScene();
        const bodies = capture.bodies;
        const bodyA = bodies.find((body) => body.id === ${boxA});
        const bodyB = bodies.find((body) => body.id === ${boxB});
        if (!bodyA || !bodyB) return { error: 'spawned bodies missing in capture' };
        const openContext = async (body) => {
          const point = toClient(body.x, body.y);
          canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: point.x, clientY: point.y, button: 2 }));
          await sleep(50);
        };
        const hoverItem = async (label) => {
          const item = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes(label));
          if (!(item instanceof HTMLElement)) throw new Error('missing menu item ' + label);
          item.dispatchEvent(new PointerEvent('pointerover', { bubbles: true, pointerType: 'mouse' }));
          item.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
          await sleep(70);
        };
        const windowsOf = (label, bodyId) => [...document.querySelectorAll('.float-dialog')].filter((dialog) =>
          (dialog.textContent || '').includes(label) && dialog.getAttribute('data-body-id') === String(bodyId),
        );
        await openContext(bodyA);
        const labels = [...document.querySelectorAll('.menu-item')].map((button) => (button.textContent || '').replace(/\\s+/g, ' ').trim());
        if (!labels.some((label) => label.includes('Удалить')) || !labels.some((label) => label.includes('Внешний вид'))) {
          return { error: 'context menu structure mismatch' };
        }
        if (!labels.some((label) => label.includes('Текст')) || !labels.some((label) => label.includes('Материал'))) {
          return { error: 'box context menu missing text or material' };
        }
        const geometry = [...document.querySelectorAll('.menu-branch .menu-item')].find((button) => (button.textContent || '').includes('Геометрия'));
        if (!(geometry instanceof HTMLElement)) return { error: 'geometry submenu missing' };
        geometry.parentElement?.dispatchEvent(new PointerEvent('pointerover', { bubbles: true }));
        geometry.parentElement?.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
        await sleep(40);
        const pin = [...document.querySelectorAll('.submenu .menu-item')].find((button) => (button.textContent || '').includes('Прикрепить к фону'));
        if (!(pin instanceof HTMLElement)) return { error: 'pin action missing for dynamic body' };
        const weld = [...document.querySelectorAll('.submenu .menu-item')].find((button) => (button.textContent || '').includes('Склеить вместе'));
        if (weld) return { error: 'single-body menu should hide weld' };

        await hoverItem('Материал');
        if (!document.querySelector('.menu')) return { error: 'hover closed the context menu' };
        let materialWindows = windowsOf('Материал', bodyA.id);
        if (materialWindows.length !== 1 || materialWindows[0].getAttribute('data-attached') !== '1') {
          return { error: 'hover did not attach material dialog' };
        }
        if ((materialWindows[0].querySelector('strong')?.textContent || '').trim() !== 'Материал') {
          return { error: 'attached material title is not generic' };
        }
        const menuEl = document.querySelector('.menu:not(.submenu)');
        if (!(menuEl instanceof HTMLElement)) return { error: 'context menu missing during hover' };
        const hoverLeave = (el) => el.dispatchEvent(new PointerEvent('pointerleave', { bubbles: false, pointerType: 'mouse' }));
        const hoverEnter = (el) => el.dispatchEvent(new PointerEvent('pointerenter', { bubbles: false, pointerType: 'mouse' }));
        hoverLeave(menuEl);
        await sleep(80);
        if (!document.querySelector('.float-dialog.attached')) return { error: 'attached dialog closed before hover delay' };
        hoverEnter(materialWindows[0]);
        await sleep(220);
        if (!document.querySelector('.float-dialog.attached') || !document.querySelector('.menu')) {
          return { error: 'moving from menu to dialog closed the cluster' };
        }
        hoverLeave(menuEl);
        hoverLeave(materialWindows[0]);
        await sleep(220);
        if (document.querySelector('.float-dialog.attached')) return { error: 'leaving menu and dialog did not close attached dialog' };
        if (!document.querySelector('.menu')) return { error: 'leaving cluster closed the context menu' };
        await hoverItem('Материал');
        materialWindows = windowsOf('Материал', bodyA.id);
        if (materialWindows.length !== 1 || materialWindows[0].getAttribute('data-attached') !== '1') {
          return { error: 'material dialog did not reopen after hover leave' };
        }
        const density = materialWindows[0].querySelector('[data-field="density"] input[type="range"]');
        if (!(density instanceof HTMLInputElement)) return { error: 'density slider missing' };
        const setValue = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value')?.set;
        setValue?.call(density, '3.5');
        density.dispatchEvent(new Event('input', { bubbles: true }));
        density.dispatchEvent(new Event('change', { bubbles: true }));
        await sleep(240);
        if (!document.querySelector('.menu')) return { error: 'slider interaction closed the menu' };
        if (materialWindows[0].getAttribute('data-attached') !== '1') return { error: 'slider detached the dialog' };
        const afterDensity = (await window.physim.captureScene()).bodies.find((body) => body.id === bodyA.id);
        if (!afterDensity || Math.abs(afterDensity.density - 3.5) > 1e-3) {
          return { error: 'density was not applied: ' + String(afterDensity?.density) };
        }
        const area = bodyA.halfWidth * bodyA.halfHeight * 4;
        if (Math.abs(afterDensity.mass - 3.5 * area) > 2e-3) return { error: 'mass was not recomputed from density' };
        const massField = materialWindows[0].querySelector('[data-field="mass"] input[type="number"]');
        if (!(massField instanceof HTMLInputElement) || Math.abs(Number(massField.value) - afterDensity.mass) > 0.06) {
          return { error: 'mass field did not follow density' };
        }

        const titlebar = materialWindows[0].querySelector('.float-titlebar');
        if (!(titlebar instanceof HTMLElement)) return { error: 'titlebar missing' };
        const dialogRect = materialWindows[0].getBoundingClientRect();
        titlebar.dispatchEvent(new PointerEvent('pointerdown', {
          bubbles: true, clientX: dialogRect.left + 24, clientY: dialogRect.top + 10, button: 0, pointerId: 7, pointerType: 'mouse',
        }));
        window.dispatchEvent(new PointerEvent('pointermove', {
          bubbles: true, clientX: dialogRect.left + 48, clientY: dialogRect.top + 28, button: 0, pointerId: 7, pointerType: 'mouse',
        }));
        await sleep(40);
        if (document.querySelector('.menu')) return { error: 'title drag did not close the menu' };
        materialWindows = windowsOf('Материал', bodyA.id);
        if (materialWindows.length !== 1 || materialWindows[0].getAttribute('data-attached') !== '0') {
          return { error: 'title drag did not detach the dialog' };
        }
        materialWindows[0].dispatchEvent(new PointerEvent('pointerleave', { bubbles: false, pointerType: 'mouse' }));
        await sleep(220);
        if (windowsOf('Материал', bodyA.id).length !== 1) return { error: 'independent dialog closed on pointer leave' };
        const detachedId = materialWindows[0].getAttribute('data-window-id');

        await openContext(bodyA);
        await hoverItem('Материал');
        materialWindows = windowsOf('Материал', bodyA.id);
        if (materialWindows.length !== 1 || materialWindows[0].getAttribute('data-window-id') !== detachedId) {
          return { error: 'identical material dialog duplicated instead of raising the existing window' };
        }

        const firstDensity = materialWindows[0].querySelector('[data-field="density"] input[type="number"]');
        if (!(firstDensity instanceof HTMLInputElement)) return { error: 'density input missing' };
        firstDensity.focus();
        setValue?.call(firstDensity, '1.25');
        firstDensity.dispatchEvent(new Event('input', { bubbles: true }));
        firstDensity.dispatchEvent(new Event('change', { bubbles: true }));
        firstDensity.blur();
        await sleep(200);
        const syncedBody = (await window.physim.captureScene()).bodies.find((body) => body.id === bodyA.id);
        const synced = windowsOf('Материал', bodyA.id).map((dialog) => {
          const input = dialog.querySelector('[data-field="density"] input[type="number"]');
          return input instanceof HTMLInputElement ? input.value : '';
        });
        if (!syncedBody || Math.abs(syncedBody.density - 1.25) > 1e-4 || synced.length !== 1 || synced[0] !== '1.25') {
          return { error: 'material window did not apply density' };
        }

        const pointB = toClient(bodyB.x, bodyB.y);
        canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: pointB.x, clientY: pointB.y, button: 0, pointerId: 1 }));
        canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: pointB.x, clientY: pointB.y, button: 0, pointerId: 1 }));
        await sleep(80);
        if (windowsOf('Материал', bodyA.id).length !== 1) return { error: 'selection change retargeted open dialogs' };

        await openContext(bodyA);
        await hoverItem('Материал');
        const glass = document.querySelector('[data-preset="glass"]');
        if (!(glass instanceof HTMLElement)) return { error: 'glass preset missing' };
        glass.click();
        await sleep(160);
        await hoverItem('Внешний вид');
        if (document.querySelector('.float-dialog.attached')?.textContent?.includes('Материал')) {
          return { error: 'previous attached category stayed open' };
        }
        const appearance = windowsOf('Внешний вид', bodyA.id)[0];
        if (!(appearance instanceof HTMLElement)) return { error: 'appearance dialog missing' };
        if ((appearance.querySelector('strong')?.textContent || '').trim() !== 'Внешний вид') {
          return { error: 'appearance dialog title is not generic' };
        }
        const color = appearance.querySelector('input[type="color"]');
        const border = appearance.querySelector('input[type="checkbox"]');
        if (!(color instanceof HTMLInputElement) || !(border instanceof HTMLInputElement)) return { error: 'appearance controls missing' };
        if (color.value.toLowerCase() !== '#a8d7e7') return { error: 'appearance color did not follow preset' };
        if (border.checked) border.click();
        await sleep(180);
        const appeared = (await window.physim.captureScene()).bodies.find((body) => body.id === bodyA.id);
        if (!appeared || appeared.showBorder !== false || appeared.color.r !== 0xa8) return { error: 'appearance was not applied' };

        await hoverItem('Текст');
        const textDialog = windowsOf('Текст', bodyA.id)[0];
        if ((textDialog?.querySelector('strong')?.textContent || '').trim() !== 'Текст') {
          return { error: 'text dialog title is not generic' };
        }
        const textarea = textDialog?.querySelector('textarea');
        if (!(textarea instanceof HTMLTextAreaElement)) return { error: 'text dialog missing' };
        const setText = Object.getOwnPropertyDescriptor(HTMLTextAreaElement.prototype, 'value')?.set;
        setText?.call(textarea, 'ящик');
        textarea.dispatchEvent(new Event('input', { bubbles: true }));
        await sleep(180);
        const labeled = (await window.physim.captureScene()).bodies.find((body) => body.id === bodyA.id);
        if (!labeled || labeled.text !== 'ящик') return { error: 'text was not applied' };

        await window.physim.destroyBody(bodyA.id);
        await sleep(220);
        if (windowsOf('Материал', bodyA.id).length !== 0 || windowsOf('Текст', bodyA.id).length !== 0) {
          return { error: 'deleted body windows stayed open' };
        }
        return { ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (dialogs.error || !dialogs.ok) {
      throw new Error(dialogs.error || 'dialog tests failed');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const liveId = native.spawnBody({ shape: 0, kind: 0, x: 0, y: 18, radius: 0.7 });
    const liveMate = native.spawnBody({ shape: 0, kind: 0, x: 3.2, y: 18, radius: 0.55 });
    if (liveId <= 0 || liveMate <= 0) {
      throw new Error('live property spawn failed');
    }
    const liveUi = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const canvas = document.querySelector('canvas');
        if (!(canvas instanceof HTMLCanvasElement)) return { error: 'canvas missing' };
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (button instanceof HTMLElement) button.click();
        };
        clickTitle('Вписать сцену');
        clickTitle('Перетаскивание');
        await sleep(120);
        const fieldValue = (dialog, field) => {
          const input = dialog?.querySelector('[data-field="' + field + '"] input[type="number"]');
          return input instanceof HTMLInputElement ? Number(input.value) : NaN;
        };
        const infoValue = (dialog, label) => {
          const row = [...(dialog?.querySelectorAll('dt') ?? [])].find((item) => (item.textContent || '') === label);
          return row?.nextElementSibling?.textContent || '';
        };
        const openBodyMenu = async (id) => {
          const capture = await window.physim.captureScene();
          const body = capture.bodies.find((item) => item.id === id);
          if (!body) throw new Error('live body missing');
          const rect = canvas.getBoundingClientRect();
          const camera = window.physimDebug?.camera?.() ?? { x: 0, y: 30, pixelsPerMeter: 10 };
          const point = {
            x: rect.left + (body.x - camera.x) * camera.pixelsPerMeter + rect.width * 0.5,
            y: rect.top + rect.height * 0.5 - (body.y - camera.y) * camera.pixelsPerMeter,
          };
          canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: point.x, clientY: point.y, button: 2 }));
          await sleep(60);
        };
        const choose = async (label) => {
          const item = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes(label));
          if (!(item instanceof HTMLElement)) throw new Error('missing ' + label);
          item.click();
          await sleep(80);
        };
        await openBodyMenu(${liveId});
        await choose('Скорости');
        await openBodyMenu(${liveId});
        await choose('Информация');
        const velocity = [...document.querySelectorAll('.float-dialog')].find((dialog) => (dialog.textContent || '').includes('Скорости'));
        const info = [...document.querySelectorAll('.float-dialog')].find((dialog) => (dialog.textContent || '').includes('Информация'));
        if (!(velocity instanceof HTMLElement) || !(info instanceof HTMLElement)) return { error: 'live dialogs missing' };
        const vy0 = fieldValue(velocity, 'vy');
        await window.physim.setPaused(false);
        await sleep(700);
        const vy1 = fieldValue(velocity, 'vy');
        const infoVy = infoValue(info, 'Vy');
        if (!(vy1 < vy0 - 0.4) || !infoVy.includes('-')) return { error: 'live velocity windows stayed frozen: ' + vy0 + ' -> ' + vy1 + ' / ' + infoVy };
        await window.physim.setPaused(true);
        await sleep(200);
        const pausedVy = fieldValue(velocity, 'vy');
        await sleep(280);
        if (Math.abs(fieldValue(velocity, 'vy') - pausedVy) > 1e-3) return { error: 'paused velocity kept changing: ' + pausedVy + ' -> ' + fieldValue(velocity, 'vy') };
        const vxInput = velocity.querySelector('[data-field="vx"] input[type="number"]');
        if (!(vxInput instanceof HTMLInputElement)) return { error: 'vx field missing' };
        vxInput.focus();
        const setter = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value')?.set;
        setter?.call(vxInput, '4.5');
        vxInput.dispatchEvent(new Event('input', { bubbles: true }));
        await window.physim.setPaused(false);
        await sleep(250);
        if (vxInput.value !== '4.5') return { error: 'snapshot overwrote active velocity input' };
        vxInput.blur();
        await sleep(160);
        await window.physim.setPaused(true);
        await sleep(80);
        if (Math.abs(fieldValue(velocity, 'vx') - 4.5) > 0.05) return { error: 'edited vx was not applied: ' + fieldValue(velocity, 'vx') };
        await window.physim.editorOp({ kind: 'velocity', velocities: [{ id: ${liveId}, vx: 3, vy: 4 }] });
        await sleep(160);
        const speedInput = velocity.querySelector('[data-field="speed"] input[type="number"]');
        if (!(speedInput instanceof HTMLInputElement)) return { error: 'speed field missing' };
        setter?.call(speedInput, '10');
        speedInput.dispatchEvent(new Event('input', { bubbles: true }));
        speedInput.dispatchEvent(new Event('blur', { bubbles: true }));
        await sleep(180);
        const afterSpeed = (await window.physim.captureScene()).bodies.find((body) => body.id === ${liveId});
        if (!afterSpeed || Math.abs(afterSpeed.vx - 6) > 0.15 || Math.abs(afterSpeed.vy - 8) > 0.15) {
          return { error: 'speed edit used stale components: ' + afterSpeed?.vx + ',' + afterSpeed?.vy };
        }
        const stop = [...velocity.querySelectorAll('button')].find((button) => (button.textContent || '').includes('Остановить'));
        if (!(stop instanceof HTMLElement)) return { error: 'stop button missing' };
        stop.click();
        await sleep(160);
        if (Math.abs(fieldValue(velocity, 'vx')) > 0.05 || Math.abs(fieldValue(velocity, 'vy')) > 0.05) {
          return { error: 'stop did not clear displayed velocity' };
        }
        await window.physim.setPaused(false);
        await sleep(500);
        if (!(fieldValue(velocity, 'vy') < -0.3)) return { error: 'body did not resume after stop' };
        await window.physim.setPaused(true);
        await window.physim.stepOnce();
        await sleep(120);
        await openBodyMenu(${liveMate});
        await choose('Скорости');
        const velocityWindows = [...document.querySelectorAll('.float-dialog')].filter((dialog) => (dialog.textContent || '').includes('Скорости'));
        if (velocityWindows.length < 2) return { error: 'second velocity window missing' };
        await window.physim.destroyBody(${liveMate});
        await sleep(220);
        if ([...document.querySelectorAll('.float-dialog')].some((dialog) => dialog.getAttribute('data-body-id') === String(${liveMate}))) {
          return { error: 'deleted body left a live window' };
        }
        const sample = async () => {
          const before = await window.physim.getCommandStats();
          await sleep(500);
          const after = await window.physim.getCommandStats();
          const snap = await window.physim.getSnapshot();
          const bytes = snap instanceof ArrayBuffer ? snap.byteLength : snap.length;
          return { getFrameMs: after.frameCopyMs - before.frameCopyMs, copies: after.frameCopies - before.frameCopies, bytes };
        };
        const opened = await sample();
        document.querySelectorAll('.float-dialog button').forEach((button) => {
          if ((button.textContent || '').includes('×') || button.getAttribute('title') === 'Закрыть') button.click();
        });
        await sleep(160);
        const closed = await sample();
        return { ok: true, opened, closed };
      })()
    `)) as { ok?: boolean; error?: string };
    if (liveUi.error || !liveUi.ok) {
      throw new Error(liveUi.error || 'live property tests failed');
    }
    result.liveWindows = { opened: (liveUi as { opened?: unknown }).opened, closed: (liveUi as { closed?: unknown }).closed };

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const motorBody = native.spawnBody({ shape: 0, kind: 0, x: 0, y: 8, radius: 0.8 });
    const motorJoint = native.createJoint({
      kind: 'revolute',
      bodyA: 0,
      bodyB: motorBody,
      anchorAx: 0,
      anchorAy: 8,
      anchorBx: 0,
      anchorBy: 8,
    });
    if (motorBody <= 0 || motorJoint <= 0 || !native.setJointProperties(motorJoint, { enableMotor: true, motorSpeed: Math.PI, maxMotorForce: 400 })) {
      throw new Error('motor fixture failed');
    }
    await sleep(160);
    const motorUi = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const canvas = document.querySelector('canvas');
        if (!(canvas instanceof HTMLCanvasElement)) return { error: 'canvas missing' };
        const clickTitle = (title) => document.querySelector('button[title="' + title + '"]')?.click();
        clickTitle('Вписать сцену');
        await sleep(100);
        const capture = await window.physim.captureScene();
        const body = capture.bodies.find((item) => item.id === ${motorBody});
        if (!body) return { error: 'motor body missing' };
        const rect = canvas.getBoundingClientRect();
        const camera = window.physimDebug?.camera?.() ?? { x: 0, y: 30, pixelsPerMeter: 10 };
        const point = {
          x: rect.left + (body.x - camera.x) * camera.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (body.y - camera.y) * camera.pixelsPerMeter,
        };
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: point.x, clientY: point.y, button: 2 }));
        await sleep(60);
        const labels = [...document.querySelectorAll('.menu-item')].map((button) => (button.textContent || '').trim());
        const props = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Свойства'));
        if (!(props instanceof HTMLElement)) return { error: 'joint properties missing: ' + labels.join('|') + ' sel=' + JSON.stringify(window.physimDebug?.selection?.()) };
        props.click();
        await sleep(80);
        const dialog = document.querySelector('.float-dialog[data-window-id="joint-props"]');
        const speed = dialog?.querySelector('[data-field="speed"] input[type="number"]');
        const force = dialog?.querySelector('[data-field="force"] input[type="number"]');
        if (!(speed instanceof HTMLInputElement) || !(force instanceof HTMLInputElement)) return { error: 'motor fields missing: ' + (dialog?.textContent || 'no dialog') };
        const setter = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value')?.set;
        setter?.call(speed, '-1500');
        speed.dispatchEvent(new Event('input', { bubbles: true }));
        speed.dispatchEvent(new Event('blur', { bubbles: true }));
        setter?.call(force, '12000');
        force.dispatchEvent(new Event('input', { bubbles: true }));
        force.dispatchEvent(new Event('blur', { bubbles: true }));
        await sleep(180);
        const saved = (await window.physim.captureScene()).joints?.find((joint) => joint.id === ${motorJoint});
        if (!saved || saved.motorSpeed > -100 || saved.motorSpeed < -200 || saved.maxMotorForce < 11000) {
          return { error: 'extended motor range was rejected: ' + saved?.motorSpeed + ' / ' + saved?.maxMotorForce };
        }
        const reverse = [...(dialog?.querySelectorAll('button') ?? [])].find((button) => (button.textContent || '').includes('Обратное направление'));
        reverse?.click();
        await sleep(120);
        await window.physim.setPaused(false);
        await sleep(700);
        const actual = dialog?.textContent || '';
        if (!actual.includes('Фактическая относительная скорость')) return { error: 'actual motor speed missing' };
        const rpm = Number((actual.match(/Фактическая относительная скорость: (-?[0-9.]+)/) || [])[1]);
        if (!Number.isFinite(rpm) || Math.abs(rpm) < 1) return { error: 'actual motor speed stayed zero: ' + actual };
        await window.physim.setPaused(true);
        const brake = [...(dialog?.querySelectorAll('label') ?? [])].find((label) => (label.textContent || '').includes('Тормоз'));
        brake?.querySelector('input')?.click();
        await sleep(160);
        if (!(dialog?.textContent || '').includes('эффективная цель: 0')) return { error: 'brake target was not shown as zero' };
        const kept = (await window.physim.captureScene()).joints?.find((joint) => joint.id === ${motorJoint});
        if (!kept || Math.abs(kept.motorSpeed) < 100) return { error: 'brake overwrote stored motor speed' };
        return { ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (motorUi.error || !motorUi.ok) {
      throw new Error(motorUi.error || 'motor ui tests failed');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const saveBodyId = native.spawnBody({ shape: 1, kind: 0, x: 0.1, y: 1.2, halfWidth: 0.5, halfHeight: 0.3 });
    if (saveBodyId <= 0) {
      throw new Error('save test spawn failed');
    }
    const uiSavePath = path.join(userData, 'editor-save.physcene');
    await session.saveManual(uiSavePath, { x: 0.5, y: 3.5, pixelsPerMeter: 44 });
    const openedForSave = await session.openFile(uiSavePath);
    if (!openedForSave.ok) {
      throw new Error(openedForSave.error);
    }
    await sleep(80);
    if (native.captureScene().bodies.length === 0) {
      throw new Error('opened save scene is empty');
    }

    const saveUi = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const canvas = document.querySelector('canvas');
        if (!(canvas instanceof HTMLCanvasElement)) return { error: 'canvas missing' };
        const frameBefore = await window.physim.getFrame(0);
        const cameraBefore = {
          paused: new DataView(frameBefore.snapshot instanceof ArrayBuffer ? frameBefore.snapshot : frameBefore.snapshot.buffer).getUint32(24, true) !== 0,
        };
        const play = document.querySelector('button[title="Пуск / пауза · Space"]');
        if (!(play instanceof HTMLElement)) return { error: 'play button missing' };
        if (cameraBefore.paused) {
          play.click();
          await sleep(80);
        }
        const runningSnap = await window.physim.getSnapshot();
        const runningView = new DataView(runningSnap instanceof ArrayBuffer ? runningSnap : runningSnap.buffer);
        if (runningView.getUint32(24, true) !== 0) return { error: 'could not start simulation' };
        const save = document.querySelector('button[title="Сохранить · Ctrl+S"]');
        if (!(save instanceof HTMLElement)) return { error: 'save button missing' };
        save.click();
        await sleep(250);
        const afterRunSave = await window.physim.getSnapshot();
        const afterRunView = new DataView(afterRunSave instanceof ArrayBuffer ? afterRunSave : afterRunSave.buffer);
        if (afterRunView.getUint32(24, true) !== 0) return { error: 'save paused a running simulation' };

        play.click();
        await sleep(80);
        const pausedSnap = await window.physim.getSnapshot();
        const pausedView = new DataView(pausedSnap instanceof ArrayBuffer ? pausedSnap : pausedSnap.buffer);
        if (pausedView.getUint32(24, true) === 0) return { error: 'could not pause simulation' };

        const dragTool = document.querySelector('button[title="Перетаскивание"]');
        if (dragTool instanceof HTMLElement) dragTool.click();
        const rect = canvas.getBoundingClientRect();
        canvas.dispatchEvent(new PointerEvent('pointerdown', {
          bubbles: true, clientX: rect.left + rect.width * 0.5, clientY: rect.top + rect.height * 0.45,
          button: 2, buttons: 2, pointerId: 1, pointerType: 'mouse',
        }));
        canvas.dispatchEvent(new PointerEvent('pointerup', {
          bubbles: true, clientX: rect.left + rect.width * 0.5, clientY: rect.top + rect.height * 0.45,
          button: 2, buttons: 0, pointerId: 1, pointerType: 'mouse',
        }));
        canvas.dispatchEvent(new MouseEvent('contextmenu', {
          bubbles: true, clientX: rect.left + rect.width * 0.5, clientY: rect.top + rect.height * 0.45, button: 2,
        }));
        await sleep(80);
        const materialItem = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Материал'));
        if (materialItem instanceof HTMLElement) {
          materialItem.dispatchEvent(new PointerEvent('pointerenter', { bubbles: false, pointerType: 'mouse' }));
          await sleep(80);
        }
        const objectDialog = '.float-dialog[data-body-id]:not([data-body-id=""])';
        const dialogBefore = document.querySelector(objectDialog);
        const toolBefore = document.querySelector('button[title="Перемещение"]')?.className ?? '';
        const cameraBeforeSave = document.querySelector('#status span')?.textContent ?? '';
        save.click();
        await sleep(250);
        const afterPauseSave = await window.physim.getSnapshot();
        const afterPauseView = new DataView(afterPauseSave instanceof ArrayBuffer ? afterPauseSave : afterPauseSave.buffer);
        if (afterPauseView.getUint32(24, true) === 0) return { error: 'save resumed a paused simulation' };
        if (dialogBefore && !document.querySelector(objectDialog)) return { error: 'save closed object dialog' };
        const toolAfter = document.querySelector('button[title="Перемещение"]')?.className ?? '';
        if (toolBefore !== toolAfter) return { error: 'save changed editor tool' };
        const cameraAfterSave = document.querySelector('#status span')?.textContent ?? '';
        if (cameraBeforeSave !== cameraAfterSave) return { error: 'save changed camera scale' };

        const created = await window.physim.captureScene();
        const body = created.bodies[0];
        if (!body) return { error: 'save scene body missing: ' + created.bodies.length };
        if (!await window.physim.setBodyMaterial(body.id, { density: 1.8 })) return { error: 'density patch failed' };
        if (!await window.physim.setBodyMaterial(body.id, { friction: 0.62 })) return { error: 'friction patch failed' };
        if (!await window.physim.setBodyMaterial(body.id, { restitution: 0.27 })) return { error: 'restitution patch failed' };
        const patched = (await window.physim.captureScene()).bodies.find((item) => item.id === body.id);
        if (!patched || Math.abs(patched.density - 1.8) > 1e-4 || Math.abs(patched.friction - 0.62) > 1e-4 || Math.abs(patched.restitution - 0.27) > 1e-4) {
          return { error: 'ui material patches lost neighboring fields' };
        }
        if (!await window.physim.setBodyAppearance(body.id, { color: { r: 11, g: 22, b: 33 } })) return { error: 'color patch failed' };
        if (!await window.physim.setBodyAppearance(body.id, { showBorder: false })) return { error: 'border patch failed' };
        if (!await window.physim.setBodyAppearance(body.id, { text: 'keep' })) return { error: 'text patch failed' };
        const appeared = (await window.physim.captureScene()).bodies.find((item) => item.id === body.id);
        if (!appeared || appeared.color.r !== 11 || appeared.showBorder !== false || appeared.text !== 'keep') {
          return { error: 'ui appearance patches lost neighboring fields' };
        }

        const rebuildsBefore = window.physimDebug?.rendererStats?.().rebuildCount ?? -1;
        await window.physim.setPaused(true);
        if (!await window.physim.setBodyMaterial(body.id, { density: 2.4 })) return { error: 'paused density patch failed' };
        await sleep(80);
        await window.physim.setPaused(false);
        if (!await window.physim.setBodyMaterial(body.id, { friction: 0.48 })) return { error: 'running friction patch failed' };
        await sleep(80);
        const rebuildsAfterMaterial = window.physimDebug?.rendererStats?.().rebuildCount ?? -1;
        if (rebuildsBefore >= 0 && rebuildsAfterMaterial !== rebuildsBefore) {
          return { error: 'material edit rebuilt graphics' };
        }
        if (!await window.physim.setBodyAppearance(body.id, { color: { r: 90, g: 40, b: 20 } })) return { error: 'color patch failed' };
        if (!await window.physim.setBodyAppearance(body.id, { showBorder: true })) return { error: 'border patch failed' };
        if (!await window.physim.setBodyAppearance(body.id, { text: 'edge' })) return { error: 'text patch failed' };
        await sleep(80);
        const rebuildsAfterAppearance = window.physimDebug?.rendererStats?.().rebuildCount ?? -1;
        if (rebuildsBefore >= 0 && rebuildsAfterAppearance !== rebuildsBefore) {
          return { error: 'appearance edit rebuilt graphics' };
        }
        const savedAfterEdit = await window.physim.captureScene();
        const savedBody = savedAfterEdit.bodies.find((item) => item.id === body.id);
        if (!savedBody || Math.abs(savedBody.density - 2.4) > 1e-4 || savedBody.text !== 'edge' || savedBody.showBorder !== true) {
          return { error: 'edited properties were not captured' };
        }
        await window.physim.setPaused(true);

        const newScene = document.querySelector('button[title="Новая сцена · Ctrl+N"]');
        if (!(newScene instanceof HTMLElement)) return { error: 'new scene button missing' };
        const bodiesBeforeDialog = (await window.physim.captureScene()).bodies.length;
        newScene.click();
        await sleep(80);
        const dialog = document.querySelector('.float-dialog[data-window-id="new-scene"]');
        if (!(dialog instanceof HTMLElement)) return { error: 'new scene dialog missing' };
        if ((await window.physim.captureScene()).bodies.length !== bodiesBeforeDialog) {
          return { error: 'new scene dialog mutated the current scene' };
        }
        const cancel = document.querySelector('button[data-new-scene-cancel]');
        if (!(cancel instanceof HTMLElement)) return { error: 'new scene cancel missing' };
        cancel.click();
        await sleep(80);
        if ((await window.physim.captureScene()).bodies.length !== bodiesBeforeDialog) {
          return { error: 'canceled new scene changed the world' };
        }
        newScene.click();
        await sleep(80);
        const confirm = document.querySelector('button[data-new-scene-confirm]');
        if (!(confirm instanceof HTMLElement)) return { error: 'new scene confirm missing' };
        confirm.click();
        await sleep(200);
        const newWorld = await window.physim.captureScene();
        if (newWorld.bodies.length !== 0 || Math.abs(newWorld.bounds.minX + 50) > 1e-3 || Math.abs(newWorld.bounds.maxY - 60) > 1e-3) {
          return { error: 'confirmed new scene has wrong world size' };
        }
        if (!newWorld.bounds.walls?.bottom || !newWorld.bounds.walls?.top || !newWorld.bounds.walls?.left || !newWorld.bounds.walls?.right) {
          return { error: 'confirmed new scene walls missing' };
        }
        if (document.querySelector('.float-dialog[data-body-id]:not([data-body-id=""])') || document.querySelector('.menu')) {
          return { error: 'scene replace left dialogs or menu open' };
        }

        await window.physim.setPaused(true);
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (button instanceof HTMLElement) button.click();
        };
        const pointer = (type, x, y, mods = {}) => {
          canvas.dispatchEvent(new PointerEvent(type, {
            bubbles: true, clientX: x, clientY: y, button: 0, buttons: type === 'pointerup' ? 0 : 1, pointerId: 1, pointerType: 'mouse',
            shiftKey: Boolean(mods.shift), ctrlKey: Boolean(mods.ctrl),
          }));
        };
        const drag = async (x0, y0, x1, y1) => {
          pointer('pointerdown', x0, y0);
          await sleep(30);
          pointer('pointermove', x1, y1);
          await sleep(30);
          pointer('pointerup', x1, y1);
          await sleep(120);
        };
        const bodyCount = async () => {
          const snap = await window.physim.getSnapshot();
          return new DataView(snap instanceof ArrayBuffer ? snap : snap.buffer).getUint32(16, true);
        };
        const firstBody = async () => {
          const snap = await window.physim.getSnapshot();
          const view = new DataView(snap instanceof ArrayBuffer ? snap : snap.buffer);
          if (view.getUint32(16, true) < 1) return null;
          return { id: view.getUint32(132, true), x: view.getFloat32(136, true), y: view.getFloat32(140, true) };
        };
        const fittedCamera = async () => {
          clickTitle('Вписать сцену');
          await sleep(80);
          for (let wait = 0; wait < 20 && !window.physimDebug?.camera; wait += 1) {
            await sleep(25);
          }
          const rect = canvas.getBoundingClientRect();
          const camera = window.physimDebug?.camera?.() ?? { x: 0, y: 30, pixelsPerMeter: 10 };
          return { rect, camera };
        };
        const toClient = (wx, wy, camera, rect) => ({
          x: rect.left + (wx - camera.x) * camera.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (wy - camera.y) * camera.pixelsPerMeter,
        });
        clickTitle('Круг');
        let fitted = await fittedCamera();
        let center = toClient(fitted.camera.x, fitted.camera.y, fitted.camera, fitted.rect);
        await drag(center.x, center.y, center.x + 36, center.y);
        let circleBody = await firstBody();
        if (!circleBody) return { error: 'm22 circle missing' };
        const clickCircle = async (tool) => {
          clickTitle(tool);
          fitted = await fittedCamera();
          const pose = (await window.physim.captureScene()).bodies.find((item) => item.id === circleBody.id);
          const point = toClient(pose.x, pose.y, fitted.camera, fitted.rect);
          pointer('pointerdown', point.x, point.y);
          pointer('pointerup', point.x, point.y);
          await sleep(60);
          return window.physimDebug?.selection?.().bodies ?? [];
        };
        for (const tool of ['Круг', 'Прямоугольник', 'Перемещение', 'Вращение', 'Перетаскивание']) {
          const selected = await clickCircle(tool);
          if (!selected.includes(circleBody.id)) return { error: tool + ' click did not select' };
        }
        clickTitle('Круг');
        fitted = await fittedCamera();
        const empty = toClient(fitted.camera.x + 8, fitted.camera.y + 6, fitted.camera, fitted.rect);
        pointer('pointerdown', empty.x, empty.y);
        pointer('pointerup', empty.x, empty.y);
        await sleep(60);
        if ((await bodyCount()) !== 1) return { error: 'short circle click created a body' };
        if ((window.physimDebug?.selection?.().bodies ?? []).length !== 0) return { error: 'empty circle click kept selection' };
        const poseBeforeClick = (await window.physim.captureScene()).bodies.find((item) => item.id === circleBody.id);
        clickTitle('Перетаскивание');
        fitted = await fittedCamera();
        const dragPoint = toClient(poseBeforeClick.x, poseBeforeClick.y, fitted.camera, fitted.rect);
        pointer('pointerdown', dragPoint.x, dragPoint.y);
        pointer('pointerup', dragPoint.x, dragPoint.y);
        await sleep(80);
        const poseAfterClick = (await window.physim.captureScene()).bodies.find((item) => item.id === circleBody.id);
        if (!poseAfterClick || Math.hypot(poseAfterClick.x - poseBeforeClick.x, poseAfterClick.y - poseBeforeClick.y) > 0.02) {
          return { error: 'short drag click moved the body' };
        }
        const secondId = await window.physim.spawnBody({ shape: 0, kind: 0, x: poseBeforeClick.x + 10, y: poseBeforeClick.y, radius: 2.2 });
        if (!secondId) return { error: 'second circle missing' };
        for (let wait = 0; wait < 20 && (window.physimDebug?.sceneInfo?.().bodies ?? 0) < 2; wait += 1) {
          await sleep(40);
        }
        clickTitle('Перемещение');
        fitted = await fittedCamera();
        const liveFirst = (await window.physim.captureScene()).bodies.find((item) => item.id === circleBody.id);
        const firstPoint = toClient(liveFirst.x, liveFirst.y, fitted.camera, fitted.rect);
        pointer('pointerdown', firstPoint.x, firstPoint.y);
        pointer('pointerup', firstPoint.x, firstPoint.y);
        await sleep(40);
        const secondPose = (await window.physim.captureScene()).bodies.find((item) => item.id === secondId);
        const secondPoint = toClient(secondPose.x, secondPose.y, fitted.camera, fitted.rect);
        pointer('pointerdown', secondPoint.x, secondPoint.y, { shift: true });
        pointer('pointerup', secondPoint.x, secondPoint.y, { shift: true });
        await sleep(60);
        const grouped = window.physimDebug?.selection?.().bodies ?? [];
        if (!grouped.includes(circleBody.id) || !grouped.includes(secondId)) return { error: 'shift click did not add the second body' };
        pointer('pointerdown', secondPoint.x, secondPoint.y, { ctrl: true });
        pointer('pointerup', secondPoint.x, secondPoint.y, { ctrl: true });
        await sleep(60);
        const withoutSecond = window.physimDebug?.selection?.().bodies ?? [];
        if (!withoutSecond.includes(circleBody.id) || withoutSecond.includes(secondId)) return { error: 'ctrl click did not remove the second body' };
        pointer('pointerdown', secondPoint.x, secondPoint.y, { ctrl: true });
        pointer('pointerup', secondPoint.x, secondPoint.y, { ctrl: true });
        await sleep(60);
        const regrouped = window.physimDebug?.selection?.().bodies ?? [];
        if (!regrouped.includes(circleBody.id) || !regrouped.includes(secondId)) return { error: 'ctrl click did not add the second body' };
        await window.physim.destroyBody(secondId);
        await sleep(80);
        const boxId = await window.physim.spawnBody({ shape: 1, kind: 0, x: poseBeforeClick.x + 10, y: poseBeforeClick.y, halfWidth: 1.2, halfHeight: 1.2 });
        if (!boxId) return { error: 'box for circle menu missing' };
        for (let wait = 0; wait < 20 && (window.physimDebug?.sceneInfo?.().bodies ?? 0) < 2; wait += 1) {
          await sleep(40);
        }
        fitted = await fittedCamera();
        const boxPose = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        const boxPoint = toClient(boxPose.x, boxPose.y, fitted.camera, fitted.rect);
        clickTitle('Перемещение');
        pointer('pointerdown', boxPoint.x, boxPoint.y);
        pointer('pointerup', boxPoint.x, boxPoint.y);
        await sleep(40);
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: boxPoint.x, clientY: boxPoint.y, button: 2 }));
        await sleep(80);
        if (!(window.physimDebug?.selection?.().bodies ?? []).includes(boxId)) return { error: 'rectangle click did not select' };
        const boxCircleItem = [...document.querySelectorAll('.menu-item')].find((button) => ((button.querySelector('.menu-label')?.textContent || button.textContent || '').trim() === 'Круг'));
        if (boxCircleItem) return { error: 'circle menu appeared for a rectangle' };
        window.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, code: 'Escape', key: 'Escape' }));
        await sleep(40);
        await window.physim.destroyBody(boxId);
        await sleep(80);

        const hingePose = (await window.physim.captureScene()).bodies.find((item) => item.id === circleBody.id);
        const hinge = await window.physim.createJoint({
          kind: 'revolute',
          bodyA: 0,
          bodyB: circleBody.id,
          anchorAx: hingePose.x,
          anchorAy: hingePose.y,
          anchorBx: hingePose.x,
          anchorBy: hingePose.y,
        });
        if (!hinge) return { error: 'm22 world hinge missing' };
        clickTitle('Перемещение');
        fitted = await fittedCamera();
        center = toClient(hingePose.x, hingePose.y, fitted.camera, fitted.rect);
        await drag(center.x, center.y, center.x + 30, center.y);
        const movedCapture = await window.physim.captureScene();
        const movedBody = movedCapture.bodies.find((item) => item.id === circleBody.id);
        const movedJoint = (movedCapture.joints || []).find((item) => item.id === hinge);
        if (!movedBody || !movedJoint || Math.abs(movedJoint.localAnchorAx - movedBody.x) > 0.05 || Math.abs(movedJoint.localAnchorAy - movedBody.y) > 0.05) {
          return { error: 'paused move left the world hinge behind' };
        }

        const movedPoint = toClient(movedBody.x, movedBody.y, fitted.camera, fitted.rect);
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: movedPoint.x, clientY: movedPoint.y, button: 2 }));
        await sleep(80);
        const circleItem = [...document.querySelectorAll('.menu-item')].find((button) => ((button.querySelector('.menu-label')?.textContent || button.textContent || '').trim() === 'Круг'));
        if (!(circleItem instanceof HTMLElement)) return { error: 'circle menu missing' };
        circleItem.dispatchEvent(new PointerEvent('pointerover', { bubbles: true, pointerType: 'mouse' }));
        circleItem.dispatchEvent(new PointerEvent('pointerenter', { bubbles: false, pointerType: 'mouse' }));
        circleItem.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
        await sleep(120);
        const circleDialog = [...document.querySelectorAll('.float-dialog')].find((dialog) => (dialog.querySelector('strong')?.textContent || '').trim() === 'Круг');
        if (!circleDialog) return { error: 'circle dialog missing' };
        const radiusInput = circleDialog.querySelector('[data-field="radius"] input');
        const radiusUnit = circleDialog.querySelector('[data-field="radius"] .unit');
        const radiusBody = (await window.physim.captureScene()).bodies.find((item) => item.id === circleBody.id);
        const shownMeters = (input, unitNode, meters) => {
          if (!(input instanceof HTMLInputElement)) return false;
          const unit = (unitNode?.textContent || '') === 'см' ? 100 : 1;
          const tolerance = unit === 100 ? 6e-5 : 0.006;
          return Math.abs(Number(input.value) / unit - meters) <= tolerance;
        };
        if (!radiusBody || !shownMeters(radiusInput, radiusUnit, radiusBody.radius) || (radiusUnit?.textContent || '') !== (Math.abs(radiusBody.radius) < 1 ? 'см' : 'м')) {
          return { error: 'radius display lost geometric precision' };
        }
        if (!await window.physim.setBodyCircle(circleBody.id, { radius: 0.23757 })) return { error: 'radius patch failed' };
        await sleep(80);
        const shown = circleDialog.querySelector('[data-field="radius"] input');
        const shownUnit = circleDialog.querySelector('[data-field="radius"] .unit');
        if (!shownMeters(shown, shownUnit, 0.23757) || shown.value === '0.2' || shown.value === '0.24' || (shownUnit?.textContent || '') !== 'см') {
          return { error: 'radius display lost geometric precision' };
        }
        const stored = (await window.physim.captureScene()).bodies.find((item) => item.id === circleBody.id);
        if (!stored || Math.abs(stored.radius - 0.23757) > 1e-5) return { error: 'display rounding rewrote radius' };
        return { ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (saveUi.error || !saveUi.ok) {
      throw new Error(saveUi.error || 'save/state tests failed');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(200);
    const ux = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (!(button instanceof HTMLElement)) throw new Error('missing ' + title);
          button.click();
        };
        const canvas = document.querySelector('canvas');
        if (!(canvas instanceof HTMLCanvasElement)) return { error: 'canvas missing' };
        const pointer = (type, x, y, button = 0) => canvas.dispatchEvent(new PointerEvent(type, {
          bubbles: true, clientX: x, clientY: y, button, buttons: type === 'pointerup' ? 0 : button === 2 ? 2 : 1, pointerId: 1, pointerType: 'mouse',
        }));
        const fittedCamera = async () => {
          clickTitle('Вписать сцену');
          await sleep(80);
          const rect = canvas.getBoundingClientRect();
          const camera = window.physimDebug?.camera?.() ?? { x: 0, y: 30, pixelsPerMeter: 10 };
          return { rect, camera };
        };
        const toClient = (wx, wy, camera, rect) => ({
          x: rect.left + (wx - camera.x) * camera.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (wy - camera.y) * camera.pixelsPerMeter,
        });
        const sameCamera = (a, b) => Math.abs(a.x - b.x) < 1e-6 && Math.abs(a.y - b.y) < 1e-6 && Math.abs(a.pixelsPerMeter - b.pixelsPerMeter) < 1e-6;
        for (let wait = 0; wait < 40 && !window.physimDebug?.camera; wait += 1) await sleep(50);
        await window.physim.setPaused(true);
        let fitted = await fittedCamera();
        const beforeCreate = window.physimDebug.camera();
        const first = await window.physim.spawnBody({ shape: 0, kind: 0, x: 1.4, y: 5.4, radius: 0.5 });
        await sleep(200);
        if (!sameCamera(beforeCreate, window.physimDebug.camera())) return { error: 'creating the first body moved the camera' };
        const second = await window.physim.spawnBody({ shape: 1, kind: 0, x: -2.2, y: 6.1, halfWidth: 0.4, halfHeight: 0.3, angle: 0.3 });
        await sleep(160);
        if (!sameCamera(beforeCreate, window.physimDebug.camera())) return { error: 'creating a later body moved the camera' };
        const hinge = await window.physim.createJoint({ kind: 'revolute', bodyA: first, bodyB: second, anchorAx: 1.4, anchorAy: 5.4, anchorBx: -2.2, anchorBy: 6.1 });
        await sleep(160);
        if (!hinge || !sameCamera(beforeCreate, window.physimDebug.camera())) return { error: 'creating a joint moved the camera' };

        const snapButton = document.querySelector('button[title="Привязка к сетке"]');
        if (!(snapButton instanceof HTMLElement)) return { error: 'snap button missing' };
        if (snapButton.classList.contains('active')) return { error: 'snap should start disabled' };
        clickTitle('Перемещение');
        let pose = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        let point = toClient(pose.x, pose.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 28, point.y - 18);
        pointer('pointerup', point.x + 28, point.y - 18);
        await sleep(80);
        const unsnapped = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        if (!unsnapped || (Math.abs(unsnapped.x - Math.round(unsnapped.x)) < 1e-4 && Math.abs(unsnapped.y - Math.round(unsnapped.y)) < 1e-4 && Math.abs(unsnapped.x - 1.4) < 1e-3)) {
          return { error: 'move without snap stayed on the original point' };
        }

        snapButton.click();
        await sleep(40);
        fitted = await fittedCamera();
        pose = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        point = toClient(pose.x, pose.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 36, point.y - 24);
        pointer('pointerup', point.x + 36, point.y - 24);
        await sleep(80);
        const snapped = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        const moveStep = 2 ** Math.ceil(Math.log2(40 / fitted.camera.pixelsPerMeter));
        const onGrid = (value) => Math.abs(value / moveStep - Math.round(value / moveStep)) < 1e-4;
        if (!snapped || !onGrid(snapped.x) || !onGrid(snapped.y)) {
          return { error: 'snap move did not land on the visible grid' };
        }

        const boxId = await window.physim.spawnBody({ shape: 1, kind: 0, x: 2.2, y: 4.3, halfWidth: 0.5, halfHeight: 1, angle: 0 });
        await sleep(120);
        const zoomRect = canvas.getBoundingClientRect();
        const zoomX = zoomRect.left + zoomRect.width * 0.5;
        const zoomY = zoomRect.top + zoomRect.height * 0.5;
        for (let zoom = 0; zoom < 40; zoom += 1) {
          const ppm = window.physimDebug.camera().pixelsPerMeter;
          const step = 2 ** Math.ceil(Math.log2(40 / ppm));
          if (step === 1) break;
          canvas.dispatchEvent(new WheelEvent('wheel', { bubbles: true, cancelable: true, clientX: zoomX, clientY: zoomY, deltaY: step > 1 ? -240 : 240 }));
          await sleep(20);
        }
        fitted = { rect: canvas.getBoundingClientRect(), camera: window.physimDebug.camera() };
        let snapBox = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        if (!snapBox) return { error: 'snap rectangle missing' };
        clickTitle('Перемещение');
        point = toClient(snapBox.x, snapBox.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 22, point.y - 18);
        pointer('pointerup', point.x + 22, point.y - 18);
        await sleep(80);
        snapBox = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        const boxStep = 2 ** Math.ceil(Math.log2(40 / fitted.camera.pixelsPerMeter));
        const boxOnGrid = (value) => Math.abs(value - Math.round(value / boxStep) * boxStep) < 2e-3;
        if (boxStep !== 1) return { error: 'rectangle snap test did not reach a 1 m grid step' };
        if (!snapBox || !boxOnGrid(snapBox.x - snapBox.halfWidth) || !boxOnGrid(snapBox.x + snapBox.halfWidth) || !boxOnGrid(snapBox.y - snapBox.halfHeight) || !boxOnGrid(snapBox.y + snapBox.halfHeight)) {
          return { error: 'snap rectangle move did not align sides with the grid' };
        }
        const firstBoxPose = { x: snapBox.x, y: snapBox.y, angle: snapBox.angle };
        point = toClient(snapBox.x, snapBox.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(40);
        const afterClick = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        if (!afterClick || Math.hypot(afterClick.x - firstBoxPose.x, afterClick.y - firstBoxPose.y) > 1e-4) {
          return { error: 'short click moved the snapped rectangle' };
        }
        point = toClient(afterClick.x, afterClick.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 28, point.y);
        pointer('pointerup', point.x + 28, point.y);
        await sleep(80);
        const secondBoxPose = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        if (!secondBoxPose || !boxOnGrid(secondBoxPose.x - secondBoxPose.halfWidth) || !boxOnGrid(secondBoxPose.y - secondBoxPose.halfHeight)) {
          return { error: 'repeated rectangle snap accumulated an offset' };
        }
        if (Math.abs(secondBoxPose.angle - firstBoxPose.angle) > 1e-4 || Math.abs(secondBoxPose.halfWidth - 0.5) > 1e-4 || Math.abs(secondBoxPose.halfHeight - 1) > 1e-4) {
          return { error: 'rectangle snap changed size or angle' };
        }

        await window.physim.setBodyTransform(boxId, -3.2, -1.4, 0);
        await sleep(80);
        fitted = { rect: canvas.getBoundingClientRect(), camera: window.physimDebug.camera() };
        snapBox = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        if (!snapBox) return { error: 'negative snap rectangle missing' };
        point = toClient(snapBox.x, snapBox.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 18, point.y - 14);
        pointer('pointerup', point.x + 18, point.y - 14);
        await sleep(80);
        snapBox = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        if (!snapBox || !boxOnGrid(snapBox.x - 0.5) || !boxOnGrid(snapBox.y - 1)) {
          return { error: 'negative rectangle snap did not align sides with the grid' };
        }

        await window.physim.setBodyTransform(boxId, 1.15, 2.35, 0.4);
        await sleep(80);
        snapBox = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        if (!snapBox) return { error: 'rotated snap rectangle missing' };
        const grabLocal = { x: -0.42, y: -0.88 };
        const grabWorld = {
          x: snapBox.x + grabLocal.x * Math.cos(snapBox.angle) - grabLocal.y * Math.sin(snapBox.angle),
          y: snapBox.y + grabLocal.x * Math.sin(snapBox.angle) + grabLocal.y * Math.cos(snapBox.angle),
        };
        point = toClient(grabWorld.x, grabWorld.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 16, point.y - 12);
        pointer('pointerup', point.x + 16, point.y - 12);
        await sleep(80);
        const rotatedBox = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        const cornerLocal = { x: -0.5, y: -1 };
        const rotatedAnchor = {
          x: rotatedBox.x + cornerLocal.x * Math.cos(rotatedBox.angle) - cornerLocal.y * Math.sin(rotatedBox.angle),
          y: rotatedBox.y + cornerLocal.x * Math.sin(rotatedBox.angle) + cornerLocal.y * Math.cos(rotatedBox.angle),
        };
        if (!rotatedBox || Math.abs(rotatedBox.angle - snapBox.angle) > 2e-3 || !boxOnGrid(rotatedAnchor.x) || !boxOnGrid(rotatedAnchor.y)) {
          return { error: 'rotated rectangle did not snap the chosen corner' };
        }

        if (snapButton.classList.contains('active')) snapButton.click();
        await sleep(40);
        await window.physim.setBodyTransform(boxId, 2.17, 3.41, 0);
        await sleep(80);
        snapBox = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        if (!snapBox) return { error: 'unsnapped rectangle missing' };
        point = toClient(snapBox.x, snapBox.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 19, point.y - 11);
        pointer('pointerup', point.x + 19, point.y - 11);
        await sleep(80);
        const freeBox = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        const expectedFreeX = 2.17 + 19 / fitted.camera.pixelsPerMeter;
        const expectedFreeY = 3.41 + 11 / fitted.camera.pixelsPerMeter;
        if (!freeBox || Math.abs(freeBox.x - expectedFreeX) > 0.05 || Math.abs(freeBox.y - expectedFreeY) > 0.05) {
          return { error: 'disabled snap changed the unsnapped rectangle move' };
        }
        if (!snapButton.classList.contains('active')) snapButton.click();
        await sleep(40);
        clickTitle('Перетаскивание');
        await window.physim.setBodyTransform(boxId, 2.2, 4.3, 0);
        await sleep(80);
        snapBox = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        if (!snapBox) return { error: 'drag-tool snap rectangle missing' };
        point = toClient(snapBox.x, snapBox.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(40);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 24, point.y - 16);
        pointer('pointerup', point.x + 24, point.y - 16);
        await sleep(80);
        snapBox = (await window.physim.captureScene()).bodies.find((item) => item.id === boxId);
        if (!snapBox || !boxOnGrid(snapBox.x - 0.5) || !boxOnGrid(snapBox.y - 1)) {
          return { error: 'paused drag tool did not snap the rectangle corner' };
        }
        await window.physim.destroyBody(boxId);
        await sleep(80);

        fitted = await fittedCamera();
        const snappedNow = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        const other = (await window.physim.captureScene()).bodies.find((item) => item.id === second);
        const relX = other.x - snappedNow.x;
        const relY = other.y - snappedNow.y;
        clickTitle('Перетаскивание');
        point = toClient(snappedNow.x, snappedNow.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(40);
        const groupPoint = toClient(other.x, other.y, fitted.camera, fitted.rect);
        canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: groupPoint.x, clientY: groupPoint.y, button: 0, buttons: 1, pointerId: 1, pointerType: 'mouse', ctrlKey: true }));
        canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: groupPoint.x, clientY: groupPoint.y, button: 0, pointerId: 1, pointerType: 'mouse', ctrlKey: true }));
        await sleep(40);
        const selected = window.physimDebug.selection();
        if (selected.bodies.length < 2) return { error: 'group selection failed' };
        const beforeGroup = await window.physim.captureScene();
        const a0 = beforeGroup.bodies.find((item) => item.id === first);
        const b0 = beforeGroup.bodies.find((item) => item.id === second);
        point = toClient(a0.x, a0.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 30, point.y);
        pointer('pointerup', point.x + 30, point.y);
        await sleep(80);
        const afterGroup = await window.physim.captureScene();
        const a1 = afterGroup.bodies.find((item) => item.id === first);
        const b1 = afterGroup.bodies.find((item) => item.id === second);
        if (Math.abs((b1.x - a1.x) - (b0.x - a0.x)) > 1e-4 || Math.abs((b1.y - a1.y) - (b0.y - a0.y)) > 1e-4) {
          return { error: 'group move changed relative positions' };
        }

        const beforeCloneCam = window.physimDebug.camera();
        const cloned = await window.physim.editorOp({ kind: 'clone', bodyIds: [first, second], dx: 0.35, dy: 0.35 });
        await sleep(160);
        if (!cloned.ok || cloned.createdIds.length !== 2) return { error: 'group clone failed' };
        if (!sameCamera(beforeCloneCam, window.physimDebug.camera())) return { error: 'clone moved the camera' };
        const afterClone = await window.physim.captureScene();
        const cloneJoint = (afterClone.joints || []).some((joint) => cloned.createdIds.includes(joint.bodyA) && cloned.createdIds.includes(joint.bodyB));
        if (!cloneJoint) return { error: 'internal joint was not cloned' };

        const materialPoint = toClient(a1.x, a1.y, fitted.camera, fitted.rect);
        const openMenuItem = async (label) => {
          canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: materialPoint.x, clientY: materialPoint.y, button: 2 }));
          await sleep(60);
          const item = [...document.querySelectorAll('.menu-item')].find((button) => (button.querySelector('.menu-label')?.textContent || '').trim() === label);
          if (!(item instanceof HTMLElement)) return false;
          item.click();
          await sleep(80);
          return true;
        };
        if (!(await openMenuItem('Скорости'))) return { error: 'velocity item missing' };
        if (!(await openMenuItem('Информация'))) return { error: 'info item missing' };
        const propertyDialogs = () => [...document.querySelectorAll('.float-dialog')].filter((dialog) => {
          const id = dialog.getAttribute('data-window-id') || '';
          return id !== 'new-scene' && id !== 'settings' && id !== 'profiler' && id !== 'scripts';
        });
        let dialogs = propertyDialogs();
        if (dialogs.length < 2) return { error: 'expected overlapping property windows' };
        const reopenCount = dialogs.length;
        if (!(await openMenuItem('Скорости'))) return { error: 'velocity item missing on reopen' };
        dialogs = propertyDialogs();
        if (dialogs.length !== reopenCount) return { error: 'reopening the same window duplicated it' };
        const topBefore = dialogs.map((dialog) => Number((dialog instanceof HTMLElement ? dialog.style.zIndex : 0) || 0));
        const oldest = dialogs.reduce((best, dialog) => (Number(dialog.style.zIndex || 0) < Number(best.style.zIndex || 0) ? dialog : best), dialogs[0]);
        oldest.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, pointerType: 'mouse' }));
        await sleep(40);
        const raisedZ = Number(oldest.style.zIndex || 0);
        if (!(raisedZ > Math.max(...topBefore))) return { error: 'focusing an old window did not raise it' };
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: materialPoint.x, clientY: materialPoint.y, button: 2 }));
        await sleep(60);
        const menu = document.querySelector('.menu');
        const menuZ = menu instanceof HTMLElement ? Number(menu.style.zIndex || 0) : 0;
        const windowZ = Math.max(...propertyDialogs().map((dialog) => Number(dialog.style.zIndex || 0)));
        if (!(menuZ > windowZ)) return { error: 'context menu stayed under property windows' };
        const materialItem = [...document.querySelectorAll('.menu-item')].find((button) => (button.querySelector('.menu-label')?.textContent || '').trim() === 'Материал');
        if (!(materialItem instanceof HTMLElement)) return { error: 'material item missing' };
        materialItem.dispatchEvent(new PointerEvent('pointerover', { bubbles: true, pointerType: 'mouse' }));
        materialItem.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
        await sleep(80);
        const flyout = document.querySelector('.float-dialog.attached');
        if (!(flyout instanceof HTMLElement)) return { error: 'material flyout missing' };
        if (!(Number(flyout.style.zIndex || 0) > menuZ)) return { error: 'flyout stayed under the context menu' };
        const eye = propertyDialogs()[0].querySelector('button[title="Показать объект"]');
        if (!(eye instanceof HTMLElement)) return { error: 'eye button missing' };
        eye.click();
        await sleep(80);
        const camAfterEye = window.physimDebug.camera();
        if (!(camAfterEye.pixelsPerMeter > 0) || !Number.isFinite(camAfterEye.x)) return { error: 'eye focus produced an invalid camera' };
        window.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, code: 'Escape', key: 'Escape' }));
        await sleep(40);

        if (snapButton.classList.contains('active')) snapButton.click();
        await sleep(40);
        for (const id of cloned.createdIds) await window.physim.destroyBody(id);
        await sleep(80);
        clickTitle('Круг');
        await window.physim.setPaused(true);
        fitted = await fittedCamera();
        let live = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        point = toClient(live.x, live.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(40);
        const beforePausedMove = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        point = toClient(beforePausedMove.x, beforePausedMove.y, window.physimDebug.camera(), canvas.getBoundingClientRect());
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 36, point.y);
        pointer('pointerup', point.x + 36, point.y);
        await sleep(80);
        const afterPausedMove = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        if (!afterPausedMove || Math.hypot(afterPausedMove.x - beforePausedMove.x, afterPausedMove.y - beforePausedMove.y) < 0.05) {
          return { error: 'paused circle tool did not move the selected body' };
        }
        const bodiesAfterMove = (await window.physim.captureScene()).bodies.length;
        const empty = toClient(afterPausedMove.x + 8, afterPausedMove.y + 6, window.physimDebug.camera(), canvas.getBoundingClientRect());
        pointer('pointerdown', empty.x, empty.y);
        pointer('pointermove', empty.x + 30, empty.y);
        pointer('pointerup', empty.x + 30, empty.y);
        await sleep(100);
        if ((await window.physim.captureScene()).bodies.length !== bodiesAfterMove + 1) return { error: 'empty drag with circle tool did not create a body' };

        const angleBefore = afterPausedMove.angle;
        point = toClient(afterPausedMove.x, afterPausedMove.y, window.physimDebug.camera(), canvas.getBoundingClientRect());
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(40);
        pointer('pointerdown', point.x, point.y, 2);
        pointer('pointermove', point.x + 20, point.y - 16, 2);
        pointer('pointerup', point.x + 20, point.y - 16, 2);
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: point.x + 20, clientY: point.y - 16, button: 2 }));
        await sleep(80);
        if (document.querySelector('.menu')) return { error: 'rotate drag opened the context menu' };
        const rotated = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        if (!rotated || Math.abs(rotated.angle - angleBefore) < 0.01) return { error: 'paused right drag did not rotate the selected body' };

        const hingeAfterRotate = await window.physim.createJoint({
          kind: 'revolute', bodyA: 0, bodyB: first, anchorAx: rotated.x, anchorAy: rotated.y, anchorBx: rotated.x, anchorBy: rotated.y,
        });
        if (!hingeAfterRotate) return { error: 'world hinge for rotate missing' };
        point = toClient(rotated.x, rotated.y, window.physimDebug.camera(), canvas.getBoundingClientRect());
        pointer('pointerdown', point.x, point.y, 2);
        pointer('pointermove', point.x + 18, point.y - 22, 2);
        pointer('pointerup', point.x + 18, point.y - 22, 2);
        await sleep(80);
        const afterHingeRotate = await window.physim.captureScene();
        const hingeBody = afterHingeRotate.bodies.find((item) => item.id === first);
        const hingeJoint = (afterHingeRotate.joints || []).find((item) => item.id === hingeAfterRotate);
        if (!hingeBody || !hingeJoint || Math.abs(hingeJoint.localAnchorAx - hingeBody.x) > 0.05 || Math.abs(hingeJoint.localAnchorAy - hingeBody.y) > 0.05) {
          return { error: 'paused rotate left the world hinge behind' };
        }

        for (const tool of ['Перемещение', 'Перетаскивание', 'Прямоугольник']) {
          clickTitle(tool);
          fitted = await fittedCamera();
          live = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
          point = toClient(live.x, live.y, fitted.camera, fitted.rect);
          pointer('pointerdown', point.x, point.y);
          pointer('pointerup', point.x, point.y);
          await sleep(40);
          const beforeToolMove = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
          point = toClient(beforeToolMove.x, beforeToolMove.y, window.physimDebug.camera(), canvas.getBoundingClientRect());
          pointer('pointerdown', point.x, point.y);
          pointer('pointermove', point.x + 28, point.y - 12);
          pointer('pointerup', point.x + 28, point.y - 12);
          await sleep(80);
          const afterToolMove = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
          if (!afterToolMove || Math.hypot(afterToolMove.x - beforeToolMove.x, afterToolMove.y - beforeToolMove.y) < 0.05) {
            return { error: tool + ' paused drag did not move the selected body' };
          }
        }

        const camBeforeJoints = window.physimDebug.camera();
        const jointA = await window.physim.spawnBody({ shape: 0, kind: 0, x: -6, y: 8, radius: 0.5 });
        const jointB = await window.physim.spawnBody({ shape: 0, kind: 0, x: -3.5, y: 8, radius: 0.5 });
        const jointC = await window.physim.spawnBody({ shape: 1, kind: 0, x: -6, y: 11, halfWidth: 0.4, halfHeight: 0.3 });
        const jointD = await window.physim.spawnBody({ shape: 1, kind: 0, x: -3.5, y: 11, halfWidth: 0.4, halfHeight: 0.3 });
        await sleep(160);
        if (!sameCamera(camBeforeJoints, window.physimDebug.camera())) return { error: 'creating joint fixtures moved the camera' };
        const extraJoints = [
          await window.physim.createJoint({ kind: 'weld', bodyA: jointC, bodyB: jointD, anchorAx: -6, anchorAy: 11, anchorBx: -3.5, anchorBy: 11 }),
          await window.physim.createJoint({ kind: 'distance', bodyA: jointA, bodyB: jointB, anchorAx: -6, anchorAy: 8, anchorBx: -3.5, anchorBy: 8 }),
          await window.physim.createJoint({ kind: 'prismatic', bodyA: jointC, bodyB: jointD, anchorAx: -4.75, anchorAy: 11, anchorBx: -4.75, anchorBy: 11, axisX: 1, axisY: 0 }),
          await window.physim.createJoint({ kind: 'wheel', bodyA: jointC, bodyB: jointA, anchorAx: -6, anchorAy: 11, anchorBx: -6, anchorBy: 8, axisX: 0, axisY: 1 }),
          await window.physim.createJoint({ kind: 'coupling', bodyA: jointA, bodyB: jointB, anchorAx: -6, anchorAy: 8, anchorBx: -3.5, anchorBy: 8 }),
          await window.physim.createJoint({ kind: 'belt', bodyA: jointA, bodyB: jointB, anchorAx: -6, anchorAy: 8, anchorBx: -3.5, anchorBy: 8 }),
        ];
        await sleep(200);
        if (extraJoints.some((id) => !id)) return { error: 'supported joint was not created' };
        if (!sameCamera(camBeforeJoints, window.physimDebug.camera())) return { error: 'creating a supported joint moved the camera' };

        clickTitle('Перемещение');
        fitted = await fittedCamera();
        const circlePoseA = (await window.physim.captureScene()).bodies.find((item) => item.id === jointA);
        const circlePoseB = (await window.physim.captureScene()).bodies.find((item) => item.id === jointB);
        point = toClient(circlePoseA.x, circlePoseA.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(40);
        const circlePointB = toClient(circlePoseB.x, circlePoseB.y, fitted.camera, fitted.rect);
        canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: circlePointB.x, clientY: circlePointB.y, button: 0, buttons: 1, pointerId: 1, pointerType: 'mouse', ctrlKey: true }));
        canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: circlePointB.x, clientY: circlePointB.y, button: 0, pointerId: 1, pointerType: 'mouse', ctrlKey: true }));
        await sleep(40);
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: point.x, clientY: point.y, button: 2 }));
        await sleep(60);
        const circleGroupLabels = [...document.querySelectorAll('.menu-item')].map((button) => (button.querySelector('.menu-label')?.textContent || '').trim());
        if (!circleGroupLabels.includes('Круг') || !circleGroupLabels.includes('Клонировать')) return { error: 'circle group menu missing circle or clone' };
        window.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, code: 'Escape', key: 'Escape' }));
        await sleep(40);
        const boxPose = (await window.physim.captureScene()).bodies.find((item) => item.id === jointC);
        const mixedPoint = toClient(boxPose.x, boxPose.y, fitted.camera, fitted.rect);
        pointer('pointerdown', mixedPoint.x, mixedPoint.y);
        pointer('pointerup', mixedPoint.x, mixedPoint.y);
        await sleep(40);
        canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: point.x, clientY: point.y, button: 0, buttons: 1, pointerId: 1, pointerType: 'mouse', ctrlKey: true }));
        canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: point.x, clientY: point.y, button: 0, pointerId: 1, pointerType: 'mouse', ctrlKey: true }));
        await sleep(40);
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: mixedPoint.x, clientY: mixedPoint.y, button: 2 }));
        await sleep(60);
        const mixedLabels = [...document.querySelectorAll('.menu-item')].map((button) => (button.querySelector('.menu-label')?.textContent || '').trim());
        if (mixedLabels.includes('Круг') || mixedLabels.includes('Текст')) return { error: 'mixed shape menu exposed incompatible actions' };
        if ((window.physimDebug.selection().bodies || []).length < 2) return { error: 'rmb on group member cleared the group' };
        window.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, code: 'Escape', key: 'Escape' }));
        await sleep(40);

        if (!snapButton.classList.contains('active')) snapButton.click();
        await sleep(40);
        clickTitle('Круг');
        fitted = await fittedCamera();
        const drawStart = toClient(fitted.camera.x + 1.3, fitted.camera.y - 2.2, fitted.camera, fitted.rect);
        pointer('pointerdown', drawStart.x, drawStart.y);
        pointer('pointermove', drawStart.x + 42, drawStart.y + 8);
        pointer('pointerup', drawStart.x + 42, drawStart.y + 8);
        await sleep(120);
        const drawn = (await window.physim.captureScene()).bodies.at(-1);
        const ppm = window.physimDebug.camera().pixelsPerMeter;
        const step = 2 ** Math.ceil(Math.log2(40 / ppm));
        if (!drawn || Math.abs(drawn.x / step - Math.round(drawn.x / step)) > 1e-3 || Math.abs(drawn.y / step - Math.round(drawn.y / step)) > 1e-3) {
          return { error: 'snap circle create did not land on the visible grid' };
        }

        clickTitle('Перетаскивание');
        live = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        await window.physim.setBodyTransform(first, live.x + 0.37, live.y + 0.21, live.angle);
        await sleep(80);
        await window.physim.setPaused(false);
        await sleep(40);
        fitted = await fittedCamera();
        live = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        point = toClient(live.x, live.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', point.x + 30, point.y);
        await sleep(80);
        pointer('pointerup', point.x + 30, point.y);
        await sleep(80);
        const dragged = (await window.physim.captureScene()).bodies.find((item) => item.id === first);
        await window.physim.setPaused(true);
        if (!dragged || Math.hypot(dragged.x - live.x, dragged.y - live.y) < 0.05) return { error: 'running physics drag did not move the body' };
        if (Math.abs(dragged.x / step - Math.round(dragged.x / step)) < 1e-4 && Math.abs(dragged.y / step - Math.round(dragged.y / step)) < 1e-4 && Math.abs(live.x / step - Math.round(live.x / step)) > 1e-3) {
          return { error: 'physics drag snapped to the grid' };
        }

        const infoItemOpen = async () => {
          fitted = await fittedCamera();
          live = (await window.physim.captureScene()).bodies.find((item) => item.id === second);
          point = toClient(live.x, live.y, fitted.camera, fitted.rect);
          canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: point.x, clientY: point.y, button: 2 }));
          await sleep(60);
          const infoItem = [...document.querySelectorAll('.menu-item')].find((button) => (button.querySelector('.menu-label')?.textContent || '').trim() === 'Информация');
          infoItem?.click();
          await sleep(80);
        };
        await infoItemOpen();
        const doomedEye = [...document.querySelectorAll('.float-dialog')].find((dialog) => (dialog.querySelector('strong')?.textContent || '').trim() === 'Информация')?.querySelector('button[title="Показать объект"]');
        await window.physim.destroyBody(second);
        await sleep(120);
        try {
          doomedEye?.click();
        } catch (error) {
          return { error: 'eye on deleted target threw' };
        }
        await sleep(80);
        if ((window.physimDebug.selection().bodies || []).includes(second)) return { error: 'deleted target stayed selected' };

        clickTitle('Настройки симуляции');
        await sleep(60);
        const settingsDialog = document.querySelector('.float-dialog[data-window-id="settings"]');
        if (settingsDialog?.querySelector('button[title="Показать объект"]')) return { error: 'system window has an eye button' };
        settingsDialog?.querySelector('button[title="Закрыть"]')?.click();

        clickTitle('Вписать сцену');
        await sleep(80);
        const fittedAgain = window.physimDebug.camera();
        if (!(fittedAgain.pixelsPerMeter > 0)) return { error: 'explicit fit failed' };
        return { error: '', ok: true, relX, relY };
      })()
    `)) as { ok?: boolean; error?: string };
    if (ux.error || !ux.ok) {
      throw new Error(ux.error || 'm2.3 editor tests failed');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(200);
    const m3 = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (!(button instanceof HTMLElement)) throw new Error('missing ' + title);
          button.click();
        };
        const canvas = document.querySelector('canvas');
        if (!(canvas instanceof HTMLCanvasElement)) return { error: 'canvas missing' };
        const pointer = (type, x, y, buttons = type === 'pointerup' ? 0 : 1) => {
          canvas.dispatchEvent(new PointerEvent(type, {
            bubbles: true, clientX: x, clientY: y, button: 0, buttons, pointerId: 1, pointerType: 'mouse',
          }));
        };
        const toClient = (wx, wy, camera, rect) => ({
          x: rect.left + (wx - camera.x) * camera.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (wy - camera.y) * camera.pixelsPerMeter,
        });
        const fittedCamera = async (focusX = 0, focusY = 30) => {
          clickTitle('Вписать сцену');
          await sleep(80);
          let rect = canvas.getBoundingClientRect();
          let camera = window.physimDebug.camera();
          const focus = toClient(focusX, focusY, camera, rect);
          for (let i = 0; i < 8; i += 1) {
            canvas.dispatchEvent(new WheelEvent('wheel', { bubbles: true, cancelable: true, clientX: focus.x, clientY: focus.y, deltaY: -240 }));
            await sleep(16);
          }
          await sleep(40);
          return { camera: window.physimDebug.camera(), rect: canvas.getBoundingClientRect() };
        };
        const onGrid = (value, step) => Math.abs(value / step - Math.round(value / step)) < 2e-3;
        const localToWorld = (pose, lx, ly) => {
          const c = Math.cos(pose.angle), s = Math.sin(pose.angle);
          return { x: pose.x + lx * c - ly * s, y: pose.y + lx * s + ly * c };
        };
        await window.physim.setPaused(true);
        const bodyA = await window.physim.spawnBody({ shape: 1, kind: 0, x: 1.37, y: 29.41, halfWidth: 1.1, halfHeight: 0.7, angle: 0.35 });
        const bodyB = await window.physim.spawnBody({ shape: 0, kind: 0, x: -2.22, y: 30.18, radius: 0.55 });
        for (let wait = 0; wait < 40 && (window.physimDebug?.sceneInfo?.().bodies ?? 0) < 2; wait += 1) {
          await sleep(50);
        }
        if ((window.physimDebug?.sceneInfo?.().bodies ?? 0) < 2) return { error: 'm3 renderer bodies missing' };
        const snapButton = document.querySelector('button[title="Привязка к сетке"]');
        if (!(snapButton instanceof HTMLElement)) return { error: 'snap button missing' };
        if (!snapButton.classList.contains('active')) snapButton.click();
        clickTitle('Пружина');
        let fitted = await fittedCamera(1.37, 29.41);
        let step = 2 ** Math.ceil(Math.log2(40 / fitted.camera.pixelsPerMeter));
        let point = toClient(1.37, 29.41, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(40);
        point = toClient(-2.22, 30.18, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        let capture = await window.physim.captureScene();
        for (let wait = 0; wait < 20 && (capture.joints || []).length === 0; wait += 1) {
          await sleep(50);
          capture = await window.physim.captureScene();
        }
        let joint = (capture.joints || [])[0];
        let poseA = capture.bodies.find((item) => item.id === bodyA);
        let poseB = capture.bodies.find((item) => item.id === bodyB);
        if (!joint || !poseA || !poseB) return { error: 'snapped spring was not created' };
        let worldA = localToWorld(poseA, joint.localAnchorAx, joint.localAnchorAy);
        let worldB = localToWorld(poseB, joint.localAnchorBx, joint.localAnchorBy);
        if (!onGrid(worldA.x, step) || !onGrid(worldA.y, step) || !onGrid(worldB.x, step) || !onGrid(worldB.y, step)) {
          return { error: 'spring anchors ignored the world grid' };
        }
        if (joint.bodyA !== bodyA || joint.bodyB !== bodyB) return { error: 'snap changed spring targets' };

        await window.physim.destroyJoint(joint.id);
        const edge = await window.physim.spawnBody({ shape: 1, kind: 0, x: 1.2, y: 28.2, halfWidth: 0.5, halfHeight: 0.45, angle: 0 });
        await sleep(120);
        fitted = await fittedCamera(1.2, 28.2);
        step = 2 ** Math.ceil(Math.log2(40 / fitted.camera.pixelsPerMeter));
        point = toClient(0.72, 28.2, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(40);
        point = toClient(-3.18, 30.22, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(180);
        capture = await window.physim.captureScene();
        joint = (capture.joints || []).find((item) => item.bodyA === edge || item.bodyB === edge);
        const edgePose = capture.bodies.find((item) => item.id === edge);
        if (!joint || !edgePose) return { error: 'edge snap spring missed the body' };
        worldA = joint.bodyA === edge ? localToWorld(edgePose, joint.localAnchorAx, joint.localAnchorAy) : { x: joint.localAnchorAx, y: joint.localAnchorAy };
        if (!onGrid(worldA.x, step) || !onGrid(worldA.y, step)) return { error: 'edge spring anchor left the grid' };

        if (snapButton.classList.contains('active')) snapButton.click();
        clickTitle('Перетаскивание');
        const spring = (await window.physim.captureScene()).joints[0];
        const springCapture = await window.physim.captureScene();
        const poseFor = (id, lx, ly) => {
          if (id === 0) return { x: lx, y: ly };
          const pose = springCapture.bodies.find((item) => item.id === id);
          return localToWorld(pose, lx, ly);
        };
        const handle = poseFor(spring.bodyA, spring.localAnchorAx, spring.localAnchorAy);
        const other = poseFor(spring.bodyB, spring.localAnchorBx, spring.localAnchorBy);
        fitted = await fittedCamera(handle.x, handle.y);
        const mid = { x: (handle.x + other.x) * 0.5, y: (handle.y + other.y) * 0.5 };
        point = toClient(mid.x, mid.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(40);
        point = toClient(handle.x, handle.y, fitted.camera, fitted.rect);
        const beforeMove = (await window.physim.captureScene()).bodies.find((item) => item.id === spring.bodyA || item.id === spring.bodyB);
        const restBefore = spring.restLength;
        const anchorBefore = { x: spring.localAnchorAx, y: spring.localAnchorAy };
        const otherBefore = { x: spring.localAnchorBx, y: spring.localAnchorBy };
        const dest = toClient(handle.x + 0.8, handle.y + 0.4, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointermove', dest.x, dest.y);
        pointer('pointerup', dest.x, dest.y);
        await sleep(160);
        capture = await window.physim.captureScene();
        const moved = capture.joints.find((item) => item.id === spring.id);
        const afterMove = capture.bodies.find((item) => item.id === (beforeMove && beforeMove.id));
        if (!moved || Math.abs(moved.restLength - restBefore) > 1e-4) return { error: 'moving a spring anchor changed rest length' };
        if (Math.abs(moved.localAnchorAx - anchorBefore.x) < 1e-3 && Math.abs(moved.localAnchorAy - anchorBefore.y) < 1e-3) {
          return { error: 'spring anchor A did not move' };
        }
        if (Math.abs(moved.localAnchorBx - otherBefore.x) > 1e-4 || Math.abs(moved.localAnchorBy - otherBefore.y) > 1e-4) {
          return { error: 'moving anchor A changed anchor B' };
        }
        if (beforeMove && afterMove && Math.hypot(afterMove.x - beforeMove.x, afterMove.y - beforeMove.y) > 1e-3) {
          return { error: 'moving a spring anchor moved the body' };
        }

        clickTitle('Перетаскивание');
        const pickBodyPose = (await window.physim.captureScene()).bodies.find((item) => item.id === bodyB);
        if (!pickBodyPose) return { error: 'layers body missing' };
        fitted = await fittedCamera(pickBodyPose.x, pickBodyPose.y);
        point = toClient(pickBodyPose.x, pickBodyPose.y, fitted.camera, fitted.rect);
        pointer('pointerdown', point.x, point.y);
        pointer('pointerup', point.x, point.y);
        await sleep(40);
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: point.x, clientY: point.y, button: 2 }));
        let layersItem;
        for (let attempt = 0; attempt < 10; attempt += 1) {
          await sleep(40);
          layersItem = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Слои столкновений'));
          if (layersItem instanceof HTMLElement) break;
        }
        if (!(layersItem instanceof HTMLElement)) return { error: 'collision layers menu missing' };
        layersItem.dispatchEvent(new PointerEvent('pointerover', { bubbles: true, pointerType: 'mouse' }));
        layersItem.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
        let layersDialog;
        for (let attempt = 0; attempt < 10; attempt += 1) {
          await sleep(40);
          layersDialog = [...document.querySelectorAll('.float-dialog')].find((dialog) => (dialog.querySelector('strong')?.textContent || '').trim() === 'Слои столкновений');
          if (layersDialog instanceof HTMLElement) break;
        }
        if (!(layersDialog instanceof HTMLElement)) return { error: 'collision layers dialog missing' };
        layersDialog.querySelector('[data-layers-none]')?.click();
        await sleep(120);
        const emptied = (await window.physim.captureScene()).bodies.find((item) => item.id === bodyB);
        if (!emptied || emptied.collisionLayers !== 0) return { error: 'none did not clear collision layers' };
        layersDialog.querySelector('[data-layer="2"]')?.click();
        await sleep(120);
        const layered = (await window.physim.captureScene()).bodies.find((item) => item.id === bodyB);
        if (!layered || layered.collisionLayers !== 2) return { error: 'layer button did not enable layer 2' };

        const densityHost = document.querySelector('[data-field="density"] input') || null;
        void densityHost;
        await window.physim.setBodyMaterial(bodyB, { density: 0.025, friction: 0.00365, restitution: 0.015625 });
        await sleep(80);
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: point.x, clientY: point.y, button: 2 }));
        await sleep(50);
        const materialItem = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Материал'));
        materialItem?.dispatchEvent(new PointerEvent('pointerover', { bubbles: true, pointerType: 'mouse' }));
        materialItem?.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
        await sleep(80);
        const density = document.querySelector('[data-field="density"] input');
        const friction = document.querySelector('[data-field="friction"] input');
        if (!(density instanceof HTMLInputElement) || density.value !== '0.025') return { error: 'small density formatting lost precision' };
        if (!(friction instanceof HTMLInputElement) || friction.value !== '0.00365') return { error: 'small friction formatting lost precision' };
        density.focus();
        density.blur();
        await sleep(40);
        const kept = (await window.physim.captureScene()).bodies.find((item) => item.id === bodyB);
        if (!kept || Math.abs(kept.density - 0.025) > 1e-6) return { error: 'blur rewrote an unchanged density' };

        await window.physim.setPaused(true);
        const mergeA = await window.physim.spawnBody({ shape: 1, kind: 0, x: -1.2, y: 3.2, halfWidth: 0.28, halfHeight: 0.18 });
        const mergeB = await window.physim.spawnBody({ shape: 0, kind: 0, x: 1.2, y: 3.2, radius: 0.22 });
        if (!mergeA || !mergeB) return { error: 'compound editor spawn failed' };
        await window.physim.setBodyMaterial(mergeB, { density: 2.5 });
        const merged = await window.physim.editorOp({ kind: 'merge', bodyIds: [mergeA, mergeB], primaryId: mergeA });
        const afterMerge = await window.physim.captureScene();
        const mergedBody = afterMerge.bodies.find((item) => item.id === mergeA);
        if (!merged.ok || afterMerge.bodies.some((item) => item.id === mergeB) || !mergedBody || (mergedBody.figures || []).length !== 2) {
          return { error: merged.error || 'editor merge did not create a compound body' };
        }
        const figureB = mergedBody.figures[1];
        const patched = await window.physim.editorOp({ kind: 'material', figureIds: [figureB.id], material: { density: 4 } });
        const afterPatch = (await window.physim.captureScene()).bodies.find((item) => item.id === mergeA);
        if (!patched.ok || !afterPatch || afterPatch.figures[0].density === 4 || Math.abs(afterPatch.figures[1].density - 4) > 1e-4) {
          return { error: 'figure material patch changed the wrong part' };
        }
        const cloned = await window.physim.editorOp({ kind: 'clone', bodyIds: [mergeA], dx: 0.4, dy: 0.4 });
        const afterClone = await window.physim.captureScene();
        const cloneBody = afterClone.bodies.find((item) => item.id === cloned.createdIds[0]);
        if (!cloned.ok || !cloneBody || (cloneBody.figures || []).length !== 2 || cloneBody.figures[0].id === mergedBody.figures[0].id) {
          return { error: 'compound clone did not allocate new figure ids' };
        }
        const split = await window.physim.editorOp({ kind: 'split', bodyIds: [mergeA] });
        const afterSplit = await window.physim.captureScene();
        if (!split.ok || split.createdIds.length !== 2 || afterSplit.bodies.filter((item) => split.createdIds.includes(item.id)).some((item) => (item.figures || []).length !== 1)) {
          return { error: split.error || 'editor split did not restore figures' };
        }
        await window.physim.setPaused(true);
        const uiA = await window.physim.spawnBody({ shape: 1, kind: 0, x: -1.5, y: 5.1, halfWidth: 0.26, halfHeight: 0.18 });
        const uiB = await window.physim.spawnBody({ shape: 0, kind: 0, x: 1.5, y: 5.1, radius: 0.24 });
        if (!uiA || !uiB) return { error: 'compound ui spawn failed' };
        await sleep(80);
        clickTitle('Перетаскивание');
        fitted = await fittedCamera(0, 5.1);
        const pointerShift = (type, x, y) => {
          canvas.dispatchEvent(new PointerEvent(type, {
            bubbles: true, clientX: x, clientY: y, button: 0, buttons: type === 'pointerup' ? 0 : 1, pointerId: 1, pointerType: 'mouse', shiftKey: true,
          }));
        };
        const uiPointA = toClient(-1.5, 5.1, fitted.camera, fitted.rect);
        const uiPointB = toClient(1.5, 5.1, fitted.camera, fitted.rect);
        pointer('pointerdown', uiPointA.x, uiPointA.y);
        pointer('pointerup', uiPointA.x, uiPointA.y);
        await sleep(40);
        pointerShift('pointerdown', uiPointB.x, uiPointB.y);
        pointerShift('pointerup', uiPointB.x, uiPointB.y);
        await sleep(40);
        let uiSelected = window.physimDebug?.selection?.();
        if (!uiSelected || uiSelected.bodies.length !== 2) return { error: 'compound ui selection missed the two bodies' };
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: uiPointA.x, clientY: uiPointA.y, button: 2 }));
        await sleep(50);
        const mergeItem = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Объединить в одно тело'));
        if (!(mergeItem instanceof HTMLElement)) return { error: 'merge menu item missing' };
        mergeItem.click();
        await sleep(180);
        const afterUiMerge = await window.physim.captureScene();
        const uiMerged = afterUiMerge.bodies.find((item) => (item.figures || []).length === 2 && (item.id === uiA || item.id === uiB));
        if (!uiMerged) return { error: 'ui merge did not create a compound body' };
        uiSelected = window.physimDebug?.selection?.();
        if (!uiSelected || uiSelected.bodies.length !== 1 || uiSelected.bodies[0] !== uiMerged.id) {
          return { error: 'ui merge did not select the compound body' };
        }
        fitted = await fittedCamera(uiMerged.x, uiMerged.y);
        const mergedPoint = toClient(uiMerged.x, uiMerged.y, fitted.camera, fitted.rect);
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: mergedPoint.x, clientY: mergedPoint.y, button: 2 }));
        await sleep(50);
        const compoundTitle = [...document.querySelectorAll('.menu-item')].map((button) => (button.textContent || '').trim());
        if (!compoundTitle.some((label) => label.includes('Составное тело')) || !compoundTitle.some((label) => label.includes('Разъединить на фигуры'))) {
          return { error: 'compound context menu is incomplete' };
        }
        const geometryBranch = [...document.querySelectorAll('.menu-branch .menu-item')].find((button) => (button.textContent || '').includes('Геометрия'));
        if (geometryBranch instanceof HTMLElement) {
          geometryBranch.parentElement?.dispatchEvent(new PointerEvent('pointerover', { bubbles: true }));
          geometryBranch.parentElement?.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
          await sleep(40);
          if ([...document.querySelectorAll('.submenu .menu-item')].some((button) => (button.textContent || '').includes('Преобразовать'))) {
            return { error: 'compound menu still offers shape conversion' };
          }
        }
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: mergedPoint.x, clientY: mergedPoint.y, button: 2 }));
        await sleep(50);
        const figuresBranch = [...document.querySelectorAll('.menu-branch .menu-item')].find((button) => (button.textContent || '').includes('Фигуры'));
        if (!(figuresBranch instanceof HTMLElement)) return { error: 'figures submenu missing' };
        figuresBranch.parentElement?.dispatchEvent(new PointerEvent('pointerover', { bubbles: true }));
        figuresBranch.parentElement?.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
        await sleep(40);
        const figureItem = [...document.querySelectorAll('.submenu .menu-item')].find((button) => (button.textContent || '').includes('Фигура 2'));
        if (!(figureItem instanceof HTMLElement)) return { error: 'figure list item missing' };
        figureItem.click();
        await sleep(40);
        uiSelected = window.physimDebug?.selection?.();
        if (!uiSelected || uiSelected.figureId !== uiMerged.figures[1].id) return { error: 'figure submenu did not select the part' };
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: mergedPoint.x, clientY: mergedPoint.y, button: 2 }));
        await sleep(50);
        const figureTitle = [...document.querySelectorAll('.menu-item')].some((button) => (button.textContent || '').trim() === 'Фигура');
        if (!figureTitle) return { error: 'selected figure title missing' };
        const figureWorld = uiMerged.figures[1];
        const c = Math.cos(uiMerged.angle || 0);
        const s = Math.sin(uiMerged.angle || 0);
        const worldOf = (figure) => {
          const localX = figure.localX || 0;
          const localY = figure.localY || 0;
          return toClient(uiMerged.x + c * localX - s * localY, uiMerged.y + s * localX + c * localY, fitted.camera, fitted.rect);
        };
        const figurePoint = worldOf(figureWorld);
        const bodyPoint = worldOf(uiMerged.figures[0]);
        canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: bodyPoint.x, clientY: bodyPoint.y, button: 0, buttons: 1, pointerId: 1, pointerType: 'mouse' }));
        canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: bodyPoint.x, clientY: bodyPoint.y, button: 0, buttons: 0, pointerId: 1, pointerType: 'mouse' }));
        await sleep(40);
        if (window.physimDebug?.selection?.()?.figureId) return { error: 'plain click selected a compound figure' };
        canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: figurePoint.x, clientY: figurePoint.y, button: 0, buttons: 1, pointerId: 1, pointerType: 'mouse', altKey: true }));
        canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: figurePoint.x, clientY: figurePoint.y, button: 0, buttons: 0, pointerId: 1, pointerType: 'mouse', altKey: true }));
        await sleep(50);
        if (window.physimDebug?.selection?.()?.figureId !== figureWorld.id) return { error: 'alt click did not select the compound figure' };
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: figurePoint.x, clientY: figurePoint.y, button: 2 }));
        await sleep(50);
        const splitItem = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Разъединить на фигуры'));
        if (!(splitItem instanceof HTMLElement)) return { error: 'split menu item missing' };
        splitItem.click();
        await sleep(180);
        const afterUiSplit = await window.physim.captureScene();
        const splitBodies = afterUiSplit.bodies.filter((item) => (item.figures || []).some((figure) => uiMerged.figures.some((source) => source.id === figure.id)));
        if (splitBodies.length !== 2 || splitBodies.some((item) => (item.figures || []).length !== 1)) {
          return { error: 'ui split did not restore independent figures' };
        }
        return { error: '', ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (m3.error || !m3.ok) {
      throw new Error(m3.error || 'm3 editor tests failed');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(80);
    const smallId = native.spawnBody({ shape: 1, kind: 0, x: 0, y: 4, halfWidth: 0.03125, halfHeight: 0.03125 });
    const minCircle = native.spawnBody({ shape: 0, kind: 0, x: 1.2, y: 4, radius: 0.0078125 });
    const tooSmall = native.spawnBody({ shape: 1, kind: 0, x: 2.4, y: 4, halfWidth: 0.007, halfHeight: 0.007 });
    if (smallId <= 0 || minCircle <= 0 || tooSmall !== 0) {
      throw new Error('minimum figure sizes were not enforced');
    }
    const sensorToggle = native.editorOp({ kind: 'sensor', bodyIds: [smallId], sensor: { sensor: true } });
    const afterSensor = native.captureScene() as unknown as { bodies: Array<{ id: number; figures?: Array<{ sensor?: boolean }> }> };
    const sensorBody = afterSensor.bodies.find((item) => item.id === smallId);
    if (!sensorToggle.ok || !sensorBody?.figures?.[0]?.sensor) {
      throw new Error('sensor toggle did not persist on the figure');
    }
    const m51 = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (button instanceof HTMLElement) button.click();
        };
        clickTitle('Вписать сцену');
        await sleep(80);
        const fitted = window.physimDebug?.camera?.();
        const canvas = document.querySelector('canvas');
        if (!fitted || !(canvas instanceof HTMLCanvasElement)) return { error: 'm51 camera missing' };
        const rect = canvas.getBoundingClientRect();
        const toClient = (wx, wy) => ({
          x: rect.left + (wx - fitted.x) * fitted.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (wy - fitted.y) * fitted.pixelsPerMeter,
        });
        const point = toClient(0, 4);
        canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: point.x, clientY: point.y, button: 0, buttons: 1, pointerId: 1, pointerType: 'mouse' }));
        canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: point.x, clientY: point.y, button: 0, buttons: 0, pointerId: 1, pointerType: 'mouse' }));
        await sleep(40);
        const selected = window.physimDebug?.selection?.();
        if (!selected || selected.bodies[0] !== ${smallId}) return { error: 'sensor figure picking failed' };
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: point.x, clientY: point.y, button: 2 }));
        await sleep(50);
        const sensorItem = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').includes('Сенсор'));
        if (!(sensorItem instanceof HTMLElement)) return { error: 'sensor menu item missing' };
        sensorItem.dispatchEvent(new PointerEvent('pointerover', { bubbles: true, pointerType: 'mouse' }));
        sensorItem.dispatchEvent(new PointerEvent('pointerenter', { bubbles: false, pointerType: 'mouse' }));
        sensorItem.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
        await sleep(220);
        const sensorDialog = [...document.querySelectorAll('.float-dialog')].find((dialog) => (dialog.querySelector('strong')?.textContent || '').trim() === 'Сенсор');
        const sensorBox = [...document.querySelectorAll('label')].find((label) => (label.textContent || '').includes('Сенсор'));
        if (!(sensorDialog instanceof HTMLElement) || !(sensorBox instanceof HTMLElement)) return { error: 'sensor dialog missing' };
        const cameraAfter = window.physimDebug?.camera?.();
        if (!cameraAfter || Math.abs(cameraAfter.x - fitted.x) > 1e-4 || Math.abs(cameraAfter.y - fitted.y) > 1e-4) {
          return { error: 'sensor edit moved the camera' };
        }
        return { error: '', ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (m51.error || !m51.ok) {
      throw new Error(m51.error || 'm51 editor tests failed');
    }

    const m52 = (await execute(`
      (async () => {
        const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
        const clickTitle = (title) => {
          const button = document.querySelector('button[title="' + title + '"]');
          if (button instanceof HTMLElement) button.click();
        };
        clickTitle('Вписать сцену');
        await sleep(80);
        await window.physim.setPaused(true);
        await sleep(40);
        const fitted = window.physimDebug?.camera?.();
        const canvas = document.querySelector('canvas');
        if (!fitted || !(canvas instanceof HTMLCanvasElement)) return { error: 'm52 camera missing' };
        const rect = canvas.getBoundingClientRect();
        const toClient = (wx, wy) => ({
          x: rect.left + (wx - fitted.x) * fitted.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (wy - fitted.y) * fitted.pixelsPerMeter,
        });
        clickTitle('Генератор');
        await sleep(30);
        const point = toClient(-2, 5);
        canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: point.x, clientY: point.y, button: 0, buttons: 1, pointerId: 1, pointerType: 'mouse' }));
        canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: point.x, clientY: point.y, button: 0, buttons: 0, pointerId: 1, pointerType: 'mouse' }));
        await sleep(80);
        const info = window.physimDebug?.sceneInfo?.();
        const selected = window.physimDebug?.selection?.();
        if (!info || info.emitters < 1) return { error: 'generator was not placed' };
        if (!selected || selected.emitters.length !== 1) return { error: 'generator was not selected' };
        canvas.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, clientX: point.x, clientY: point.y, button: 2 }));
        await sleep(50);
        const generatorItem = [...document.querySelectorAll('.menu-item')].find((button) => (button.textContent || '').trim() === 'Генератор' && !(button instanceof HTMLButtonElement && button.disabled));
        if (!(generatorItem instanceof HTMLElement)) return { error: 'generator menu item missing' };
        generatorItem.click();
        await sleep(50);
        const generatorDialog = [...document.querySelectorAll('.float-dialog')].find((dialog) => (dialog.querySelector('strong')?.textContent || '').trim() === 'Генератор');
        if (!(generatorDialog instanceof HTMLElement)) return { error: 'generator dialog missing' };
        if (![...generatorDialog.querySelectorAll('strong')].some((item) => (item.textContent || '').trim() === 'Шаблон')) return { error: 'generator template block missing' };
        if (![...generatorDialog.querySelectorAll('button')].some((item) => (item.textContent || '').includes('Редактировать шаблон'))) return { error: 'edit template button missing' };
        if (![...generatorDialog.querySelectorAll('button')].some((item) => (item.textContent || '').includes('Взять шаблон из объекта сцены'))) return { error: 'pick template button missing' };
        const editTemplate = [...generatorDialog.querySelectorAll('button')].find((item) => (item.textContent || '').includes('Редактировать шаблон'));
        if (editTemplate instanceof HTMLElement) editTemplate.click();
        await sleep(40);
        if (![...generatorDialog.querySelectorAll('*')].some((item) => (item.textContent || '').includes('Радиус'))) return { error: 'template radius editor missing' };
        const cameraAfter = window.physimDebug?.camera?.();
        if (!cameraAfter || Math.abs(cameraAfter.x - fitted.x) > 1e-4 || Math.abs(cameraAfter.y - fitted.y) > 1e-4) {
          return { error: 'generator placement moved the camera' };
        }
        const pause = [...document.querySelectorAll('button')].find((button) => (button.getAttribute('title') || '').includes('Пуск / пауза'));
        if (!(pause instanceof HTMLButtonElement)) return { error: 'pause button missing' };
        pause.click();
        await sleep(400);
        const liveInfo = window.physimDebug?.sceneInfo?.();
        const liveCamera = window.physimDebug?.camera?.();
        const rebuilds = window.physimDebug?.rendererStats?.().rebuildCount ?? -1;
        pause.click();
        if (!liveInfo || liveInfo.bodies < 1) return { error: 'live generator did not spawn bodies' };
        if (!liveCamera || Math.abs(liveCamera.x - fitted.x) > 1e-4 || Math.abs(liveCamera.y - fitted.y) > 1e-4) {
          return { error: 'live emission moved the camera' };
        }
        if (rebuilds < 0) return { error: 'renderer stats missing during churn' };
        return { error: '', ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (m52.error || !m52.ok) {
      throw new Error(m52.error || 'm52 editor tests failed');
    }

    const scriptsUi = (await execute(`
      (async () => {
        const cameraBefore = window.physimDebug?.camera?.() ?? null;
        const button = document.querySelector('button[title="Скрипты"]');
        if (!(button instanceof HTMLElement)) return { error: 'scripts button missing' };
        button.click();
        await new Promise((resolve) => setTimeout(resolve, 80));
        const dialog = document.querySelector('.float-dialog[data-window-id="scripts"]');
        if (!(dialog instanceof HTMLElement)) return { error: 'scripts dialog missing' };
        const empty = dialog.querySelector('.scripts-empty');
        if (!empty) return { error: 'scripts empty state missing' };
        const create = dialog.querySelector('button[title="Создать скрипт"]');
        if (!(create instanceof HTMLElement)) return { error: 'create script missing' };
        create.click();
        await new Promise((resolve) => setTimeout(resolve, 40));
        const submit = [...dialog.querySelectorAll('.scripts-form button')].find((item) => item.textContent === 'Создать');
        if (!(submit instanceof HTMLElement)) return { error: 'create script form missing' };
        submit.click();
        await new Promise((resolve) => setTimeout(resolve, 120));
        const apply = [...dialog.querySelectorAll('button')].find((item) => item.textContent === 'Применить');
        if (!(apply instanceof HTMLElement)) return { error: 'apply missing' };
        const editor = dialog.querySelector('.cm-editor');
        if (!editor) return { error: 'codemirror missing' };
        const gutter = dialog.querySelector('.cm-gutters');
        if (!(gutter instanceof HTMLElement)) return { error: 'codemirror gutter missing' };
        const gutterBg = getComputedStyle(gutter).backgroundColor;
        if (gutterBg === 'rgb(255, 255, 255)' || gutterBg === 'rgba(0, 0, 0, 0)') {
          return { error: 'codemirror gutter is not dark' };
        }
        const filter = dialog.querySelector('.scripts-catalog select');
        if (!(filter instanceof HTMLSelectElement)) return { error: 'script filter missing' };
        filter.value = 'figure';
        filter.dispatchEvent(new Event('change', { bubbles: true }));
        await new Promise((resolve) => setTimeout(resolve, 40));
        filter.value = 'all';
        filter.dispatchEvent(new Event('change', { bubbles: true }));
        const search = dialog.querySelector('.scripts-search input');
        if (!(search instanceof HTMLInputElement)) return { error: 'script search missing' };
        const state = await window.physim.getScriptState();
        if (!state.catalog.scripts.length) return { error: 'script catalog empty after create' };
        const created = state.catalog.scripts[0];
        search.value = created.name;
        search.dispatchEvent(new Event('input', { bubbles: true }));
        const maximize = dialog.querySelector('button[title="Развернуть"]');
        if (!(maximize instanceof HTMLElement)) return { error: 'scripts maximize missing' };
        maximize.click();
        await new Promise((resolve) => setTimeout(resolve, 40));
        if (dialog.getAttribute('data-maximized') !== '1') return { error: 'scripts dialog did not maximize' };
        dialog.querySelector('button[title="Восстановить"]')?.click();
        await new Promise((resolve) => setTimeout(resolve, 40));
        if (dialog.getAttribute('data-maximized') === '1') return { error: 'scripts dialog did not restore' };
        const cameraAfter = window.physimDebug?.camera?.() ?? cameraBefore;
        if (cameraBefore && cameraAfter && (Math.abs(cameraAfter.x - cameraBefore.x) > 1e-4 || Math.abs(cameraAfter.y - cameraBefore.y) > 1e-4 || Math.abs(cameraAfter.pixelsPerMeter - cameraBefore.pixelsPerMeter) > 1e-4)) {
          return { error: 'scripts editor moved the camera' };
        }
        const consoles = [...dialog.querySelectorAll('button')].map((item) => item.textContent);
        if (!consoles.includes('Консоль') || !consoles.some((item) => (item || '').startsWith('Проблемы')) || !consoles.includes('Global')) {
          return { error: 'script bottom panels missing' };
        }
        const current = await window.physim.getScriptState();
        const sceneId = current.catalog.nextScriptId || 1;
        const sceneScript = { id: sceneId, name: 'scene.js', ownerKind: 'scene', source: 'function onStart(scene, state) {\\n}\\n' };
        const applied = await window.physim.applyScriptCatalog({
          nextScriptId: sceneId + 1,
          scripts: [...current.catalog.scripts, sceneScript],
          bindings: [...current.catalog.bindings.filter((binding) => !(binding.ownerKind === 'scene' && binding.ownerId === 0)), { ownerKind: 'scene', ownerId: 0, scriptId: sceneId, enabled: true }],
          globals: current.catalog.globals ?? [],
        }, current.sceneEpoch);
        if (!applied.ok) return { error: applied.error || 'scene script assign failed' };
        dialog.querySelector('button[title="Закрыть"]')?.click();
        await new Promise((resolve) => setTimeout(resolve, 80));
        const settingsButton = document.querySelector('button[title="Настройки симуляции"]');
        if (!(settingsButton instanceof HTMLElement)) return { error: 'settings button missing' };
        settingsButton.click();
        await new Promise((resolve) => setTimeout(resolve, 500));
        const openEditor = [...document.querySelectorAll('.float-dialog[data-window-id="settings"] button')].find((item) => item.textContent === 'Открыть в редакторе');
        if (!(openEditor instanceof HTMLElement)) return { error: 'open script from settings missing' };
        openEditor.click();
        await new Promise((resolve) => setTimeout(resolve, 160));
        const reopened = document.querySelector('.float-dialog[data-window-id="scripts"]');
        if (!(reopened instanceof HTMLElement)) return { error: 'scripts editor did not reopen from properties' };
        const activeTab = reopened.querySelector('.scripts-tab.active')?.textContent || '';
        if (!activeTab.includes('scene.js')) return { error: 'property window did not open assigned script' };
        const cameraFromProps = window.physimDebug?.camera?.() ?? cameraBefore;
        if (cameraBefore && cameraFromProps && (Math.abs(cameraFromProps.x - cameraBefore.x) > 1e-4 || Math.abs(cameraFromProps.y - cameraBefore.y) > 1e-4 || Math.abs(cameraFromProps.pixelsPerMeter - cameraBefore.pixelsPerMeter) > 1e-4)) {
          return { error: 'opening script from properties moved the camera' };
        }
        const help = reopened.querySelector('button[title="Справка по API"]');
        if (!(help instanceof HTMLElement)) return { error: 'api help button missing' };
        help.click();
        await new Promise((resolve) => setTimeout(resolve, 40));
        if (!reopened.querySelector('.scripts-help')) return { error: 'api help panel missing' };
        const globalTab = [...reopened.querySelectorAll('button')].find((item) => item.textContent === 'Global');
        if (!(globalTab instanceof HTMLElement)) return { error: 'global tab missing' };
        globalTab.click();
        await new Promise((resolve) => setTimeout(resolve, 40));
        const addGlobal = [...reopened.querySelectorAll('button')].find((item) => item.textContent === 'Добавить');
        if (!(addGlobal instanceof HTMLElement)) return { error: 'add global missing' };
        addGlobal.click();
        await new Promise((resolve) => setTimeout(resolve, 40));
        const nameInput = reopened.querySelector('.scripts-globalform input');
        if (!(nameInput instanceof HTMLInputElement)) return { error: 'global name input missing' };
        const setInput = (input, value) => {
          const proto = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value');
          proto?.set?.call(input, value);
          input.dispatchEvent(new Event('input', { bubbles: true }));
        };
        setInput(nameInput, 'intakeOpen');
        const typeSelect = reopened.querySelector('.scripts-globalform select');
        if (!(typeSelect instanceof HTMLSelectElement)) return { error: 'global type missing' };
        typeSelect.value = 'boolean';
        typeSelect.dispatchEvent(new Event('change', { bubbles: true }));
        await new Promise((resolve) => setTimeout(resolve, 40));
        const valueInput = [...reopened.querySelectorAll('.scripts-globalform input')].at(1);
        if (valueInput instanceof HTMLInputElement) setInput(valueInput, 'false');
        const okGlobal = [...reopened.querySelectorAll('.scripts-globalform button')].find((item) => item.textContent === 'OK');
        if (!(okGlobal instanceof HTMLElement)) return { error: 'global ok missing' };
        okGlobal.click();
        await new Promise((resolve) => setTimeout(resolve, 160));
        const afterGlobal = await window.physim.getScriptState();
        if (!(afterGlobal.catalog.globals || []).some((item) => item.name === 'intakeOpen' && item.value === 'false')) {
          return { error: 'declared global was not stored' };
        }
        reopened.querySelector('button[title="Справка по API"]')?.click();
        await new Promise((resolve) => setTimeout(resolve, 40));
        const cmContent = reopened.querySelector('.cm-content');
        if (!(cmContent instanceof HTMLElement)) return { error: 'script editor content missing' };
        cmContent.focus();
        const viewDoc = reopened.querySelector('.cm-editor');
        if (!viewDoc) return { error: 'codemirror view missing' };
        document.execCommand('selectAll');
        document.execCommand('insertText', false, 'function onStart(scene, state) {\\n  scene.');
        await new Promise((resolve) => setTimeout(resolve, 200));
        let tooltip = document.querySelector('.cm-tooltip-autocomplete');
        if (!tooltip) {
          cmContent.dispatchEvent(new KeyboardEvent('keydown', { key: ' ', code: 'Space', ctrlKey: true, bubbles: true }));
          await new Promise((resolve) => setTimeout(resolve, 120));
          tooltip = document.querySelector('.cm-tooltip-autocomplete');
        }
        if (!tooltip) return { error: 'autocomplete tooltip missing after dot' };
        const tooltipBg = getComputedStyle(tooltip).backgroundColor;
        if (tooltipBg === 'rgb(255, 255, 255)') return { error: 'autocomplete tooltip is not dark' };
        reopened.querySelector('button[title="Закрыть"]')?.click();
        document.querySelector('.float-dialog[data-window-id="settings"] button[title="Закрыть"]')?.click();
        return { error: '', ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (scriptsUi.error || !scriptsUi.ok) {
      throw new Error(scriptsUi.error || 'scripts editor tests failed');
    }

    result.ok = true;
    result.circleId = circleId;
    result.boxId = boxId;
  } catch (error) {
    result.error = error instanceof Error ? error.message : String(error);
  }
  fs.writeFileSync(path.join(__dirname, '..', 'editor-test-result.json'), JSON.stringify(result, null, 2));
  if (!result.ok) {
    throw new Error(String(result.error ?? 'editor test failed'));
  }
}
