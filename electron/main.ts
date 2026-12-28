import { app, BrowserWindow, ipcMain } from 'electron';
import fs from 'node:fs';
import path from 'node:path';

type NativeAddon = {
  start: () => void;
  stop: () => void;
  setPaused: (paused: boolean) => void;
  stepOnce: () => void;
  resetScene: () => void;
  setParams: (params: Record<string, unknown>) => void;
  pointerDown: (x: number, y: number) => void;
  pointerMove: (x: number, y: number) => void;
  pointerUp: () => void;
  cancelDrag: () => void;
  getSnapshot: () => Buffer;
  getStaticScene: () => Buffer;
  getStaticGeneration: () => number;
  startVisualSuite: (suite: string, outputRoot: string) => void;
  getVisualStatus: () => string;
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

const native = loadNative();
let mainWindow: BrowserWindow | null = null;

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
    },
  });

  const dev = process.env.PHYSIM_DEV === '1';
  if (dev) {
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
    native.cancelDrag();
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
    offset += 20;
  }
  return { dragActive, awakeCount, contactCount, bodies };
}

async function runAutotest(): Promise<void> {
  const result: Record<string, unknown> = { ok: false };
  try {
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
        const rect = canvas.getBoundingClientRect();
        const samples = [
          [0.35, 0.58],
          [0.42, 0.62],
          [0.50, 0.66],
          [0.60, 0.58],
          [0.70, 0.64],
        ];
        let dragActive = false;
        for (const [sx, sy] of samples) {
          const x = rect.left + rect.width * sx;
          const y = rect.top + rect.height * sy;
          canvas.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, clientX: x, clientY: y, button: 0, pointerId: 1, pointerType: 'mouse' }));
          await new Promise((resolve) => setTimeout(resolve, 60));
          const snap = await window.physim.getSnapshot();
          const view = new DataView(snap instanceof ArrayBuffer ? snap : snap.buffer);
          dragActive = view.getUint32(84, true) !== 0;
          canvas.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, clientX: x, clientY: y, button: 0, pointerId: 1, pointerType: 'mouse' }));
          await new Promise((resolve) => setTimeout(resolve, 40));
          if (dragActive) break;
        }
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

app.whenReady().then(() => {
  native.start();
  if (process.env.PHYSIM_VISUAL === '1') {
    native.startVisualSuite(process.env.PHYSIM_VISUAL_SUITE || 'quick', 'benchmark-results');
  }

  ipcMain.handle('physim:getSnapshot', () => native.getSnapshot());
  ipcMain.handle('physim:getStaticScene', () => native.getStaticScene());
  ipcMain.handle('physim:getStaticGeneration', () => native.getStaticGeneration());
  ipcMain.handle('physim:startVisualSuite', (_event, suite: string, outputRoot: string) => {
    native.startVisualSuite(suite, outputRoot);
  });
  ipcMain.handle('physim:getVisualStatus', () => native.getVisualStatus());
  ipcMain.handle('physim:getLaunchMode', () => ({
    visual: process.env.PHYSIM_VISUAL === '1',
    suite: process.env.PHYSIM_VISUAL_SUITE || 'quick',
  }));
  ipcMain.handle('physim:setPaused', (_event, paused: boolean) => native.setPaused(paused));
  ipcMain.handle('physim:stepOnce', () => native.stepOnce());
  ipcMain.handle('physim:resetScene', () => native.resetScene());
  ipcMain.handle('physim:setParams', (_event, params: Record<string, unknown>) => native.setParams(params));
  ipcMain.handle('physim:pointerDown', (_event, x: number, y: number) => {
    native.pointerDown(x, y);
  });
  ipcMain.handle('physim:pointerMove', (_event, x: number, y: number) => native.pointerMove(x, y));
  ipcMain.handle('physim:pointerUp', () => native.pointerUp());
  ipcMain.handle('physim:cancelDrag', () => native.cancelDrag());

  createWindow();
});

app.on('window-all-closed', () => {
  native.stop();
  if (process.platform !== 'darwin') {
    app.quit();
  }
});

app.on('before-quit', () => {
  native.stop();
});
