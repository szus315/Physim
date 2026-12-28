import { spawnSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const { env } = toolchainEnv();
const require = createRequire(import.meta.url);

function run(command, args, extraEnv = {}) {
  const result = spawnSync(command, args, {
    stdio: 'inherit',
    cwd: root,
    env: { ...env, ...extraEnv },
    shell: process.platform === 'win32' && command.endsWith('.cmd'),
  });
  if (result.status !== 0) {
    process.exit(result.status ?? 1);
  }
}

function fail(message) {
  console.error(`SCENE_TEST FAIL: ${message}`);
  process.exit(1);
}

run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['tsc', '-p', 'tsconfig.electron.json']);
run(process.execPath, [path.join(root, 'scripts', 'build-native.mjs')]);

const { loadSceneText, serializeScene, documentFromCapture } = require('../dist-electron/sceneDocument.js');
const { atomicWriteFile } = require('../dist-electron/sceneFiles.js');
const { SceneSession } = require('../dist-electron/sceneSession.js');

const sampleCapture = {
  bounds: { minX: -16, minY: -2, maxX: 16, maxY: 16 },
  simulation: {
    physicsHz: 320,
    timeScale: 1,
    substeps: 4,
    gravity: 9.81,
    ccd: true,
    sleeping: true,
    workerAuto: true,
    workerCount: 8,
    seed: 1,
  },
  bodies: [
    {
      id: 1,
      shape: 0,
      kind: 0,
      heavy: false,
      color: { r: 10, g: 20, b: 30 },
      radius: 0.25,
      halfWidth: 0,
      halfHeight: 0,
      vertices: [],
      x: 1.5,
      y: 2.5,
      angle: 0.3,
      vx: 0.4,
      vy: -1.2,
      omega: 0.7,
      density: 1.1,
      friction: 0.4,
      restitution: 0.2,
      mass: 0.5,
      inertia: 0.1,
      linearDamping: 0.02,
      angularDamping: 0.04,
      awake: true,
    },
  ],
};

const document = documentFromCapture(sampleCapture, {
  id: 'scene-1',
  name: 'Test',
  camera: { x: 3, y: 4, pixelsPerMeter: 50 },
});
const roundTrip = loadSceneText(serializeScene(document));
if (!roundTrip.ok) {
  fail(`round trip: ${roundTrip.error}`);
}
if (roundTrip.document.bodies[0].x !== 1.5 || roundTrip.document.camera.pixelsPerMeter !== 50) {
  fail('round trip values');
}
if (roundTrip.document.simulation.gravity !== 9.81) {
  fail('simulation settings');
}

const corrupt = loadSceneText('{');
if (corrupt.ok) {
  fail('corrupt file accepted');
}
const unsupported = loadSceneText(JSON.stringify({ ...document, formatVersion: 99 }));
if (unsupported.ok || !unsupported.error.includes('Неподдерживаемая версия')) {
  fail('unsupported version');
}

const tempRoot = mkdtempSync(path.join(os.tmpdir(), 'physim-scene-'));
try {
  const filePath = path.join(tempRoot, 'scene.physcene');
  atomicWriteFile(filePath, serializeScene(document));
  const loadedFile = loadSceneText(readFileSync(filePath, 'utf8'));
  if (!loadedFile.ok) {
    fail('atomic write round trip');
  }

  const blocked = path.join(tempRoot, 'blocked');
  writeFileSync(blocked, 'not-a-dir');
  let writeFailed = false;
  try {
    atomicWriteFile(path.join(blocked, 'scene.physcene'), '{}');
  } catch {
    writeFailed = true;
  }
  if (!writeFailed) {
    fail('write error not reported');
  }

  let current = structuredClone(sampleCapture);
  const native = {
    captureScene: () => structuredClone(current),
    loadScene: (capture) => {
      current = structuredClone(capture);
      return true;
    },
    newEmptyScene: () => {
      current = { ...structuredClone(sampleCapture), bodies: [] };
    },
    loadDemoScene: () => {
      current = structuredClone(sampleCapture);
    },
    setPaused: () => {},
  };

  const userData = path.join(tempRoot, 'user');
  mkdirSync(userData, { recursive: true });
  const session = new SceneSession(userData, native);
  const first = session.bootstrap();
  if (!first.firstLaunch) {
    fail('first launch');
  }
  current.bodies[0].x = 8.5;
  await session.autosave({ x: 1, y: 2, pixelsPerMeter: 30 }, true);
  current.bodies[0].x = 9.25;
  await session.autosave({ x: 1, y: 2, pixelsPerMeter: 33 }, true);
  current.bodies[0].x = 0;
  const restored = new SceneSession(userData, native);
  const boot = restored.bootstrap();
  if (!boot.restored || current.bodies[0].x !== 9.25) {
    fail('session restore');
  }
  if (boot.camera.pixelsPerMeter !== 33) {
    fail('camera restore');
  }

  writeFileSync(path.join(userData, 'session', 'autosave.physcene'), '{');
  current.bodies[0].x = 0;
  const recovered = new SceneSession(userData, native);
  const recoveredBoot = recovered.bootstrap();
  if (!recoveredBoot.restored || current.bodies[0].x !== 8.5) {
    fail('backup autosave restore');
  }
} finally {
  rmSync(tempRoot, { recursive: true, force: true });
}

const liveData = mkdtempSync(path.join(os.tmpdir(), 'physim-scene-live-'));
const electronBin =
  process.platform === 'win32'
    ? path.join(root, 'node_modules', 'electron', 'dist', 'electron.exe')
    : path.join(root, 'node_modules', '.bin', 'electron');
const live = spawnSync(electronBin, ['.'], {
  cwd: root,
  env: {
    ...env,
    PHYSIM_SCENE_TEST: '1',
    PHYSIM_USER_DATA: liveData,
  },
  encoding: 'utf8',
  timeout: 60000,
});
if (live.stdout) {
  process.stdout.write(live.stdout);
}
if (live.stderr) {
  process.stderr.write(live.stderr);
}
rmSync(liveData, { recursive: true, force: true });
if (live.status !== 0) {
  fail('live scene test process');
}

console.log('SCENE_TEST PASS');
