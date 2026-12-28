import { spawn } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const { env } = toolchainEnv();

function run(command, args) {
  return spawn(command, args, {
    cwd: root,
    env: { ...env, PHYSIM_DEV: '1' },
    stdio: 'inherit',
    shell: process.platform === 'win32',
  });
}

const tsc = run(process.execPath, [path.join(root, 'node_modules', 'typescript', 'bin', 'tsc'), '-p', 'tsconfig.electron.json']);
tsc.on('exit', (code) => {
  if (code !== 0) {
    process.exit(code ?? 1);
  }

  const vite = run(process.execPath, [path.join(root, 'node_modules', 'vite', 'bin', 'vite.js')]);
  const wait = spawn(process.execPath, [path.join(root, 'node_modules', 'wait-on', 'bin', 'wait-on'), 'http://127.0.0.1:5173'], {
    cwd: root,
    env,
    stdio: 'inherit',
    shell: process.platform === 'win32',
  });

  wait.on('exit', (waitCode) => {
    if (waitCode !== 0) {
      vite.kill();
      process.exit(waitCode ?? 1);
    }
    const electronBin = path.join(root, 'node_modules', 'electron', 'cli.js');
    const electron = spawn(process.execPath, [electronBin, '.'], {
      cwd: root,
      env: { ...env, PHYSIM_DEV: '1' },
      stdio: 'inherit',
    });
    electron.on('exit', (electronCode) => {
      vite.kill();
      process.exit(electronCode ?? 0);
    });
  });
});
