# Physics Sandbox

Прототип двумерной физической песочницы: Electron + React + нативное ядро C++20 / Box2D 3.2.

Физика считается в отдельном нативном потоке с фиксированным шагом 320 Гц. Renderer читает последнее согласованное snapshot-состояние и не участвует в шаге симуляции. Графический backend — PixiJS 8 WebGL.

Интерактивная песочница и автоматические benchmark-тесты используют один и тот же нативный backend Box2D.

## Требования

- Windows x64
- Node.js 22+
- Visual Studio 2022 с MSVC x64
- CMake (подойдёт CMake из Visual Studio)
- Git (нужен для загрузки Box2D 3.2.0)

## Сборка и запуск

```powershell
npm install
npm run sandbox
```

`npm install` собирает нативный модуль в Release через CMake и Box2D v3.2.0.

Проверка ядра без UI:

```powershell
npm run test:core
npm run test:scene
npm run test:render
npm run test:editor
npm run test:autotest
```

Автоматические тесты физического ядра:

```powershell
npm run benchmark:quick
npm run benchmark:full
npm run benchmark:visual
npm run benchmark:compare
npm run benchmark:research-quick
npm run benchmark:research
npm run benchmark:renderer
```

Подробности сценариев, CLI и метрик: [BENCHMARKS.md](BENCHMARKS.md). Исследование пределов backend: [RESEARCH.md](RESEARCH.md). Архитектура приложения: [ARCHITECTURE.md](ARCHITECTURE.md). Производительность PixiJS renderer: [RENDERER.md](RENDERER.md). Формат сцены: [SCENE.md](SCENE.md). Инструкции для агентной оптимизации: [AGENTS.md](AGENTS.md).

Продакшен-сборка:

```powershell
npm run build
npm start
```

## Интерфейс

Рабочее пространство занимает всё окно. Компактные плавающие панели содержат меню, файловые операции, инструменты, управление симуляцией и индикатор масштаба. Настройки симуляции и профайлер открываются как немодальные диалоги. ПКМ по объекту открывает контекстное меню: наведение на «Внешний вид», «Текст» или «Материал» показывает прикреплённый диалог, перетаскивание заголовка отсоединяет его в самостоятельное окно. Можно открыть несколько одинаковых окон одного объекта. Положение системных диалогов хранится в настройках приложения и не входит в `.physcene`.

## Управление

- Инструменты: выделение, физическое перетаскивание, перемещение и вращение в паузе, круг, прямоугольник, удаление
- Static / Dynamic — тип создаваемого тела
- ЛКМ — действие текущего инструмента
- ПКМ по объекту — контекстное меню
- СКМ — перемещение камеры
- Колесо — масштаб относительно курсора
- Space — пауза / продолжение
- R — сброс текущей сцены
- N — один физический шаг в паузе
- F — вписать сцену в окно
- Delete — удалить выделенный объект
- Escape — отменить незавершённое действие
- Ctrl+N — новая сцена
- Ctrl+O — открыть сцену
- Ctrl+S — сохранить
- Ctrl+Shift+S — сохранить как

Сцены сохраняются в `.physcene`. При следующем запуске восстанавливается последний рабочий сеанс в паузе. Ручное сохранение и автосохранение хранятся раздельно.

## Архитектура

- `native/` — Physics Core, demo scene, simulation loop, Node-API, headless benchmark
- `electron/` — main process, preload с `contextIsolation`, файловые диалоги и хранение сеанса
- `src/renderer/` — React UI, runtime, команды, input, camera, PixiJS renderer, profiler

Мир Box2D принадлежит одному simulation thread. Команды изменения мира выполняются между шагами. Состояние сцены передаётся бинарными snapshot-буферами, без JSON на каждый кадр.

Time scale меняет только скорость накопления симулируемого времени. Физический timestep остаётся `1 / physicsHz`. Если CPU не успевает, timestep не увеличивается: отображаются фактическая скорость, отставание, backlog текущего интервала и накопительный счётчик отброшенных catch-up шагов.

Headless benchmark измеряет только физический шаг и не ждёт реальное время. Результаты пишутся в `benchmark-results/`.
