import type { StaticJoint } from '../protocol';

export type EditorTool =
  | 'select'
  | 'drag'
  | 'move'
  | 'rotate'
  | 'box'
  | 'circle'
  | 'delete'
  | 'hinge'
  | 'weld'
  | 'spring'
  | 'guide'
  | 'suspension';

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

export interface PreviewJoint {
  kind: 'joint';
  jointKind: 'revolute' | 'weld' | 'distance' | 'prismatic' | 'wheel';
  ax: number;
  ay: number;
  bx: number;
  by: number;
  axisX: number;
  axisY: number;
}

export type EditorPreview = PreviewCircle | PreviewBox | PreviewJoint | null;

export interface EditorOverlayState {
  selectedId: number | null;
  selectedJointId: number | null;
  preview: EditorPreview;
  previewLabel: string;
  joints: StaticJoint[];
  showJoints: boolean;
}

export const TOOL_HINTS: Record<EditorTool, string> = {
  select: 'Выделение · ПКМ — свойства',
  drag: 'Физическое перетаскивание',
  move: 'Перемещение · только в паузе',
  rotate: 'Вращение · только в паузе',
  box: 'Прямоугольник · потяните мышью',
  circle: 'Круг · потяните мышью',
  delete: 'Удаление · клик по объекту',
  hinge: 'Шарнир · тело, затем тело или мир',
  weld: 'Склейка · тело, затем тело или мир',
  spring: 'Пружина · две точки крепления',
  guide: 'Направляющая · точки и ось',
  suspension: 'Подвеска · точки и ось',
};

export function isJointTool(tool: EditorTool): boolean {
  return tool === 'hinge' || tool === 'weld' || tool === 'spring' || tool === 'guide' || tool === 'suspension';
}
