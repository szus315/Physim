import type { ScriptOwnerKindName } from './types';

export type ApiAccess = 'R' | 'RW';

export interface ApiMember {
  name: string;
  kind: 'property' | 'method';
  type: string;
  access: ApiAccess;
  detail: string;
  unit?: string;
  signature?: string;
  returns?: string;
  snippet?: boolean;
}

export interface ApiHandler {
  name: string;
  owners: ScriptOwnerKindName[];
  params: Array<{ name: string; type: string }>;
  detail: string;
  snippet: string;
}

const bodyMembers: ApiMember[] = [
  { name: 'id', kind: 'property', type: 'number', access: 'R', detail: 'Идентификатор тела' },
  { name: 'type', kind: 'property', type: 'string', access: 'R', detail: 'Тип владельца: body' },
  { name: 'kind', kind: 'property', type: '"dynamic" | "static"', access: 'R', detail: 'Физический вид тела' },
  { name: 'x', kind: 'property', type: 'number', access: 'RW', detail: 'Мировая координата X. Запись — телепорт', unit: 'м' },
  { name: 'y', kind: 'property', type: 'number', access: 'RW', detail: 'Мировая координата Y. Запись — телепорт', unit: 'м' },
  { name: 'angle', kind: 'property', type: 'number', access: 'RW', detail: 'Угол тела. Запись — телепорт', unit: 'рад' },
  { name: 'position', kind: 'property', type: '{x, y}', access: 'RW', detail: 'Снимок позиции. Запись целиком', unit: 'м' },
  { name: 'vx', kind: 'property', type: 'number', access: 'RW', detail: 'Скорость по X', unit: 'м/с' },
  { name: 'vy', kind: 'property', type: 'number', access: 'RW', detail: 'Скорость по Y', unit: 'м/с' },
  { name: 'velocity', kind: 'property', type: '{x, y}', access: 'RW', detail: 'Снимок скорости. Запись целиком', unit: 'м/с' },
  { name: 'omega', kind: 'property', type: 'number', access: 'RW', detail: 'Угловая скорость', unit: 'рад/с' },
  { name: 'mass', kind: 'property', type: 'number', access: 'R', detail: 'Масса', unit: 'кг' },
  { name: 'inertia', kind: 'property', type: 'number', access: 'R', detail: 'Момент инерции', unit: 'кг·м²' },
  { name: 'linearDamping', kind: 'property', type: 'number', access: 'RW', detail: 'Линейное демпфирование' },
  { name: 'angularDamping', kind: 'property', type: 'number', access: 'RW', detail: 'Угловое демпфирование' },
  { name: 'ttl', kind: 'property', type: 'number', access: 'RW', detail: 'Оставшееся время жизни, 0 — без ограничения', unit: 'с' },
  { name: 'figures', kind: 'property', type: 'Figure[]', access: 'R', detail: 'Фигуры этого тела' },
  { name: 'figure', kind: 'property', type: 'Figure | null', access: 'R', detail: 'Единственная фигура или null у составного тела' },
  { name: 'applyForce', kind: 'method', type: 'void', access: 'R', detail: 'Сила в мировой точке', signature: 'applyForce(fx, fy, worldX?, worldY?)', returns: 'void' },
  { name: 'applyImpulse', kind: 'method', type: 'void', access: 'R', detail: 'Линейный импульс', signature: 'applyImpulse(ix, iy, worldX?, worldY?)', returns: 'void' },
  { name: 'applyTorque', kind: 'method', type: 'void', access: 'R', detail: 'Момент', signature: 'applyTorque(torque)', returns: 'void' },
  { name: 'applyAngularImpulse', kind: 'method', type: 'void', access: 'R', detail: 'Угловой импульс', signature: 'applyAngularImpulse(impulse)', returns: 'void' },
  { name: 'clone', kind: 'method', type: 'Body | null', access: 'R', detail: 'Клонировать тело со смещением', signature: 'clone(dx?, dy?)', returns: 'Body | null' },
  { name: 'destroy', kind: 'method', type: 'void', access: 'R', detail: 'Удалить тело', signature: 'destroy()', returns: 'void' },
];

const figureMembers: ApiMember[] = [
  { name: 'id', kind: 'property', type: 'number', access: 'R', detail: 'Идентификатор фигуры' },
  { name: 'type', kind: 'property', type: 'string', access: 'R', detail: 'Тип владельца: figure' },
  { name: 'bodyId', kind: 'property', type: 'number', access: 'R', detail: 'Тело-владелец' },
  { name: 'kind', kind: 'property', type: '"circle" | "box" | "polygon"', access: 'R', detail: 'Геометрия фигуры' },
  { name: 'radius', kind: 'property', type: 'number', access: 'RW', detail: 'Радиус круга. Для других форм только чтение текущего значения', unit: 'м' },
  { name: 'width', kind: 'property', type: 'number', access: 'R', detail: 'Полная ширина прямоугольника', unit: 'м' },
  { name: 'height', kind: 'property', type: 'number', access: 'R', detail: 'Полная высота прямоугольника', unit: 'м' },
  { name: 'localX', kind: 'property', type: 'number', access: 'R', detail: 'Локальная поза X', unit: 'м' },
  { name: 'localY', kind: 'property', type: 'number', access: 'R', detail: 'Локальная поза Y', unit: 'м' },
  { name: 'localAngle', kind: 'property', type: 'number', access: 'R', detail: 'Локальный угол', unit: 'рад' },
  { name: 'density', kind: 'property', type: 'number', access: 'RW', detail: 'Плотность', unit: 'кг/м²' },
  { name: 'friction', kind: 'property', type: 'number', access: 'RW', detail: 'Трение' },
  { name: 'restitution', kind: 'property', type: 'number', access: 'RW', detail: 'Восстановление' },
  { name: 'collisionLayers', kind: 'property', type: 'number', access: 'RW', detail: 'Битовая маска слоёв 0…65535. 0 — без групп' },
  { name: 'sensor', kind: 'property', type: 'boolean', access: 'RW', detail: 'Сенсор' },
  { name: 'contactEvents', kind: 'property', type: 'boolean', access: 'RW', detail: 'События столкновений' },
  { name: 'color', kind: 'property', type: '{r, g, b}', access: 'RW', detail: 'Цвет 0…255' },
  { name: 'showBorder', kind: 'property', type: 'boolean', access: 'RW', detail: 'Обводка' },
  { name: 'text', kind: 'property', type: 'string', access: 'RW', detail: 'Подпись фигуры' },
  { name: 'limitRotation', kind: 'property', type: 'boolean', access: 'RW', detail: 'Ограничение вращения круга' },
];

const jointMembers: ApiMember[] = [
  { name: 'id', kind: 'property', type: 'number', access: 'R', detail: 'Идентификатор соединения' },
  { name: 'type', kind: 'property', type: 'string', access: 'R', detail: 'Тип владельца' },
  { name: 'kind', kind: 'property', type: 'string', access: 'R', detail: 'Вид соединения' },
  { name: 'enableMotor', kind: 'property', type: 'boolean', access: 'RW', detail: 'Мотор' },
  { name: 'motorSpeed', kind: 'property', type: 'number', access: 'RW', detail: 'Скорость мотора', unit: 'рад/с или м/с' },
  { name: 'maxMotorForce', kind: 'property', type: 'number', access: 'RW', detail: 'Максимальная сила/момент мотора' },
  { name: 'brake', kind: 'property', type: 'boolean', access: 'RW', detail: 'Тормоз' },
  { name: 'hertz', kind: 'property', type: 'number', access: 'RW', detail: 'Жёсткость пружины', unit: 'Гц' },
  { name: 'dampingRatio', kind: 'property', type: 'number', access: 'RW', detail: 'Демпфирование пружины' },
  { name: 'rigidSync', kind: 'property', type: 'boolean', access: 'RW', detail: 'Жёсткая синхронизация передачи' },
];

const emitterMembers: ApiMember[] = [
  { name: 'id', kind: 'property', type: 'number', access: 'R', detail: 'Идентификатор генератора' },
  { name: 'type', kind: 'property', type: 'string', access: 'R', detail: 'Тип владельца: emitter' },
  { name: 'enabled', kind: 'property', type: 'boolean', access: 'RW', detail: 'Автоматический выпуск' },
  { name: 'rate', kind: 'property', type: 'number', access: 'RW', detail: 'Частота выпуска', unit: '1/с' },
  { name: 'burst', kind: 'property', type: 'number', access: 'RW', detail: 'Число попыток за срабатывание, 1…32' },
  { name: 'speed', kind: 'property', type: 'number', access: 'RW', detail: 'Начальная скорость вдоль угла генератора', unit: 'м/с' },
  { name: 'omega', kind: 'property', type: 'number', access: 'RW', detail: 'Начальная угловая скорость', unit: 'рад/с' },
  { name: 'ttlEnabled', kind: 'property', type: 'boolean', access: 'RW', detail: 'Включить TTL экземпляров' },
  { name: 'ttl', kind: 'property', type: 'number', access: 'RW', detail: 'Время жизни экземпляров', unit: 'с' },
  { name: 'maxAlive', kind: 'property', type: 'number', access: 'RW', detail: 'Лимит живых экземпляров' },
  { name: 'liveCount', kind: 'property', type: 'number', access: 'R', detail: 'Текущее число живых экземпляров' },
  { name: 'x', kind: 'property', type: 'number', access: 'RW', detail: 'Позиция X', unit: 'м' },
  { name: 'y', kind: 'property', type: 'number', access: 'RW', detail: 'Позиция Y', unit: 'м' },
  { name: 'angle', kind: 'property', type: 'number', access: 'RW', detail: 'Направление выпуска', unit: 'рад' },
  { name: 'template', kind: 'property', type: 'BodyDescription', access: 'RW', detail: 'Шаблон будущих экземпляров. В onEmit менять нельзя' },
  { name: 'fire', kind: 'method', type: 'number', access: 'R', detail: 'Ручной выпуск. Возвращает число созданных тел', signature: 'fire()', returns: 'number' },
];

const sceneMembers: ApiMember[] = [
  { name: 'id', kind: 'property', type: 'number', access: 'R', detail: 'Идентификатор сцены: 0' },
  { name: 'type', kind: 'property', type: 'string', access: 'R', detail: 'Тип владельца: scene' },
  { name: 'getBody', kind: 'method', type: 'Body | null', access: 'R', detail: 'Тело по id', signature: 'getBody(id)', returns: 'Body | null' },
  { name: 'getFigure', kind: 'method', type: 'Figure | null', access: 'R', detail: 'Фигура по id', signature: 'getFigure(id)', returns: 'Figure | null' },
  { name: 'getJoint', kind: 'method', type: 'Joint | null', access: 'R', detail: 'Соединение по id', signature: 'getJoint(id)', returns: 'Joint | null' },
  { name: 'getEmitter', kind: 'method', type: 'Emitter | null', access: 'R', detail: 'Генератор по id', signature: 'getEmitter(id)', returns: 'Emitter | null' },
  { name: 'createBody', kind: 'method', type: 'Body', access: 'R', detail: 'Создать тело по описанию', signature: 'createBody(description)', returns: 'Body' },
  { name: 'createCircle', kind: 'method', type: 'Body', access: 'R', detail: 'Создать круг. options — поля createBody', signature: 'createCircle(x, y, radius, options?)', returns: 'Body' },
  { name: 'createBox', kind: 'method', type: 'Body', access: 'R', detail: 'Создать прямоугольник. hw/hh — половины сторон', signature: 'createBox(x, y, halfWidth, halfHeight, options?)', returns: 'Body' },
  { name: 'destroy', kind: 'method', type: 'void', access: 'R', detail: 'Удалить тело или список тел', signature: 'destroy(id | Body | Array)', returns: 'void' },
];

const eventMembers: ApiMember[] = [
  { name: 'figure', kind: 'property', type: 'Figure', access: 'R', detail: 'Фигура обработчика' },
  { name: 'body', kind: 'property', type: 'Body', access: 'R', detail: 'Тело фигуры обработчика' },
  { name: 'otherFigure', kind: 'property', type: 'Figure', access: 'R', detail: 'Другая фигура события' },
  { name: 'otherBody', kind: 'property', type: 'Body', access: 'R', detail: 'Другое тело события' },
];

const draftMembers: ApiMember[] = [
  { name: 'kind', kind: 'property', type: '"dynamic" | "static"', access: 'RW', detail: 'Вид создаваемого тела' },
  { name: 'geometry', kind: 'property', type: 'object', access: 'RW', detail: 'Геометрия целиком: circle/box/polygon' },
  { name: 'position', kind: 'property', type: '{x, y}', access: 'RW', detail: 'Позиция рождения', unit: 'м' },
  { name: 'angle', kind: 'property', type: 'number', access: 'RW', detail: 'Угол', unit: 'рад' },
  { name: 'velocity', kind: 'property', type: '{x, y}', access: 'RW', detail: 'Начальная скорость', unit: 'м/с' },
  { name: 'omega', kind: 'property', type: 'number', access: 'RW', detail: 'Начальная угловая скорость', unit: 'рад/с' },
  { name: 'density', kind: 'property', type: 'number', access: 'RW', detail: 'Плотность' },
  { name: 'friction', kind: 'property', type: 'number', access: 'RW', detail: 'Трение' },
  { name: 'restitution', kind: 'property', type: 'number', access: 'RW', detail: 'Восстановление' },
  { name: 'collisionLayers', kind: 'property', type: 'number', access: 'RW', detail: 'Битовая маска 0…65535' },
  { name: 'color', kind: 'property', type: '{r, g, b}', access: 'RW', detail: 'Цвет' },
  { name: 'showBorder', kind: 'property', type: 'boolean', access: 'RW', detail: 'Обводка' },
  { name: 'text', kind: 'property', type: 'string', access: 'RW', detail: 'Подпись' },
  { name: 'sensor', kind: 'property', type: 'boolean', access: 'RW', detail: 'Сенсор' },
  { name: 'contactEvents', kind: 'property', type: 'boolean', access: 'RW', detail: 'События столкновений' },
  { name: 'linearDamping', kind: 'property', type: 'number', access: 'RW', detail: 'Линейное демпфирование' },
  { name: 'angularDamping', kind: 'property', type: 'number', access: 'RW', detail: 'Угловое демпфирование' },
  { name: 'limitRotation', kind: 'property', type: 'boolean', access: 'RW', detail: 'Ограничение вращения круга' },
  { name: 'ttl', kind: 'property', type: 'number', access: 'RW', detail: 'Время жизни', unit: 'с' },
  { name: 'bodyScriptId', kind: 'property', type: 'number', access: 'RW', detail: 'Скрипт создаваемого тела' },
  { name: 'figureScriptId', kind: 'property', type: 'number', access: 'RW', detail: 'Скрипт создаваемой фигуры' },
];

const consoleMembers: ApiMember[] = [
  { name: 'log', kind: 'method', type: 'void', access: 'R', detail: 'Сообщение в консоль', signature: 'log(...args)', returns: 'void' },
  { name: 'warn', kind: 'method', type: 'void', access: 'R', detail: 'Предупреждение', signature: 'warn(...args)', returns: 'void' },
  { name: 'error', kind: 'method', type: 'void', access: 'R', detail: 'Ошибка', signature: 'error(...args)', returns: 'void' },
];

const builtinGlobals: ApiMember[] = [
  { name: 'tick', kind: 'property', type: 'number', access: 'R', detail: 'Номер текущего шага' },
  { name: 'dt', kind: 'property', type: 'number', access: 'R', detail: 'Шаг модельного времени', unit: 'с' },
  { name: 'time', kind: 'property', type: 'number', access: 'R', detail: 'Модельное время начала шага', unit: 'с' },
  { name: 'hz', kind: 'property', type: 'number', access: 'R', detail: 'Частота физики', unit: 'Гц' },
  { name: 'timeScale', kind: 'property', type: 'number', access: 'R', detail: 'Масштаб времени' },
];

export const SCRIPT_HANDLERS: ApiHandler[] = [
  {
    name: 'onStart',
    owners: ['scene', 'body', 'figure', 'revolute', 'weld', 'distance', 'prismatic', 'wheel', 'coupling', 'belt', 'emitter'],
    params: [
      { name: 'owner', type: 'owner' },
      { name: 'state', type: 'state' },
    ],
    detail: 'Первая активация привязки',
    snippet: 'function onStart(${owner}, state) {\n\t${}\n}',
  },
  {
    name: 'onStep',
    owners: ['scene', 'body', 'figure', 'revolute', 'weld', 'distance', 'prismatic', 'wheel', 'coupling', 'belt', 'emitter'],
    params: [
      { name: 'owner', type: 'owner' },
      { name: 'state', type: 'state' },
    ],
    detail: 'Один раз за физический тик, до Box2D',
    snippet: 'function onStep(${owner}, state) {\n\t${}\n}',
  },
  {
    name: 'onEmit',
    owners: ['emitter'],
    params: [
      { name: 'emitter', type: 'emitter' },
      { name: 'draft', type: 'draft' },
      { name: 'state', type: 'state' },
    ],
    detail: 'До создания экземпляра. Верните описание, undefined или null',
    snippet: 'function onEmit(emitter, draft, state) {\n\t${}\n}',
  },
  {
    name: 'onSensorEnter',
    owners: ['figure'],
    params: [
      { name: 'figure', type: 'figure' },
      { name: 'event', type: 'event' },
      { name: 'state', type: 'state' },
    ],
    detail: 'Вход в сенсор',
    snippet: 'function onSensorEnter(figure, event, state) {\n\t${}\n}',
  },
  {
    name: 'onSensorExit',
    owners: ['figure'],
    params: [
      { name: 'figure', type: 'figure' },
      { name: 'event', type: 'event' },
      { name: 'state', type: 'state' },
    ],
    detail: 'Выход из сенсора',
    snippet: 'function onSensorExit(figure, event, state) {\n\t${}\n}',
  },
  {
    name: 'onContactBegin',
    owners: ['figure'],
    params: [
      { name: 'figure', type: 'figure' },
      { name: 'event', type: 'event' },
      { name: 'state', type: 'state' },
    ],
    detail: 'Начало контакта',
    snippet: 'function onContactBegin(figure, event, state) {\n\t${}\n}',
  },
  {
    name: 'onContactEnd',
    owners: ['figure'],
    params: [
      { name: 'figure', type: 'figure' },
      { name: 'event', type: 'event' },
      { name: 'state', type: 'state' },
    ],
    detail: 'Конец контакта',
    snippet: 'function onContactEnd(figure, event, state) {\n\t${}\n}',
  },
];

export type ApiTypeName = 'body' | 'figure' | 'joint' | 'emitter' | 'scene' | 'event' | 'draft' | 'console' | 'global' | 'state';

const jointMembersByKind: Record<string, string[]> = {
  revolute: ['id', 'type', 'kind', 'enableMotor', 'motorSpeed', 'maxMotorForce'],
  weld: ['id', 'type', 'kind'],
  distance: ['id', 'type', 'kind', 'hertz', 'dampingRatio'],
  prismatic: ['id', 'type', 'kind', 'enableMotor', 'motorSpeed', 'maxMotorForce'],
  wheel: ['id', 'type', 'kind', 'enableMotor', 'motorSpeed', 'maxMotorForce', 'hertz', 'dampingRatio'],
  coupling: ['id', 'type', 'kind', 'enableMotor', 'maxMotorForce', 'brake', 'rigidSync'],
  belt: ['id', 'type', 'kind', 'enableMotor', 'maxMotorForce', 'brake', 'rigidSync'],
};

export function membersForType(type: ApiTypeName, ownerKind?: ScriptOwnerKindName): ApiMember[] {
  if (type === 'body') return bodyMembers;
  if (type === 'figure') return figureMembers;
  if (type === 'joint') {
    const allowed = ownerKind ? jointMembersByKind[ownerKind] : undefined;
    return allowed ? jointMembers.filter((member) => allowed.includes(member.name)) : jointMembers;
  }
  if (type === 'emitter') return emitterMembers;
  if (type === 'scene') return sceneMembers;
  if (type === 'event') return eventMembers;
  if (type === 'draft') return draftMembers;
  if (type === 'console') return consoleMembers;
  if (type === 'global') return builtinGlobals;
  return [];
}

export function ownerTypeName(kind: ScriptOwnerKindName): ApiTypeName {
  if (kind === 'scene') return 'scene';
  if (kind === 'body') return 'body';
  if (kind === 'figure') return 'figure';
  if (kind === 'emitter') return 'emitter';
  return 'joint';
}

export function ownerParamName(kind: ScriptOwnerKindName): string {
  return ownerTypeName(kind);
}

export function handlersForOwner(kind: ScriptOwnerKindName): ApiHandler[] {
  return SCRIPT_HANDLERS.filter((handler) => handler.owners.includes(kind));
}

export function findMember(type: ApiTypeName, name: string, ownerKind?: ScriptOwnerKindName): ApiMember | undefined {
  return membersForType(type, ownerKind).find((member) => member.name === name);
}

export const NATIVE_API_NAMES = {
  body: bodyMembers.map((item) => item.name),
  figure: figureMembers.map((item) => item.name),
  joint: jointMembers.map((item) => item.name),
  emitter: emitterMembers.map((item) => item.name),
  scene: sceneMembers.map((item) => item.name),
};
