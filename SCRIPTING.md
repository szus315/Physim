# Скрипты Physim

Скрипт — ресурс сцены: стабильный `scriptId`, уникальное имя, тип владельца и исходник JavaScript. Он не принадлежит телу и может быть назначен нескольким совместимым сущностям. У сцены, тела, фигуры, соединения или генератора не больше одного скрипта.

## Выполнение

Код не запускается при открытии файла, проверке сцены или правке в редакторе. Для текущего сеанса нужно явно включить «Разрешить выполнение скриптов». Пауза не делает скрытых шагов. Одиночный шаг выполняет ровно один физический тик.

Порядок тика:

1. `onStart` при первой активации привязки, затем `onStep` — один раз до шага Box2D.
2. Шаг физики, TTL и выпуск генераторов.
3. `onSensorEnter` / `onSensorExit` / `onContactBegin` / `onContactEnd` по figure-level событиям этого шага.

Обработчики получают владельца явно. Локальные данные экземпляра хранятся в `state`. Общие данные сцены — в `global`. И `state`, и пользовательские поля `global` живут только в текущем runtime и не сохраняются в `.physcene`.

Встроенные поля только для чтения: `global.tick`, `global.dt`, `global.time`, `global.hz`, `global.timeScale`. `time` — модельное время начала текущего шага.

Нет `self`, таймеров, Promise, `async`, модулей, DOM, файлов и системного времени.

## API

- Тело: `id`, `x`, `y`, `angle`, `vx`, `vy`, `omega`, `mass`, `inertia`, `ttl`, `applyForce`, `applyImpulse`, `applyTorque`, `applyAngularImpulse`, `clone`, `destroy`.
- Фигура: `bodyId`, `radius`, `density`, `friction`, `restitution`, `collisionLayers`, `sensor`, `contactEvents`.
- Соединение: `enableMotor`, `motorSpeed`, `maxMotorForce`, `brake`, `hertz`, `dampingRatio`, `rigidSync`.
- Генератор: `enabled`, `rate`, `fire()`.
- Сцена: `getBody`, `getFigure`, `getJoint`, `getEmitter`, `createCircle(x, y, r, options?)`, `createBox(x, y, hw, hh, options?)`, `destroy`. В `options` можно задать `ttl`, `collisionLayers`, `density`, `friction`, `restitution` и совместимый `scriptId`.
- Консоль: `console.log` / `warn` / `error`.

Единицы SI: метры, секунды, килограммы, ньютоны.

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
  state.created = scene.createCircle(0, 8, 0.2);
}
```

Лимиты runtime: 32 МиБ памяти, 512 КиБ стека, 8 мс на шаг, 4 мс на обработчик, 20000 API-вызовов, 128 созданий и 32 сообщения консоли за шаг. Ошибка или превышение лимита отключает проблемную привязку и пишет запись в «Проблемы».
