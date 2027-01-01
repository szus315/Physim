import { spawn, spawnSync } from 'node:child_process';
import { closeSync, mkdirSync, mkdtempSync, openSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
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
      figures: [
        {
          id: 1,
          bodyId: 1,
          shape: 0,
          color: { r: 10, g: 20, b: 30 },
          radius: 0.25,
          halfWidth: 0,
          halfHeight: 0,
          vertices: [],
          density: 1.1,
          friction: 0.4,
          restitution: 0.2,
          limitRotation: true,
          collisionLayers: 1,
          localX: 0,
          localY: 0,
          localAngle: 0,
        },
      ],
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
if (roundTrip.document.walls.left || roundTrip.document.walls.bottom) {
  fail('legacy capture gained walls');
}
if (roundTrip.document.formatVersion !== 6 || roundTrip.document.bodies[0].figures?.length !== 1) {
  fail('v6 round trip missing figures');
}
if (roundTrip.document.bodies[0].figures[0].sensor !== false || roundTrip.document.bodies[0].figures[0].contactEvents !== false) {
  fail('default sensor flags missing');
}
const v1 = structuredClone(document);
v1.formatVersion = 1;
const rejectedV1 = loadSceneText(JSON.stringify(v1));
if (rejectedV1.ok || !rejectedV1.error.includes('Неподдерживаемая версия')) {
  fail('v1 scene was not rejected');
}
const v2 = structuredClone(document);
v2.formatVersion = 2;
const rejectedV2 = loadSceneText(JSON.stringify(v2));
if (rejectedV2.ok || !rejectedV2.error.includes('Неподдерживаемая версия')) {
  fail('v2 scene was not rejected');
}
const v3 = structuredClone(document);
v3.formatVersion = 3;
const rejectedV3 = loadSceneText(JSON.stringify(v3));
if (rejectedV3.ok || !rejectedV3.error.includes('Неподдерживаемая версия')) {
  fail('v3 scene was not rejected');
}
const v4 = structuredClone(document);
v4.formatVersion = 4;
const rejectedV4 = loadSceneText(JSON.stringify(v4));
if (rejectedV4.ok || !rejectedV4.error.includes('Неподдерживаемая версия')) {
  fail('v4 scene was not rejected');
}
const v5 = structuredClone(document);
v5.formatVersion = 5;
const rejectedV5 = loadSceneText(JSON.stringify(v5));
if (rejectedV5.ok || !rejectedV5.error.includes('Неподдерживаемая версия')) {
  fail('v5 scene was not rejected');
}
const missingFlags = structuredClone(document);
delete missingFlags.bodies[0].figures[0].sensor;
if (loadSceneText(JSON.stringify(missingFlags)).ok) {
  fail('scene without sensor flag accepted');
}
const smallSquare = structuredClone(document);
smallSquare.bodies[0].shape = 'box';
smallSquare.bodies[0].radius = 0;
smallSquare.bodies[0].halfWidth = 0.03125;
smallSquare.bodies[0].halfHeight = 0.03125;
smallSquare.bodies[0].figures[0].shape = 'box';
smallSquare.bodies[0].figures[0].radius = 0;
smallSquare.bodies[0].figures[0].halfWidth = 0.03125;
smallSquare.bodies[0].figures[0].halfHeight = 0.03125;
smallSquare.bodies[0].figures[0].sensor = true;
if (!loadSceneText(JSON.stringify(smallSquare)).ok) {
  fail('0.0625 sensor box rejected');
}
const ttlDoc = structuredClone(document);
ttlDoc.bodies[0].lifetimeEnabled = true;
ttlDoc.bodies[0].lifetimeDuration = 0.02;
ttlDoc.bodies[0].lifetimeRemaining = 0.012;
ttlDoc.emitters = [
  {
    id: 3,
    x: 0,
    y: 4,
    angle: 0.5,
    enabled: true,
    rate: 2.5,
    burst: 1,
    speed: 1,
    omega: 0,
    ttlEnabled: true,
    ttlSeconds: 0.005,
    maxAlive: 8,
    emitIntervalRemaining: 0.2,
    template: {
      shape: 'circle',
      kind: 'dynamic',
      color: { r: 200, g: 200, b: 200 },
      radius: 0.2,
      halfWidth: 0.25,
      halfHeight: 0.25,
      vertices: [],
      showBorder: true,
      text: '',
      density: 1,
      friction: 0.4,
      restitution: 0.1,
      limitRotation: true,
      collisionLayers: 1,
      sensor: false,
      contactEvents: false,
    },
  },
];
ttlDoc.bodies[0].emitterId = 3;
const ttlRound = loadSceneText(JSON.stringify(ttlDoc));
if (!ttlRound.ok || ttlRound.document.emitters.length !== 1 || ttlRound.document.bodies[0].lifetimeRemaining !== 0.012) {
  fail('ttl/emitter round trip');
}
const dangling = structuredClone(ttlDoc);
dangling.bodies[0].emitterId = 99;
if (loadSceneText(JSON.stringify(dangling)).ok) {
  fail('dangling emitter reference accepted');
}
const badRemaining = structuredClone(ttlDoc);
badRemaining.bodies[0].lifetimeRemaining = 1;
if (loadSceneText(JSON.stringify(badRemaining)).ok) {
  fail('ttl remaining larger than duration accepted');
}
const badTemplate = structuredClone(ttlDoc);
badTemplate.emitters[0].template.radius = 0.001;
if (loadSceneText(JSON.stringify(badTemplate)).ok) {
  fail('undersize emitter template accepted');
}
const badShape = structuredClone(ttlDoc);
badShape.emitters[0].template.shape = 'triangle';
if (loadSceneText(JSON.stringify(badShape)).ok) {
  fail('invalid emitter template shape accepted');
}
const badMaterial = structuredClone(ttlDoc);
badMaterial.emitters[0].template.density = 0;
if (loadSceneText(JSON.stringify(badMaterial)).ok) {
  fail('invalid emitter template material accepted');
}
const sensorContact = structuredClone(ttlDoc);
sensorContact.emitters[0].template.sensor = true;
sensorContact.emitters[0].template.contactEvents = true;
if (loadSceneText(JSON.stringify(sensorContact)).ok) {
  fail('sensor contact emitter template accepted');
}
const missingLayers = structuredClone(ttlDoc);
delete missingLayers.emitters[0].template.collisionLayers;
if (loadSceneText(JSON.stringify(missingLayers)).ok) {
  fail('emitter template without collision layers accepted');
}
const badMask = structuredClone(ttlDoc);
badMask.emitters[0].template.collisionLayers = 70000;
if (loadSceneText(JSON.stringify(badMask)).ok) {
  fail('invalid emitter template mask accepted');
}
const tinySquare = structuredClone(smallSquare);
tinySquare.bodies[0].halfWidth = 0.007;
tinySquare.bodies[0].figures[0].halfWidth = 0.007;
if (loadSceneText(JSON.stringify(tinySquare)).ok) {
  fail('undersize box accepted');
}
const missingFigures = structuredClone(document);
delete missingFigures.bodies[0].figures;
if (loadSceneText(JSON.stringify(missingFigures)).ok) {
  fail('scene without figures accepted');
}
const compoundDoc = structuredClone(roundTrip.document);
compoundDoc.bodies[0].figures = [
  { ...compoundDoc.bodies[0].figures[0], id: 11, bodyId: 1, localX: 0, localY: 0, localAngle: 0 },
  {
    ...compoundDoc.bodies[0].figures[0],
    id: 12,
    bodyId: 1,
    shape: 'box',
    radius: 0,
    halfWidth: 0.3,
    halfHeight: 0.2,
    vertices: [],
    localX: 0.8,
    localY: 0,
    localAngle: 0.2,
    collisionLayers: 2,
  },
];
const compoundRoundTrip = loadSceneText(serializeScene(compoundDoc));
if (!compoundRoundTrip.ok || compoundRoundTrip.document.bodies[0].figures.length !== 2 || compoundRoundTrip.document.bodies[0].figures[1].collisionLayers !== 2) {
  fail('compound scene round trip');
}
const duplicateFigures = structuredClone(compoundDoc);
duplicateFigures.bodies[0].figures[1].id = 11;
if (loadSceneText(JSON.stringify(duplicateFigures)).ok) {
  fail('duplicate figure id accepted');
}
const legacy = structuredClone(document);
delete legacy.walls;
const legacyLoaded = loadSceneText(JSON.stringify(legacy));
if (!legacyLoaded.ok || legacyLoaded.document.walls.left || legacyLoaded.document.walls.top) {
  fail('legacy file without walls');
}
const walled = structuredClone(document);
walled.bounds = { minX: -50, minY: 0, maxX: 50, maxY: 60 };
walled.walls = { left: true, right: true, bottom: true, top: false };
const walledRoundTrip = loadSceneText(serializeScene(walled));
if (!walledRoundTrip.ok || !walledRoundTrip.document.walls.left || walledRoundTrip.document.walls.top || walledRoundTrip.document.bounds.maxY !== 60) {
  fail('world config round trip');
}

const corrupt = loadSceneText('{');
if (corrupt.ok) {
  fail('corrupt file accepted');
}
const unsupported = loadSceneText(JSON.stringify({ ...document, formatVersion: 99 }));
if (unsupported.ok || !unsupported.error.includes('Неподдерживаемая версия')) {
  fail('unsupported version');
}
const overflowId = structuredClone(document);
overflowId.bodies[0].id = 4294967296;
if (loadSceneText(JSON.stringify(overflowId)).ok) {
  fail('overflow id accepted');
}
const badCamera = structuredClone(document);
badCamera.camera.pixelsPerMeter = 0;
if (loadSceneText(JSON.stringify(badCamera)).ok) {
  fail('non-positive camera scale accepted');
}
const badBounds = structuredClone(document);
badBounds.bounds.minX = 4;
badBounds.bounds.maxX = 4;
if (loadSceneText(JSON.stringify(badBounds)).ok) {
  fail('invalid bounds accepted');
}

const tempRoot = mkdtempSync(path.join(os.tmpdir(), 'physim-scene-'));
try {
  const filePath = path.join(tempRoot, 'scene.physcene');
  await atomicWriteFile(filePath, serializeScene(document));
  const loadedFile = loadSceneText(readFileSync(filePath, 'utf8'));
  if (!loadedFile.ok) {
    fail('atomic write round trip');
  }

  const blocked = path.join(tempRoot, 'blocked');
  writeFileSync(blocked, 'not-a-dir');
  let writeFailed = false;
  try {
    await atomicWriteFile(path.join(blocked, 'scene.physcene'), '{}');
  } catch {
    writeFailed = true;
  }
  if (!writeFailed) {
    fail('write error not reported');
  }
  if (readFileSync(blocked, 'utf8') !== 'not-a-dir') {
    fail('temp write error damaged unrelated file');
  }

  const preservedPath = path.join(tempRoot, 'preserved.physcene');
  await atomicWriteFile(preservedPath, 'keep-me');
  const preservedDir = tempRoot;
  let tempWriteFailed = false;
  if (process.platform === 'win32') {
    spawnSync('icacls', [preservedDir, '/deny', `${process.env.USERNAME}:(W)`], { stdio: 'ignore' });
  }
  try {
    await atomicWriteFile(preservedPath, 'overwrite');
  } catch {
    tempWriteFailed = true;
  } finally {
    if (process.platform === 'win32') {
      spawnSync('icacls', [preservedDir, '/remove:d', process.env.USERNAME], { stdio: 'ignore' });
    }
  }
  if (!tempWriteFailed) {
    fail('denied temp write unexpectedly succeeded');
  }
  if (readFileSync(preservedPath, 'utf8') !== 'keep-me') {
    fail('temp write error destroyed the previous file');
  }

  const lockedPath = path.join(tempRoot, 'locked.physcene');
  await atomicWriteFile(lockedPath, 'original-scene');
  let replaceFailed = false;
  if (process.platform === 'win32') {
    const holder = spawn(
      'powershell.exe',
      [
        '-NoProfile',
        '-Command',
        `$fs = [System.IO.File]::Open('${lockedPath.replace(/'/g, "''")}', 'Open', 'ReadWrite', 'None'); Start-Sleep -Seconds 8; $fs.Close()`,
      ],
      { stdio: 'ignore' },
    );
    await new Promise((resolve) => setTimeout(resolve, 400));
    try {
      await atomicWriteFile(lockedPath, 'replacement-scene');
    } catch {
      replaceFailed = true;
    } finally {
      holder.kill();
      await new Promise((resolve) => {
        holder.once('exit', resolve);
        setTimeout(resolve, 1000);
      });
    }
  } else {
    const lockedFd = openSync(lockedPath, 'r+');
    try {
      await atomicWriteFile(lockedPath, 'replacement-scene');
    } catch {
      replaceFailed = true;
    } finally {
      closeSync(lockedFd);
    }
  }
  if (!replaceFailed) {
    fail('locked replace unexpectedly succeeded');
  }
  if (readFileSync(lockedPath, 'utf8') !== 'original-scene') {
    fail('replace error destroyed the previous file');
  }

  let current = structuredClone(sampleCapture);
  const native = {
    captureScene: () => structuredClone(current),
    loadScene: (capture) => {
      if (capture.bodies.some((body) => !(body.density > 0))) {
        return false;
      }
      current = structuredClone(capture);
      return true;
    },
    newEmptyScene: (config) => {
      current = {
        ...structuredClone(sampleCapture),
        bodies: [],
        bounds: config
          ? { minX: -config.width / 2, minY: 0, maxX: config.width / 2, maxY: config.height }
          : { minX: -50, minY: 0, maxX: 50, maxY: 60 },
        walls: config
          ? { left: config.left, right: config.right, bottom: config.bottom, top: config.top }
          : { left: true, right: true, bottom: true, top: true },
      };
    },
    loadDemoScene: () => {
      current = structuredClone(sampleCapture);
    },
    paused: false,
    setPaused: (paused) => {
      native.paused = paused;
    },
    isPaused: () => native.paused,
  };

  const userData = path.join(tempRoot, 'user');
  mkdirSync(userData, { recursive: true });
  const session = new SceneSession(userData, native);
  const first = await session.bootstrap();
  if (!first.firstLaunch) {
    fail('first launch');
  }
  current.bodies[0].x = 8.5;
  await session.autosave({ x: 1, y: 2, pixelsPerMeter: 30 }, true);
  current.bodies[0].density = 4.2;
  const densityAutosave = await session.autosave({ x: 1, y: 2, pixelsPerMeter: 30 });
  if (!densityAutosave.wrote) {
    fail('density change skipped autosave');
  }
  current.bodies[0].friction = 0.81;
  current.bodies[0].restitution = 0.27;
  current.bodies[0].showBorder = false;
  current.bodies[0].text = 'crate';
  current.bodies[0].kind = 1;
  current.bodies[0].color = { r: 1, g: 2, b: 3 };
  const propsAutosave = await session.autosave({ x: 1, y: 2, pixelsPerMeter: 30 });
  if (!propsAutosave.wrote) {
    fail('property change skipped autosave');
  }
  const unchanged = await session.autosave({ x: 1, y: 2, pixelsPerMeter: 30 });
  if (unchanged.wrote) {
    fail('unchanged scene rewrote autosave');
  }
  await session.saveManual(path.join(tempRoot, 'manual.physcene'), { x: 1, y: 2, pixelsPerMeter: 30 });
  current.bodies[0].density = 1.4;
  const afterManual = await session.autosave({ x: 1, y: 2, pixelsPerMeter: 30 });
  if (!afterManual.wrote) {
    fail('manual save blocked autosave');
  }
  current.bodies[0].x = 9.25;
  await session.autosave({ x: 1, y: 2, pixelsPerMeter: 33 }, true);
  current.bodies[0].x = 0;
  const restored = new SceneSession(userData, native);
  const boot = await restored.bootstrap();
  if (!boot.restored || current.bodies[0].x !== 9.25) {
    fail('session restore');
  }
  if (boot.camera.pixelsPerMeter !== 33) {
    fail('camera restore');
  }

  const beforeFailed = structuredClone(current);
  const failedDoc = structuredClone(document);
  failedDoc.bodies[0].density = -3;
  if (failedDoc.bodies[0].figures?.[0]) {
    failedDoc.bodies[0].figures[0].density = -3;
  }
  const failedPath = path.join(tempRoot, 'invalid-native.physcene');
  writeFileSync(failedPath, serializeScene(failedDoc));
  const failedOpen = await restored.openFile(failedPath);
  if (failedOpen.ok || current.bodies[0].density !== beforeFailed.bodies[0].density || restored.currentState().sceneId !== boot.sceneId) {
    fail('failed load mutated scene or session');
  }

  writeFileSync(path.join(userData, 'session', 'autosave.physcene'), '{');
  current.bodies[0].x = 0;
  const recovered = new SceneSession(userData, native);
  const recoveredBoot = await recovered.bootstrap();
  if (!recoveredBoot.restored || current.bodies[0].x !== 8.5) {
    fail('backup autosave restore');
  }
} finally {
  try {
    rmSync(tempRoot, { recursive: true, force: true });
  } catch {
    await new Promise((resolve) => setTimeout(resolve, 500));
    rmSync(tempRoot, { recursive: true, force: true });
  }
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

run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['vite', 'build']);

function runSession(mode, userData) {
  const launched = spawnSync(electronBin, ['.'], {
    cwd: root,
    env: {
      ...env,
      PHYSIM_SESSION_TEST: mode,
      PHYSIM_USER_DATA: userData,
    },
    encoding: 'utf8',
    timeout: 60000,
  });
  if (launched.stdout) {
    process.stdout.write(launched.stdout);
  }
  if (launched.stderr) {
    process.stderr.write(launched.stderr);
  }
  if (launched.status !== 0) {
    fail(`session ${mode} process`);
  }
}

const sessionData = mkdtempSync(path.join(os.tmpdir(), 'physim-session-'));
runSession('prepare', sessionData);
const autosavePath = path.join(sessionData, 'session', 'autosave.physcene');
const autosaved = loadSceneText(readFileSync(autosavePath, 'utf8'));
if (!autosaved.ok || autosaved.document.bodies.length !== 2) {
  fail('quit did not persist non-empty scene');
}
if (Math.abs(autosaved.document.bodies[0].density - 2.4) > 1e-4 && Math.abs(autosaved.document.bodies[1].density - 2.4) > 1e-4) {
  fail('quit autosave missed density');
}
runSession('restore', sessionData);
rmSync(sessionData, { recursive: true, force: true });

const shutdownData = mkdtempSync(path.join(os.tmpdir(), 'physim-shutdown-'));
runSession('shutdown', shutdownData);
const shutdownSave = loadSceneText(readFileSync(path.join(shutdownData, 'session', 'autosave.physcene'), 'utf8'));
if (!shutdownSave.ok || shutdownSave.document.bodies.length !== 2) {
  fail('repeated quit lost the session autosave');
}
rmSync(shutdownData, { recursive: true, force: true });

console.log('SCENE_TEST PASS');
