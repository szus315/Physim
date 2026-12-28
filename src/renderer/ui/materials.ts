export interface MaterialPreset {
  id: string;
  name: string;
  color: string;
  density: number;
  friction: number;
  restitution: number;
}

export const MATERIAL_PRESETS: MaterialPreset[] = [
  { id: 'default', name: 'Стандартный', color: '#9ca7b4', density: 1, friction: 0.5, restitution: 0.2 },
  { id: 'glass', name: 'Стекло', color: '#a8d7e7', density: 2.5, friction: 0.2, restitution: 0.1 },
  { id: 'gold', name: 'Золото', color: '#d8b456', density: 19.3, friction: 0.4, restitution: 0.1 },
  { id: 'ice', name: 'Лёд', color: '#9cd8ef', density: 0.92, friction: 0.05, restitution: 0.1 },
  { id: 'rubber', name: 'Резина', color: '#565b65', density: 1.1, friction: 0.9, restitution: 0.8 },
  { id: 'steel', name: 'Сталь', color: '#aeb6c4', density: 7.85, friction: 0.5, restitution: 0.15 },
  { id: 'stone', name: 'Камень', color: '#9f958c', density: 2.6, friction: 0.7, restitution: 0.1 },
  { id: 'wood', name: 'Дерево', color: '#c89762', density: 0.7, friction: 0.5, restitution: 0.3 },
];
