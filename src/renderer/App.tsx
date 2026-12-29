import { useCallback, useEffect, useRef, useState } from 'react';
import { type SimulationUiParams } from './commands/SimulationCommands';
import { pickBody, pickJoint } from './editor/hitTest';
import { TOOL_HINTS, type BodyKindUi, type EditorTool } from './editor/types';
import type { SnapshotHeader, StaticBody } from './protocol';

import { SandboxRuntime, type SandboxHudState } from './runtime/SandboxRuntime';
import { SessionController, type SessionView } from './session/SessionController';
import { Checkbox } from './ui/Checkbox';
import { FloatingDialog } from './ui/FloatingDialog';
import { IconButton } from './ui/IconButton';
import { Icons } from './ui/icons';
import { Menu, MenuItem, MenuSeparator, Submenu } from './ui/Menu';
import { NumericInput } from './ui/NumericInput';
import {
  AppearanceDialogBody,
  MaterialDialogBody,
  objectDialogTitle,
  TextDialogBody,
  type ObjectDialogKind,
} from './ui/ObjectDialogs';
import { JointDialogBody, jointDialogTitle } from './ui/JointDialog';

const defaultParams: SimulationUiParams = {
  physicsHz: 320,
  timeScale: 1,
  substeps: 4,
  gravity: 9.81,
  ccd: true,
  workerAuto: true,
  workerCount: 8,
};

interface SystemDialogState {
  open: boolean;
  collapsed: boolean;
  x: number;
  y: number;
  z: number;
}

interface ObjectWindow {
  windowId: string;
  kind: ObjectDialogKind;
  bodyId: number;
  attached: boolean;
  collapsed: boolean;
  x: number;
  y: number;
  z: number;
}

const defaultSystemDialogs: Record<'settings' | 'profiler', SystemDialogState> = {
  settings: { open: false, collapsed: false, x: 0, y: 88, z: 10 },
  profiler: { open: false, collapsed: false, x: 0, y: 128, z: 11 },
};

const defaultNewScene = {
  width: 100,
  height: 60,
  left: true,
  right: true,
  bottom: true,
  top: true,
};

function paramsFromSession(session: SessionView): SimulationUiParams {
  if (!session.simulation) {
    return defaultParams;
  }
  return {
    physicsHz: session.simulation.physicsHz,
    timeScale: session.simulation.timeScale,
    substeps: session.simulation.substeps,
    gravity: session.simulation.gravity,
    ccd: session.simulation.ccd,
    workerAuto: session.simulation.workerAuto,
    workerCount: session.simulation.workerCount,
  };
}

function placeBesideMenu(menuX: number, menuY: number, width: number, height: number): { x: number; y: number } {
  const menu = document.querySelector('.menu:not(.submenu)');
  const rect = menu?.getBoundingClientRect();
  const right = rect ? rect.right + 8 : menuX + 228;
  const left = rect ? rect.left - width - 8 : menuX - width - 8;
  const x = right + width + 6 <= window.innerWidth ? right : Math.max(4, left);
  const y = Math.max(4, Math.min(menuY, window.innerHeight - height - 6));
  return { x, y };
}

export function App() {
  const hostRef = useRef<HTMLElement | null>(null);
  const runtimeRef = useRef<SandboxRuntime | null>(null);
  const sessionRef = useRef<SessionController | null>(null);
  const persistTimer = useRef<number | null>(null);
  const windowSerial = useRef(0);
  const [params, setParams] = useState<SimulationUiParams>(defaultParams);
  const [session, setSession] = useState<SessionView | null>(null);
  const [tool, setTool] = useState<EditorTool>('select');
  const [createKind, setCreateKind] = useState<BodyKindUi>(0);
  const [menu, setMenu] = useState<{ id: string; x: number; y: number } | null>(null);
  const [contextId, setContextId] = useState<number | null>(null);
  const [contextJointId, setContextJointId] = useState<number | null>(null);
  const [jointWindow, setJointWindow] = useState<{ id: number; x: number; y: number; z: number; collapsed: boolean } | null>(null);
  const [showJoints, setShowJoints] = useState(true);
  const [systemDialogs, setSystemDialogs] = useState(defaultSystemDialogs);
  const [windows, setWindows] = useState<ObjectWindow[]>([]);
  const [newSceneOpen, setNewSceneOpen] = useState(false);
  const [newSceneDraft, setNewSceneDraft] = useState(defaultNewScene);
  const [hud, setHud] = useState<SandboxHudState>({
    fps: 0,
    frameMs: 0,
    header: null,
    error: '',
    paused: false,
    selected: null,
    pixelsPerMeter: 42,
  });
  const paused = hud.paused;

  const persistDialogs = (next: Record<'settings' | 'profiler', SystemDialogState>): void => {
    if (persistTimer.current !== null) {
      window.clearTimeout(persistTimer.current);
    }
    persistTimer.current = window.setTimeout(() => {
      const payload = {
        dialogs: Object.fromEntries(
          Object.entries(next).map(([id, dialog]) => [
            id,
            { x: dialog.x, y: dialog.y, open: dialog.open, collapsed: dialog.collapsed },
          ]),
        ),
      };
      void window.physim.setUiSettings(payload);
    }, 200);
  };

  const updateSystemDialogs = (
    updater: (current: Record<'settings' | 'profiler', SystemDialogState>) => Record<'settings' | 'profiler', SystemDialogState>,
  ): void => {
    setSystemDialogs((current) => {
      const next = updater(current);
      persistDialogs(next);
      return next;
    });
  };

  const closeContext = useCallback((): void => {
    setMenu(null);
    setContextJointId(null);
    setWindows((current) => current.filter((item) => !item.attached));
  }, []);

  const applySession = (view: SessionView): void => {
    setSession(view);
    setParams(paramsFromSession(view));
    runtimeRef.current?.applyCamera(view.camera);
    if (view.firstLaunch) {
      runtimeRef.current?.requestFit();
    }
    runtimeRef.current?.setPaused(view.paused);
  };

  const openNewSceneDialog = (): void => {
    setNewSceneDraft({ ...defaultNewScene });
    setNewSceneOpen(true);
    setMenu(null);
  };

  const confirmNewScene = (): void => {
    const width = newSceneDraft.width;
    const height = newSceneDraft.height;
    if (!(width > 0) || !(height > 0) || width > 10000 || height > 10000) {
      return;
    }
    setNewSceneOpen(false);
    void sessionRef.current?.newScene((view) => {
      applySession(view);
      runtimeRef.current?.requestFit();
    }, newSceneDraft);
  };

  const applySaveSession = (view: SessionView): void => {
    setSession(view);
  };

  useEffect(() => {
    const host = hostRef.current;
    if (!host) {
      return;
    }
    const runtime = new SandboxRuntime();
    const sessionController = new SessionController();
    runtimeRef.current = runtime;
    sessionRef.current = sessionController;
    sessionController.setCameraProvider(() => runtime.cameraState());
    window.physim.onQueryCamera(() => runtime.cameraState());

    void runtime
      .start(host, setHud, {
        onNewScene: () => {
          openNewSceneDialog();
        },
        onOpenScene: () => {
          void sessionController.openScene(applySession);
        },
        onSaveScene: () => {
          void sessionController.save(applySaveSession, false);
        },
        onSaveSceneAs: () => {
          void sessionController.save(applySaveSession, true);
        },
        onSceneReplace: () => {
          setMenu(null);
          setContextId(null);
          setContextJointId(null);
          setJointWindow(null);
          setWindows([]);
        },
        onContextMenu: (clientX, clientY, worldX, worldY) => {
          if (clientX < 0) {
            closeContext();
            return;
          }
          runtime.editor.pixelsPerMeter = runtime.camera.pixelsPerMeter;
          const jointId = runtime.editor.showJoints
            ? pickJoint(runtime.scene, worldX, worldY, runtime.camera.pixelsPerMeter)
            : null;
          if (jointId !== null) {
            runtime.editor.selectJoint(jointId);
            setContextId(null);
            setContextJointId(jointId);
            setWindows((current) => current.filter((item) => !item.attached));
            setMenu({
              id: 'joint-context',
              x: clientX,
              y: clientY,
            });
            return;
          }
          const id = pickBody(runtime.scene, worldX, worldY);
          if (id === null) {
            closeContext();
            return;
          }
          runtime.editor.select(id);
          setContextId(id);
          setContextJointId(null);
          setWindows((current) => current.filter((item) => !item.attached));
          setMenu({
            id: 'context',
            x: clientX,
            y: clientY,
          });
        },
      })
      .then(async () => {
        await sessionController.start(applySession);
        const stored = await window.physim.getUiSettings();
        setSystemDialogs((current) => {
          const next = { ...current };
          for (const [id, value] of Object.entries(stored.dialogs)) {
            if (id === 'settings' || id === 'profiler') {
              next[id] = { ...next[id], ...value };
            }
          }
          if (next.settings.x === 0) {
            next.settings.x = Math.max(12, window.innerWidth - 280);
          }
          if (next.profiler.x === 0) {
            next.profiler.x = Math.max(12, window.innerWidth - 280);
          }
          return next;
        });
      });

    return () => {
      sessionController.stop();
      runtime.stop();
      runtimeRef.current = null;
      sessionRef.current = null;
    };
  }, [closeContext]);

  useEffect(() => {
    const live = new Set(runtimeRef.current?.scene.staticBodies.map((body) => body.id) ?? []);
    if (live.size === 0 && !hud.header) {
      return;
    }
    setWindows((current) => current.filter((item) => live.has(item.bodyId)));
    if (contextId !== null && hud.header && !live.has(contextId) && hud.header.bodyCount === live.size) {
      closeContext();
    }
    if (contextJointId !== null && !runtimeRef.current?.scene.staticJoints.some((joint) => joint.id === contextJointId)) {
      closeContext();
    }
    if (jointWindow && !runtimeRef.current?.scene.staticJoints.some((joint) => joint.id === jointWindow.id)) {
      setJointWindow(null);
    }
  }, [closeContext, contextId, contextJointId, hud, jointWindow]);

  const header: SnapshotHeader | null = hud.header;
  const speedPct = header ? header.achievedSpeed * 100 : 0;
  const sessionError = session?.error ?? '';
  const scaleWidth = Math.max(24, Math.min(160, hud.pixelsPerMeter));
  const contextBody = contextId !== null ? runtimeRef.current?.staticBody(contextId) : undefined;
  const contextJoint = contextJointId !== null ? runtimeRef.current?.scene.staticJoints.find((joint) => joint.id === contextJointId) : undefined;
  const liveJoint = jointWindow ? runtimeRef.current?.scene.staticJoints.find((joint) => joint.id === jointWindow.id) : undefined;

  const chooseTool = (next: EditorTool): void => {
    setTool(next);
    runtimeRef.current?.setTool(next);
    closeContext();
  };

  const openSystemDialog = (id: 'settings' | 'profiler'): void => {
    updateSystemDialogs((current) => {
      const maxZ = Math.max(current.settings.z, current.profiler.z, 10);
      return {
        ...current,
        [id]: {
          ...current[id],
          open: true,
          collapsed: false,
          z: maxZ + 1,
          x: current[id].x || Math.max(12, window.innerWidth - 280),
        },
      };
    });
    setMenu(null);
  };

  const focusSystemDialog = (id: 'settings' | 'profiler'): void => {
    setSystemDialogs((current) => {
      const maxZ = Math.max(current.settings.z, current.profiler.z, ...windows.map((item) => item.z), 10);
      if (current[id].z === maxZ) {
        return current;
      }
      return { ...current, [id]: { ...current[id], z: maxZ + 1 } };
    });
  };

  const nextZ = (): number =>
    Math.max(systemDialogs.settings.z, systemDialogs.profiler.z, ...windows.map((item) => item.z), 40) + 1;

  const openObjectWindow = (kind: ObjectDialogKind, bodyId: number, attached: boolean, x: number, y: number): string => {
    const windowId = `win-${(windowSerial.current += 1)}`;
    setWindows((current) => {
      const kept = attached ? current.filter((item) => !item.attached) : current;
      const offset = kept.length % 5 * 18;
      return [
        ...kept,
        {
          windowId,
          kind,
          bodyId,
          attached,
          collapsed: false,
          x: x + (attached ? 0 : offset),
          y: y + (attached ? 0 : offset),
          z: 50 + kept.length,
        },
      ];
    });
    return windowId;
  };

  const attachCategory = (kind: ObjectDialogKind, item: HTMLElement): void => {
    if (contextId === null || !menu) {
      return;
    }
    const existing = windows.find((itemWindow) => itemWindow.attached && itemWindow.kind === kind && itemWindow.bodyId === contextId);
    if (existing) {
      return;
    }
    const pos = placeBesideMenu(menu.x, item.getBoundingClientRect().top, 278, 280);
    openObjectWindow(kind, contextId, true, pos.x, pos.y);
  };

  const closeAttachedDialogs = useCallback((): void => {
    setWindows((current) => current.filter((item) => !item.attached));
  }, []);

  const bodyOf = (id: number): StaticBody | undefined => runtimeRef.current?.staticBody(id);

  const applyAppearance = (
    bodyId: number,
    patch: { color?: { r: number; g: number; b: number }; showBorder?: boolean; text?: string },
  ): void => {
    void runtimeRef.current?.commands.setBodyAppearance(bodyId, patch);
  };

  return (
    <div className="shell">
      <main className="viewport" ref={hostRef} />

      <div id="top" className="float-panel float-bar">
        <span className="brand">PHYSIM</span>
        <div className="sep" />
        <button
          type="button"
          onClick={(event) => {
            const rect = event.currentTarget.getBoundingClientRect();
            setMenu({ id: 'file', x: rect.left, y: rect.bottom + 5 });
          }}
        >
          Файл
        </button>
        <button
          type="button"
          onClick={(event) => {
            const rect = event.currentTarget.getBoundingClientRect();
            setMenu({ id: 'edit', x: rect.left, y: rect.bottom + 5 });
          }}
        >
          Правка
        </button>
        <button
          type="button"
          onClick={(event) => {
            const rect = event.currentTarget.getBoundingClientRect();
            setMenu({ id: 'view', x: rect.left, y: rect.bottom + 5 });
          }}
        >
          Вид
        </button>
        <div className="sep" />
        <IconButton title="Настройки симуляции" onClick={() => openSystemDialog('settings')}>
          {Icons.settings}
        </IconButton>
        <IconButton title="Профайлер" onClick={() => openSystemDialog('profiler')}>
          {Icons.info}
        </IconButton>
      </div>

      <div id="files" className="float-panel">
        <IconButton title="Новая сцена · Ctrl+N" onClick={() => openNewSceneDialog()}>
          {Icons.file}
        </IconButton>
        <IconButton title="Открыть · Ctrl+O" onClick={() => sessionRef.current && void sessionRef.current.openScene(applySession)}>
          {Icons.folder}
        </IconButton>
        <IconButton title="Сохранить · Ctrl+S" onClick={() => sessionRef.current && void sessionRef.current.save(applySaveSession, false)}>
          {Icons.save}
        </IconButton>
      </div>

      <div id="tools" className="float-panel">
        <IconButton title="Выделение" active={tool === 'select'} onClick={() => chooseTool('select')}>
          {Icons.select}
        </IconButton>
        <IconButton title="Физическое перетаскивание" active={tool === 'drag'} onClick={() => chooseTool('drag')}>
          {Icons.drag}
        </IconButton>
        <IconButton title="Перемещение" active={tool === 'move'} onClick={() => chooseTool('move')}>
          {Icons.move}
        </IconButton>
        <IconButton title="Вращение" active={tool === 'rotate'} onClick={() => chooseTool('rotate')}>
          {Icons.rotate}
        </IconButton>
        <div className="rule" />
        <IconButton title="Прямоугольник" active={tool === 'box'} onClick={() => chooseTool('box')}>
          {Icons.box}
        </IconButton>
        <IconButton title="Круг" active={tool === 'circle'} onClick={() => chooseTool('circle')}>
          {Icons.circle}
        </IconButton>
        <div className="rule" />
        <IconButton title="Шарнир" active={tool === 'hinge'} onClick={() => chooseTool('hinge')}>
          {Icons.hinge}
        </IconButton>
        <IconButton title="Склейка" active={tool === 'weld'} onClick={() => chooseTool('weld')}>
          {Icons.weld}
        </IconButton>
        <IconButton title="Пружина" active={tool === 'spring'} onClick={() => chooseTool('spring')}>
          {Icons.spring}
        </IconButton>
        <IconButton title="Направляющая" active={tool === 'guide'} onClick={() => chooseTool('guide')}>
          {Icons.guide}
        </IconButton>
        <IconButton title="Подвеска" active={tool === 'suspension'} onClick={() => chooseTool('suspension')}>
          {Icons.suspension}
        </IconButton>
        <div className="rule" />
        <IconButton
          title="Удалить"
          active={tool === 'delete'}
          onClick={() => {
            chooseTool('delete');
            void runtimeRef.current?.editor.deleteSelected();
          }}
        >
          {Icons.trash}
        </IconButton>
        <IconButton title="Вписать сцену" onClick={() => runtimeRef.current?.fitScene()}>
          {Icons.fit}
        </IconButton>
        <button
          className="kind-toggle"
          type="button"
          title="Тип создаваемого тела"
          onClick={() => {
            const next = createKind === 0 ? 1 : 0;
            setCreateKind(next);
            runtimeRef.current?.setCreateKind(next);
          }}
        >
          {createKind === 1 ? 'Static' : 'Dynamic'}
        </button>
      </div>

      <div id="transport" className="float-panel float-bar">
        <IconButton title="Вписать сцену" onClick={() => runtimeRef.current?.fitScene()}>
          {Icons.fit}
        </IconButton>
        <div className="sep" />
        <IconButton
          className="play"
          title="Пуск / пауза · Space"
          onClick={() => {
            runtimeRef.current?.setPaused(!paused);
          }}
        >
          {paused ? Icons.play : Icons.pause}
        </IconButton>
        <IconButton title="Один шаг" onClick={() => void runtimeRef.current?.commands.stepOnce()}>
          {Icons.step}
        </IconButton>
      </div>

      <div id="status">
        <span>{Math.round((hud.pixelsPerMeter / 42) * 100)}% · 1 м</span>
        <div id="scale" style={{ width: scaleWidth }} />
      </div>
      <div className="toolhint">{TOOL_HINTS[tool]}</div>

      {menu?.id === 'file' ? (
        <Menu x={menu.x} y={menu.y} onClose={() => setMenu(null)}>
          <MenuItem onSelect={() => openNewSceneDialog()} shortcut="Ctrl+N">
            Новая сцена
          </MenuItem>
          <MenuItem onSelect={() => void sessionRef.current?.openScene(applySession)} shortcut="Ctrl+O">
            Открыть
          </MenuItem>
          <MenuItem onSelect={() => void sessionRef.current?.save(applySaveSession, false)} shortcut="Ctrl+S">
            Сохранить
          </MenuItem>
          <MenuItem onSelect={() => void sessionRef.current?.save(applySaveSession, true)}>Сохранить как…</MenuItem>
          <MenuSeparator />
          <MenuItem
            onSelect={() =>
              void sessionRef.current?.openDemo((view) => {
                applySession(view);
                runtimeRef.current?.requestFit();
              })
            }
          >
            Демонстрационная сцена
          </MenuItem>
          <MenuItem onSelect={() => void runtimeRef.current?.commands.resetScene()} shortcut="R">
            Сбросить сцену
          </MenuItem>
        </Menu>
      ) : null}

      {menu?.id === 'edit' ? (
        <Menu x={menu.x} y={menu.y} onClose={() => setMenu(null)}>
          <MenuItem
            onSelect={() => {
              void runtimeRef.current?.editor.deleteSelected();
            }}
            shortcut="Del"
          >
            Удалить
          </MenuItem>
        </Menu>
      ) : null}

      {menu?.id === 'view' ? (
        <Menu x={menu.x} y={menu.y} onClose={() => setMenu(null)}>
          <MenuItem onSelect={() => runtimeRef.current?.fitScene()}>Вписать сцену</MenuItem>
          <MenuItem onSelect={() => openSystemDialog('settings')}>Симуляция</MenuItem>
          <MenuItem onSelect={() => openSystemDialog('profiler')}>Профайлер</MenuItem>
          <MenuItem
            onSelect={() => {
              const next = !showJoints;
              setShowJoints(next);
              if (runtimeRef.current) {
                runtimeRef.current.editor.showJoints = next;
              }
            }}
          >
            {showJoints ? 'Скрыть соединения' : 'Показать соединения'}
          </MenuItem>
        </Menu>
      ) : null}

      {menu?.id === 'context' && contextId !== null && contextBody ? (
        <Menu
          x={menu.x}
          y={menu.y}
          onClose={closeContext}
          hoverCluster
          onHoverIdle={closeAttachedDialogs}
          onHoverPlain={closeAttachedDialogs}
          onHoverAttach={(attachId, item) => {
            if (attachId === 'appearance' || attachId === 'text' || attachId === 'material') {
              attachCategory(attachId, item);
            }
          }}
        >
          <MenuItem
            icon="×"
            onSelect={() => {
              void runtimeRef.current?.commands.destroyBody(contextId).then(() => {
                const editor = runtimeRef.current?.editor;
                if (editor?.selectedId === contextId) {
                  editor.select(null);
                }
                editor?.syncMissingSelection();
              });
            }}
            shortcut="Del"
          >
            Удалить
          </MenuItem>
          <MenuSeparator />
          <MenuItem icon="◈" attachId="appearance">
            Внешний вид
          </MenuItem>
          {contextBody.shape === 1 ? (
            <MenuItem icon="T" attachId="text">
              Текст
            </MenuItem>
          ) : null}
          <MenuItem icon="▧" attachId="material">
            Материал
          </MenuItem>
          <MenuSeparator />
          <Submenu icon="◇" label="Действия с геометрией">
            <MenuItem
              icon="⌖"
              onSelect={() => {
                void runtimeRef.current?.commands.setBodyKind(contextId, contextBody.kind === 1 ? 0 : 1);
              }}
            >
              {contextBody.kind === 1 ? 'Открепить от фона' : 'Прикрепить к фону'}
            </MenuItem>
          </Submenu>
          <Submenu icon="◫" label="Объединение фигур">
            <MenuItem disabled>Разрезать</MenuItem>
            <MenuItem disabled>Пересечение</MenuItem>
            <MenuItem disabled>Вычитание</MenuItem>
            <MenuItem disabled>Сложение</MenuItem>
          </Submenu>
        </Menu>
      ) : null}

      {menu?.id === 'joint-context' && contextJointId !== null && contextJoint ? (
        <Menu x={menu.x} y={menu.y} onClose={closeContext}>
          <MenuItem
            icon="×"
            onSelect={() => {
              void runtimeRef.current?.commands.destroyJoint(contextJointId).then(() => {
                if (runtimeRef.current?.editor.selectedJointId === contextJointId) {
                  runtimeRef.current.editor.selectJoint(null);
                }
                setJointWindow((current) => (current?.id === contextJointId ? null : current));
              });
            }}
            shortcut="Del"
          >
            Удалить
          </MenuItem>
          <MenuItem
            onSelect={() => {
              setJointWindow({
                id: contextJointId,
                x: Math.max(12, menu.x + 12),
                y: Math.max(12, menu.y + 12),
                z: 40,
                collapsed: false,
              });
            }}
          >
            Свойства
          </MenuItem>
        </Menu>
      ) : null}

      <FloatingDialog
        windowId="new-scene"
        title="Новая сцена"
        open={newSceneOpen}
        collapsed={false}
        x={Math.max(12, Math.round(window.innerWidth * 0.5 - 140))}
        y={96}
        zIndex={30}
        onClose={() => setNewSceneOpen(false)}
        onToggleCollapse={() => undefined}
        onFocus={() => undefined}
        onMove={() => undefined}
      >
        <div className="field">
          <label>Ширина мира</label>
          <NumericInput
            value={newSceneDraft.width}
            min={0.1}
            max={10000}
            step={1}
            onChange={(width) => setNewSceneDraft((current) => ({ ...current, width }))}
          />
          <span className="unit">м</span>
        </div>
        <div className="field">
          <label>Высота мира</label>
          <NumericInput
            value={newSceneDraft.height}
            min={0.1}
            max={10000}
            step={1}
            onChange={(height) => setNewSceneDraft((current) => ({ ...current, height }))}
          />
          <span className="unit">м</span>
        </div>
        <Checkbox checked={newSceneDraft.bottom} onChange={(bottom) => setNewSceneDraft((current) => ({ ...current, bottom }))}>
          Нижняя физическая граница
        </Checkbox>
        <Checkbox checked={newSceneDraft.top} onChange={(top) => setNewSceneDraft((current) => ({ ...current, top }))}>
          Верхняя физическая граница
        </Checkbox>
        <Checkbox checked={newSceneDraft.left} onChange={(left) => setNewSceneDraft((current) => ({ ...current, left }))}>
          Левая физическая граница
        </Checkbox>
        <Checkbox checked={newSceneDraft.right} onChange={(right) => setNewSceneDraft((current) => ({ ...current, right }))}>
          Правая физическая граница
        </Checkbox>
        <div className="dialog-actions">
          <button type="button" data-new-scene-confirm="" onClick={() => confirmNewScene()}>
            Создать
          </button>
          <button type="button" data-new-scene-cancel="" onClick={() => setNewSceneOpen(false)}>
            Отмена
          </button>
        </div>
      </FloatingDialog>

      <FloatingDialog
        windowId="settings"
        title="Симуляция"
        open={systemDialogs.settings.open}
        collapsed={systemDialogs.settings.collapsed}
        x={systemDialogs.settings.x}
        y={systemDialogs.settings.y}
        zIndex={systemDialogs.settings.z}
        onClose={() => updateSystemDialogs((current) => ({ ...current, settings: { ...current.settings, open: false } }))}
        onToggleCollapse={() =>
          updateSystemDialogs((current) => ({
            ...current,
            settings: { ...current.settings, collapsed: !current.settings.collapsed },
          }))
        }
        onFocus={() => focusSystemDialog('settings')}
        onMove={(x, y) => updateSystemDialogs((current) => ({ ...current, settings: { ...current.settings, x, y } }))}
      >
        <div className="field">
          <label>Частота</label>
          <NumericInput
            value={params.physicsHz}
            min={30}
            max={1000}
            step={10}
            onChange={(physicsHz) => setParams({ ...params, physicsHz })}
          />
          <span className="unit">Гц</span>
        </div>
        <div className="field">
          <label>Скорость</label>
          <NumericInput
            value={params.timeScale}
            min={0}
            max={4}
            step={0.1}
            onChange={(timeScale) => setParams({ ...params, timeScale })}
          />
          <span className="unit">×</span>
        </div>
        <div className="field">
          <label>Подшаги</label>
          <NumericInput value={params.substeps} min={1} max={16} step={1} onChange={(substeps) => setParams({ ...params, substeps })} />
        </div>
        <div className="field">
          <label>Гравитация</label>
          <NumericInput
            value={params.gravity}
            min={0}
            max={40}
            step={0.01}
            onChange={(gravity) => setParams({ ...params, gravity })}
          />
        </div>
        <div className="field">
          <label>Потоки</label>
          <select
            value={params.workerAuto ? 'auto' : String(params.workerCount)}
            onChange={(event) => {
              const value = event.target.value;
              if (value === 'auto') {
                setParams({ ...params, workerAuto: true });
              } else {
                setParams({ ...params, workerAuto: false, workerCount: Number(value) });
              }
            }}
          >
            <option value="1">1</option>
            <option value="2">2</option>
            <option value="4">4</option>
            <option value="8">8</option>
            <option value="auto">Auto</option>
          </select>
        </div>
        <Checkbox checked={params.ccd} onChange={(ccd) => setParams({ ...params, ccd })}>
          CCD
        </Checkbox>
        <div className="field">
          <label>Автосохранение</label>
          <NumericInput
            value={session?.autosaveIntervalSec ?? 30}
            min={5}
            max={600}
            step={5}
            onChange={(value) => {
              if (sessionRef.current) {
                void sessionRef.current.setAutosaveInterval(value, setSession);
              }
            }}
          />
          <span className="unit">с</span>
        </div>
        <button type="button" onClick={() => void runtimeRef.current?.commands.applyParams(params)}>
          Применить
        </button>
        {sessionError ? <p className="error">{sessionError}</p> : null}
        {hud.error ? <p className="error">{hud.error}</p> : null}
      </FloatingDialog>

      <FloatingDialog
        windowId="profiler"
        title="Профайлер"
        open={systemDialogs.profiler.open}
        collapsed={systemDialogs.profiler.collapsed}
        x={systemDialogs.profiler.x}
        y={systemDialogs.profiler.y}
        zIndex={systemDialogs.profiler.z}
        onClose={() => updateSystemDialogs((current) => ({ ...current, profiler: { ...current.profiler, open: false } }))}
        onToggleCollapse={() =>
          updateSystemDialogs((current) => ({
            ...current,
            profiler: { ...current.profiler, collapsed: !current.profiler.collapsed },
          }))
        }
        onFocus={() => focusSystemDialog('profiler')}
        onMove={(x, y) => updateSystemDialogs((current) => ({ ...current, profiler: { ...current.profiler, x, y } }))}
      >
        <dl className="stats">
          <div>
            <dt>FPS</dt>
            <dd>{hud.fps.toFixed(0)}</dd>
          </div>
          <div>
            <dt>Кадр</dt>
            <dd>{hud.frameMs.toFixed(1)} мс</dd>
          </div>
          <div>
            <dt>Шаг физики</dt>
            <dd>{header ? `${header.stepMs.toFixed(2)} мс` : '—'}</dd>
          </div>
          <div>
            <dt>Скорость</dt>
            <dd>{header ? `${speedPct.toFixed(0)}%` : '—'}</dd>
          </div>
          <div>
            <dt>Частота</dt>
            <dd>{header ? `${header.achievedHz.toFixed(0)} Гц` : '—'}</dd>
          </div>
          <div>
            <dt>Контакты</dt>
            <dd>{header ? header.contactCount : '—'}</dd>
          </div>
          <div>
            <dt>Тела</dt>
            <dd>{header ? header.bodyCount : '—'}</dd>
          </div>
          <div>
            <dt>Состояние</dt>
            <dd>{header?.paused ? 'пауза' : 'работа'}</dd>
          </div>
        </dl>
      </FloatingDialog>

      {jointWindow && liveJoint ? (
        <FloatingDialog
          windowId="joint-props"
          title={jointDialogTitle(liveJoint)}
          open
          collapsed={jointWindow.collapsed}
          x={jointWindow.x}
          y={jointWindow.y}
          zIndex={jointWindow.z}
          onClose={() => setJointWindow(null)}
          onToggleCollapse={() => setJointWindow((current) => (current ? { ...current, collapsed: !current.collapsed } : current))}
          onFocus={() => setJointWindow((current) => (current ? { ...current, z: current.z + 1 } : current))}
          onMove={(x, y) => setJointWindow((current) => (current ? { ...current, x, y } : current))}
        >
          <JointDialogBody
            joint={liveJoint}
            onPatch={(patch) => {
              void runtimeRef.current?.commands.setJointProperties(liveJoint.id, patch);
            }}
          />
        </FloatingDialog>
      ) : null}

      {windows.map((item) => {
        const body = bodyOf(item.bodyId);
        if (!body) {
          return null;
        }
        if (item.kind === 'text' && body.shape !== 1) {
          return null;
        }
        return (
          <FloatingDialog
            key={item.windowId}
            windowId={item.windowId}
            bodyId={item.bodyId}
            title={objectDialogTitle(item.kind)}
            open
            attached={item.attached}
            collapsed={item.collapsed}
            x={item.x}
            y={item.y}
            zIndex={item.z}
            onClose={() => setWindows((current) => current.filter((entry) => entry.windowId !== item.windowId))}
            onToggleCollapse={() =>
              setWindows((current) =>
                current.map((entry) => (entry.windowId === item.windowId ? { ...entry, collapsed: !entry.collapsed } : entry)),
              )
            }
            onFocus={() =>
              setWindows((current) => {
                const z = nextZ();
                return current.map((entry) => (entry.windowId === item.windowId ? { ...entry, z } : entry));
              })
            }
            onMove={(x, y) =>
              setWindows((current) => current.map((entry) => (entry.windowId === item.windowId ? { ...entry, x, y } : entry)))
            }
            onTitleDragStart={() => {
              if (!item.attached) {
                return;
              }
              setWindows((current) =>
                current.map((entry) => (entry.windowId === item.windowId ? { ...entry, attached: false } : entry)),
              );
              setMenu(null);
            }}
          >
            {item.kind === 'appearance' ? (
              <AppearanceDialogBody
                body={body}
                onColor={(color) => applyAppearance(body.id, { color })}
                onBorder={(showBorder) => applyAppearance(body.id, { showBorder })}
              />
            ) : null}
            {item.kind === 'text' ? (
              <TextDialogBody
                body={body}
                onChange={(text) => applyAppearance(body.id, { text })}
              />
            ) : null}
            {item.kind === 'material' ? (
              <MaterialDialogBody
                body={body}
                onMaterial={(patch) => {
                  void runtimeRef.current?.commands.setBodyMaterial(body.id, patch);
                }}
                onAppearance={(color) => applyAppearance(body.id, { color })}
              />
            ) : null}
          </FloatingDialog>
        );
      })}
    </div>
  );
}
