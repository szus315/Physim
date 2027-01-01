# Скрипты Physim

Скрипт — ресурс сцены: стабильный `scriptId`, уникальное имя, тип владельца и исходник JavaScript. Он не принадлежит телу и может быть назначен нескольким совместимым сущностям. У сцены, тела, фигуры, соединения или генератора не больше одного скрипта.

## Выполнение

Код не запускается при открытии файла, проверке сцены или правке в редакторе. Для текущего сеанса нужно явно включить «Разрешить выполнение скриптов». Пауза не делает скрытых шагов. Одиночный шаг выполняет ровно один физический тик.

Порядок тика:

1. `onStart` при первой активации привязки, затем `onStep` — один раз до шага Box2D.
2. Шаг физики и TTL.
3. Выпуск генераторов: для каждой попытки сначала `onEmit`, затем создание тела по возвращённому описанию.
4. `onSensorEnter` / `onSensorExit` / `onContactBegin` / `onContactEnd` по figure-level событиям этого шага.

Обработчики получают владельца явно. Локальные данные экземпляра хранятся в `state`. Общие данные сцены — в `global`. Объявления глобальных переменных сохраняются в `.physcene`; текущие значения живут только в runtime.

Встроенные поля только для чтения: `global.tick`, `global.dt`, `global.time`, `global.hz`, `global.timeScale`. `time` — модельное время начала текущего шага.

Пользовательские глобальные переменные объявляются во вкладке Global: имя, тип `number` | `boolean` | `string` | `null` и начальное значение. Имя — корректный JS identifier, не совпадающий со встроенными полями и служебными именами вроде `__proto__`. При создании runtime объявленные начальные значения подставляются до `onStart`. Правка начального значения не затирает текущее модельное значение на каждом тике; для этого есть действие «Применить к текущему значению». Новая декларация получает начальное значение на безопасной границе. Удаление декларации не стирает текущее runtime-значение и не затрагивает встроенные поля. Пауза значения не сбрасывает. Новая сцена и загрузка файла инициализируют объявления заново. Произвольный JS heap в файл не пишется.

Если `onEmit` бросил исключение или вернул недопустимое описание, экземпляр не создаётся, привязка отключается и появляется запись в «Проблемах». Последующие выпуски этого генератора идут по обычному шаблону, пока привязку снова не включат.

Нет `self`, таймеров, Promise, `async`, модулей, DOM, файлов и системного времени.

## API

- Тело: `id`, `type`, `kind`, `x`, `y`, `angle`, `position`, `vx`, `vy`, `velocity`, `omega`, `mass`, `inertia`, `linearDamping`, `angularDamping`, `ttl`, `figures`, `figure`, `applyForce`, `applyImpulse`, `applyTorque`, `applyAngularImpulse`, `clone`, `destroy`. `x`/`y`/`angle`/`position` задают телепорт. `position` и `velocity` — снимки; запись только целиком.
- Фигура: `id`, `bodyId`, `kind`, `radius`, `width`, `height`, `localX`, `localY`, `localAngle`, `density`, `friction`, `restitution`, `collisionLayers`, `sensor`, `contactEvents`, `color`, `showBorder`, `text`, `limitRotation`. `width`/`height`/`local*` только чтение. `collisionLayers` — битовая маска 0…65535, например `1 | 4`.
- Соединение: `kind`, `enableMotor`, `motorSpeed`, `maxMotorForce`, `brake`, `hertz`, `dampingRatio`, `rigidSync`.
- Генератор: `enabled`, `rate`, `burst`, `speed`, `omega`, `ttlEnabled`, `ttl`, `maxAlive`, `liveCount`, `x`, `y`, `angle`, `template`, `fire()`.
- Сцена: `getBody`, `getFigure`, `getJoint`, `getEmitter`, `createBody(description)`, `createCircle(x, y, r, options?)`, `createBox(x, y, hw, hh, options?)`, `destroy`. `createCircle`/`createBox` — обёртки `createBody`. У `createBox` аргументы — половины сторон; в `geometry` для box указываются полные `width`/`height`.
- Консоль: `console.log` / `warn` / `error`.

`createBody` принимает `kind`, `geometry`, `position`, `angle`, `velocity`, `omega`, материал, маску, внешний вид, `sensor`/`contactEvents`, damping, `limitRotation`, `ttl`, `bodyScriptId`/`figureScriptId`. Неизвестное или некорректное поле отклоняет создание. Масса считается ядром.

`onEmit(emitter, draft, state)` вызывается до создания экземпляра. Верните описание, `undefined` (использовать draft) или `null` (пропустить выпуск). Внутри нельзя создавать/удалять тела, вызывать `fire` или менять шаблон.

Единицы SI: метры, секунды, килограммы, ньютоны, радианы.

## Примеры

```js
function onStep(body, state) {
  state.n = (state.n || 0) + 1;
  body.applyForce(0, 12, body.x, body.y);
}
```

```js
function onSensorEnter(figure, event, state) {
  if (event.otherBody) {
    event.otherBody.ttl = 0.25;
  }
}
```

```js
function onStart(scene, state) {
  state.created = scene.createBody({
    kind: "dynamic",
    geometry: { kind: "circle", radius: 0.05 },
    position: { x: 0, y: 3 },
    velocity: { x: 1, y: -2 },
    collisionLayers: 1 | 4,
    ttl: 0.25
  });
}
```

```js
function onEmit(emitter, draft, state) {
  if (!global.intakeOpen) return null;
  return { ...draft, velocity: { x: 0, y: -2 }, collisionLayers: 1 | 2 };
}
```

Лимиты runtime: 32 МиБ памяти, 512 КиБ стека, 8 мс на шаг, 4 мс на обработчик, 20000 API-вызовов, 128 созданий и 32 сообщения консоли за шаг. Ошибка или превышение лимита отключает проблемную привязку и пишет запись в «Проблемы».
