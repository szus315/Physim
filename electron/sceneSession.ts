import { randomUUID } from 'node:crypto';
import path from 'node:path';
import {
  DEFAULT_CAMERA,
  captureFromDocument,
  documentFromCapture,
  loadSceneText,
  serializeScene,
  type NativeSceneCapture,
  type SceneCamera,
  type SceneDocument,
  type SceneSimulation,
} from './sceneDocument';
import { atomicWriteFile, ensureDir, fileExists, readTextFile } from './sceneFiles';

export type SceneOrigin = 'demo' | 'empty' | 'file' | 'untitled';

export interface DialogPersistState {
  x: number;
  y: number;
  open: boolean;
  collapsed: boolean;
}

export interface UiSettings {
  dialogs: Record<string, DialogPersistState>;
  snapGrid: boolean;
}

export interface SessionState {
  autosaveIntervalSec: number;
  recentScenes: string[];
  lastManualSavePath: string | null;
  lastOpenedPath: string | null;
  sceneId: string;
  sceneName: string;
  origin: SceneOrigin;
  camera: SceneCamera;
  ui: UiSettings;
}

export interface SessionBootstrap {
  firstLaunch: boolean;
  restored: boolean;
  paused: boolean;
  error: string;
  origin: SceneOrigin;
  sceneId: string;
  sceneName: string;
  filePath: string | null;
  camera: SceneCamera;
  simulation: SceneSimulation | null;
  recentScenes: string[];
  autosaveIntervalSec: number;
  lastManualSavePath: string | null;
}

export interface NativeSceneApi {
  captureScene: () => NativeSceneCapture;
  loadScene: (capture: NativeSceneCapture) => boolean;
  newEmptyScene: (config?: { width: number; height: number; left: boolean; right: boolean; bottom: boolean; top: boolean }) => void;
  loadDemoScene: () => void;
  setPaused: (paused: boolean) => void;
  isPaused: () => boolean;
}

const MAX_RECENT = 8;

function sanitizeUiSettings(raw: unknown): UiSettings {
  const dialogs: Record<string, DialogPersistState> = {};
  const snapGrid = Boolean(raw && typeof raw === 'object' && (raw as UiSettings).snapGrid);
  if (!raw || typeof raw !== 'object' || !('dialogs' in raw) || typeof (raw as UiSettings).dialogs !== 'object') {
    return { dialogs, snapGrid };
  }
  for (const [id, value] of Object.entries((raw as UiSettings).dialogs ?? {})) {
    if (!value || typeof value !== 'object') {
      continue;
    }
    if (!Number.isFinite(value.x) || !Number.isFinite(value.y)) {
      continue;
    }
    dialogs[id] = {
      x: value.x,
      y: value.y,
      open: Boolean(value.open),
      collapsed: Boolean(value.collapsed),
    };
  }
  return { dialogs, snapGrid };
}

function defaultSimulation(): SceneSimulation {
  return {
    physicsHz: 320,
    timeScale: 1,
    substeps: 4,
    gravity: 9.81,
    ccd: true,
    sleeping: true,
    workerAuto: true,
    workerCount: 8,
    seed: 0xa160d00,
  };
}

export class SceneSession {
  private writeChain: Promise<void> = Promise.resolve();
  private lastAutosaveKey = '';
  private state: SessionState;
  private launchFirst = false;
  private launchRestored = false;
  private launchError = '';

  constructor(
    private readonly rootDir: string,
    private readonly native: NativeSceneApi,
  ) {
    this.state = this.readState() ?? {
      autosaveIntervalSec: 30,
      recentScenes: [],
      lastManualSavePath: null,
      lastOpenedPath: null,
      sceneId: randomUUID(),
      sceneName: 'Демонстрационная сцена',
      origin: 'demo',
      camera: { ...DEFAULT_CAMERA },
      ui: { dialogs: {}, snapGrid: false },
    };
  }

  sessionDir(): string {
    return path.join(this.rootDir, 'session');
  }

  autosavePath(): string {
    return path.join(this.sessionDir(), 'autosave.physcene');
  }

  autosavePrevPath(): string {
    return path.join(this.sessionDir(), 'autosave.prev.physcene');
  }

  statePath(): string {
    return path.join(this.sessionDir(), 'state.json');
  }

  async bootstrap(): Promise<SessionBootstrap> {
    ensureDir(this.sessionDir());
    if (!fileExists(this.statePath()) && !fileExists(this.autosavePath()) && !fileExists(this.autosavePrevPath())) {
      this.native.loadDemoScene();
      this.state.origin = 'demo';
      this.state.sceneName = 'Демонстрационная сцена';
      this.state.lastOpenedPath = null;
      await this.persistState();
      return this.rememberBootstrap(this.snapshotBootstrap(true, false, ''));
    }

    const restored = (await this.tryRestoreAutosave(this.autosavePath())) || (await this.tryRestoreAutosave(this.autosavePrevPath()));
    if (!restored) {
      this.native.newEmptyScene();
      this.native.setPaused(true);
      this.state.origin = 'empty';
      this.state.sceneName = 'Пустая сцена';
      this.state.lastOpenedPath = null;
      await this.persistState();
      return this.rememberBootstrap(this.snapshotBootstrap(false, false, 'Не удалось восстановить рабочий сеанс. Создана пустая сцена.'));
    }

    this.native.setPaused(true);
    return this.rememberBootstrap(
      this.snapshotBootstrap(false, true, restored === 'prev' ? 'Восстановлена предыдущая корректная копия автосохранения.' : ''),
    );
  }

  captureDocument(camera: SceneCamera): SceneDocument {
    const capture = this.native.captureScene();
    return documentFromCapture(capture, {
      id: this.state.sceneId,
      name: this.state.sceneName,
      camera,
    });
  }

  async saveManual(filePath: string, camera: SceneCamera): Promise<SceneDocument> {
    return this.enqueueWrite(async () => {
      const document = this.captureDocument(camera);
      await atomicWriteFile(filePath, serializeScene(document));
      this.state.lastManualSavePath = filePath;
      this.state.lastOpenedPath = filePath;
      this.state.origin = 'file';
      this.state.camera = { ...camera };
      this.rememberRecent(filePath);
      await this.persistState();
      return document;
    });
  }

  async autosave(camera: SceneCamera, force = false): Promise<{ wrote: boolean }> {
    return this.enqueueWrite(async () => {
      const document = this.captureDocument(camera);
      const key = this.autosaveKey(document);
      if (!force && key === this.lastAutosaveKey) {
        return { wrote: false };
      }
      await this.rotateAutosave();
      await atomicWriteFile(this.autosavePath(), serializeScene(document));
      this.state.camera = { ...camera };
      await this.persistState();
      this.lastAutosaveKey = key;
      return { wrote: true };
    });
  }

  async openFile(filePath: string): Promise<{ ok: true; document: SceneDocument } | { ok: false; error: string }> {
    let text: string;
    try {
      text = readTextFile(filePath);
    } catch {
      return { ok: false, error: 'Не удалось прочитать файл сцены.' };
    }
    const parsed = loadSceneText(text);
    if (!parsed.ok) {
      return parsed;
    }
    const loaded = this.native.loadScene(captureFromDocument(parsed.document));
    if (!loaded) {
      return { ok: false, error: 'Не удалось загрузить сцену в физический мир.' };
    }
    this.native.setPaused(true);
    this.state.sceneId = parsed.document.id;
    this.state.sceneName = parsed.document.name;
    this.state.origin = 'file';
    this.state.lastOpenedPath = filePath;
    this.state.camera = { ...parsed.document.camera };
    this.rememberRecent(filePath);
    await this.persistState();
    this.lastAutosaveKey = '';
    return parsed;
  }

  async newScene(config?: { width: number; height: number; left: boolean; right: boolean; bottom: boolean; top: boolean }): Promise<SessionBootstrap> {
    this.native.newEmptyScene(config);
    this.native.setPaused(true);
    this.state.sceneId = randomUUID();
    this.state.sceneName = 'Новая сцена';
    this.state.origin = 'untitled';
    this.state.lastOpenedPath = null;
    this.state.camera = { ...DEFAULT_CAMERA };
    await this.persistState();
    this.lastAutosaveKey = '';
    return this.snapshotBootstrap(false, false, '');
  }

  async openDemo(): Promise<SessionBootstrap> {
    this.native.loadDemoScene();
    this.state.sceneId = randomUUID();
    this.state.sceneName = 'Демонстрационная сцена';
    this.state.origin = 'demo';
    this.state.lastOpenedPath = null;
    this.state.camera = { ...DEFAULT_CAMERA };
    await this.persistState();
    this.lastAutosaveKey = '';
    return this.snapshotBootstrap(false, false, '');
  }

  async setAutosaveInterval(seconds: number): Promise<number> {
    const next = Math.min(600, Math.max(5, Math.round(seconds)));
    this.state.autosaveIntervalSec = next;
    await this.persistState();
    return next;
  }

  currentState(): SessionBootstrap {
    return this.snapshotBootstrap(this.launchFirst, this.launchRestored, this.launchError);
  }

  private rememberBootstrap(bootstrap: SessionBootstrap): SessionBootstrap {
    this.launchFirst = bootstrap.firstLaunch;
    this.launchRestored = bootstrap.restored;
    this.launchError = bootstrap.error;
    return bootstrap;
  }

  private async tryRestoreAutosave(filePath: string): Promise<false | 'current' | 'prev'> {
    if (!fileExists(filePath)) {
      return false;
    }
    try {
      const parsed = loadSceneText(readTextFile(filePath));
      if (!parsed.ok) {
        return false;
      }
      const loaded = this.native.loadScene(captureFromDocument(parsed.document));
      if (!loaded) {
        return false;
      }
      this.state.sceneId = parsed.document.id;
      this.state.sceneName = parsed.document.name;
      this.state.camera = { ...parsed.document.camera };
      this.state.origin = this.state.lastOpenedPath ? 'file' : this.state.origin === 'demo' ? 'demo' : 'untitled';
      await this.persistState();
      return filePath === this.autosavePrevPath() ? 'prev' : 'current';
    } catch {
      return false;
    }
  }

  private async rotateAutosave(): Promise<void> {
    if (!fileExists(this.autosavePath())) {
      return;
    }
    const currentText = readTextFile(this.autosavePath());
    const parsed = loadSceneText(currentText);
    if (!parsed.ok) {
      return;
    }
    await atomicWriteFile(this.autosavePrevPath(), currentText.endsWith('\n') ? currentText : `${currentText}\n`);
  }

  private rememberRecent(filePath: string): void {
    this.state.recentScenes = [filePath, ...this.state.recentScenes.filter((item) => item !== filePath)].slice(0, MAX_RECENT);
  }

  uiSettings(): UiSettings {
    return { dialogs: { ...this.state.ui.dialogs }, snapGrid: Boolean(this.state.ui.snapGrid) };
  }

  async setUiSettings(settings: UiSettings): Promise<UiSettings> {
    this.state.ui = sanitizeUiSettings(settings);
    await this.persistState();
    return this.uiSettings();
  }

  private async persistState(): Promise<void> {
    ensureDir(this.sessionDir());
    await atomicWriteFile(this.statePath(), `${JSON.stringify(this.state, null, 2)}\n`);
  }

  private readState(): SessionState | null {
    if (!fileExists(this.statePath())) {
      return null;
    }
    try {
      const raw = JSON.parse(readTextFile(this.statePath())) as SessionState;
      if (!raw || typeof raw !== 'object') {
        return null;
      }
      return {
        autosaveIntervalSec: Number.isFinite(raw.autosaveIntervalSec) ? raw.autosaveIntervalSec : 30,
        recentScenes: Array.isArray(raw.recentScenes) ? raw.recentScenes.filter((item) => typeof item === 'string') : [],
        lastManualSavePath: typeof raw.lastManualSavePath === 'string' ? raw.lastManualSavePath : null,
        lastOpenedPath: typeof raw.lastOpenedPath === 'string' ? raw.lastOpenedPath : null,
        sceneId: typeof raw.sceneId === 'string' ? raw.sceneId : randomUUID(),
        sceneName: typeof raw.sceneName === 'string' ? raw.sceneName : 'Сцена',
        origin: raw.origin === 'empty' || raw.origin === 'file' || raw.origin === 'untitled' ? raw.origin : 'demo',
        camera: raw.camera && Number.isFinite(raw.camera.x) ? raw.camera : { ...DEFAULT_CAMERA },
        ui: sanitizeUiSettings(raw.ui),
      };
    } catch {
      return null;
    }
  }

  private snapshotBootstrap(firstLaunch: boolean, restored: boolean, error: string): SessionBootstrap {
    let simulation: SceneSimulation | null = defaultSimulation();
    try {
      simulation = this.native.captureScene().simulation;
    } catch {
      simulation = defaultSimulation();
    }
    return {
      firstLaunch,
      restored,
      paused: this.native.isPaused(),
      error,
      origin: this.state.origin,
      sceneId: this.state.sceneId,
      sceneName: this.state.sceneName,
      filePath: this.state.lastOpenedPath,
      camera: { ...this.state.camera },
      simulation,
      recentScenes: [...this.state.recentScenes],
      autosaveIntervalSec: this.state.autosaveIntervalSec,
      lastManualSavePath: this.state.lastManualSavePath,
    };
  }

  private autosaveKey(document: SceneDocument): string {
    return JSON.stringify({
      bounds: document.bounds,
      walls: document.walls,
      simulation: document.simulation,
      camera: document.camera,
      bodies: document.bodies,
      joints: document.joints,
      emitters: document.emitters,
      scripts: document.scripts,
      scriptBindings: document.scriptBindings,
      nextScriptId: document.nextScriptId,
      scriptGlobals: document.scriptGlobals,
    });
  }

  private enqueueWrite<T>(task: () => Promise<T> | T): Promise<T> {
    const run = this.writeChain.then(task, task);
    this.writeChain = run.then(
      () => undefined,
      () => undefined,
    );
    return run;
  }
}
