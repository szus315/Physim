import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const { env } = toolchainEnv();

const build = spawnSync(process.execPath, [path.join(root, 'scripts', 'build-native.mjs'), '--benchmark'], {
  stdio: 'inherit',
  cwd: root,
  env,
});
if (build.status !== 0) {
  process.exit(build.status ?? 1);
}

const exe = [
  path.join(root, 'native', 'build-core', 'Release', 'physim_scripting_benchmark.exe'),
  path.join(root, 'native', 'build-core', 'physim_scripting_benchmark.exe'),
  path.join(root, 'native', 'build-core', 'physim_scripting_benchmark'),
].find((candidate) => existsSync(candidate));

if (!exe) {
  console.error('Не найден physim_scripting_benchmark после сборки.');
  process.exit(1);
}

const result = spawnSync(exe, [], { encoding: 'utf8', cwd: root, env });
process.stdout.write(result.stdout ?? '');
process.stderr.write(result.stderr ?? '');
if (result.status !== 0) {
  process.exit(result.status ?? 1);
}

const outDir = path.join(root, 'benchmark-results', `scripting-${Date.now()}`);
mkdirSync(outDir, { recursive: true });
writeFileSync(path.join(outDir, 'scripting.txt'), result.stdout ?? '');
