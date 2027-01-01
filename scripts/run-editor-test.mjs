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
run(process.execPath, [
  '--experimental-strip-types',
  '--experimental-loader',
  './scripts/resolve-ts-ext.mjs',
  '--no-warnings',
  '--input-type=module',
  '-e',
  `import { completionsAt, lintKnownApi, collectGlobalNames } from './src/renderer/scripts/scriptAssist.ts';
import { NATIVE_API_NAMES, membersForType } from './src/renderer/scripts/apiCatalog.ts';
const ctx = { ownerKind: 'body', source: 'function onStep(obj, local) { obj. }', catalogSources: ['global.fuelRate = 1'], declaredGlobals: [{ name: 'intakeOpen', type: 'boolean', value: 'false' }], runtimeGlobals: ['liveFlag'] };
const afterDot = completionsAt('function onStep(obj, local) { obj.', 'function onStep(obj, local) { obj.'.length, ctx);
if (!afterDot || !afterDot.options.some((item) => item.label === 'position') || afterDot.options.some((item) => item.label === 'radius')) {
  throw new Error('body completions missed aliased handler parameter');
}
const globals = collectGlobalNames(ctx);
if (!globals.includes('intakeOpen') || !globals.includes('fuelRate') || !globals.includes('liveFlag') || !globals.includes('dt')) {
  throw new Error('global completions missed declarations');
}
const alias = completionsAt('const b = scene.getBody(1); b.', 'const b = scene.getBody(1); b.'.length, { ...ctx, source: 'const b = scene.getBody(1); b.' });
if (!alias || !alias.options.some((item) => item.label === 'applyForce')) throw new Error('alias getBody completions failed');
const unknown = lintKnownApi('function onStep(body, state) { mystery.foo = 1; body.position = { x: 1, y: 2 }; }', 'body');
if (unknown.some((item) => item.message.includes('mystery'))) throw new Error('unknown JS was blocked');
const readonly = lintKnownApi('function onStep(body, state) { body.mass = 1; }', 'body');
if (!readonly.some((item) => item.message.includes('только для чтения'))) throw new Error('readonly write was not diagnosed');
const joint = membersForType('joint', 'weld').map((item) => item.name);
if (joint.includes('motorSpeed') || !joint.includes('kind')) throw new Error('weld completions leaked motor fields');
if (!NATIVE_API_NAMES.body.includes('createBody') && !NATIVE_API_NAMES.scene.includes('createBody')) throw new Error('catalog missing createBody');
if (!NATIVE_API_NAMES.emitter.includes('liveCount') || !NATIVE_API_NAMES.figure.includes('collisionLayers')) throw new Error('catalog missing emitter/figure API');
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
