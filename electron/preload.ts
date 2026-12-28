import { contextBridge, ipcRenderer } from 'electron';

const api = {
  getSnapshot: (): Promise<ArrayBuffer> => ipcRenderer.invoke('physim:getSnapshot'),
  getStaticScene: (): Promise<ArrayBuffer> => ipcRenderer.invoke('physim:getStaticScene'),
  getStaticGeneration: (): Promise<number> => ipcRenderer.invoke('physim:getStaticGeneration'),
  setPaused: (paused: boolean): Promise<void> => ipcRenderer.invoke('physim:setPaused', paused),
  stepOnce: (): Promise<void> => ipcRenderer.invoke('physim:stepOnce'),
  resetScene: (): Promise<void> => ipcRenderer.invoke('physim:resetScene'),
  setParams: (params: {
    physicsHz: number;
    timeScale: number;
    substeps: number;
    gravity: number;
    ccd: boolean;
    workerAuto: boolean;
    workerCount: number;
  }): Promise<void> => ipcRenderer.invoke('physim:setParams', params),
  pointerDown: (x: number, y: number): Promise<void> => ipcRenderer.invoke('physim:pointerDown', x, y),
  pointerMove: (x: number, y: number): Promise<void> => ipcRenderer.invoke('physim:pointerMove', x, y),
  pointerUp: (): Promise<void> => ipcRenderer.invoke('physim:pointerUp'),
  cancelDrag: (): Promise<void> => ipcRenderer.invoke('physim:cancelDrag'),
  spawnBody: (desc: {
    shape: number;
    kind: number;
    x: number;
    y: number;
    angle?: number;
    radius?: number;
    halfWidth?: number;
    halfHeight?: number;
  }): Promise<number> => ipcRenderer.invoke('physim:spawnBody', desc),
  destroyBody: (id: number): Promise<boolean> => ipcRenderer.invoke('physim:destroyBody', id),
  setBodyTransform: (id: number, x: number, y: number, angle: number): Promise<boolean> =>
    ipcRenderer.invoke('physim:setBodyTransform', id, x, y, angle),
  setBodyKind: (id: number, kind: number): Promise<boolean> => ipcRenderer.invoke('physim:setBodyKind', id, kind),
  setBodyMaterial: (id: number, density: number, friction: number, restitution: number): Promise<boolean> =>
    ipcRenderer.invoke('physim:setBodyMaterial', id, density, friction, restitution),
  setBodyAppearance: (
    id: number,
    color: { r: number; g: number; b: number },
    showBorder: boolean,
    text: string,
  ): Promise<boolean> => ipcRenderer.invoke('physim:setBodyAppearance', id, color, showBorder, text),
  captureScene: (): Promise<unknown> => ipcRenderer.invoke('physim:captureScene'),
  startVisualSuite: (suite: string, outputRoot: string): Promise<void> =>
    ipcRenderer.invoke('physim:startVisualSuite', suite, outputRoot),
  getVisualStatus: (): Promise<string> => ipcRenderer.invoke('physim:getVisualStatus'),
  getLaunchMode: (): Promise<{ visual: boolean; suite: string }> => ipcRenderer.invoke('physim:getLaunchMode'),
  getSession: (): Promise<unknown> => ipcRenderer.invoke('physim:getSession'),
  newScene: (): Promise<unknown> => ipcRenderer.invoke('physim:newScene'),
  openDemoScene: (): Promise<unknown> => ipcRenderer.invoke('physim:openDemoScene'),
  openScene: (filePath?: string): Promise<unknown> => ipcRenderer.invoke('physim:openScene', filePath),
  saveScene: (camera: { x: number; y: number; pixelsPerMeter: number }, saveAs: boolean, currentPath: string | null): Promise<unknown> =>
    ipcRenderer.invoke('physim:saveScene', camera, saveAs, currentPath),
  autosave: (camera: { x: number; y: number; pixelsPerMeter: number }, force?: boolean): Promise<unknown> =>
    ipcRenderer.invoke('physim:autosave', camera, force),
  setAutosaveInterval: (seconds: number): Promise<number> => ipcRenderer.invoke('physim:setAutosaveInterval', seconds),
  getUiSettings: (): Promise<unknown> => ipcRenderer.invoke('physim:getUiSettings'),
  setUiSettings: (settings: unknown): Promise<unknown> => ipcRenderer.invoke('physim:setUiSettings', settings),
  onQueryCamera: (handler: () => { x: number; y: number; pixelsPerMeter: number }): void => {
    ipcRenderer.removeAllListeners('physim:queryCamera');
    ipcRenderer.on('physim:queryCamera', () => {
      ipcRenderer.send('physim:cameraReply', handler());
    });
  },
};

contextBridge.exposeInMainWorld('physim', api);

export type PhysimApi = typeof api;
