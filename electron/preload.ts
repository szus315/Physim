import { contextBridge, ipcRenderer } from 'electron';

const api = {
  getSnapshot: (): Promise<ArrayBuffer> => ipcRenderer.invoke('physim:getSnapshot'),
  getStaticScene: (): Promise<ArrayBuffer> => ipcRenderer.invoke('physim:getStaticScene'),
  getStaticGeneration: (): Promise<number> => ipcRenderer.invoke('physim:getStaticGeneration'),
  getFrame: (
    knownGeneration: number,
    knownPropertyRevision?: number,
    knownSequence?: number,
  ): Promise<{
    snapshot: ArrayBuffer | null;
    staticScene: ArrayBuffer | null;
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
  }> => ipcRenderer.invoke('physim:getFrame', knownGeneration, knownPropertyRevision, knownSequence),
  getSceneEpoch: (): Promise<number> => ipcRenderer.invoke('physim:getSceneEpoch'),
  getCommandStats: (): Promise<{
    enqueued: number;
    executed: number;
    coalesced: number;
    queueSize: number;
    maxQueueSize: number;
    frameCopies: number;
    frameCopyMs: number;
  }> => ipcRenderer.invoke('physim:getCommandStats'),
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
  pointerDown: (x: number, y: number, sceneEpoch?: number): Promise<void> =>
    ipcRenderer.invoke('physim:pointerDown', x, y, sceneEpoch),
  pointerMove: (x: number, y: number, sceneEpoch?: number): Promise<void> =>
    ipcRenderer.invoke('physim:pointerMove', x, y, sceneEpoch),
  pointerUp: (sceneEpoch?: number): Promise<void> => ipcRenderer.invoke('physim:pointerUp', sceneEpoch),
  cancelDrag: (sceneEpoch?: number): Promise<void> => ipcRenderer.invoke('physim:cancelDrag', sceneEpoch),
  spawnBody: (
    desc: {
      shape: number;
      kind: number;
      x: number;
      y: number;
      angle?: number;
      radius?: number;
      halfWidth?: number;
      halfHeight?: number;
      vertices?: Array<{ x: number; y: number }>;
      worldVertices?: boolean;
    },
    sceneEpoch?: number,
  ): Promise<number> => ipcRenderer.invoke('physim:spawnBody', desc, sceneEpoch),
  destroyBody: (id: number, sceneEpoch?: number): Promise<boolean> => ipcRenderer.invoke('physim:destroyBody', id, sceneEpoch),
  setBodyTransform: (id: number, x: number, y: number, angle: number, sceneEpoch?: number): Promise<boolean> =>
    ipcRenderer.invoke('physim:setBodyTransform', id, x, y, angle, sceneEpoch),
  setBodyKind: (id: number, kind: number, sceneEpoch?: number): Promise<boolean> =>
    ipcRenderer.invoke('physim:setBodyKind', id, kind, sceneEpoch),
  setBodyMaterial: (
    id: number,
    patch: { density?: number; friction?: number; restitution?: number },
    sceneEpoch?: number,
  ): Promise<boolean> => ipcRenderer.invoke('physim:setBodyMaterial', id, patch, sceneEpoch),
  setBodyAppearance: (
    id: number,
    patch: { color?: { r: number; g: number; b: number }; showBorder?: boolean; text?: string },
    sceneEpoch?: number,
  ): Promise<boolean> => ipcRenderer.invoke('physim:setBodyAppearance', id, patch, sceneEpoch),
  setBodyCircle: (
    id: number,
    patch: { radius?: number; limitRotation?: boolean },
    sceneEpoch?: number,
  ): Promise<boolean> => ipcRenderer.invoke('physim:setBodyCircle', id, patch, sceneEpoch),
  createJoint: (desc: Record<string, unknown>, sceneEpoch?: number): Promise<number> =>
    ipcRenderer.invoke('physim:createJoint', desc, sceneEpoch),
  destroyJoint: (id: number, sceneEpoch?: number): Promise<boolean> => ipcRenderer.invoke('physim:destroyJoint', id, sceneEpoch),
  setJointProperties: (id: number, patch: Record<string, unknown>, sceneEpoch?: number): Promise<boolean> =>
    ipcRenderer.invoke('physim:setJointProperties', id, patch, sceneEpoch),
  setJointWorldAnchor: (id: number, first: boolean, x: number, y: number, sceneEpoch?: number): Promise<boolean> =>
    ipcRenderer.invoke('physim:setJointWorldAnchor', id, first, x, y, sceneEpoch),
  getJointProperties: (id: number): Promise<unknown> => ipcRenderer.invoke('physim:getJointProperties', id),
  editorOp: (op: Record<string, unknown>, sceneEpoch?: number): Promise<{ ok: boolean; createdIds: number[] }> =>
    ipcRenderer.invoke('physim:editorOp', op, sceneEpoch),
  captureScene: (): Promise<unknown> => ipcRenderer.invoke('physim:captureScene'),
  getScriptState: (): Promise<unknown> => ipcRenderer.invoke('physim:getScriptState'),
  applyScriptCatalog: (catalog: unknown, sceneEpoch?: number): Promise<{ ok: boolean; error: string }> =>
    ipcRenderer.invoke('physim:applyScriptCatalog', catalog, sceneEpoch),
  setScriptsEnabled: (enabled: boolean, sceneEpoch?: number): Promise<boolean> =>
    ipcRenderer.invoke('physim:setScriptsEnabled', enabled, sceneEpoch),
  setScriptGlobal: (name: string, value: string): Promise<{ ok: boolean; error: string }> =>
    ipcRenderer.invoke('physim:setScriptGlobal', name, value),
  clearScriptLogs: (): Promise<void> => ipcRenderer.invoke('physim:clearScriptLogs'),
  startVisualSuite: (suite: string, outputRoot: string): Promise<void> =>
    ipcRenderer.invoke('physim:startVisualSuite', suite, outputRoot),
  getVisualStatus: (): Promise<string> => ipcRenderer.invoke('physim:getVisualStatus'),
  getLaunchMode: (): Promise<{ visual: boolean; suite: string }> => ipcRenderer.invoke('physim:getLaunchMode'),
  getSession: (): Promise<unknown> => ipcRenderer.invoke('physim:getSession'),
  newScene: (config?: { width: number; height: number; left: boolean; right: boolean; bottom: boolean; top: boolean }): Promise<unknown> =>
    ipcRenderer.invoke('physim:newScene', config),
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
