import type { StaticBody, StaticJoint } from '../protocol';

export interface SelectionContext {
  bodies: StaticBody[];
  joints: StaticJoint[];
  bodyIds: number[];
  jointIds: number[];
  convertBlocked: boolean;
  flipBlocked: boolean;
  paused: boolean;
  compound: boolean;
  selectedFigureId?: number | null;
  beltReady?: boolean;
}

export type ContextMenuGroup = 'main' | 'selection' | 'geometry';

export interface ContextAction {
  key: string;
  label: string;
  group: ContextMenuGroup;
  shortcut?: string;
  attachId?: string;
  available: (selection: SelectionContext) => boolean;
}

export function bodiesOnly(selection: SelectionContext): boolean {
  return selection.bodyIds.length > 0 && selection.jointIds.length === 0;
}

export function jointsOnly(selection: SelectionContext): boolean {
  return selection.jointIds.length > 0 && selection.bodyIds.length === 0;
}

export function mixedSelection(selection: SelectionContext): boolean {
  return selection.bodyIds.length > 0 && selection.jointIds.length > 0;
}

function selectedFigure(selection: SelectionContext): StaticBody | undefined {
  return selection.selectedFigureId
    ? selection.bodies.find((body) => body.id === selection.selectedFigureId)
    : undefined;
}

export function allCircles(selection: SelectionContext): boolean {
  const figure = selectedFigure(selection);
  if (figure) {
    return bodiesOnly(selection) && figure.shape === 0;
  }
  return bodiesOnly(selection) && selection.bodies.length > 0 && selection.bodies.every((body) => body.shape === 0);
}

export function allBoxes(selection: SelectionContext): boolean {
  const figure = selectedFigure(selection);
  if (figure) {
    return bodiesOnly(selection) && figure.shape === 1;
  }
  return bodiesOnly(selection) && selection.bodies.length > 0 && selection.bodies.every((body) => body.shape === 1);
}

export function canCreateCoupling(selection: SelectionContext): boolean {
  return bodiesOnly(selection) && selection.bodyIds.length === 2 && selection.bodies.some((body) => body.kind === 0);
}

export function canCreateBelt(selection: SelectionContext): boolean {
  return canCreateCoupling(selection) && selection.beltReady === true;
}

export function compatibleJointWindows(selection: SelectionContext): boolean {
  if (selection.joints.length === 0) {
    return false;
  }
  if (jointsOnly(selection)) {
    return true;
  }
  return false;
}

export const CONTEXT_ACTIONS: ContextAction[] = [
  { key: 'delete', label: 'Удалить', group: 'main', shortcut: 'Del', available: (selection) => selection.bodyIds.length + selection.jointIds.length > 0 },
  { key: 'clone', label: 'Клонировать', group: 'main', available: bodiesOnly },
  {
    key: 'merge',
    label: 'Объединить в одно тело',
    group: 'main',
    available: (selection) => bodiesOnly(selection) && selection.paused && selection.bodyIds.length >= 2,
  },
  {
    key: 'split',
    label: 'Разъединить на фигуры',
    group: 'main',
    available: (selection) => bodiesOnly(selection) && selection.paused && selection.bodyIds.length === 1 && selection.compound,
  },
  { key: 'select-all', label: 'Выделить всё', group: 'selection', available: () => true },
  { key: 'select-none', label: 'Снять выделение', group: 'selection', available: () => true },
  { key: 'select-invert', label: 'Инвертировать', group: 'selection', available: () => true },
  { key: 'appearance', label: 'Внешний вид', group: 'main', attachId: 'appearance', available: bodiesOnly },
  { key: 'text', label: 'Текст', group: 'main', attachId: 'text', available: allBoxes },
  { key: 'material', label: 'Материал', group: 'main', attachId: 'material', available: bodiesOnly },
  { key: 'layers', label: 'Слои столкновений', group: 'main', attachId: 'layers', available: bodiesOnly },
  { key: 'sensor', label: 'Сенсор', group: 'main', attachId: 'sensor', available: bodiesOnly },
  { key: 'lifetime', label: 'Время жизни', group: 'main', attachId: 'lifetime', available: bodiesOnly },
  {
    key: 'scripts',
    label: 'Скрипты',
    group: 'main',
    available: (selection) => bodiesOnly(selection) || jointsOnly(selection),
  },
  {
    key: 'make-emitter',
    label: 'Создать генератор из объекта',
    group: 'main',
    available: (selection) => bodiesOnly(selection) && selection.bodyIds.length === 1 && !selection.compound,
  },
  { key: 'circle', label: 'Круг', group: 'main', attachId: 'circle', available: allCircles },
  { key: 'velocity', label: 'Скорости', group: 'main', available: bodiesOnly },
  { key: 'info', label: 'Информация', group: 'main', available: (selection) => selection.bodyIds.length + selection.jointIds.length > 0 },
  { key: 'coupling', label: 'Муфта', group: 'main', available: canCreateCoupling },
  { key: 'belt', label: 'Ременная передача', group: 'main', available: canCreateBelt },
  { key: 'joint-props', label: 'Свойства', group: 'main', available: compatibleJointWindows },
  { key: 'joint-appearance', label: 'Внешний вид', group: 'main', available: compatibleJointWindows },
  {
    key: 'pin',
    label: 'Прикрепить к фону',
    group: 'geometry',
    available: (selection) => bodiesOnly(selection) && selection.bodies.some((body) => body.kind !== 1),
  },
  {
    key: 'unpin',
    label: 'Открепить от фона',
    group: 'geometry',
    available: (selection) => bodiesOnly(selection) && selection.bodies.length > 0 && selection.bodies.every((body) => body.kind === 1),
  },
  { key: 'weld-group', label: 'Склеить вместе', group: 'geometry', available: (selection) => bodiesOnly(selection) && selection.bodyIds.length >= 2 },
  { key: 'center-hinge', label: 'Добавить центральный шарнир', group: 'geometry', available: bodiesOnly },
  {
    key: 'to-circle',
    label: 'Преобразовать в круг',
    group: 'geometry',
    available: (selection) => bodiesOnly(selection) && !selection.convertBlocked,
  },
  {
    key: 'to-box',
    label: 'Преобразовать в прямоугольник',
    group: 'geometry',
    available: (selection) => bodiesOnly(selection) && !selection.convertBlocked,
  },
  {
    key: 'flip-h',
    label: 'Отразить по горизонтали',
    group: 'geometry',
    available: (selection) => bodiesOnly(selection) && !selection.flipBlocked,
  },
  {
    key: 'flip-v',
    label: 'Отразить по вертикали',
    group: 'geometry',
    available: (selection) => bodiesOnly(selection) && !selection.flipBlocked,
  },
];

export function availableActions(selection: SelectionContext, group?: ContextMenuGroup): ContextAction[] {
  return CONTEXT_ACTIONS.filter((action) => (group ? action.group === group : true) && action.available(selection));
}

export function selectionTitle(selection: SelectionContext): string {
  if (mixedSelection(selection)) {
    return 'Смешанное выделение';
  }
  if (jointsOnly(selection)) {
    return selection.jointIds.length > 1 ? 'Соединения' : 'Соединение';
  }
  if (selection.bodyIds.length > 1) {
    return allCircles(selection) ? 'Группа кругов' : allBoxes(selection) ? 'Группа прямоугольников' : 'Группа тел';
  }
  if (selection.selectedFigureId) {
    return 'Фигура';
  }
  return selection.compound ? 'Составное тело' : 'Тело';
}
