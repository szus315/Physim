import { spawnSync } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const { env } = toolchainEnv();
const full = process.argv.includes('--full');

function run(command, args, extraEnv = {}) {
  const result = spawnSync(command, args, {
    stdio: 'inherit',
    cwd: root,
    env: { ...env, ...extraEnv },
  });
  if (result.status !== 0) {
    process.exit(result.status ?? 1);
  }
}

run(process.execPath, [path.join(root, 'scripts', 'build-native.mjs')]);
run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['tsc', '-p', 'tsconfig.electron.json']);
run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['vite', 'build']);
run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['electron', '.'], {
  PHYSIM_VISUAL: '1',
  PHYSIM_VISUAL_SUITE: full ? 'full' : 'quick',
});
