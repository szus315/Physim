export interface SceneCameraState {
  x: number;
  y: number;
  pixelsPerMeter: number;
}

export interface SessionView {
  sceneName: string;
  filePath: string | null;
  recentScenes: string[];
  autosaveIntervalSec: number;
  lastManualSavePath: string | null;
  error: string;
  paused: boolean;
  restored: boolean;
  firstLaunch: boolean;
  camera: SceneCameraState;
  simulation: SessionBootstrap['simulation'];
}

export class SessionController {
  private timer: number | null = null;
  private cameraProvider: (() => SceneCameraState) | null = null;
  view: SessionView = {
    sceneName: 'Демонстрационная сцена',
    filePath: null,
    recentScenes: [],
    autosaveIntervalSec: 30,
    lastManualSavePath: null,
    error: '',
    paused: false,
    restored: false,
    firstLaunch: false,
    camera: { x: 0, y: 6.4, pixelsPerMeter: 42 },
    simulation: null,
  };

  setCameraProvider(provider: () => SceneCameraState): void {
    this.cameraProvider = provider;
  }

  async start(onChange: (view: SessionView) => void): Promise<SessionView> {
    const bootstrap = await window.physim.getSession();
    this.applyBootstrap(bootstrap);
    this.restartTimer(onChange);
    onChange(this.view);
    this.view = { ...this.view, firstLaunch: false };
    return this.view;
  }

  stop(): void {
    if (this.timer !== null) {
      window.clearInterval(this.timer);
      this.timer = null;
    }
  }

  async newScene(
    onChange: (view: SessionView) => void,
    config?: { width: number; height: number; left: boolean; right: boolean; bottom: boolean; top: boolean },
  ): Promise<SessionView> {
    const bootstrap = await window.physim.newScene(config);
    this.applyBootstrap(bootstrap);
    onChange(this.view);
    return this.view;
  }

  async openDemo(onChange: (view: SessionView) => void): Promise<SessionView> {
    const bootstrap = await window.physim.openDemoScene();
    this.applyBootstrap(bootstrap);
    onChange(this.view);
    return this.view;
  }

  async openScene(onChange: (view: SessionView) => void, filePath?: string): Promise<SessionView> {
    const result = await window.physim.openScene(filePath);
    if (result.canceled) {
      return this.view;
    }
    if (!result.ok || !result.session) {
      this.view = { ...this.view, error: result.error || 'Не удалось открыть сцену.' };
      onChange(this.view);
      return this.view;
    }
    this.applyBootstrap(result.session);
    onChange(this.view);
    return this.view;
  }

  async save(onChange: (view: SessionView) => void, saveAs: boolean): Promise<SessionView> {
    const camera = this.cameraProvider?.() ?? this.view.camera;
    let currentPath = this.view.filePath;
    if (!saveAs && !currentPath) {
      currentPath = (await window.physim.getSession()).filePath;
    }
    const result = await window.physim.saveScene(camera, saveAs, currentPath);
    if (result.canceled) {
      return this.view;
    }
    if (!result.ok) {
      this.view = { ...this.view, error: result.error || 'Не удалось сохранить сцену.' };
      onChange(this.view);
      return this.view;
    }
    if (result.session) {
      this.view = {
        ...this.view,
        sceneName: result.session.sceneName,
        filePath: result.filePath,
        recentScenes: result.session.recentScenes,
        lastManualSavePath: result.session.lastManualSavePath,
        error: '',
      };
    } else {
      this.view = { ...this.view, filePath: result.filePath, error: '' };
    }
    onChange(this.view);
    return this.view;
  }

  async setAutosaveInterval(seconds: number, onChange: (view: SessionView) => void): Promise<void> {
    const next = await window.physim.setAutosaveInterval(seconds);
    this.view = { ...this.view, autosaveIntervalSec: next };
    this.restartTimer(onChange);
    onChange(this.view);
  }

  private applyBootstrap(bootstrap: SessionBootstrap): void {
    this.view = {
      sceneName: bootstrap.sceneName,
      filePath: bootstrap.filePath,
      recentScenes: bootstrap.recentScenes,
      autosaveIntervalSec: bootstrap.autosaveIntervalSec,
      lastManualSavePath: bootstrap.lastManualSavePath,
      error: bootstrap.error,
      paused: bootstrap.paused,
      restored: bootstrap.restored,
      firstLaunch: bootstrap.firstLaunch,
      camera: bootstrap.camera,
      simulation: bootstrap.simulation,
    };
  }

  private restartTimer(onChange: (view: SessionView) => void): void {
    this.stop();
    this.timer = window.setInterval(() => {
      const camera = this.cameraProvider?.() ?? this.view.camera;
      void window.physim.autosave(camera).catch((error: unknown) => {
        this.view = { ...this.view, error: error instanceof Error ? error.message : 'Ошибка автосохранения.' };
        onChange(this.view);
      });
    }, this.view.autosaveIntervalSec * 1000);
  }
}
