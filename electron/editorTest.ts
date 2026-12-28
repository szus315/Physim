import fs from 'node:fs';
import path from 'node:path';
import type { SceneSession } from './sceneSession';

interface NativeLike {
  newEmptyScene: () => void;
  setPaused: (paused: boolean) => void;
  spawnBody: (desc: Record<string, unknown>) => number;
  destroyBody: (id: number) => boolean;
  setBodyTransform: (id: number, x: number, y: number, angle: number) => boolean;
  setBodyKind: (id: number, kind: number) => boolean;
  captureScene: () => {
    bodies: Array<{ id: number; kind: number; x: number; y: number; angle: number; shape: number }>;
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
          const view = await snapshot();
          const rect = canvas.getBoundingClientRect();
          const minX = view.getFloat32(108, true);
          const minY = view.getFloat32(112, true);
          const maxX = view.getFloat32(116, true);
          const maxY = view.getFloat32(120, true);
          const pad = 1.2;
          const worldW = Math.max(1, maxX - minX + pad * 2);
          const worldH = Math.max(1, maxY - minY + pad * 2);
          return {
            rect,
            camera: {
              x: (minX + maxX) * 0.5,
              y: (minY + maxY) * 0.5,
              pixelsPerMeter: Math.min(rect.width / worldW, rect.height / worldH),
            },
          };
        };
        const toClient = (wx, wy, camera, rect) => ({
          x: rect.left + (wx - camera.x) * camera.pixelsPerMeter + rect.width * 0.5,
          y: rect.top + rect.height * 0.5 - (wy - camera.y) * camera.pixelsPerMeter,
        });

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

        clickTitle('Выделение');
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
        await sleep(40);
        const propertiesItem = [...document.querySelectorAll('.menu button')].find((button) =>
          (button.textContent || '').includes('Свойства'),
        );
        if (!(propertiesItem instanceof HTMLElement)) return { error: 'select context menu missing' };
        propertiesItem.click();
        await sleep(180);
        const propertiesDialog = [...document.querySelectorAll('.float-dialog')].find((dialog) =>
          (dialog.textContent || '').includes('Свойства'),
        );
        if (!(propertiesDialog instanceof HTMLElement) || (propertiesDialog.textContent || '').includes('Объект не выделен')) {
          return { error: 'select did not highlight the body' };
        }
        const close = propertiesDialog.querySelector('button[title="Закрыть"]');
        if (close instanceof HTMLElement) close.click();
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

        clickTitle('Выделение');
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
    capture = native.captureScene();
    const circle = capture.bodies.find((body) => body.id === circleId);
    const box = capture.bodies.find((body) => body.id === boxId);
    if (!circle || Math.abs(circle.x - 1.6) > 1e-3 || Math.abs(circle.angle - 0.4) > 2e-3) {
      throw new Error('circle transform mismatch');
    }
    if (!box || box.kind !== 0) {
      throw new Error('box kind mismatch');
    }

    const savePath = path.join(userData, 'edited.physcene');
    await session.saveManual(savePath, { x: 0, y: 4, pixelsPerMeter: 48 });
    native.newEmptyScene();
    await sleep(40);
    if (native.captureScene().bodies.length !== 0) {
      throw new Error('empty scene after edit');
    }
    const opened = session.openFile(savePath);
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
