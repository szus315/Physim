import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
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
  console.error(`RENDER_COORDS_TEST FAIL: ${message}`);
  process.exit(1);
}

run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['tsc', '-p', 'tsconfig.electron.json']);
run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['vite', 'build']);

const electronBin =
  process.platform === 'win32'
    ? path.join(root, 'node_modules', 'electron', 'dist', 'electron.exe')
    : path.join(root, 'node_modules', '.bin', 'electron');
const live = spawnSync(electronBin, ['.'], {
  cwd: root,
  env: {
    ...env,
    PHYSIM_RENDER_COORDS_TEST: '1',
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
if (live.status !== 0) {
  fail('electron render coordinate test process');
}

let result;
try {
  result = JSON.parse(readFileSync(path.join(root, 'render-coords-test-result.json'), 'utf8'));
} catch {
  fail('missing render-coords-test-result.json');
}
if (!result?.ok) {
  fail(result?.error || 'renderer geometry mismatch');
}

console.log('RENDER_COORDS_TEST PASS');
