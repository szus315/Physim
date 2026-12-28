export type EditorTool = 'select' | 'drag' | 'move' | 'rotate' | 'box' | 'circle' | 'delete';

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

export type EditorPreview = PreviewCircle | PreviewBox | null;

export interface EditorOverlayState {
  selectedId: number | null;
  preview: EditorPreview;
  previewLabel: string;
}

export const TOOL_HINTS: Record<EditorTool, string> = {
  select: 'Выделение · ПКМ — свойства',
  drag: 'Физическое перетаскивание',
  move: 'Перемещение · только в паузе',
  rotate: 'Вращение · только в паузе',
  box: 'Прямоугольник · потяните мышью',
  circle: 'Круг · потяните мышью',
  delete: 'Удаление · клик по объекту',
};
