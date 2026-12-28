import { spawnSync } from 'node:child_process';
import { mkdirSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const { env } = toolchainEnv();
const extra = process.argv.slice(2);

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

run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['tsc', '-p', 'tsconfig.electron.json']);
run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['vite', 'build']);

const stamp = Date.now();
const outDir = path.join(root, 'benchmark-results', `run-renderer-${stamp}`);
mkdirSync(outDir, { recursive: true });

const electronBin =
  process.platform === 'win32'
    ? path.join(root, 'node_modules', 'electron', 'dist', 'electron.exe')
    : path.join(root, 'node_modules', '.bin', 'electron');
const electron = spawnSync(electronBin, ['.'], {
  cwd: root,
  env: {
    ...env,
    PHYSIM_RENDER_BENCH: '1',
    PHYSIM_RENDER_BENCH_OUT: outDir,
    PHYSIM_RENDER_BENCH_ARGS: extra.join('&'),
  },
  encoding: 'utf8',
  timeout: 50 * 60 * 1000,
});

if (electron.stdout) {
  process.stdout.write(electron.stdout);
}
if (electron.stderr) {
  process.stderr.write(electron.stderr);
}
if (electron.status !== 0) {
  process.exit(electron.status ?? 1);
}

writeFileSync(path.join(root, 'benchmark-results', 'renderer-latest.txt'), outDir);
console.log(`PHYSIM_RENDER_BENCH out=${outDir}`);
