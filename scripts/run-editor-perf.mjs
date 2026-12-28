import { spawnSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, rmSync } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const { env } = toolchainEnv();
const label = process.argv.includes('--after') ? 'after' : 'baseline';
const outputDir = path.join(root, 'benchmark-results', `editor-perf-${label}`);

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
  console.error(`EDITOR_PERF FAIL: ${message}`);
  process.exit(1);
}

run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['tsc', '-p', 'tsconfig.electron.json']);
run(process.execPath, [path.join(root, 'scripts', 'build-native.mjs')]);
run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['vite', 'build']);

mkdirSync(outputDir, { recursive: true });
const liveData = mkdtempSync(path.join(os.tmpdir(), 'physim-editor-perf-'));
const electronBin =
  process.platform === 'win32'
    ? path.join(root, 'node_modules', 'electron', 'dist', 'electron.exe')
    : path.join(root, 'node_modules', '.bin', 'electron');
const live = spawnSync(electronBin, ['.'], {
  cwd: root,
  env: {
    ...env,
    PHYSIM_EDITOR_PERF: '1',
    PHYSIM_USER_DATA: liveData,
    PHYSIM_EDITOR_PERF_OUT: outputDir,
  },
  encoding: 'utf8',
  timeout: 300000,
});
if (live.stdout) {
  process.stdout.write(live.stdout);
}
if (live.stderr) {
  process.stderr.write(live.stderr);
}

let result;
try {
  result = JSON.parse(readFileSync(path.join(outputDir, 'summary.json'), 'utf8'));
} catch {
  rmSync(liveData, { recursive: true, force: true });
  fail('missing summary.json');
}
rmSync(liveData, { recursive: true, force: true });
if (live.status !== 0 || !result?.ok) {
  fail(result?.error || 'editor perf process');
}

console.log(`EDITOR_PERF ${label.toUpperCase()} PASS`);
