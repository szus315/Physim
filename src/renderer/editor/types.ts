import type { StaticJoint } from '../protocol';

export type EditorTool =
  | 'drag'
  | 'move'
  | 'rotate'
  | 'box'
  | 'circle'
  | 'polygon'
  | 'delete'
  | 'hinge'
  | 'weld'
  | 'spring'
  | 'guide'
  | 'suspension'
  | 'generator';

export type BodyKindUi = 0 | 1;

export interface PreviewCircle {
  kind: 'circle';
  x: number;
  y: number;
  radius: number;
}

export interface PreviewBox {
  kind: 'box';
  x: number;
  y: number;
  halfWidth: number;
  halfHeight: number;
}

export interface PreviewPolygon {
  kind: 'polygon';
  points: Array<{ x: number; y: number }>;
  cursor: { x: number; y: number } | null;
}

export interface PreviewJoint {
  kind: 'joint';
  jointKind: 'revolute' | 'weld' | 'distance' | 'prismatic' | 'wheel';
  ax: number;
  ay: number;
  bx: number;
  by: number;
  axisX: number;
  axisY: number;
  restLength: number;
  spring: boolean;
  highlightIds: number[];
}

export interface PreviewMarquee {
  kind: 'marquee';
  x0: number;
  y0: number;
  x1: number;
  y1: number;
}

export type EditorPreview = PreviewCircle | PreviewBox | PreviewPolygon | PreviewJoint | PreviewMarquee | null;

export interface EditorOverlayState {
  selectedBodies: number[];
  selectedFigureId?: number | null;
  selectedJoints: number[];
  preview: EditorPreview;
  previewLabel: string;
  joints: StaticJoint[];
  showJoints: boolean;
  gridStep?: number;
  selectedSpringEnd?: 'A' | 'B' | null;
  springHandlePreview?: { jointId: number; ax: number; ay: number; bx: number; by: number } | null;
  emitters?: import('../protocol').StaticEmitter[];
  selectedEmitters?: number[];
}

export const TOOL_HINTS: Record<EditorTool, string> = {
  drag: 'Выделение и перетаскивание · Ctrl/Shift — группа · рамка на пустом месте',
  move: 'Перемещение группы · только в паузе',
  rotate: 'Поворот группы вокруг центра · только в паузе',
  box: 'Прямоугольник · потяните мышью',
  circle: 'Круг · потяните мышью',
  polygon: 'Полигон · клики добавляют вершины · клик у первой точки или Enter закрывает · на паузе ЛКМ двигает, ПКМ вращает выделенное тело · Alt начинает поверх тела · Backspace убирает вершину · Esc отменяет',
  delete: 'Удаление · клик по объекту',
  hinge: 'Шарнир · один клик по телу или пересечению',
  weld: 'Склейка · один клик по телу или пересечению',
  spring: 'Пружина · две точки или протяните, можно начать с мира',
  guide: 'Направляющая · две точки или протяните, затем ось',
  suspension: 'Подвеска · две точки или протяните, затем ось',
  generator: 'Генератор · клик ставит точку выпуска',
};

export function isJointTool(tool: EditorTool): boolean {
  return tool === 'hinge' || tool === 'weld' || tool === 'spring' || tool === 'guide' || tool === 'suspension';
}
