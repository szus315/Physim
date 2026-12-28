import { useEffect, useRef, useState } from 'react';
import { type SimulationUiParams } from './commands/SimulationCommands';
import type { SnapshotHeader } from './protocol';
import { createSceneRenderer, resolveRendererKind } from './render/createRenderer';
import { SandboxRuntime, type SandboxHudState } from './runtime/SandboxRuntime';

const defaultParams: SimulationUiParams = {
  physicsHz: 320,
  timeScale: 1,
  substeps: 4,
  gravity: 9.81,
  ccd: true,
  workerAuto: true,
  workerCount: 8,
};

export function App() {
  const hostRef = useRef<HTMLElement | null>(null);
  const runtimeRef = useRef<SandboxRuntime | null>(null);
  const [params, setParams] = useState<SimulationUiParams>(defaultParams);
  const [paused, setPaused] = useState(false);
  const [hud, setHud] = useState<SandboxHudState>({
    fps: 0,
    frameMs: 0,
    header: null,
    error: '',
    paused: false,
  });

  const paramsRef = useRef(params);
  paramsRef.current = params;

  useEffect(() => {
    const host = hostRef.current;
    if (!host) {
      return;
    }
    const rendererKind = resolveRendererKind(new URLSearchParams(window.location.search).get('renderer'));
    const runtime = new SandboxRuntime(createSceneRenderer(rendererKind));
    runtimeRef.current = runtime;
    void runtime.start(host, paramsRef.current, (state) => {
      setHud(state);
      setPaused(state.paused);
    });
    return () => {
      runtime.stop();
      runtimeRef.current = null;
    };
  }, []);

  const header: SnapshotHeader | null = hud.header;
  const speedPct = header ? header.achievedSpeed * 100 : 0;

  return (
    <div className="shell">
      <aside className="panel">
        <h1>Physics Sandbox</h1>
        <p className="subtitle">Нативный прототип Box2D 3.2 · 600 тел</p>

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
        </section>
        {hud.error ? <p className={hud.error.startsWith('Визуальный') || hud.error.startsWith('Тесты') ? 'subtitle' : 'error'}>{hud.error}</p> : null}
      </aside>
      <main className="viewport" ref={hostRef} />
    </div>
  );
}
