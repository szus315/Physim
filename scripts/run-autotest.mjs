import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const { env } = toolchainEnv();

function run(command, args) {
  const result = spawnSync(command, args, {
    stdio: 'inherit',
    cwd: root,
    env,
    shell: process.platform === 'win32' && command.endsWith('.cmd'),
  });
  if (result.status !== 0) {
    process.exit(result.status ?? 1);
  }
}

run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['tsc', '-p', 'tsconfig.electron.json']);
run(process.platform === 'win32' ? 'npx.cmd' : 'npx', ['vite', 'build']);

const electronBin =
  process.platform === 'win32'
    ? path.join(root, 'node_modules', 'electron', 'dist', 'electron.exe')
    : path.join(root, 'node_modules', '.bin', 'electron');
const live = spawnSync(electronBin, ['.'], {
  cwd: root,
  env: { ...env, PHYSIM_AUTOTEST: '1' },
  encoding: 'utf8',
  timeout: 30000,
});
if (live.stdout) {
  process.stdout.write(live.stdout);
}
if (live.stderr) {
  process.stderr.write(live.stderr);
}

let result;
try {
  result = JSON.parse(readFileSync(path.join(root, 'autotest-result.json'), 'utf8'));
} catch {
  console.error('AUTOTEST FAIL: missing autotest-result.json');
  process.exit(1);
}
if (live.status !== 0 || !result?.ok) {
  console.error(`AUTOTEST FAIL: ${result?.error || 'drag autotest failed'}`);
  process.exit(1);
}
console.log('AUTOTEST PASS');
