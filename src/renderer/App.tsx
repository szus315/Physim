import { useEffect, useRef, useState } from 'react';
import { Camera } from './camera';
import { CommunicationLayer } from './communication';
import { PerformanceProfiler } from './profiler';
import { SceneRenderer } from './sceneRenderer';
import { SimulationController, type SimulationUiParams } from './simulationController';
import type { SnapshotHeader, StaticBody } from './protocol';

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
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const [params, setParams] = useState<SimulationUiParams>(defaultParams);
  const [paused, setPaused] = useState(false);
  const [hud, setHud] = useState({
    fps: 0,
    frameMs: 0,
    header: null as SnapshotHeader | null,
    error: '' as string,
  });

  const paramsRef = useRef(params);
  paramsRef.current = params;
  const pausedRef = useRef(paused);
  pausedRef.current = paused;

  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) {
      return;
    }

    const renderer = new SceneRenderer(canvas);
    const camera = new Camera();
    const profiler = new PerformanceProfiler();
    const comms = new CommunicationLayer();
    const controller = new SimulationController();
    let staticBodies: StaticBody[] = [];
    let staticGeneration = -1;
    let latestSnapshot = null as Awaited<ReturnType<CommunicationLayer['loadSnapshot']>> | null;
    let running = true;
    let dragging = false;
    let panning = false;
    let lastPanX = 0;
    let lastPanY = 0;
    let fitted = false;
    let hudStamp = 0;
    let visualNote = '';

    renderer.resize();

    const applyFit = () => {
      const header = latestSnapshot?.header;
      const size = renderer.size;
      if (header) {
        camera.fitBounds(header.boundsMinX, header.boundsMinY, header.boundsMaxX, header.boundsMaxY, size.width, size.height);
      } else {
        camera.fitBounds(-13.5, -1.6, 13.5, 15, size.width, size.height);
      }
      fitted = true;
    };

    const worldFromEvent = (event: PointerEvent | WheelEvent) => {
      const rect = canvas.getBoundingClientRect();
      const size = renderer.size;
      return camera.screenToWorld(event.clientX - rect.left, event.clientY - rect.top, size.width, size.height);
    };

    const onPointerDown = (event: PointerEvent) => {
      try {
        canvas.setPointerCapture(event.pointerId);
      } catch {
        // Synthetic or already-released pointers may not support capture.
      }
      if (event.button === 1) {
        panning = true;
        lastPanX = event.clientX;
        lastPanY = event.clientY;
        event.preventDefault();
        return;
      }
      if (event.button === 0) {
        const world = worldFromEvent(event);
        dragging = true;
        controller.pointerDown(world.x, world.y);
      }
    };

    const onPointerMove = (event: PointerEvent) => {
      if (panning) {
        camera.panPixels(event.clientX - lastPanX, event.clientY - lastPanY);
        lastPanX = event.clientX;
        lastPanY = event.clientY;
        return;
      }
      if (dragging) {
        const world = worldFromEvent(event);
        controller.pointerMove(world.x, world.y);
      }
    };

    const endPointer = () => {
      if (dragging) {
        controller.pointerUp();
      }
      dragging = false;
      panning = false;
    };

    const onPointerCancel = () => {
      controller.cancelDrag();
      dragging = false;
      panning = false;
    };

    const onWheel = (event: WheelEvent) => {
      event.preventDefault();
      const rect = canvas.getBoundingClientRect();
      const size = renderer.size;
      const factor = event.deltaY < 0 ? 1.12 : 1 / 1.12;
      camera.zoomAt(event.clientX - rect.left, event.clientY - rect.top, size.width, size.height, factor);
    };

    const onKeyDown = (event: KeyboardEvent) => {
      if (event.repeat) {
        return;
      }
      if (event.code === 'Space') {
        event.preventDefault();
        const next = !pausedRef.current;
        setPaused(next);
        void controller.setPaused(next);
      } else if (event.code === 'KeyR') {
        void controller.resetScene();
      } else if (event.code === 'KeyN') {
        void controller.stepOnce();
      } else if (event.code === 'KeyF') {
        applyFit();
      }
    };

    const onBlur = () => {
      controller.cancelDrag();
      dragging = false;
      panning = false;
    };

    const onResize = () => {
      renderer.resize();
    };

    canvas.addEventListener('pointerdown', onPointerDown);
    canvas.addEventListener('pointermove', onPointerMove);
    canvas.addEventListener('pointerup', endPointer);
    canvas.addEventListener('pointercancel', onPointerCancel);
    canvas.addEventListener('wheel', onWheel, { passive: false });
    canvas.addEventListener('auxclick', (event) => event.preventDefault());
    window.addEventListener('keydown', onKeyDown);
    window.addEventListener('blur', onBlur);
    window.addEventListener('resize', onResize);

    const tick = async () => {
      if (!running) {
        return;
      }
      profiler.beginFrame();
      try {
        const generation = await window.physim.getStaticGeneration();
        if (generation !== staticGeneration) {
          const scene = await comms.loadStaticScene();
          staticBodies = scene.bodies;
          staticGeneration = scene.generation;
          fitted = false;
        }
        try {
          const visual = JSON.parse(await window.physim.getVisualStatus()) as {
            active?: boolean;
            finished?: boolean;
            scenario?: string;
            index?: number;
            count?: number;
            outputDir?: string;
            correctness?: boolean;
          };
          if (visual.active) {
            visualNote = `Визуальный тест ${visual.index ?? 0}/${visual.count ?? 0}: ${visual.scenario ?? ''}`;
          } else if (visual.finished) {
            visualNote = `Тесты завершены (${visual.correctness ? 'PASS' : 'FAIL'}). ${visual.outputDir ?? ''}`;
          }
        } catch {
          // Visual status is optional outside benchmark mode.
        }
        latestSnapshot = await comms.loadSnapshot();
        if (!fitted && latestSnapshot.header.bodyCount > 0) {
          applyFit();
        }
        renderer.draw(camera, staticBodies, latestSnapshot);
        const now = performance.now();
        if (now - hudStamp > 120) {
          hudStamp = now;
          setHud({
            fps: profiler.fps,
            frameMs: profiler.frameMs,
            header: latestSnapshot.header,
            error: visualNote,
          });
          setPaused(latestSnapshot.header.paused);
        }
      } catch (error) {
        const message = error instanceof Error ? error.message : String(error);
        setHud((prev) => ({ ...prev, error: message }));
      }
      requestAnimationFrame(() => {
        void tick();
      });
    };

    void controller.applyParams(paramsRef.current);
    requestAnimationFrame(() => {
      void tick();
    });

    return () => {
      running = false;
      canvas.removeEventListener('pointerdown', onPointerDown);
      canvas.removeEventListener('pointermove', onPointerMove);
      canvas.removeEventListener('pointerup', endPointer);
      canvas.removeEventListener('pointercancel', onPointerCancel);
      canvas.removeEventListener('wheel', onWheel);
      window.removeEventListener('keydown', onKeyDown);
      window.removeEventListener('blur', onBlur);
      window.removeEventListener('resize', onResize);
    };
  }, []);

  const header = hud.header;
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
                void window.physim.setPaused(next);
              }}
            >
              {paused ? 'Продолжить' : 'Пауза'}
            </button>
            <button type="button" onClick={() => void window.physim.stepOnce()}>
              Шаг
            </button>
            <button type="button" onClick={() => void window.physim.resetScene()}>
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
              void window.physim.setParams(params);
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
      <main className="viewport">
        <canvas ref={canvasRef} role="img" aria-label="Физическая сцена" />
      </main>
    </div>
  );
}
