/// <reference types="vite/client" />

interface PhysimApi {
  getSnapshot: () => Promise<ArrayBuffer | Uint8Array>;
  getStaticScene: () => Promise<ArrayBuffer | Uint8Array>;
  getStaticGeneration: () => Promise<number>;
  setPaused: (paused: boolean) => Promise<void>;
  stepOnce: () => Promise<void>;
  resetScene: () => Promise<void>;
  setParams: (params: {
    physicsHz: number;
    timeScale: number;
    substeps: number;
    gravity: number;
    ccd: boolean;
    workerAuto: boolean;
    workerCount: number;
  }) => Promise<void>;
  pointerDown: (x: number, y: number) => Promise<void>;
  pointerMove: (x: number, y: number) => Promise<void>;
  pointerUp: () => Promise<void>;
  cancelDrag: () => Promise<void>;
  startVisualSuite: (suite: string, outputRoot: string) => Promise<void>;
  getVisualStatus: () => Promise<string>;
  getLaunchMode: () => Promise<{ visual: boolean; suite: string }>;
}

interface Window {
  physim: PhysimApi;
}
