import { BrowserWindow, dialog, ipcMain } from 'electron';
import type { SceneCamera } from './sceneDocument';
import type { SceneSession } from './sceneSession';

const SCENE_FILTERS = [{ name: 'Physics Sandbox Scene', extensions: ['physcene'] }];

export function registerSceneIpc(session: SceneSession, getWindow: () => BrowserWindow | null): void {
  ipcMain.handle('physim:getSession', () => session.currentState());
  ipcMain.handle('physim:newScene', (_event, config?: { width: number; height: number; left: boolean; right: boolean; bottom: boolean; top: boolean }) =>
    session.newScene(config),
  );
  ipcMain.handle('physim:openDemoScene', () => session.openDemo());
  ipcMain.handle('physim:setAutosaveInterval', (_event, seconds: number) => session.setAutosaveInterval(seconds));
  ipcMain.handle('physim:getUiSettings', () => session.uiSettings());
  ipcMain.handle(
    'physim:setUiSettings',
    (
      _event,
      settings: { dialogs: Record<string, { x: number; y: number; open: boolean; collapsed: boolean }>; snapGrid?: boolean },
    ) => session.setUiSettings({ dialogs: settings.dialogs ?? {}, snapGrid: Boolean(settings.snapGrid) }),
  );
  ipcMain.handle('physim:autosave', async (_event, camera: SceneCamera, force?: boolean) => session.autosave(camera, Boolean(force)));

  ipcMain.handle('physim:openScene', async (_event, requestedPath?: string) => {
    let filePath = requestedPath;
    if (!filePath) {
      const window = getWindow();
      const result = window
        ? await dialog.showOpenDialog(window, {
            title: 'Открыть сцену',
            properties: ['openFile'],
            filters: SCENE_FILTERS,
          })
        : await dialog.showOpenDialog({
            title: 'Открыть сцену',
            properties: ['openFile'],
            filters: SCENE_FILTERS,
          });
      if (result.canceled || result.filePaths.length === 0) {
        return { ok: false, canceled: true, error: '' };
      }
      filePath = result.filePaths[0];
    }
    const opened = await session.openFile(filePath);
    if (!opened.ok) {
      return { ok: false, canceled: false, error: opened.error };
    }
    return { ok: true, canceled: false, error: '', session: session.currentState(), camera: opened.document.camera };
  });

  ipcMain.handle('physim:saveScene', async (_event, camera: SceneCamera, saveAs: boolean, currentPath: string | null) => {
    let filePath = !saveAs && currentPath ? currentPath : null;
    if (!filePath) {
      const window = getWindow();
      const options = {
        title: saveAs ? 'Сохранить сцену как' : 'Сохранить сцену',
        defaultPath: currentPath ?? 'scene.physcene',
        filters: SCENE_FILTERS,
      };
      const result = window ? await dialog.showSaveDialog(window, options) : await dialog.showSaveDialog(options);
      if (result.canceled || !result.filePath) {
        return { ok: false, canceled: true, error: '', filePath: currentPath };
      }
      filePath = result.filePath.endsWith('.physcene') ? result.filePath : `${result.filePath}.physcene`;
    }
    try {
      await session.saveManual(filePath, camera);
      return { ok: true, canceled: false, error: '', filePath, session: session.currentState() };
    } catch (error) {
      return {
        ok: false,
        canceled: false,
        error: error instanceof Error ? error.message : 'Не удалось сохранить сцену.',
        filePath: currentPath,
      };
    }
  });
}
