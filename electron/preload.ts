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
  startVisualSuite: (suite: string, outputRoot: string): Promise<void> =>
    ipcRenderer.invoke('physim:startVisualSuite', suite, outputRoot),
  getVisualStatus: (): Promise<string> => ipcRenderer.invoke('physim:getVisualStatus'),
  getLaunchMode: (): Promise<{ visual: boolean; suite: string }> => ipcRenderer.invoke('physim:getLaunchMode'),
};

contextBridge.exposeInMainWorld('physim', api);

export type PhysimApi = typeof api;
