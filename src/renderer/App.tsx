import { useEffect, useRef, useState } from 'react';
import { type SimulationUiParams } from './commands/SimulationCommands';
import type { SnapshotHeader } from './protocol';
import { SandboxRuntime, type SandboxHudState } from './runtime/SandboxRuntime';
import { SessionController, type SessionView } from './session/SessionController';

const defaultParams: SimulationUiParams = {
  physicsHz: 320,
  timeScale: 1,
  substeps: 4,
  gravity: 9.81,
  ccd: true,
  workerAuto: true,
  workerCount: 8,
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

export function App() {
  const hostRef = useRef<HTMLElement | null>(null);
  const runtimeRef = useRef<SandboxRuntime | null>(null);
  const sessionRef = useRef<SessionController | null>(null);
  const [params, setParams] = useState<SimulationUiParams>(defaultParams);
  const [paused, setPaused] = useState(false);
  const [session, setSession] = useState<SessionView | null>(null);
  const [hud, setHud] = useState<SandboxHudState>({
    fps: 0,
    frameMs: 0,
    header: null,
    error: '',
    paused: false,
  });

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

    const applySession = (view: SessionView): void => {
      setSession(view);
      setPaused(view.paused);
      setParams(paramsFromSession(view));
      runtime.applyCamera(view.camera);
      if (view.paused) {
        runtime.setPaused(true);
      }
    };

    void runtime.start(
      host,
      (state) => {
        setHud(state);
        setPaused(state.paused);
      },
      {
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
      },
    ).then(() => sessionController.start(applySession));

    return () => {
      sessionController.stop();
      runtime.stop();
      runtimeRef.current = null;
      sessionRef.current = null;
    };
  }, []);

  const header: SnapshotHeader | null = hud.header;
  const speedPct = header ? header.achievedSpeed * 100 : 0;
  const sessionError = session?.error ?? '';

  return (
    <div className="shell">
      <aside className="panel">
        <h1>Physics Sandbox</h1>
        <p className="subtitle">
          {session?.sceneName ?? 'Сцена'} · {header ? `${header.bodyCount} тел` : 'загрузка'}
        </p>

        <section>
          <h2>Сцена</h2>
          <div className="row wrap">
            <button type="button" onClick={() => sessionRef.current && void sessionRef.current.newScene((view) => {
              setSession(view);
              setPaused(view.paused);
              setParams(paramsFromSession(view));
              runtimeRef.current?.applyCamera(view.camera);
              runtimeRef.current?.setPaused(true);
            })}>
              Новая
            </button>
            <button type="button" onClick={() => sessionRef.current && void sessionRef.current.openScene((view) => {
              setSession(view);
              setPaused(view.paused);
              setParams(paramsFromSession(view));
              runtimeRef.current?.applyCamera(view.camera);
              runtimeRef.current?.setPaused(view.paused);
            })}>
              Открыть
            </button>
            <button type="button" onClick={() => sessionRef.current && void sessionRef.current.save((view) => {
              setSession(view);
            }, false)}>
              Сохранить
            </button>
            <button type="button" onClick={() => sessionRef.current && void sessionRef.current.save((view) => {
              setSession(view);
            }, true)}>
              Сохранить как
            </button>
            <button type="button" onClick={() => sessionRef.current && void sessionRef.current.openDemo((view) => {
              setSession(view);
              setPaused(false);
              setParams(paramsFromSession(view));
              runtimeRef.current?.applyCamera(view.camera);
              runtimeRef.current?.requestFit();
            })}>
              Демо
            </button>
          </div>
          {session?.recentScenes.length ? (
            <label>
              Недавние сцены
              <select
                defaultValue=""
                onChange={(event) => {
                  const filePath = event.target.value;
                  if (!filePath || !sessionRef.current) {
                    return;
                  }
                  void sessionRef.current.openScene((view) => {
                    setSession(view);
                    setPaused(view.paused);
                    setParams(paramsFromSession(view));
                    runtimeRef.current?.applyCamera(view.camera);
                    runtimeRef.current?.setPaused(view.paused);
                  }, filePath);
                  event.target.value = '';
                }}
              >
                <option value="">Выберите файл</option>
                {session.recentScenes.map((item) => (
                  <option key={item} value={item}>
                    {item}
                  </option>
                ))}
              </select>
            </label>
          ) : null}
          <label>
            Автосохранение, с
            <input
              type="number"
              min={5}
              max={600}
              step={5}
              value={session?.autosaveIntervalSec ?? 30}
              onChange={(event) => {
                const value = Number(event.target.value);
                if (!sessionRef.current || !Number.isFinite(value)) {
                  return;
                }
                void sessionRef.current.setAutosaveInterval(value, setSession);
              }}
            />
          </label>
          {session?.lastManualSavePath ? <p className="subtitle">Ручное сохранение: {session.lastManualSavePath}</p> : null}
        </section>

        <section>
          <h2>Симуляция</h2>
          <div className="row">
            <button
              type="button"
              onClick={() => {
                const next = !paused;
                setPaused(next);
                runtimeRef.current?.setPaused(next);
              }}
            >
              {paused ? 'Продолжить' : 'Пауза'}
            </button>
            <button type="button" onClick={() => void runtimeRef.current?.commands.stepOnce()}>
              Шаг
            </button>
            <button type="button" onClick={() => void runtimeRef.current?.commands.resetScene()}>
              Сброс
            </button>
          </div>
        </section>

        <section>
          <h2>Параметры</h2>
          <label>
            Частота физики, Гц
            <input
              type="number"
              min={30}
              max={1000}
              step={10}
              value={params.physicsHz}
              onChange={(event) => setParams({ ...params, physicsHz: Number(event.target.value) })}
            />
          </label>
          <label>
            Time scale
            <input
              type="number"
              min={0}
              max={4}
              step={0.1}
              value={params.timeScale}
              onChange={(event) => setParams({ ...params, timeScale: Number(event.target.value) })}
            />
          </label>
          <label>
            Подшаги решателя
            <input
              type="number"
              min={1}
              max={16}
              step={1}
              value={params.substeps}
              onChange={(event) => setParams({ ...params, substeps: Number(event.target.value) })}
            />
          </label>
          <label>
            Рабочие потоки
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
          </label>
          <button
            type="button"
            className="apply"
            onClick={() => {
              void runtimeRef.current?.commands.applyParams(params);
            }}
          >
            Применить параметры
          </button>
        </section>

        <section>
          <h2>Профайлер</h2>
          <dl className="stats">
            <div>
              <dt>FPS отрисовки</dt>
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
              <dt>Факт. скорость</dt>
              <dd>{header ? `${speedPct.toFixed(0)}%` : '—'}</dd>
            </div>
            <div>
              <dt>Факт. частота</dt>
              <dd>{header ? `${header.achievedHz.toFixed(0)} Гц` : '—'}</dd>
            </div>
            <div>
              <dt>Отставание</dt>
              <dd>{header ? `${header.lagMs.toFixed(1)} мс` : '—'}</dd>
            </div>
            <div>
              <dt>Пропущено всего</dt>
              <dd>{header ? header.droppedSteps : '—'}</dd>
            </div>
            <div>
              <dt>Пропущено за интервал</dt>
              <dd>{header ? header.droppedStepsInterval : '—'}</dd>
            </div>
            <div>
              <dt>Backlog шагов</dt>
              <dd>{header ? header.backlogSteps : '—'}</dd>
            </div>
            <div>
              <dt>Контакты</dt>
              <dd>{header ? header.contactCount : '—'}</dd>
            </div>
            <div>
              <dt>Активные тела</dt>
              <dd>{header ? header.awakeCount : '—'}</dd>
            </div>
            <div>
              <dt>Потоки Box2D</dt>
              <dd>{header ? header.workerCount : '—'}</dd>
            </div>
            <div>
              <dt>Состояние</dt>
              <dd>{header?.paused ? 'пауза' : 'работа'}</dd>
            </div>
          </dl>
        </section>

        <section className="help">
          <h2>Управление</h2>
          <p>ЛКМ — физическое перетаскивание</p>
          <p>СКМ — камера, колесо — масштаб</p>
          <p>Space — пауза, N — шаг, R — сброс, F — вся сцена</p>
          <p>Ctrl+N / Ctrl+O / Ctrl+S / Ctrl+Shift+S — сцена</p>
        </section>
        {sessionError ? <p className="error">{sessionError}</p> : null}
        {hud.error ? <p className={hud.error.startsWith('Визуальный') || hud.error.startsWith('Тесты') ? 'subtitle' : 'error'}>{hud.error}</p> : null}
      </aside>
      <main className="viewport" ref={hostRef} />
    </div>
  );
}
