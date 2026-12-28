import { spawnSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const { env } = toolchainEnv();

const candidates = [
  path.join(root, 'native', 'build-core', 'Release', 'physim_core_test.exe'),
  path.join(root, 'native', 'build-core', 'physim_core_test.exe'),
  path.join(root, 'native', 'build-core', 'physim_core_test'),
];

const build = spawnSync(process.execPath, [path.join(root, 'scripts', 'build-native.mjs'), '--core-test'], {
  stdio: 'inherit',
  cwd: root,
  env,
});
if (build.status !== 0) {
  process.exit(build.status ?? 1);
}
const exe = candidates.find((candidate) => existsSync(candidate));

if (!exe) {
  console.error('Не найден physim_core_test после сборки.');
  process.exit(1);
}

const result = spawnSync(exe, [], { stdio: 'inherit', cwd: root, env });
process.exit(result.status ?? 1);
