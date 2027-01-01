import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const coreTest = process.argv.includes('--core-test');
const benchmark = process.argv.includes('--benchmark');
const { env, cmake, vsRoot } = toolchainEnv();

if (!cmake) {
  console.error('CMake не найден. Установите CMake или Visual Studio с компонентом C++ CMake tools.');
  process.exit(1);
}

function run(command, args, options = {}) {
  const result = spawnSync(command, args, {
    stdio: 'inherit',
    cwd: root,
    env,
    shell: false,
    ...options,
  });
  if (result.status !== 0) {
    process.exit(result.status ?? 1);
  }
}

if (coreTest || benchmark) {
  const buildDir = path.join(root, 'native', 'build-core');
  mkdirSync(buildDir, { recursive: true });
  const generatorArgs = vsRoot
    ? ['-G', 'Visual Studio 17 2022', '-A', 'x64']
    : [];
  run(cmake, [
    '-S',
    path.join(root, 'native'),
    '-B',
    buildDir,
    ...generatorArgs,
    '-DPHYSIM_BUILD_ADDON=OFF',
    '-DPHYSIM_BUILD_CORE_TEST=ON',
    '-DPHYSIM_BUILD_BENCHMARK=ON',
  ]);
  const targets = coreTest && !benchmark ? ['physim_core_test', 'physim_benchmark'] : ['physim_benchmark'];
  if (coreTest) {
    targets.push('physim_core_test');
  }
  run(cmake, ['--build', buildDir, '--config', 'Release', '--target', 'physim_benchmark']);
  run(cmake, ['--build', buildDir, '--config', 'Release', '--target', 'physim_scripting_benchmark']);
  if (coreTest || benchmark) {
    run(cmake, ['--build', buildDir, '--config', 'Release', '--target', 'physim_core_test']);
  }
  process.exit(0);
}

const cmakeJs = path.join(root, 'node_modules', 'cmake-js', 'bin', 'cmake-js');
if (!existsSync(cmakeJs)) {
  console.error('cmake-js не установлен. Сначала выполните npm install.');
  process.exit(1);
}

const electronVersion = '45.8.2';
run(process.execPath, [
  cmakeJs,
  'compile',
  '--runtime',
  'electron',
  '--runtime-version',
  electronVersion,
  '--arch',
  'x64',
  '--config',
  'Release',
  '--directory',
  path.join(root, 'native'),
  '--out',
  path.join(root, 'native', 'build'),
  '--cmake-path',
  cmake,
  '-G',
  'Visual Studio 17 2022',
  '-A',
  'x64',
]);
