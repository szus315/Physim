import { app, BrowserWindow, ipcMain } from 'electron';
import fs from 'node:fs';
import path from 'node:path';
import { registerSceneIpc } from './sceneIpc';
import { SceneSession } from './sceneSession';
import { runEditorPerf } from './editorPerf';
import { runIdlePerf } from './idlePerf';
import { runEditorTest } from './editorTest';
import { runSceneTest } from './sceneTest';
import type { NativeSceneCapture, SceneCamera } from './sceneDocument';
import { runSessionIntegrityTest } from './sessionIntegrityTest';

type NativeAddon = {
  start: () => void;
  stop: () => void;
  setPaused: (paused: boolean) => void;
  stepOnce: () => void;
  resetScene: () => void;
  setParams: (params: Record<string, unknown>) => void;
  pointerDown: (x: number, y: number, sceneEpoch?: number) => void;
  pointerMove: (x: number, y: number, sceneEpoch?: number) => void;
  pointerUp: (sceneEpoch?: number) => void;
  cancelDrag: (sceneEpoch?: number) => void;
  spawnBody: (desc: Record<string, unknown>, sceneEpoch?: number) => number;
  destroyBody: (id: number, sceneEpoch?: number) => boolean;
  setBodyTransform: (id: number, x: number, y: number, angle: number, sceneEpoch?: number) => boolean;
  setBodyKind: (id: number, kind: number, sceneEpoch?: number) => boolean;
  setBodyMaterial: (
    id: number,
    patch: { density?: number; friction?: number; restitution?: number },
    sceneEpoch?: number,
  ) => boolean;
  setBodyAppearance: (
    id: number,
    patch: { color?: { r: number; g: number; b: number }; showBorder?: boolean; text?: string },
    sceneEpoch?: number,
  ) => boolean;
  setBodyCircle: (id: number, patch: { radius?: number; limitRotation?: boolean }, sceneEpoch?: number) => boolean;
  createJoint: (desc: Record<string, unknown>, sceneEpoch?: number) => number;
  destroyJoint: (id: number, sceneEpoch?: number) => boolean;
  setJointProperties: (id: number, patch: Record<string, unknown>, sceneEpoch?: number) => boolean;
  setJointWorldAnchor: (id: number, first: boolean, x: number, y: number, sceneEpoch?: number) => boolean;
  getJointProperties: (id: number) => unknown;
  editorOp: (op: Record<string, unknown>, sceneEpoch?: number) => { ok: boolean; createdIds: number[] };
  getSnapshot: () => Buffer;
  getStaticScene: () => Buffer;
  getStaticGeneration: () => number;
  getFrame: (
    knownGeneration: number,
    knownPropertyRevision?: number,
    knownSequence?: number,
  ) => {
    snapshot: Buffer | null;
    staticScene: Buffer | null;
    sceneEpoch: number;
    propertyRevision: number;
    snapshotSequence: number;
    propertyUpdates: Array<{
      id: number;
      density?: number;
      friction?: number;
      restitution?: number;
      color?: { r: number; g: number; b: number };
      showBorder?: boolean;
      text?: string;
    }>;
    jointUpdates: unknown[];
  };
  getSceneEpoch: () => number;
  getCommandStats: () => {
    enqueued: number;
    executed: number;
    coalesced: number;
    queueSize: number;
    maxQueueSize: number;
    frameCopies: number;
    frameCopyMs: number;
  };
  startVisualSuite: (suite: string, outputRoot: string) => void;
  getVisualStatus: () => string;
  captureScene: () => NativeSceneCapture;
  loadScene: (capture: NativeSceneCapture) => boolean;
  getScriptState: () => unknown;
  applyScriptCatalog: (catalog: unknown, sceneEpoch?: number) => { ok: boolean; error: string };
  setScriptsEnabled: (enabled: boolean, sceneEpoch?: number) => boolean;
  setScriptGlobal: (name: string, value: string) => { ok: boolean; error: string };
  clearScriptLogs: () => void;
  newEmptyScene: (config?: { width: number; height: number; left: boolean; right: boolean; bottom: boolean; top: boolean }) => void;
  loadDemoScene: () => void;
  isPaused: () => boolean;
};

function loadNative(): NativeAddon {
  const candidates = [
    path.join(__dirname, '..', 'native', 'build', 'Release', 'physim_native.node'),
    path.join(__dirname, '..', 'native', 'build', 'physim_native.node'),
    path.join(process.resourcesPath, 'native', 'physim_native.node'),
  ];
  for (const candidate of candidates) {
    try {
      // Native addon is loaded only in the main process.
      // eslint-disable-next-line @typescript-eslint/no-require-imports
      return require(candidate) as NativeAddon;
    } catch {
      // Try the next candidate.
    }
  }
  throw new Error('Не удалось загрузить native physics addon physim_native.node');
}

const renderBench = process.env.PHYSIM_RENDER_BENCH === '1';
const renderCoordsTest = process.env.PHYSIM_RENDER_COORDS_TEST === '1';
const rendererHarness = renderBench || renderCoordsTest;
const native = rendererHarness ? null : loadNative();
let mainWindow: BrowserWindow | null = null;
let sceneSession: SceneSession | null = null;
let allowQuit = false;
let nativeStopped = false;
let shutdownPromise: Promise<void> | null = null;
let cameraWaiter: ((camera: SceneCamera | null) => void) | null = null;

function skipSessionAutosave(): boolean {
  return (
    process.env.PHYSIM_AUTOTEST === '1' ||
    process.env.PHYSIM_SCENE_TEST === '1' ||
    process.env.PHYSIM_EDITOR_TEST === '1' ||
    process.env.PHYSIM_EDITOR_PERF === '1' ||
    process.env.PHYSIM_IDLE_PERF === '1' ||
    process.env.PHYSIM_RENDER_COORDS_TEST === '1' ||
    process.env.PHYSIM_RENDER_BENCH === '1'
  );
}

function stopNativeOnce(): void {
  if (nativeStopped) {
    return;
  }
  nativeStopped = true;
  native?.stop();
}

function requestLiveCamera(): Promise<SceneCamera | null> {
  if (!mainWindow || mainWindow.isDestroyed() || mainWindow.webContents.isDestroyed()) {
    return Promise.resolve(null);
  }
  return new Promise((resolve) => {
    const timer = setTimeout(() => {
      if (cameraWaiter) {
        cameraWaiter = null;
        resolve(null);
      }
    }, 800);
    cameraWaiter = (camera) => {
      clearTimeout(timer);
      cameraWaiter = null;
      resolve(camera);
    };
    mainWindow?.webContents.send('physim:queryCamera');
  });
}

async function finishShutdown(): Promise<void> {
  if (shutdownPromise) {
    return shutdownPromise;
  }
  shutdownPromise = (async () => {
    try {
      if (sceneSession && !skipSessionAutosave()) {
        const liveCamera = await requestLiveCamera();
        const camera = liveCamera ?? sceneSession.currentState().camera;
        await Promise.race([
          sceneSession.autosave(camera, true),
          new Promise((_, reject) => {
            setTimeout(() => reject(new Error('final autosave timeout')), 8000);
          }),
        ]);
      }
    } catch (error) {
      console.error(error instanceof Error ? error.message : error);
    } finally {
      stopNativeOnce();
      allowQuit = true;
      app.quit();
    }
  })();
  return shutdownPromise;
}

function createWindow(): void {
  mainWindow = new BrowserWindow({
    width: 1440,
    height: 900,
    x: 80,
    y: 60,
    minWidth: 960,
    minHeight: 640,
    backgroundColor: '#12151c',
    autoHideMenuBar: true,
    webPreferences: {
      preload: path.join(__dirname, 'preload.js'),
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: true,
      backgroundThrottling:
        process.env.PHYSIM_IDLE_PERF !== '1' &&
        process.env.PHYSIM_EDITOR_PERF !== '1' &&
        process.env.PHYSIM_EDITOR_TEST !== '1',
    },
  });

  mainWindow.on('close', (event) => {
    if (allowQuit || skipSessionAutosave() || !sceneSession) {
      return;
    }
    event.preventDefault();
    app.quit();
  });

  const dev = process.env.PHYSIM_DEV === '1';
  if (renderCoordsTest) {
    mainWindow.webContents.on('did-finish-load', () => {
      void pollRenderCoordsTest();
    });
    if (dev) {
      void mainWindow.loadURL('http://127.0.0.1:5173/render-coords-test.html');
    } else {
      void mainWindow.loadFile(path.join(__dirname, '..', 'dist', 'render-coords-test.html'));
    }
  } else if (renderBench) {
    const query = process.env.PHYSIM_RENDER_BENCH_ARGS || '';
    let polling = false;
    const startPoll = (): void => {
      if (polling) {
        return;
      }
      polling = true;
      void pollRenderBench();
    };
    mainWindow.webContents.on('console-message', (details) => {
      const outDir = process.env.PHYSIM_RENDER_BENCH_OUT;
      if (outDir) {
        fs.mkdirSync(outDir, { recursive: true });
        fs.appendFileSync(path.join(outDir, 'console.log'), `${details.message}\n`);
      }
    });
    mainWindow.webContents.on('did-fail-load', (_event, code, desc) => {
      const outDir = process.env.PHYSIM_RENDER_BENCH_OUT;
      if (outDir) {
        fs.mkdirSync(outDir, { recursive: true });
        fs.appendFileSync(path.join(outDir, 'console.log'), `did-fail-load ${code} ${desc}\n`);
      }
    });
    mainWindow.webContents.on('render-process-gone', (_event, details) => {
      const outDir = process.env.PHYSIM_RENDER_BENCH_OUT;
      if (outDir) {
        fs.mkdirSync(outDir, { recursive: true });
        fs.writeFileSync(path.join(outDir, 'error.json'), JSON.stringify({ error: details.reason }, null, 2));
      }
    });
    mainWindow.webContents.on('did-finish-load', startPoll);
    if (dev) {
      void mainWindow.loadURL(`http://127.0.0.1:5173/renderer-bench.html${query ? `?${query}` : ''}`);
    } else {
      void mainWindow.loadFile(path.join(__dirname, '..', 'dist', 'renderer-bench.html'), {
        search: query,
      });
    }
    setTimeout(startPoll, 1000);
  } else if (dev) {
    void mainWindow.loadURL('http://127.0.0.1:5173');
  } else {
    void mainWindow.loadFile(path.join(__dirname, '..', 'dist', 'index.html'));
  }

  if (process.env.PHYSIM_AUTOTEST === '1') {
    mainWindow.webContents.on('did-finish-load', () => {
      setTimeout(() => {
        void runAutotest();
      }, 1200);
    });
  }

  mainWindow.on('blur', () => {
    native?.cancelDrag();
  });
  mainWindow.webContents.on('before-input-event', (_event, input) => {
    if (input.type === 'keyDown' && input.key === 'F12') {
      mainWindow?.webContents.openDevTools({ mode: 'detach' });
    }
  });
  mainWindow.on('closed', () => {
    mainWindow = null;
  });
}

async function pollRenderCoordsTest(): Promise<void> {
  const started = Date.now();
  const resultPath = path.join(__dirname, '..', 'render-coords-test-result.json');
  while (Date.now() - started < 45000) {
    let state: { done?: boolean; ok?: boolean; error?: string; details?: unknown } | null = null;
    try {
      state = (await mainWindow?.webContents.executeJavaScript(
        'window.__PHYSIM_RENDER_COORDS_TEST__ || null',
      )) as { done?: boolean; ok?: boolean; error?: string; details?: unknown } | null;
    } catch {
      state = null;
    }
    if (state?.done) {
      fs.writeFileSync(resultPath, JSON.stringify(state, null, 2));
      app.exit(state.ok ? 0 : 1);
      return;
    }
    await new Promise((resolve) => setTimeout(resolve, 100));
  }
  fs.writeFileSync(resultPath, JSON.stringify({ ok: false, error: 'timeout' }, null, 2));
  app.exit(1);
}

async function pollRenderBench(): Promise<void> {
  const started = Date.now();
  const outDir = process.env.PHYSIM_RENDER_BENCH_OUT || path.join(__dirname, '..', 'benchmark-results');
  let lastProgress = '';
  fs.mkdirSync(outDir, { recursive: true });
  while (Date.now() - started < 45 * 60 * 1000) {
    let state: { done?: boolean; error?: string; progress?: string; report?: unknown } | null = null;
    try {
      state = (await mainWindow?.webContents.executeJavaScript('window.__PHYSIM_RENDER_BENCH__ || null')) as
        | { done?: boolean; error?: string; progress?: string; report?: unknown }
        | null;
      if (state && !state.done && state.progress && state.progress !== lastProgress) {
        lastProgress = state.progress;
        fs.appendFileSync(path.join(outDir, 'progress.log'), `${new Date().toISOString()} ${state.progress}\n`);
      }
    } catch {
      state = null;
    }
    if (state?.done) {
      if (state.error) {
        fs.writeFileSync(path.join(outDir, 'error.json'), JSON.stringify({ error: state.error }, null, 2));
        app.exit(1);
        return;
      }
      fs.writeFileSync(path.join(outDir, 'summary.json'), JSON.stringify(state.report, null, 2));
      app.quit();
      return;
    }
    await new Promise((resolve) => setTimeout(resolve, 250));
  }
  app.exit(1);
}

function readSnapshot(buffer: Buffer): {
  dragActive: boolean;
  awakeCount: number;
  contactCount: number;
  bodies: Array<{ id: number; x: number; y: number; flags: number }>;
} {
  const dragActive = buffer.readUInt32LE(84) !== 0;
  const contactCount = buffer.readUInt32LE(60);
  const awakeCount = buffer.readUInt32LE(64);
  const bodyCount = buffer.readUInt32LE(16);
  const bodies = [];
  let offset = 132;
  for (let i = 0; i < bodyCount; i += 1) {
    bodies.push({
      id: buffer.readUInt32LE(offset),
      x: buffer.readFloatLE(offset + 4),
      y: buffer.readFloatLE(offset + 8),
      flags: buffer.readUInt32LE(offset + 16),
    });
    offset += 32;
  }
  return { dragActive, awakeCount, contactCount, bodies };
}

async function runAutotest(): Promise<void> {
  const result: Record<string, unknown> = { ok: false };
  try {
    if (!native) {
      throw new Error('native addon is required for autotest');
    }
    const before = readSnapshot(native.getSnapshot());
    const target = before.bodies.find((body) => (body.flags & 4) === 0 && body.y > 1.0);
    if (!target) {
      throw new Error('no dynamic body found');
    }
    native.pointerDown(target.x, target.y);
    await new Promise((resolve) => setTimeout(resolve, 50));
    const grabbed = readSnapshot(native.getSnapshot());
    native.pointerMove(target.x + 1.2, target.y + 0.8);
    await new Promise((resolve) => setTimeout(resolve, 250));
    const dragged = readSnapshot(native.getSnapshot());
    const moved = dragged.bodies.find((body) => body.id === target.id);
    native.pointerUp();
    await new Promise((resolve) => setTimeout(resolve, 40));
    const released = readSnapshot(native.getSnapshot());

    const pagePick = await mainWindow?.webContents.executeJavaScript(`
      (async () => {
        const canvas = document.querySelector('canvas');
        if (!canvas) return { error: 'no canvas' };
        const dragTool = document.querySelector('button[title="Перетаскивание"]');
        if (dragTool instanceof HTMLElement) {
          dragTool.click();
        }
        const fit = document.querySelector('button[title="Вписать сцену"]');
        if (fit instanceof HTMLElement) {
          fit.click();
        }
        await new Promise((resolve) => setTimeout(resolve, 80));
        const rect = canvas.getBoundingClientRect();
        const camera = window.physimDebug?.camera?.();
        const captured = await window.physim.captureScene();
        const margin = 24;
        let point = null;
        for (const body of captured.bodies || []) {
          if (!camera || (body.kind !== 0 && body.kind !== 'dynamic')) continue;
          const sx = rect.width * 0.5 + (body.x - camera.x) * camera.pixelsPerMeter;
          const sy = rect.height * 0.5 - (body.y - camera.y) * camera.pixelsPerMeter;
          if (sx > margin && sy > margin && sx < rect.width - margin && sy < rect.height - margin) {
            point = { x: rect.left + sx, y: rect.top + sy };
            break;
          }
        }
        if (!point) return { width: rect.width, height: rect.height, left: rect.left, top: rect.top, dragActive: false };
        canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: point.x, clientY: point.y, button: 0, buttons: 1, pointerId: 1, pointerType: 'mouse' }));
        canvas.dispatchEvent(new PointerEvent('pointermove', { bubbles: true, clientX: point.x + 16, clientY: point.y, button: 0, buttons: 1, pointerId: 1, pointerType: 'mouse' }));
        await new Promise((resolve) => setTimeout(resolve, 80));
        const snap = await window.physim.getSnapshot();
        const view = new DataView(snap instanceof ArrayBuffer ? snap : snap.buffer);
        const dragActive = view.getUint32(84, true) !== 0;
        canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: point.x + 16, clientY: point.y, button: 0, pointerId: 1, pointerType: 'mouse' }));
        await new Promise((resolve) => setTimeout(resolve, 40));
        return { width: rect.width, height: rect.height, left: rect.left, top: rect.top, dragActive };
      })()
    `);

    result.nativeGrab = grabbed.dragActive;
    result.nativeRelease = !released.dragActive;
    result.moved = moved ? Math.hypot(moved.x - target.x, moved.y - target.y) : 0;
    result.awakeAfterDrag = dragged.awakeCount;
    result.canvas = pagePick;
    result.ok = Boolean(
      grabbed.dragActive &&
        !released.dragActive &&
        moved &&
        Math.hypot(moved.x - target.x, moved.y - target.y) > 0.05 &&
        pagePick &&
        pagePick.dragActive,
    );
  } catch (error) {
    result.error = error instanceof Error ? error.message : String(error);
  }
  fs.writeFileSync(path.join(__dirname, '..', 'autotest-result.json'), JSON.stringify(result, null, 2));
  app.quit();
}

function requireNative(): NativeAddon {
  if (!native) {
    throw new Error('native physics addon is not loaded');
  }
  return native;
}

if (process.env.PHYSIM_USER_DATA) {
  app.setPath('userData', process.env.PHYSIM_USER_DATA);
}

app.whenReady().then(async () => {
  if (native) {
    native.start();
    if (process.env.PHYSIM_VISUAL === '1') {
      native.startVisualSuite(process.env.PHYSIM_VISUAL_SUITE || 'quick', 'benchmark-results');
    }
    const skipSession =
      process.env.PHYSIM_AUTOTEST === '1' ||
      process.env.PHYSIM_VISUAL === '1' ||
      process.env.PHYSIM_SCENE_TEST === '1' ||
      process.env.PHYSIM_EDITOR_TEST === '1' ||
      process.env.PHYSIM_EDITOR_PERF === '1' ||
      process.env.PHYSIM_IDLE_PERF === '1';
    sceneSession = new SceneSession(app.getPath('userData'), native);
    if (!skipSession) {
      await sceneSession.bootstrap();
    }
    registerSceneIpc(sceneSession, () => mainWindow);
    if (process.env.PHYSIM_SCENE_TEST === '1') {
      void runSceneTest(sceneSession, native, app.getPath('userData'))
        .then(() => app.exit(0))
        .catch(() => app.exit(1));
      return;
    }
    ipcMain.handle('physim:getSnapshot', () => requireNative().getSnapshot());
    ipcMain.handle('physim:getStaticScene', () => requireNative().getStaticScene());
    ipcMain.handle('physim:getStaticGeneration', () => requireNative().getStaticGeneration());
    ipcMain.handle('physim:getFrame', (_event, knownGeneration: number, knownPropertyRevision?: number, knownSequence?: number) =>
      requireNative().getFrame(knownGeneration, knownPropertyRevision, knownSequence),
    );
    ipcMain.handle('physim:getSceneEpoch', () => requireNative().getSceneEpoch());
    ipcMain.handle('physim:getCommandStats', () => requireNative().getCommandStats());
    ipcMain.handle('physim:startVisualSuite', (_event, suite: string, outputRoot: string) => {
      requireNative().startVisualSuite(suite, outputRoot);
    });
    ipcMain.handle('physim:getVisualStatus', () => requireNative().getVisualStatus());
    ipcMain.handle('physim:getLaunchMode', () => ({
      visual: process.env.PHYSIM_VISUAL === '1',
      suite: process.env.PHYSIM_VISUAL_SUITE || 'quick',
    }));
    ipcMain.handle('physim:setPaused', (_event, paused: boolean) => requireNative().setPaused(paused));
    ipcMain.handle('physim:stepOnce', () => requireNative().stepOnce());
    ipcMain.handle('physim:resetScene', () => requireNative().resetScene());
    ipcMain.handle('physim:setParams', (_event, params: Record<string, unknown>) => requireNative().setParams(params));
    ipcMain.handle('physim:pointerDown', (_event, x: number, y: number, sceneEpoch?: number) => {
      requireNative().pointerDown(x, y, sceneEpoch);
    });
    ipcMain.handle('physim:pointerMove', (_event, x: number, y: number, sceneEpoch?: number) =>
      requireNative().pointerMove(x, y, sceneEpoch),
    );
    ipcMain.handle('physim:pointerUp', (_event, sceneEpoch?: number) => requireNative().pointerUp(sceneEpoch));
    ipcMain.handle('physim:cancelDrag', (_event, sceneEpoch?: number) => requireNative().cancelDrag(sceneEpoch));
    ipcMain.handle('physim:spawnBody', (_event, desc: Record<string, unknown>, sceneEpoch?: number) =>
      requireNative().spawnBody(desc, sceneEpoch),
    );
    ipcMain.handle('physim:destroyBody', (_event, id: number, sceneEpoch?: number) => requireNative().destroyBody(id, sceneEpoch));
    ipcMain.handle(
      'physim:setBodyTransform',
      (_event, id: number, x: number, y: number, angle: number, sceneEpoch?: number) =>
        requireNative().setBodyTransform(id, x, y, angle, sceneEpoch),
    );
    ipcMain.handle('physim:setBodyKind', (_event, id: number, kind: number, sceneEpoch?: number) =>
      requireNative().setBodyKind(id, kind, sceneEpoch),
    );
    ipcMain.handle(
      'physim:setBodyMaterial',
      (_event, id: number, patch: { density?: number; friction?: number; restitution?: number }, sceneEpoch?: number) =>
        requireNative().setBodyMaterial(id, patch, sceneEpoch),
    );
    ipcMain.handle(
      'physim:setBodyAppearance',
      (
        _event,
        id: number,
        patch: { color?: { r: number; g: number; b: number }; showBorder?: boolean; text?: string },
        sceneEpoch?: number,
      ) => requireNative().setBodyAppearance(id, patch, sceneEpoch),
    );
    ipcMain.handle(
      'physim:setBodyCircle',
      (_event, id: number, patch: { radius?: number; limitRotation?: boolean }, sceneEpoch?: number) =>
        requireNative().setBodyCircle(id, patch, sceneEpoch),
    );
    ipcMain.handle('physim:createJoint', (_event, desc: Record<string, unknown>, sceneEpoch?: number) =>
      requireNative().createJoint(desc, sceneEpoch),
    );
    ipcMain.handle('physim:destroyJoint', (_event, id: number, sceneEpoch?: number) => requireNative().destroyJoint(id, sceneEpoch));
    ipcMain.handle(
      'physim:setJointProperties',
      (_event, id: number, patch: Record<string, unknown>, sceneEpoch?: number) =>
        requireNative().setJointProperties(id, patch, sceneEpoch),
    );
    ipcMain.handle(
      'physim:setJointWorldAnchor',
      (_event, id: number, first: boolean, x: number, y: number, sceneEpoch?: number) =>
        requireNative().setJointWorldAnchor(id, first, x, y, sceneEpoch),
    );
    ipcMain.handle('physim:getJointProperties', (_event, id: number) => requireNative().getJointProperties(id));
    ipcMain.handle('physim:editorOp', (_event, op: Record<string, unknown>, sceneEpoch?: number) => requireNative().editorOp(op, sceneEpoch));
    ipcMain.handle('physim:captureScene', () => requireNative().captureScene());
    ipcMain.handle('physim:getScriptState', () => requireNative().getScriptState());
    ipcMain.handle('physim:applyScriptCatalog', (_event, catalog: unknown, sceneEpoch?: number) =>
      requireNative().applyScriptCatalog(catalog, sceneEpoch),
    );
    ipcMain.handle('physim:setScriptsEnabled', (_event, enabled: boolean, sceneEpoch?: number) =>
      requireNative().setScriptsEnabled(enabled, sceneEpoch),
    );
    ipcMain.handle('physim:setScriptGlobal', (_event, name: string, value: string) => requireNative().setScriptGlobal(name, value));
    ipcMain.handle('physim:clearScriptLogs', () => requireNative().clearScriptLogs());
    ipcMain.on('physim:cameraReply', (_event, camera: SceneCamera) => {
      if (!cameraWaiter) {
        return;
      }
      if (
        camera &&
        Number.isFinite(camera.x) &&
        Number.isFinite(camera.y) &&
        Number.isFinite(camera.pixelsPerMeter) &&
        camera.pixelsPerMeter > 0
      ) {
        cameraWaiter(camera);
        return;
      }
      cameraWaiter(null);
    });
  }

  createWindow();

  if (process.env.PHYSIM_SESSION_TEST) {
    const session = sceneSession;
    const addon = native;
    mainWindow?.webContents.on('did-finish-load', () => {
      setTimeout(() => {
        if (!session || !addon || !mainWindow) {
          app.exit(1);
          return;
        }
        void runSessionIntegrityTest(
          process.env.PHYSIM_SESSION_TEST || '',
          session,
          addon,
          app.getPath('userData'),
          (script) => mainWindow!.webContents.executeJavaScript(script),
        )
          .then((quitApp) => {
            if (quitApp) {
              app.quit();
              if (process.env.PHYSIM_SESSION_TEST === 'shutdown') {
                app.quit();
              }
              return;
            }
            app.exit(0);
          })
          .catch(() => app.exit(1));
      }, 800);
    });
  }

  if (process.env.PHYSIM_IDLE_PERF === '1') {
    const addon = native;
    mainWindow?.webContents.on('did-finish-load', () => {
      setTimeout(() => {
        if (!addon || !mainWindow) {
          app.exit(1);
          return;
        }
        const outputDir = process.env.PHYSIM_IDLE_PERF_OUT || path.join(process.cwd(), 'benchmark-results', 'idle-perf-baseline');
        void runIdlePerf(addon as NativeAddon, (script) => mainWindow!.webContents.executeJavaScript(script), outputDir)
          .then(() => app.exit(0))
          .catch((error) => {
            fs.writeFileSync(
              path.join(outputDir, 'summary.json'),
              JSON.stringify({ ok: false, error: error instanceof Error ? error.message : String(error) }, null, 2),
            );
            app.exit(1);
          });
      }, 800);
    });
  }

  if (process.env.PHYSIM_EDITOR_PERF === '1') {
    const addon = native;
    mainWindow?.webContents.on('did-finish-load', () => {
      setTimeout(() => {
        if (!addon || !mainWindow) {
          app.exit(1);
          return;
        }
        const outputDir = process.env.PHYSIM_EDITOR_PERF_OUT || path.join(process.cwd(), 'benchmark-results', 'editor-perf-baseline');
        void runEditorPerf(addon, (script) => mainWindow!.webContents.executeJavaScript(script), outputDir)
          .then(() => app.exit(0))
          .catch((error) => {
            fs.writeFileSync(
              path.join(outputDir, 'summary.json'),
              JSON.stringify({ ok: false, error: error instanceof Error ? error.message : String(error) }, null, 2),
            );
            app.exit(1);
          });
      }, 800);
    });
  }

  if (process.env.PHYSIM_EDITOR_TEST === '1') {
    const session = sceneSession;
    const addon = native;
    mainWindow?.webContents.on('did-finish-load', () => {
      setTimeout(() => {
        if (!session || !addon || !mainWindow) {
          app.exit(1);
          return;
        }
        void runEditorTest(session, addon, app.getPath('userData'), (script) => mainWindow!.webContents.executeJavaScript(script))
          .then(() => app.exit(0))
          .catch(() => app.exit(1));
      }, 800);
    });
  }
});

app.on('window-all-closed', () => {
  if (process.platform !== 'darwin') {
    app.quit();
  }
});

app.on('before-quit', (event) => {
  if (allowQuit || !sceneSession || skipSessionAutosave()) {
    stopNativeOnce();
    return;
  }
  event.preventDefault();
  void finishShutdown();
});
