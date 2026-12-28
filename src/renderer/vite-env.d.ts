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
  getSession: () => Promise<SessionBootstrap>;
  newScene: () => Promise<SessionBootstrap>;
  openDemoScene: () => Promise<SessionBootstrap>;
  openScene: (filePath?: string) => Promise<{
    ok: boolean;
    canceled: boolean;
    error: string;
    session?: SessionBootstrap;
    camera?: { x: number; y: number; pixelsPerMeter: number };
  }>;
  saveScene: (
    camera: { x: number; y: number; pixelsPerMeter: number },
    saveAs: boolean,
    currentPath: string | null,
  ) => Promise<{ ok: boolean; canceled: boolean; error: string; filePath: string | null; session?: SessionBootstrap }>;
  autosave: (
    camera: { x: number; y: number; pixelsPerMeter: number },
    force?: boolean,
  ) => Promise<{ wrote: boolean }>;
  setAutosaveInterval: (seconds: number) => Promise<number>;
}

interface SessionBootstrap {
  firstLaunch: boolean;
  restored: boolean;
  paused: boolean;
  error: string;
  origin: 'demo' | 'empty' | 'file' | 'untitled';
  sceneId: string;
  sceneName: string;
  filePath: string | null;
  camera: { x: number; y: number; pixelsPerMeter: number };
  simulation: {
    physicsHz: number;
    timeScale: number;
    substeps: number;
    gravity: number;
    ccd: boolean;
    sleeping: boolean;
    workerAuto: boolean;
    workerCount: number;
    seed: number;
  } | null;
  recentScenes: string[];
  autosaveIntervalSec: number;
  lastManualSavePath: string | null;
}

interface Window {
  physim: PhysimApi;
}
