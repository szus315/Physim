import { useEffect, useRef, useState } from 'react';
import { type SimulationUiParams } from './commands/SimulationCommands';
import { pickBody } from './editor/hitTest';
import { TOOL_HINTS, type BodyKindUi, type EditorTool } from './editor/types';
import type { SnapshotHeader } from './protocol';
import { SandboxRuntime, type SandboxHudState } from './runtime/SandboxRuntime';
import { SessionController, type SessionView } from './session/SessionController';
import { FloatingDialog } from './ui/FloatingDialog';
import { Icons } from './ui/icons';

const defaultParams: SimulationUiParams = {
  physicsHz: 320,
  timeScale: 1,
  substeps: 4,
  gravity: 9.81,
  ccd: true,
  workerAuto: true,
  workerCount: 8,
};

interface DialogState {
  open: boolean;
  collapsed: boolean;
  x: number;
  y: number;
  z: number;
}

const defaultDialogs: Record<string, DialogState> = {
  settings: { open: false, collapsed: false, x: 0, y: 88, z: 10 },
  profiler: { open: false, collapsed: false, x: 0, y: 128, z: 11 },
  properties: { open: false, collapsed: false, x: 0, y: 168, z: 12 },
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

function shapeLabel(shape: number): string {
  if (shape === 1) {
    return 'Прямоугольник';
  }
  if (shape === 2) {
    return 'Полигон';
  }
  return 'Круг';
}

export function App() {
  const hostRef = useRef<HTMLElement | null>(null);
  const runtimeRef = useRef<SandboxRuntime | null>(null);
  const sessionRef = useRef<SessionController | null>(null);
  const persistTimer = useRef<number | null>(null);
  const [params, setParams] = useState<SimulationUiParams>(defaultParams);
  const [paused, setPaused] = useState(false);
  const [session, setSession] = useState<SessionView | null>(null);
  const [tool, setTool] = useState<EditorTool>('select');
  const [createKind, setCreateKind] = useState<BodyKindUi>(0);
  const [menu, setMenu] = useState<{ id: string; x: number; y: number } | null>(null);
  const [contextId, setContextId] = useState<number | null>(null);
  const [dialogs, setDialogs] = useState(defaultDialogs);
  const [hud, setHud] = useState<SandboxHudState>({
    fps: 0,
    frameMs: 0,
    header: null,
    error: '',
    paused: false,
    selected: null,
    pixelsPerMeter: 42,
  });

  const persistDialogs = (next: Record<string, DialogState>): void => {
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

  const updateDialogs = (updater: (current: Record<string, DialogState>) => Record<string, DialogState>): void => {
    setDialogs((current) => {
      const next = updater(current);
      persistDialogs(next);
      return next;
    });
  };

  const applySession = (view: SessionView): void => {
    setSession(view);
    setPaused(view.paused);
    setParams(paramsFromSession(view));
    runtimeRef.current?.applyCamera(view.camera);
    runtimeRef.current?.setPaused(view.paused);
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

    const hideMenus = (): void => setMenu(null);

    void runtime
      .start(host, setHud, {
        onNewScene: () => {
          void sessionController.newScene(applySession);
        },
        onOpenScene: () => {
          void sessionController.openScene(applySession);
        },
        onSaveScene: () => {
          void sessionController.save(applySession, false);
        },
        onSaveSceneAs: () => {
          void sessionController.save(applySession, true);
        },
        onContextMenu: (clientX, clientY, worldX, worldY) => {
          if (clientX < 0) {
            hideMenus();
            return;
          }
          const id = pickBody(runtime.scene, worldX, worldY);
          if (id === null) {
            hideMenus();
            return;
          }
          runtime.editor.select(id);
          setContextId(id);
          setMenu({
            id: 'context',
            x: Math.max(3, Math.min(clientX, window.innerWidth - 180)),
            y: Math.max(3, Math.min(clientY, window.innerHeight - 160)),
          });
        },
      })
      .then(async () => {
        await sessionController.start(applySession);
        const stored = await window.physim.getUiSettings();
        setDialogs((current) => {
          const next = { ...current };
          for (const [id, value] of Object.entries(stored.dialogs)) {
            if (next[id]) {
              next[id] = { ...next[id], ...value };
            }
          }
          if (next.settings.x === 0) {
            next.settings.x = Math.max(12, window.innerWidth - 280);
          }
          if (next.profiler.x === 0) {
            next.profiler.x = Math.max(12, window.innerWidth - 280);
          }
          if (next.properties.x === 0) {
            next.properties.x = Math.max(12, window.innerWidth - 280);
          }
          return next;
        });
      });

    const onPointerDown = (event: PointerEvent): void => {
      const target = event.target as HTMLElement | null;
      if (!target?.closest('.float-panel') && !target?.closest('.menu')) {
        hideMenus();
      }
    };
    window.addEventListener('pointerdown', onPointerDown);

    return () => {
      window.removeEventListener('pointerdown', onPointerDown);
      sessionController.stop();
      runtime.stop();
      runtimeRef.current = null;
      sessionRef.current = null;
    };
  }, []);

  const header: SnapshotHeader | null = hud.header;
  const speedPct = header ? header.achievedSpeed * 100 : 0;
  const sessionError = session?.error ?? '';
  const scaleWidth = Math.max(24, Math.min(160, hud.pixelsPerMeter));

  const chooseTool = (next: EditorTool): void => {
    setTool(next);
    runtimeRef.current?.setTool(next);
    setMenu(null);
  };

  const openDialog = (id: string): void => {
    updateDialogs((current) => {
      const maxZ = Math.max(...Object.values(current).map((dialog) => dialog.z), 10);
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

  const focusDialog = (id: string): void => {
    setDialogs((current) => {
      const maxZ = Math.max(...Object.values(current).map((dialog) => dialog.z), 10);
      if (current[id].z === maxZ) {
        return current;
      }
      return { ...current, [id]: { ...current[id], z: maxZ + 1 } };
    });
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
        <button className="icon" type="button" title="Настройки симуляции" onClick={() => openDialog('settings')}>
          {Icons.settings}
        </button>
        <button className="icon" type="button" title="Профайлер" onClick={() => openDialog('profiler')}>
          {Icons.info}
        </button>
      </div>

      <div id="files" className="float-panel">
        <button className="icon" type="button" title="Новая сцена · Ctrl+N" onClick={() => sessionRef.current && void sessionRef.current.newScene(applySession)}>
          {Icons.file}
        </button>
        <button className="icon" type="button" title="Открыть · Ctrl+O" onClick={() => sessionRef.current && void sessionRef.current.openScene(applySession)}>
          {Icons.folder}
        </button>
        <button className="icon" type="button" title="Сохранить · Ctrl+S" onClick={() => sessionRef.current && void sessionRef.current.save(applySession, false)}>
          {Icons.save}
        </button>
      </div>

      <div id="tools" className="float-panel">
        <button className={`icon${tool === 'select' ? ' active' : ''}`} type="button" title="Выделение" onClick={() => chooseTool('select')}>
          {Icons.select}
        </button>
        <button className={`icon${tool === 'drag' ? ' active' : ''}`} type="button" title="Физическое перетаскивание" onClick={() => chooseTool('drag')}>
          {Icons.drag}
        </button>
        <button className={`icon${tool === 'move' ? ' active' : ''}`} type="button" title="Перемещение" onClick={() => chooseTool('move')}>
          {Icons.move}
        </button>
        <button className={`icon${tool === 'rotate' ? ' active' : ''}`} type="button" title="Вращение" onClick={() => chooseTool('rotate')}>
          {Icons.rotate}
        </button>
        <div className="rule" />
        <button className={`icon${tool === 'box' ? ' active' : ''}`} type="button" title="Прямоугольник" onClick={() => chooseTool('box')}>
          {Icons.box}
        </button>
        <button className={`icon${tool === 'circle' ? ' active' : ''}`} type="button" title="Круг" onClick={() => chooseTool('circle')}>
          {Icons.circle}
        </button>
        <div className="rule" />
        <button
          className={`icon${tool === 'delete' ? ' active' : ''}`}
          type="button"
          title="Удалить"
          onClick={() => {
            chooseTool('delete');
            void runtimeRef.current?.editor.deleteSelected();
          }}
        >
          {Icons.trash}
        </button>
        <button className="icon" type="button" title="Вписать сцену" onClick={() => runtimeRef.current?.fitScene()}>
          {Icons.fit}
        </button>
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
        <button className="icon" type="button" title="Вписать сцену" onClick={() => runtimeRef.current?.fitScene()}>
          {Icons.fit}
        </button>
        <div className="sep" />
        <button
          className="icon play"
          type="button"
          title="Пуск / пауза · Space"
          onClick={() => {
            const next = !paused;
            setPaused(next);
            runtimeRef.current?.setPaused(next);
          }}
        >
          {paused ? Icons.play : Icons.pause}
        </button>
        <button className="icon" type="button" title="Один шаг" onClick={() => void runtimeRef.current?.commands.stepOnce()}>
          {Icons.step}
        </button>
      </div>

      <div id="status">
        <span>
          {Math.round((hud.pixelsPerMeter / 42) * 100)}% · 1 м
        </span>
        <div id="scale" style={{ width: scaleWidth }} />
      </div>
      <div className="toolhint">{TOOL_HINTS[tool]}</div>

      {menu?.id === 'file' ? (
        <div className="float-panel menu" style={{ left: menu.x, top: menu.y }}>
          <button type="button" onClick={() => sessionRef.current && void sessionRef.current.newScene(applySession).then(() => setMenu(null))}>
            Новая сцена <span>Ctrl+N</span>
          </button>
          <button type="button" onClick={() => sessionRef.current && void sessionRef.current.openScene(applySession).then(() => setMenu(null))}>
            Открыть <span>Ctrl+O</span>
          </button>
          <button type="button" onClick={() => sessionRef.current && void sessionRef.current.save(applySession, false).then(() => setMenu(null))}>
            Сохранить <span>Ctrl+S</span>
          </button>
          <button type="button" onClick={() => sessionRef.current && void sessionRef.current.save(applySession, true).then(() => setMenu(null))}>
            Сохранить как…
          </button>
          <hr />
          <button
            type="button"
            onClick={() =>
              sessionRef.current &&
              void sessionRef.current.openDemo((view) => {
                applySession(view);
                runtimeRef.current?.requestFit();
              }).then(() => setMenu(null))
            }
          >
            Демонстрационная сцена
          </button>
          <button type="button" onClick={() => void runtimeRef.current?.commands.resetScene().then(() => setMenu(null))}>
            Сбросить сцену <span>R</span>
          </button>
        </div>
      ) : null}

      {menu?.id === 'edit' ? (
        <div className="float-panel menu" style={{ left: menu.x, top: menu.y }}>
          <button
            type="button"
            onClick={() => {
              void runtimeRef.current?.editor.deleteSelected();
              setMenu(null);
            }}
          >
            Удалить <span>Del</span>
          </button>
        </div>
      ) : null}

      {menu?.id === 'view' ? (
        <div className="float-panel menu" style={{ left: menu.x, top: menu.y }}>
          <button
            type="button"
            onClick={() => {
              runtimeRef.current?.fitScene();
              setMenu(null);
            }}
          >
            Вписать сцену
          </button>
          <button type="button" onClick={() => openDialog('settings')}>
            Симуляция
          </button>
          <button type="button" onClick={() => openDialog('profiler')}>
            Профайлер
          </button>
        </div>
      ) : null}

      {menu?.id === 'context' && contextId !== null ? (
        <div className="float-panel menu" style={{ left: menu.x, top: menu.y }}>
          <button
            type="button"
            onClick={() => {
              runtimeRef.current?.editor.select(contextId);
              chooseTool('select');
            }}
          >
            Выделить
          </button>
          <button
            type="button"
            onClick={() => {
              void runtimeRef.current?.commands.destroyBody(contextId).then(() => {
                if (runtimeRef.current?.editor.selectedId === contextId) {
                  runtimeRef.current.editor.select(null);
                }
              });
              setMenu(null);
            }}
          >
            Удалить <span>Del</span>
          </button>
          <button
            type="button"
            onClick={() => {
              const body = runtimeRef.current?.staticBody(contextId);
              if (body) {
                void runtimeRef.current?.commands.setBodyKind(contextId, body.kind === 1 ? 0 : 1);
              }
              setMenu(null);
            }}
          >
            Сделать {runtimeRef.current?.staticBody(contextId)?.kind === 1 ? 'Dynamic' : 'Static'}
          </button>
          <hr />
          <button
            type="button"
            onClick={() => {
              runtimeRef.current?.editor.select(contextId);
              openDialog('properties');
            }}
          >
            Свойства
          </button>
        </div>
      ) : null}

      <FloatingDialog
        id="settings"
        title="Симуляция"
        open={dialogs.settings.open}
        collapsed={dialogs.settings.collapsed}
        x={dialogs.settings.x}
        y={dialogs.settings.y}
        zIndex={dialogs.settings.z}
        onClose={() => updateDialogs((current) => ({ ...current, settings: { ...current.settings, open: false } }))}
        onToggleCollapse={() =>
          updateDialogs((current) => ({ ...current, settings: { ...current.settings, collapsed: !current.settings.collapsed } }))
        }
        onFocus={() => focusDialog('settings')}
        onMove={(x, y) => updateDialogs((current) => ({ ...current, settings: { ...current.settings, x, y } }))}
      >
        <div className="field">
          <label>Частота</label>
          <input
            type="number"
            min={30}
            max={1000}
            step={10}
            value={params.physicsHz}
            onChange={(event) => setParams({ ...params, physicsHz: Number(event.target.value) })}
          />
          <span className="unit">Гц</span>
        </div>
        <div className="field">
          <label>Скорость</label>
          <input
            type="number"
            min={0}
            max={4}
            step={0.1}
            value={params.timeScale}
            onChange={(event) => setParams({ ...params, timeScale: Number(event.target.value) })}
          />
          <span className="unit">×</span>
        </div>
        <div className="field">
          <label>Подшаги</label>
          <input
            type="number"
            min={1}
            max={16}
            value={params.substeps}
            onChange={(event) => setParams({ ...params, substeps: Number(event.target.value) })}
          />
        </div>
        <div className="field">
          <label>Гравитация</label>
          <input
            type="number"
            min={0}
            max={40}
            step={0.01}
            value={params.gravity}
            onChange={(event) => setParams({ ...params, gravity: Number(event.target.value) })}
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
        <label className="check">
          <input type="checkbox" checked={params.ccd} onChange={(event) => setParams({ ...params, ccd: event.target.checked })} />
          CCD
        </label>
        <div className="field">
          <label>Автосохранение</label>
          <input
            type="number"
            min={5}
            max={600}
            step={5}
            value={session?.autosaveIntervalSec ?? 30}
            onChange={(event) => {
              const value = Number(event.target.value);
              if (sessionRef.current && Number.isFinite(value)) {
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
        id="profiler"
        title="Профайлер"
        open={dialogs.profiler.open}
        collapsed={dialogs.profiler.collapsed}
        x={dialogs.profiler.x}
        y={dialogs.profiler.y}
        zIndex={dialogs.profiler.z}
        onClose={() => updateDialogs((current) => ({ ...current, profiler: { ...current.profiler, open: false } }))}
        onToggleCollapse={() =>
          updateDialogs((current) => ({ ...current, profiler: { ...current.profiler, collapsed: !current.profiler.collapsed } }))
        }
        onFocus={() => focusDialog('profiler')}
        onMove={(x, y) => updateDialogs((current) => ({ ...current, profiler: { ...current.profiler, x, y } }))}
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

      <FloatingDialog
        id="properties"
        title="Свойства"
        open={dialogs.properties.open}
        collapsed={dialogs.properties.collapsed}
        x={dialogs.properties.x}
        y={dialogs.properties.y}
        zIndex={dialogs.properties.z}
        onClose={() => updateDialogs((current) => ({ ...current, properties: { ...current.properties, open: false } }))}
        onToggleCollapse={() =>
          updateDialogs((current) => ({
            ...current,
            properties: { ...current.properties, collapsed: !current.properties.collapsed },
          }))
        }
        onFocus={() => focusDialog('properties')}
        onMove={(x, y) => updateDialogs((current) => ({ ...current, properties: { ...current.properties, x, y } }))}
      >
        {hud.selected ? (
          <dl className="stats">
            <div>
              <dt>Форма</dt>
              <dd>{shapeLabel(hud.selected.shape)}</dd>
            </div>
            <div>
              <dt>Тип</dt>
              <dd>{hud.selected.kind === 1 ? 'Static' : 'Dynamic'}</dd>
            </div>
            <div>
              <dt>X</dt>
              <dd>{hud.selected.x.toFixed(2)} м</dd>
            </div>
            <div>
              <dt>Y</dt>
              <dd>{hud.selected.y.toFixed(2)} м</dd>
            </div>
            <div>
              <dt>Угол</dt>
              <dd>{((hud.selected.angle * 180) / Math.PI).toFixed(1)}°</dd>
            </div>
            {hud.selected.shape === 0 ? (
              <div>
                <dt>Радиус</dt>
                <dd>{hud.selected.radius.toFixed(2)} м</dd>
              </div>
            ) : (
              <div>
                <dt>Размер</dt>
                <dd>
                  {(hud.selected.halfWidth * 2).toFixed(2)} × {(hud.selected.halfHeight * 2).toFixed(2)} м
                </dd>
              </div>
            )}
          </dl>
        ) : (
          <p className="hint">Объект не выделен.</p>
        )}
      </FloatingDialog>
    </div>
  );
}
