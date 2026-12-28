# Формат сцены `.physcene`

Сцена хранится как версионируемый JSON. Текущая версия формата: `1`. Миграции для несуществующих старых версий не реализованы: неизвестная `formatVersion` отклоняется при загрузке.

Файл не содержит указатели, runtime-id Box2D и объекты PixiJS. Временное соединение перетаскивания не сохраняется.

## Поля документа

- `format`: `"physcene"`
- `formatVersion`: `1`
- `id`: постоянный идентификатор сцены
- `name`: название
- `bounds`: границы мира
- `simulation`: `physicsHz`, `timeScale`, `substeps`, `gravity`, `ccd`, `sleeping`, `workerAuto`, `workerCount`, `seed`
- `camera`: `x`, `y`, `pixelsPerMeter`
- `bodies[]`:
  - постоянный `id`
  - `kind`: `static` | `dynamic`
  - `shape`: `circle` | `box` | `polygon`
  - геометрия: `radius` либо `halfWidth`/`halfHeight` либо локальные `vertices`
  - поза: `x`, `y`, `angle`
  - скорости: `vx`, `vy`, `omega`
  - свойства: `density`, `mass`, `inertia`, `friction`, `restitution`, `linearDamping`, `angularDamping`
  - визуальные поля: `color`, `heavy`, `showBorder`, `text`
  - `awake`
- `joints`, `materials`, `scripts`: пустые массивы, зарезервированные для будущего расширения

Масса при загрузке восстанавливается из геометрии и плотности. Поле `mass` сохраняется как снимок текущего значения.

Поля `showBorder` и `text` необязательны в файлах версии 1: при отсутствии границы отображаются, текст пустой. Формат остаётся `formatVersion: 1`.

## Файлы сеанса

Пользовательские данные лежат в Electron `userData/session/`:

- `autosave.physcene` — текущее автосохранение рабочего сеанса
- `autosave.prev.physcene` — предыдущий корректный recovery snapshot
- `state.json` — интервал автосохранения, список недавних сцен, путь последнего ручного сохранения и положение плавающих диалогов

Ручное сохранение пишет выбранный пользователем `.physcene` и не затирается автосохранением.

## Команды

```powershell
npm run test:scene
npm run test:editor
```
