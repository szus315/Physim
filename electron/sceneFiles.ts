import fs from 'node:fs';
import fsp from 'node:fs/promises';
import path from 'node:path';

export function ensureDir(dir: string): void {
  fs.mkdirSync(dir, { recursive: true });
}

async function writeTempFile(tempPath: string, contents: string): Promise<void> {
  const handle = await fsp.open(tempPath, 'w');
  try {
    await handle.writeFile(contents, 'utf8');
    await handle.sync();
  } finally {
    await handle.close();
  }
}

async function removeIfExists(filePath: string): Promise<void> {
  try {
    await fsp.rm(filePath, { force: true });
  } catch (error) {
    const code = (error as NodeJS.ErrnoException).code;
    if (code !== 'ENOENT') {
      throw error;
    }
  }
}

export async function atomicWriteFile(filePath: string, contents: string): Promise<void> {
  const dir = path.dirname(filePath);
  await fsp.mkdir(dir, { recursive: true });
  const stamp = `${process.pid}.${Date.now()}.${Math.random().toString(16).slice(2)}`;
  const tempPath = `${filePath}.${stamp}.tmp`;
  const backupPath = `${filePath}.${stamp}.bak`;
  let tempWritten = false;
  let movedTarget = false;
  try {
    await writeTempFile(tempPath, contents);
    tempWritten = true;
    try {
      await fsp.access(filePath);
      await fsp.rename(filePath, backupPath);
      movedTarget = true;
    } catch (error) {
      const code = (error as NodeJS.ErrnoException).code;
      if (code !== 'ENOENT') {
        throw error;
      }
    }
    try {
      await fsp.rename(tempPath, filePath);
      tempWritten = false;
    } catch (error) {
      if (movedTarget) {
        await fsp.rename(backupPath, filePath);
        movedTarget = false;
      }
      throw error;
    }
    if (movedTarget) {
      await removeIfExists(backupPath);
      movedTarget = false;
    }
  } catch (error) {
    if (tempWritten) {
      await removeIfExists(tempPath);
    }
    if (movedTarget) {
      try {
        await fsp.access(filePath);
      } catch {
        await fsp.rename(backupPath, filePath);
      }
    }
    throw error;
  }
}

export function readTextFile(filePath: string): string {
  return fs.readFileSync(filePath, 'utf8');
}

export function fileExists(filePath: string): boolean {
  return fs.existsSync(filePath);
}
