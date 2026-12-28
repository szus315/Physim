import { existsSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import path from 'node:path';

const VS_CANDIDATES = [
  'D:\\VisualStudio',
  process.env['ProgramFiles'] ? path.join(process.env['ProgramFiles'], 'Microsoft Visual Studio', '2022', 'Community') : '',
  process.env['ProgramFiles'] ? path.join(process.env['ProgramFiles'], 'Microsoft Visual Studio', '2022', 'Professional') : '',
  process.env['ProgramFiles'] ? path.join(process.env['ProgramFiles'], 'Microsoft Visual Studio', '2022', 'Enterprise') : '',
  process.env['ProgramFiles'] ? path.join(process.env['ProgramFiles'], 'Microsoft Visual Studio', '2022', 'BuildTools') : '',
].filter(Boolean);

export function findVsRoot() {
  const vswhere = path.join(process.env['ProgramFiles(x86)'] || 'C:\\Program Files (x86)', 'Microsoft Visual Studio', 'Installer', 'vswhere.exe');
  if (existsSync(vswhere)) {
    const result = spawnSync(vswhere, ['-latest', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath'], {
      encoding: 'utf8',
    });
    const found = (result.stdout || '').trim();
    if (found && existsSync(found)) {
      return found;
    }
  }
  return VS_CANDIDATES.find((candidate) => existsSync(candidate)) || null;
}

export function findCmake(vsRoot) {
  const candidates = [
    process.env.CMAKE_PATH,
    vsRoot ? path.join(vsRoot, 'Common7', 'IDE', 'CommonExtensions', 'Microsoft', 'CMake', 'CMake', 'bin', 'cmake.exe') : '',
    'C:\\Program Files\\CMake\\bin\\cmake.exe',
    'C:\\Program Files (x86)\\CMake\\bin\\cmake.exe',
  ].filter(Boolean);
  for (const candidate of candidates) {
    if (existsSync(candidate)) {
      return candidate;
    }
  }
  const which = spawnSync(process.platform === 'win32' ? 'where' : 'which', ['cmake'], { encoding: 'utf8' });
  const first = (which.stdout || '').split(/\r?\n/).map((line) => line.trim()).find(Boolean);
  return first || null;
}

export function findNinja(vsRoot) {
  const candidate = vsRoot
    ? path.join(vsRoot, 'Common7', 'IDE', 'CommonExtensions', 'Microsoft', 'CMake', 'Ninja', 'ninja.exe')
    : '';
  return candidate && existsSync(candidate) ? candidate : null;
}

export function toolchainEnv() {
  const vsRoot = findVsRoot();
  const cmake = findCmake(vsRoot);
  const ninja = findNinja(vsRoot);
  const env = { ...process.env };
  const extras = [];
  if (cmake) {
    extras.push(path.dirname(cmake));
  }
  if (ninja) {
    extras.push(path.dirname(ninja));
  }
  if (extras.length > 0) {
    env.PATH = `${extras.join(path.delimiter)}${path.delimiter}${env.PATH || ''}`;
  }
  if (cmake) {
    env.CMAKE_PATH = cmake;
  }
  return { env, vsRoot, cmake, ninja };
}
