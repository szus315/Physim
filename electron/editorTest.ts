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
        const pointer = (type, x, y) => {
          canvas.dispatchEvent(new PointerEvent(type, {
            bubbles: true,
            clientX: x,
            clientY: y,
            button: 0,
            buttons: type === 'pointerup' ? 0 : 1,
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
        const afterMove = await firstBody();
        if (!afterMove || Math.abs(afterMove.x - beforeMove.x) < 0.05) {
          return { error: 'move tool did not change pose' };
        }

        clickTitle('Вращение');
        const beforeRotate = await firstBody();
        if (!beforeRotate) return { error: 'body missing before rotate' };
        fitted = await fittedCamera();
        center = toClient(beforeRotate.x, beforeRotate.y, fitted.camera, fitted.rect);
        await drag(center.x + 24, center.y, center.x, center.y - 24);
        const afterRotate = await firstBody();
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
        if (!(weld instanceof HTMLButtonElement) || !weld.disabled) return { error: 'single-body weld should stay disabled' };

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
        if (!(massField instanceof HTMLInputElement) || Math.abs(Number(massField.value) - afterDensity.mass) > 0.05) {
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
        const attachedAgain = windowsOf('Материал', bodyA.id).find((dialog) => dialog.getAttribute('data-attached') === '1');
        if (!attachedAgain) return { error: 'identical material dialog did not reopen' };
        const secondTitle = attachedAgain.querySelector('.float-titlebar');
        const secondRect = attachedAgain.getBoundingClientRect();
        secondTitle?.dispatchEvent(new PointerEvent('pointerdown', {
          bubbles: true, clientX: secondRect.left + 20, clientY: secondRect.top + 10, button: 0, pointerId: 8, pointerType: 'mouse',
        }));
        window.dispatchEvent(new PointerEvent('pointermove', {
          bubbles: true, clientX: secondRect.left + 40, clientY: secondRect.top + 24, button: 0, pointerId: 8, pointerType: 'mouse',
        }));
        await sleep(40);
        materialWindows = windowsOf('Материал', bodyA.id);
        if (materialWindows.length !== 2) return { error: 'second identical dialog missing' };
        const ids = materialWindows.map((dialog) => dialog.getAttribute('data-window-id'));
        if (new Set(ids).size !== 2 || !ids.includes(detachedId)) return { error: 'window ids are not unique' };

        const firstDensity = materialWindows[0].querySelector('[data-field="density"] input[type="number"]');
        if (!(firstDensity instanceof HTMLInputElement)) return { error: 'density input missing' };
        firstDensity.focus();
        setValue?.call(firstDensity, '1.25');
        firstDensity.dispatchEvent(new Event('input', { bubbles: true }));
        firstDensity.dispatchEvent(new Event('change', { bubbles: true }));
        firstDensity.blur();
        await sleep(200);
        const synced = windowsOf('Материал', bodyA.id).map((dialog) => {
          const input = dialog.querySelector('[data-field="density"] input[type="number"]');
          return input instanceof HTMLInputElement ? Number(input.value) : NaN;
        });
        if (synced.some((value) => Math.abs(value - 1.25) > 0.02)) return { error: 'material windows did not sync' };

        const pointB = toClient(bodyB.x, bodyB.y);
        canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: pointB.x, clientY: pointB.y, button: 0, pointerId: 1 }));
        canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: pointB.x, clientY: pointB.y, button: 0, pointerId: 1 }));
        await sleep(80);
        if (windowsOf('Материал', bodyA.id).length !== 2) return { error: 'selection change retargeted open dialogs' };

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
          button: 2, pointerId: 1, pointerType: 'mouse',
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
        return { ok: true };
      })()
    `)) as { ok?: boolean; error?: string };
    if (saveUi.error || !saveUi.ok) {
      throw new Error(saveUi.error || 'save/state tests failed');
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
