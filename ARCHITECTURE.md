# Архитектура Physics Sandbox

Документ задаёт границы модулей. Новые инструменты редактора, соединения и скрипты должны встраиваться в эти границы, а не обходить их.

## Слои

```text
React UI
  -> SandboxRuntime
      -> ViewportInput
      -> EditorController
      -> SimulationCommands  -> Electron IPC -> native addon -> Simulation commands
      -> NativePhysicsGateway -> snapshots
      -> SceneModel
      -> SessionController -> scene IPC -> SceneSession / files
      -> PixiWebglRenderer
      -> Camera
      -> PerformanceProfiler
```

Физическое ядро не знает о графике и Electron. Renderer не изменяет физический мир. Любое изменение симуляции проходит через команды.

## Ответственность

| Модуль | Делает | Не делает |
| --- | --- | --- |
| `PhysicsWorld` | Box2D world, drag joint, capture/load сцены | рисование, IPC, UI |
| `Simulation` | поток симуляции, очередь команд, публикация snapshot | рендеринг |
| `addon.cpp` / Electron preload | bindings и IPC | физические алгоритмы |
| `NativePhysicsGateway` | чтение snapshot и static scene | команды записи |
| `SimulationCommands` | pause/reset/params/pointer | хранение координат тел в React |
| `SceneModel` | последняя согласованная сцена | мутации физики |
| `PixiWebglRenderer` | SDF/mesh-отрисовка snapshot через PixiJS 8 WebGL | изменение мира |
| `Camera` | pan/zoom/fit | физика |
| `ViewportInput` | мышь/клавиатура | прямые вызовы Box2D |
| `EditorController` | инструменты, выделение, preview | мутации мира в обход команд |
| `App.tsx` | плавающие панели, независимые диалоги объектов и HUD | кадровое обновление координат |
| `ui/*` | общие React-компоненты меню, диалогов и полей | команды физики и хранение тел |
| `SessionController` | UI-команды сцены и таймер автосохранения | физика, запись файлов |
| `SceneSession` | autosave, restore, recent, last manual path | renderer, физический решатель |
| `sceneDocument` | JSON `.physcene`, валидация версии 1 | миграции несуществующих версий |
| `benchmark` / scenarios | headless проверка того же backend | отдельная упрощённая физика |

## Потоки данных

1. UI или input вызывает `SimulationCommands`.
2. Native `Simulation` ставит команду в очередь и выполняет её между шагами на simulation thread.
3. После шага публикуется бинарный snapshot. Номер поколения статической сцены и её байты записываются вместе под одним mutex. Изменение материала или внешнего вида не поднимает поколение и уходит компактным property update.
4. `SandboxRuntime` читает согласованный кадр через один gateway-вызов `getFrame` и передаёт renderer только совпадающие static/snapshot данные. Renderer перестраивает GPU-ресурсы только при изменении геометрии или состава сцены.
5. React получает только редкий HUD, не массив тел.
6. Сохранение снимает согласованный `SceneCapture` на simulation thread между шагами. JSON и запись файла выполняются вне физического цикла.

## Расширение

- Новый инструмент редактора реализует input/command, не вызывает `PhysicsWorld`.
- Создание, удаление, перемещение, вращение, смена типа, материала и внешнего вида тела выполняются командами simulation thread.
- Положение плавающих диалогов хранится в настройках приложения, отдельно от `.physcene`.
- Новое соединение добавляется в native backend и появляется в snapshot/static scene.
- JavaScript-скрипты должны вызывать тот же command API.

## Правила файлов

Файлы длиннее 300–500 строк нужно проверять на смешение ответственностей. `benchmark.cpp` и `scenario.cpp` остаются крупными, потому что содержат набор измерительных сценариев, а не UI/физику/рендер в одном месте. `simulation.cpp` держит цикл потока и очередь команд; визуальный suite остаётся там же, пока он управляет тем же потоком симуляции. Не разделяйте код только ради числа строк.

Не используйте React state для высокочастотных координат тел.
Не сохраняйте устаревшие реализации после перехода на новую технологию без конкретной обоснованной необходимости.
Не проектируйте функциональность под гипотетические будущие требования.
