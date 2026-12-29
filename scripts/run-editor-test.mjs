import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const { env } = toolchainEnv();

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
  console.error(`EDITOR_TEST FAIL: ${message}`);
  process.exit(1);
}

run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['tsc', '-p', 'tsconfig.electron.json']);
run(process.execPath, [path.join(root, 'scripts', 'build-native.mjs')]);
run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['vite', 'build']);
run(process.execPath, [
  '--experimental-strip-types',
  '--no-warnings',
  '--input-type=module',
  '-e',
  `import { SceneModel } from './src/renderer/scene/SceneModel.ts';
const model = new SceneModel();
const body = { id: 1 };
const snap = (generation) => ({ header: { staticGeneration: generation }, bodies: [] });
if (model.applyFrame(snap(1), null, 1)) throw new Error('empty model accepted snapshot without static scene');
if (!model.applyFrame(snap(1), { generation: 1, bodies: [body] }, 4)) throw new Error('matching frame rejected');
if (model.applyFrame(snap(2), null, 4) || model.staticGeneration !== 1 || model.snapshot.header.staticGeneration !== 1 || model.sceneEpoch !== 4) {
  throw new Error('mismatched snapshot replaced consistent scene');
}
if (model.applyFrame(snap(2), { generation: 3, bodies: [body] }, 5) || model.staticGeneration !== 1 || model.sceneEpoch !== 4) {
  throw new Error('mismatched static scene replaced consistent scene');
}
if (!model.applyFrame(snap(2), { generation: 2, bodies: [body] }, 5) || model.staticGeneration !== 2 || model.sceneEpoch !== 5) {
  throw new Error('consistent replacement rejected');
}
if (!model.applyFrame(snap(2), null, 5, 3, [{ id: 1, density: 2.5, color: { r: 1, g: 2, b: 3 } }]) || model.staticBodies[0].density !== 2.5 || model.staticBodies[0].color !== 'rgb(1, 2, 3)' || model.propertyRevision !== 3) {
  throw new Error('property update was not applied');
}
if (!model.applyFrame(null, null, 5, 4, [{ id: 1, friction: 0.7 }]) || model.staticBodies[0].friction !== 0.7 || model.snapshot.header.staticGeneration !== 2) {
  throw new Error('omitted snapshot dropped the last consistent frame');
}
if (!model.applyFrame(snap(2), { generation: 2, bodies: [body], joints: [{ id: 7, motorSpeed: 1 }] }, 5) || model.staticJoints[0].id !== 7) {
  throw new Error('static joints were not applied');
}
if (!model.applyFrame(null, null, 5, 5, [], [{ id: 7, motorSpeed: 3 }]) || model.staticJoints[0].motorSpeed !== 3) {
  throw new Error('joint property update was not applied');
}
`,
]);

const liveData = mkdtempSync(path.join(os.tmpdir(), 'physim-editor-live-'));
const electronBin =
  process.platform === 'win32'
    ? path.join(root, 'node_modules', 'electron', 'dist', 'electron.exe')
    : path.join(root, 'node_modules', '.bin', 'electron');
const live = spawnSync(electronBin, ['.'], {
  cwd: root,
  env: {
    ...env,
    PHYSIM_EDITOR_TEST: '1',
    PHYSIM_USER_DATA: liveData,
  },
  encoding: 'utf8',
  timeout: 180000,
});
if (live.stdout) {
  process.stdout.write(live.stdout);
}
if (live.stderr) {
  process.stderr.write(live.stderr);
}

let result;
try {
  result = JSON.parse(readFileSync(path.join(root, 'editor-test-result.json'), 'utf8'));
} catch {
  rmSync(liveData, { recursive: true, force: true });
  fail('missing editor-test-result.json');
}
rmSync(liveData, { recursive: true, force: true });
if (live.status !== 0 || !result?.ok) {
  fail(result?.error || 'editor test process');
}

console.log('EDITOR_TEST PASS');
