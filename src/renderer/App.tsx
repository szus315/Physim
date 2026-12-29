import { useCallback, useEffect, useRef, useState } from 'react';
import { type JointPatch, type SimulationUiParams } from './commands/SimulationCommands';
import { TOOL_HINTS, type BodyKindUi, type EditorTool } from './editor/types';
import { findBody } from './editor/hitTest';
import { bodyArea, materialMass } from './ui/bodyArea';
import type { SnapshotHeader, StaticBody, StaticJoint } from './protocol';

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
  InfoDialogBody,
  MaterialDialogBody,
  objectDialogTitle,
  TextDialogBody,
  VelocityDialogBody,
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
  bodyIds: number[];
  jointIds: number[];
  sceneEpoch: number;
  attached: boolean;
  collapsed: boolean;
  x: number;
  y: number;
  z: number;
}

interface CaptureBody {
  id: number;
  kind: number;
  shape: number;
  x: number;
  y: number;
  angle: number;
  vx: number;
  vy: number;
  omega: number;
  mass: number;
  density: number;
}

interface CaptureScene {
  bodies: CaptureBody[];
  joints?: Array<{ id: number; bodyA: number; bodyB: number }>;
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
  const [tool, setTool] = useState<EditorTool>('drag');
  const [createKind, setCreateKind] = useState<BodyKindUi>(0);
  const [menu, setMenu] = useState<{ id: string; x: number; y: number } | null>(null);
  const [contextId, setContextId] = useState<number | null>(null);
  const [contextJointId, setContextJointId] = useState<number | null>(null);
  const [jointWindow, setJointWindow] = useState<{
    ids: number[];
    epoch: number;
    x: number;
    y: number;
    z: number;
    collapsed: boolean;
    currentLength?: number;
    stiffnessNm?: number | null;
  } | null>(null);
  const [capture, setCapture] = useState<CaptureScene | null>(null);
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
          runtime.editor.ensureContextTarget(worldX, worldY);
          const bodies = runtime.editor.selectedBodies;
          const joints = runtime.editor.selectedJoints;
          if (bodies.length === 0 && joints.length === 0) {
            closeContext();
            return;
          }
          setContextId(bodies[0] ?? null);
          setContextJointId(joints[0] ?? null);
          setWindows((current) => current.filter((item) => !item.attached));
          setMenu({
            id: bodies.length > 0 && joints.length > 0 ? 'mixed-context' : joints.length > 0 ? 'joint-context' : 'context',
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
    const epoch = runtimeRef.current?.scene.sceneEpoch ?? 0;
    setWindows((current) =>
      current.filter((item) => item.sceneEpoch === epoch && item.bodyIds.every((id) => live.has(id) || item.kind === 'info')),
    );
    if (contextId !== null && hud.header && !live.has(contextId) && hud.header.bodyCount === live.size) {
      closeContext();
    }
    if (contextJointId !== null && !runtimeRef.current?.scene.staticJoints.some((joint) => joint.id === contextJointId)) {
      closeContext();
    }
    if (jointWindow && (jointWindow.epoch !== epoch || jointWindow.ids.some((id) => !runtimeRef.current?.scene.staticJoints.some((joint) => joint.id === id)))) {
      setJointWindow(null);
    }
  }, [closeContext, contextId, contextJointId, hud, jointWindow]);

  const header: SnapshotHeader | null = hud.header;
  const speedPct = header ? header.achievedSpeed * 100 : 0;
  const sessionError = session?.error ?? '';
  const scaleWidth = Math.max(24, Math.min(160, hud.pixelsPerMeter));
  const liveJoint = jointWindow ? runtimeRef.current?.scene.staticJoints.find((joint) => joint.id === jointWindow.ids[0]) : undefined;
  const liveJoints = jointWindow
    ? jointWindow.ids
        .map((id) => runtimeRef.current?.scene.staticJoints.find((joint) => joint.id === id))
        .filter((joint): joint is StaticJoint => Boolean(joint))
    : [];
  const jointCommonOnly = liveJoints.length > 1 && liveJoints.some((joint) => joint.kind !== liveJoints[0].kind);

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
    const editor = runtimeRef.current?.editor;
    const bodyIds = editor && editor.selectedBodies.length > 0 ? [...editor.selectedBodies] : [bodyId];
    const jointIds = editor ? [...editor.selectedJoints] : [];
    const sceneEpoch = runtimeRef.current?.scene.sceneEpoch ?? 0;
    if (kind === 'velocity' || kind === 'info') {
      void window.physim.captureScene().then((value) => setCapture(value as CaptureScene));
    }
    setWindows((current) => {
      const kept = attached ? current.filter((item) => !item.attached) : current;
      const offset = (kept.length % 5) * 18;
      return [
        ...kept,
        {
          windowId,
          kind,
          bodyId,
          bodyIds,
          jointIds,
          sceneEpoch,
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
    bodyIds: number[],
    patch: { color?: { r: number; g: number; b: number }; showBorder?: boolean; text?: string },
  ): void => {
    const ids = bodyIds.filter((id) => id > 0);
    if (ids.length === 1) {
      void runtimeRef.current?.commands.setBodyAppearance(ids[0], patch);
      return;
    }
    void runtimeRef.current?.commands.editorOp({ kind: 'appearance', bodyIds: ids, appearance: patch });
  };

  const selectedBodies = runtimeRef.current?.editor.selectedBodies ?? [];
  const selectedJoints = runtimeRef.current?.editor.selectedJoints ?? [];
  const selectedBodyModels = selectedBodies
    .map((id) => runtimeRef.current?.staticBody(id))
    .filter((body): body is StaticBody => Boolean(body));
  const allBoxes = selectedBodyModels.length > 0 && selectedBodyModels.every((body) => body.shape === 1);
  const flipBlocked = selectedBodies.some((id) =>
    (runtimeRef.current?.scene.staticJoints ?? []).some((joint) => {
      const aSel = joint.bodyA !== 0 && selectedBodies.includes(joint.bodyA);
      const bSel = joint.bodyB !== 0 && selectedBodies.includes(joint.bodyB);
      return (joint.bodyA === id || joint.bodyB === id) && !((aSel || joint.bodyA === 0) && (bSel || joint.bodyB === 0));
    }),
  );
  const convertBlocked = selectedBodyModels.some((body) => body.shape === 2) || selectedBodies.some((id) =>
    (runtimeRef.current?.scene.staticJoints ?? []).some((joint) => joint.bodyA === id || joint.bodyB === id),
  );

  const runEditor = async (op: Parameters<NonNullable<typeof runtimeRef.current>['commands']['editorOp']>[0]): Promise<number[]> => {
    const result = await runtimeRef.current?.commands.editorOp(op);
    runtimeRef.current?.editor.syncMissingSelection();
    return result?.createdIds ?? [];
  };

  const openJointProps = (ids: number[], x: number, y: number): void => {
    const first = runtimeRef.current?.scene.staticJoints.find((joint) => joint.id === ids[0]);
    setJointWindow({
      ids,
      epoch: runtimeRef.current?.scene.sceneEpoch ?? 0,
      x,
      y,
      z: 40,
      collapsed: false,
    });
    if (first && first.kind === 2 && ids.length === 1) {
      void window.physim.getJointProperties(first.id).then((value) => {
        const props = value as { currentLength?: number; stiffnessNm?: number } | null;
        setJointWindow((current) =>
          current
            ? {
                ...current,
                currentLength: props?.currentLength,
                stiffnessNm: props && props.stiffnessNm && props.stiffnessNm > 0 ? props.stiffnessNm : null,
              }
            : current,
        );
      });
    }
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
        <IconButton title="Перетаскивание" active={tool === 'drag'} onClick={() => chooseTool('drag')}>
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
                runtimeRef.current.editor.setShowJoints(next);
              }
            }}
          >
            {showJoints ? 'Скрыть соединения' : 'Показать соединения'}
          </MenuItem>
        </Menu>
      ) : null}

      {menu?.id === 'context' && selectedBodies.length > 0 ? (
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
          <MenuItem icon="×" onSelect={() => void runtimeRef.current?.editor.deleteSelected()} shortcut="Del">
            Удалить
          </MenuItem>
          <MenuItem
            onSelect={() => {
              void runEditor({ kind: 'clone', bodyIds: selectedBodies, dx: 0.35, dy: 0.35 }).then((created) => {
                runtimeRef.current?.editor.setSelection(created, []);
              });
            }}
          >
            Клонировать
          </MenuItem>
          <MenuSeparator />
          <Submenu label="Выделение">
            <MenuItem onSelect={() => runtimeRef.current?.editor.selectAll()}>Выделить всё</MenuItem>
            <MenuItem onSelect={() => runtimeRef.current?.editor.clearSelection()}>Снять выделение</MenuItem>
            <MenuItem onSelect={() => runtimeRef.current?.editor.invertSelection()}>Инвертировать</MenuItem>
          </Submenu>
          <MenuItem icon="◈" attachId="appearance">
            Внешний вид
          </MenuItem>
          {allBoxes ? (
            <MenuItem icon="T" attachId="text">
              Текст
            </MenuItem>
          ) : null}
          <MenuItem icon="▧" attachId="material">
            Материал
          </MenuItem>
          <MenuItem
            onSelect={() => {
              if (!menu) {
                return;
              }
              openObjectWindow('velocity', selectedBodies[0], false, menu.x + 12, menu.y + 12);
            }}
          >
            Скорости
          </MenuItem>
          <MenuItem
            onSelect={() => {
              if (!menu) {
                return;
              }
              openObjectWindow('info', selectedBodies[0], false, menu.x + 12, menu.y + 12);
            }}
          >
            Информация
          </MenuItem>
          <MenuSeparator />
          <Submenu icon="◇" label="Геометрия">
            <MenuItem
              onSelect={() => {
                const kind = selectedBodyModels.every((body) => body.kind === 1) ? 0 : 1;
                void runEditor({ kind: 'bodyKind', bodyIds: selectedBodies, bodyKind: kind });
              }}
            >
              {selectedBodyModels.every((body) => body.kind === 1) ? 'Открепить от фона' : 'Прикрепить к фону'}
            </MenuItem>
            <MenuItem
              disabled={selectedBodies.length < 2}
              onSelect={() => {
                const scene = runtimeRef.current?.scene;
                if (!scene) {
                  return;
                }
                const joints = [];
                for (let i = 0; i < selectedBodies.length - 1; i += 1) {
                  const a = selectedBodies[i];
                  const b = selectedBodies[i + 1];
                  const exists = scene.staticJoints.some(
                    (joint) => joint.kind === 1 && ((joint.bodyA === a && joint.bodyB === b) || (joint.bodyA === b && joint.bodyB === a)),
                  );
                  if (exists) {
                    continue;
                  }
                  const poseA = findBody(scene, a);
                  const poseB = findBody(scene, b);
                  if (!poseA || !poseB) {
                    continue;
                  }
                  joints.push({
                    kind: 'weld' as const,
                    bodyA: a,
                    bodyB: b,
                    anchorAx: (poseA.pose.x + poseB.pose.x) * 0.5,
                    anchorAy: (poseA.pose.y + poseB.pose.y) * 0.5,
                    anchorBx: (poseA.pose.x + poseB.pose.x) * 0.5,
                    anchorBy: (poseA.pose.y + poseB.pose.y) * 0.5,
                  });
                }
                if (joints.length > 0) {
                  void runEditor({ kind: 'createJoints', joints });
                }
              }}
            >
              Склеить вместе
            </MenuItem>
            <MenuItem
              onSelect={() => {
                const scene = runtimeRef.current?.scene;
                if (!scene) {
                  return;
                }
                const joints = [];
                for (const id of selectedBodies) {
                  const found = findBody(scene, id);
                  if (!found) {
                    continue;
                  }
                  const exists = scene.staticJoints.some((joint) => {
                    if (joint.kind !== 0) {
                      return false;
                    }
                    if (joint.bodyA === 0 && joint.bodyB === id) {
                      return Math.hypot(joint.localAnchorB.x, joint.localAnchorB.y) < 0.05;
                    }
                    if (joint.bodyB === 0 && joint.bodyA === id) {
                      return Math.hypot(joint.localAnchorA.x, joint.localAnchorA.y) < 0.05;
                    }
                    return false;
                  });
                  if (exists) {
                    continue;
                  }
                  joints.push({
                    kind: 'revolute' as const,
                    bodyA: 0,
                    bodyB: id,
                    anchorAx: found.pose.x,
                    anchorAy: found.pose.y,
                    anchorBx: found.pose.x,
                    anchorBy: found.pose.y,
                  });
                }
                if (joints.length > 0) {
                  void runEditor({ kind: 'createJoints', joints });
                }
              }}
            >
              Добавить центральный шарнир
            </MenuItem>
            <MenuItem
              disabled={convertBlocked}
              onSelect={() => void runEditor({ kind: 'convert', bodyIds: selectedBodies, shape: 0 })}
            >
              Преобразовать в круг
            </MenuItem>
            <MenuItem
              disabled={convertBlocked}
              onSelect={() => void runEditor({ kind: 'convert', bodyIds: selectedBodies, shape: 1 })}
            >
              Преобразовать в прямоугольник
            </MenuItem>
            <MenuItem disabled={flipBlocked} onSelect={() => void runEditor({ kind: 'flip', bodyIds: selectedBodies, horizontal: true })}>
              Отразить по горизонтали
            </MenuItem>
            <MenuItem disabled={flipBlocked} onSelect={() => void runEditor({ kind: 'flip', bodyIds: selectedBodies, horizontal: false })}>
              Отразить по вертикали
            </MenuItem>
            {flipBlocked ? <MenuItem disabled>Отражение недоступно: есть связь с невыбранным телом</MenuItem> : null}
            {convertBlocked ? <MenuItem disabled>Преобразование недоступно для многоугольника или связанного тела</MenuItem> : null}
          </Submenu>
        </Menu>
      ) : null}

      {menu?.id === 'joint-context' && selectedJoints.length > 0 ? (
        <Menu x={menu.x} y={menu.y} onClose={closeContext}>
          <MenuItem icon="×" onSelect={() => void runtimeRef.current?.editor.deleteSelected()} shortcut="Del">
            Удалить
          </MenuItem>
          <Submenu label="Выделение">
            <MenuItem onSelect={() => runtimeRef.current?.editor.selectAll()}>Выделить всё</MenuItem>
            <MenuItem onSelect={() => runtimeRef.current?.editor.clearSelection()}>Снять выделение</MenuItem>
            <MenuItem onSelect={() => runtimeRef.current?.editor.invertSelection()}>Инвертировать</MenuItem>
          </Submenu>
          <MenuItem
            onSelect={() => {
              openJointProps(selectedJoints, Math.max(12, menu.x + 12), Math.max(12, menu.y + 12));
            }}
          >
            Свойства
          </MenuItem>
          <MenuItem
            onSelect={() => {
              openJointProps(selectedJoints, Math.max(12, menu.x + 12), Math.max(12, menu.y + 12));
            }}
          >
            Внешний вид
          </MenuItem>
          <MenuItem
            onSelect={() => {
              openObjectWindow('info', 0, false, menu.x + 12, menu.y + 12);
            }}
          >
            Информация
          </MenuItem>
        </Menu>
      ) : null}

      {menu?.id === 'mixed-context' && (selectedBodies.length > 0 || selectedJoints.length > 0) ? (
        <Menu x={menu.x} y={menu.y} onClose={closeContext}>
          <MenuItem icon="×" onSelect={() => void runtimeRef.current?.editor.deleteSelected()} shortcut="Del">
            Удалить
          </MenuItem>
          <Submenu label="Выделение">
            <MenuItem onSelect={() => runtimeRef.current?.editor.selectAll()}>Выделить всё</MenuItem>
            <MenuItem onSelect={() => runtimeRef.current?.editor.clearSelection()}>Снять выделение</MenuItem>
            <MenuItem onSelect={() => runtimeRef.current?.editor.invertSelection()}>Инвертировать</MenuItem>
          </Submenu>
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
          title={liveJoints.length > 1 ? 'Соединения' : jointDialogTitle(liveJoint)}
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
            currentLength={jointWindow.currentLength}
            stiffnessNm={jointWindow.stiffnessNm}
            commonOnly={jointCommonOnly}
            groupCount={liveJoints.length}
            onPatch={(patch: JointPatch) => {
              if (liveJoints.length === 1) {
                void runtimeRef.current?.commands.setJointProperties(liveJoint.id, patch);
              } else {
                const ids = jointCommonOnly
                  ? liveJoints.map((joint) => joint.id)
                  : liveJoints.filter((joint) => joint.kind === liveJoint.kind).map((joint) => joint.id);
                void runtimeRef.current?.commands.editorOp({ kind: 'joints', jointPatchIds: ids, jointPatch: patch });
              }
              if (liveJoint.kind === 2 && liveJoints.length === 1) {
                void window.physim.getJointProperties(liveJoint.id).then((value) => {
                  const props = value as { currentLength?: number; stiffnessNm?: number } | null;
                  setJointWindow((current) =>
                    current
                      ? {
                          ...current,
                          currentLength: props?.currentLength,
                          stiffnessNm: props && props.stiffnessNm && props.stiffnessNm > 0 ? props.stiffnessNm : null,
                        }
                      : current,
                  );
                });
              }
            }}
          />
        </FloatingDialog>
      ) : null}

      {windows.map((item) => {
        const bodies = item.bodyIds.map((id) => bodyOf(id)).filter((body): body is StaticBody => Boolean(body));
        const body = bodies[0] ?? bodyOf(item.bodyId);
        if (item.kind !== 'info' && !body) {
          return null;
        }
        if (item.kind === 'text' && (!body || bodies.some((entry) => entry.shape !== 1))) {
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
            {item.kind === 'appearance' && body ? (
              <AppearanceDialogBody
                body={body}
                mixedColor={bodies.some((entry) => entry.color !== body.color)}
                mixedBorder={bodies.some((entry) => entry.showBorder !== body.showBorder)}
                onColor={(color) => applyAppearance(item.bodyIds, { color })}
                onBorder={(showBorder) => applyAppearance(item.bodyIds, { showBorder })}
              />
            ) : null}
            {item.kind === 'text' && body ? (
              <TextDialogBody
                body={body}
                onChange={(text) => applyAppearance(item.bodyIds.filter((id) => bodyOf(id)?.shape === 1), { text })}
              />
            ) : null}
            {item.kind === 'material' && body ? (
              <MaterialDialogBody
                body={body}
                group={bodies.length > 1}
                mixedDensity={bodies.some((entry) => Math.abs(entry.density - body.density) > 1e-5)}
                mixedFriction={bodies.some((entry) => Math.abs(entry.friction - body.friction) > 1e-5)}
                mixedRestitution={bodies.some((entry) => Math.abs(entry.restitution - body.restitution) > 1e-5)}
                onMaterial={(patch) => {
                  if (item.bodyIds.length === 1) {
                    void runtimeRef.current?.commands.setBodyMaterial(body.id, patch);
                    return;
                  }
                  void runtimeRef.current?.commands.editorOp({ kind: 'material', bodyIds: item.bodyIds, material: patch });
                }}
                onAppearance={(color) => applyAppearance(item.bodyIds, { color })}
              />
            ) : null}
            {item.kind === 'velocity' ? (
              <VelocityDialogBody
                vx={capture?.bodies.find((entry) => entry.id === item.bodyIds[0])?.vx ?? 0}
                vy={capture?.bodies.find((entry) => entry.id === item.bodyIds[0])?.vy ?? 0}
                omega={capture?.bodies.find((entry) => entry.id === item.bodyIds[0])?.omega ?? 0}
                mixedVx={Boolean(capture && item.bodyIds.some((id) => Math.abs((capture.bodies.find((entry) => entry.id === id)?.vx ?? 0) - (capture.bodies.find((entry) => entry.id === item.bodyIds[0])?.vx ?? 0)) > 1e-4))}
                mixedVy={Boolean(capture && item.bodyIds.some((id) => Math.abs((capture.bodies.find((entry) => entry.id === id)?.vy ?? 0) - (capture.bodies.find((entry) => entry.id === item.bodyIds[0])?.vy ?? 0)) > 1e-4))}
                mixedOmega={Boolean(capture && item.bodyIds.some((id) => Math.abs((capture.bodies.find((entry) => entry.id === id)?.omega ?? 0) - (capture.bodies.find((entry) => entry.id === item.bodyIds[0])?.omega ?? 0)) > 1e-4))}
                onPatch={(patch) => {
                  void runtimeRef.current?.commands
                    .editorOp({
                      kind: 'velocity',
                      velocities: item.bodyIds.map((id) => ({ id, ...patch })),
                    })
                    .then(() => window.physim.captureScene().then((value) => setCapture(value as CaptureScene)));
                }}
                onStop={() => {
                  void runtimeRef.current?.commands
                    .editorOp({
                      kind: 'velocity',
                      velocities: item.bodyIds.map((id) => ({ id, vx: 0, vy: 0, omega: 0 })),
                    })
                    .then(() => window.physim.captureScene().then((value) => setCapture(value as CaptureScene)));
                }}
              />
            ) : null}
            {item.kind === 'info' ? (
              <InfoDialogBody
                lines={(() => {
                  const joints = runtimeRef.current?.scene.staticJoints ?? [];
                  if (item.bodyIds.filter((id) => id > 0).length <= 1 && item.jointIds.length <= 1 && body) {
                    const captured = capture?.bodies.find((entry) => entry.id === body.id);
                    const pose = runtimeRef.current ? findBody(runtimeRef.current.scene, body.id) : null;
                    const jointCount = joints.filter((joint) => joint.bodyA === body.id || joint.bodyB === body.id).length;
                    return [
                      { label: 'Тип', value: body.kind === 1 ? 'static' : 'dynamic' },
                      { label: 'Форма', value: body.shape === 0 ? 'круг' : body.shape === 1 ? 'прямоугольник' : 'многоугольник' },
                      { label: 'Площадь', value: `${bodyArea(body).toFixed(3)} м²` },
                      { label: 'Масса', value: `${materialMass(body).toFixed(3)} кг` },
                      { label: 'X', value: `${(pose?.pose.x ?? captured?.x ?? 0).toFixed(3)} м` },
                      { label: 'Y', value: `${(pose?.pose.y ?? captured?.y ?? 0).toFixed(3)} м` },
                      { label: 'Угол', value: `${(((pose?.pose.angle ?? captured?.angle ?? 0) * 180) / Math.PI).toFixed(1)}°` },
                      { label: 'Vx', value: `${(captured?.vx ?? 0).toFixed(3)} м/с` },
                      { label: 'Vy', value: `${(captured?.vy ?? 0).toFixed(3)} м/с` },
                      { label: 'ω', value: `${(captured?.omega ?? 0).toFixed(3)} рад/с` },
                      { label: 'Соединения', value: String(jointCount) },
                    ];
                  }
                  if (item.jointIds.length > 0 && item.bodyIds.filter((id) => id > 0).length === 0) {
                    const joint = runtimeRef.current?.scene.staticJoints.find((entry) => entry.id === item.jointIds[0]);
                    if (!joint) {
                      return [{ label: 'Соединения', value: String(item.jointIds.length) }];
                    }
                    return [
                      { label: 'Тип', value: String(joint.kind) },
                      { label: 'Id', value: String(joint.id) },
                      { label: 'Тело A', value: joint.bodyA === 0 ? 'мир' : String(joint.bodyA) },
                      { label: 'Тело B', value: joint.bodyB === 0 ? 'мир' : String(joint.bodyB) },
                      { label: 'Группа', value: String(item.jointIds.length) },
                    ];
                  }
                  const mass = bodies.reduce((sum, entry) => sum + materialMass(entry), 0);
                  const area = bodies.reduce((sum, entry) => sum + bodyArea(entry), 0);
                  return [
                    { label: 'Тела', value: String(bodies.length) },
                    { label: 'Соединения', value: String(item.jointIds.length) },
                    { label: 'Площадь', value: `${area.toFixed(3)} м²` },
                    { label: 'Масса', value: `${mass.toFixed(3)} кг` },
                  ];
                })()}
              />
            ) : null}
          </FloatingDialog>
        );
      })}
    </div>
  );
}
