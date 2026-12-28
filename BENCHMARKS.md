# Benchmarks

Автоматическая проверка производительности и корректности нативного физического ядра. Тесты не управляют курсором, не делают скриншоты и не требуют ручного ввода.

Интерактивная сцена и benchmark runner используют один и тот же `PhysicsWorld` / Box2D 3.2 backend.

## Команды

```powershell
npm run sandbox
npm run benchmark:quick
npm run benchmark:full
npm run benchmark:visual
npm run benchmark:compare
npm run benchmark:research-quick
npm run benchmark:research
npm run benchmark:renderer
```

`benchmark:quick` — короткий набор: 600 тел, 320 Гц, 4 подшага.  
`benchmark:full` — scalability 10…10000, частоты 160/320/640 и workers 1/2/4/8.  
`benchmark:visual` — наблюдение автоматических сценариев в окне; после завершения открывается обычная песочница.  
`benchmark:compare` — сравнение последнего запуска с `benchmark-results/baseline`.  
`benchmark:research-quick` — сокращённая матрица исследования пределов backend.  
`benchmark:research` — подробное исследование: потоки, частота, sleeping и CCD, не менее 5 повторов. Research-запуски не перезаписывают baseline.  
`benchmark:renderer` — измерение PixiJS WebGL на подготовленных snapshots. Результаты: [RENDERER.md](RENDERER.md).

Прямой CLI headless runner:

```powershell
native\build-core\Release\physim_benchmark.exe --quick
native\build-core\Release\physim_benchmark.exe --scenario dense-contacts --bodies 600 --hz 320 --substeps 4 --workers auto --seed 169217024 --ccd 1 --sleep 1 --repeats 2 --duration 1 --out benchmark-results
native\build-core\Release\physim_benchmark.exe --compare --baseline benchmark-results\baseline --threshold 10
```

Параметры CLI:

- `--scenario` имя сценария
- `--bodies` число динамических тел
- `--hz` частота физики
- `--substeps` подшаги решателя
- `--workers` `auto` или 1/2/4/8
- `--duration` длительность измеряемого участка в секундах симуляции
- `--seed` детерминированный seed
- `--ccd` `1`/`0`
- `--sleep` sleeping `1`/`0`
- `--repeats` число повторений
- `--out` корень результатов
- `--realtime` тест simulation loop в реальном времени
- `--save-baseline` скопировать запуск в `benchmark-results/baseline`

## Сценарии

### dense-contacts

Плотное скопление динамических тел в замкнутой области. Кинематическая лопатка периодически возмущает кучу, чтобы удерживать большое число контактов.

### stack-stability

Пирамида прямоугольников под гравитацией. После прогрева измеряются остаточная скорость, кинетическая энергия и падения сквозь пол.

### continuous-motion

Замкнутая арена с непрерывно движущимися телами. Периодические силы не дают сцене уснуть и создают длительную нагрузку.

### scalability

Тот же dense-contacts, но с числом тел 10, 100, 500, 600, 1000, 2500, 5000, 10000. Размер арены масштабируется как `sqrt(N/600)`, чтобы сохранить сопоставимую плотность.

### scripted-drag

Программная траектория цели motor joint. Используется тот же `pointerDown` / `pointerMove` / `pointerUp`, что и при ручном перетаскивании. Системные события мыши не эмулируются.

### conservation-momentum / conservation-energy

Изолированные два упругих круга без гравитации и трения. Сохранение импульса проверяется всегда. Сохранение кинетической энергии требуется только в `conservation-energy`. В сценах с трением, damping или внешними силами энергия не обязана сохраняться.

### realtime-loop

Отдельный тест штатного simulation loop. Здесь измеряются achieved Hz, отношение simulated/real и накопительные dropped steps. Headless-сценарии физики реальное время не ждут.

### tunnel-circle-wall / tunnel-circle-circle / tunnel-box-obstacle / tunnel-spin-obstacle

Изолированные сцены непрерывного обнаружения столкновений. Проверяются наличие контакта, прохождение тел друг сквозь друга и глубина проникновения. Сравнение CCD on/off выполняется на одном и том же timestep. Тела песочницы не помечаются как bullets.

## Исследование пределов

`benchmark:research-quick` сначала проходит сокращённую матрицу. `benchmark:research` измеряет:

- workers 1/2/4/8 для dense-contacts, continuous-motion и scripted-drag при 600/1000/2500/5000/10000 телах, 320 Гц, 4 подшага;
- частоты 60…6400 Гц и 1/2/4/8 подшагов на 600 телах;
- stack-stability и dense-contacts со sleeping on/off и timeline активных тел;
- туннелирование на всех перечисленных частотах.

Каждая ключевая конфигурация повторяется 5 раз. В сводке используется медиана повторов, сохраняются min/max/stddev и все `repeatMeans`. Research-запуск не перезаписывает `benchmark-results/baseline`.

## Методология

Фазы каждого headless-теста:

1. Создание сцены с фиксированным seed.
2. Прогрев без записи метрик шага.
3. Измеряемый участок с фиксированным числом физических шагов.
4. Формирование отчёта.
5. Уничтожение мира.

Время шага включает только `world.step`. Создание сцены, warmup, IPC, отрисовка, таймеры и запись отчёта в среднее время шага не входят. Timeline буферизуется в памяти и пишется после измерений.

Каждый тест повторяется несколько раз. В `summary.json` сохраняется медиана повторов и `meanStepMsStddev`.

## Метрики

- `meanStepMs`, `medianStepMs`, `p95StepMs`, `p99StepMs`, `maxStepMs`
- `stepsPerSec` — фактическая пропускная способность headless-цикла
- `realtimeRatio` — `(1/hz) / meanStepMs`
- `dynamicBodies`, `awakeBodies`, `contacts`, `workers`
- `processMemoryBytes`, `box2dBytes`
- `droppedSteps` — только для realtime-теста
- средние фазы Box2D profile: step / collide / solve
- проверки корректности: finite state, число тел, выход за границы, rest stability, reproducibility RMS, drag distance, momentum/energy error

Различия между конфигурациями workers не считаются ошибкой автоматически. Full suite отдельно пишет `worker-divergence` с RMS расхождения состояний.

## Результаты

Каждый запуск создаёт уникальный каталог:

```text
benchmark-results/run-<suite>-<timestamp>/
  summary.json
  repeats.json
  timeline.csv
  metadata.json
  report.html
  research.html
  research-summary.json
```

`research.html` и `research-summary.json` пишутся только для research-suite. Фактические пределы backend собраны в [RESEARCH.md](RESEARCH.md).

`metadata.json` содержит дату, git commit, признак незакоммиченных изменений `gitDirty`, версию Box2D, конфигурацию сборки, CPU, число логических процессоров, параметры симуляции и seed.

Baseline хранится в `benchmark-results/baseline`. Повторные запуски baseline не перезаписывают, пока каталог уже существует.

## Сравнение

`npm run benchmark:compare` читает baseline и последний запуск. Небольшое отличие внутри порога и разброса повторных запусков считается шумом, а не улучшением. Порог по умолчанию 10%. Регрессия производительности считается по mean/median/stepsPerSec нагрузочных сценариев; p95/p99, память и микробенчмарки conservation/stack отображаются отдельно.

Код выхода:

- `0` — корректность пройдена
- `1` — провал корректности или отсутствует summary
- `2` — регрессия производительности при `--fail-on-regression`

## Интерпретация

Сравнивайте одинаковые сценарии, число тел, Hz, substeps, workers, seed и число шагов. Headless `stepsPerSec` показывает запас CPU относительно realtime. `realtimeRatio > 1` означает, что шаг в среднем быстрее бюджета `1/hz`.

Для realtime loop смотрите `achievedHz` и dropped steps вместе: накопительный счётчик хранит историю с последнего сброса сцены, интервальный — только текущее окно.
