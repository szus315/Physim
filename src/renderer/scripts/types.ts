export const SCRIPT_OWNER_KINDS = [
  'scene',
  'body',
  'figure',
  'revolute',
  'weld',
  'distance',
  'prismatic',
  'wheel',
  'coupling',
  'belt',
  'emitter',
] as const;

export type ScriptOwnerKindName = (typeof SCRIPT_OWNER_KINDS)[number];

export interface ScriptResourceUi {
  id: number;
  name: string;
  ownerKind: ScriptOwnerKindName;
  source: string;
}

export interface ScriptBindingUi {
  ownerKind: ScriptOwnerKindName;
  ownerId: number;
  scriptId: number;
  enabled: boolean;
}

export interface ScriptGlobalDeclUi {
  name: string;
  type: 'number' | 'boolean' | 'string' | 'null';
  value: string;
}

export interface ScriptCatalogUi {
  nextScriptId: number;
  scripts: ScriptResourceUi[];
  bindings: ScriptBindingUi[];
  globals: ScriptGlobalDeclUi[];
}

export interface ScriptLogUi {
  tick: number;
  time: number;
  scriptId: number;
  scriptName: string;
  ownerKind: string;
  ownerId: number;
  level: number;
  message: string;
  line: number;
}

export interface ScriptProblemUi {
  scriptId: number;
  scriptName: string;
  ownerKind: string;
  ownerId: number;
  message: string;
  line: number;
  warning: boolean;
}

export interface ScriptGlobalUi {
  name: string;
  type: string;
  value: string;
  builtin: boolean;
  declared?: boolean;
  initial?: string;
}

export interface ScriptStateUi {
  catalog: ScriptCatalogUi;
  logs: ScriptLogUi[];
  problems: ScriptProblemUi[];
  globals: ScriptGlobalUi[];
  sceneEpoch: number;
  permitted: boolean;
}

export const SCRIPT_KIND_LABELS: Record<ScriptOwnerKindName, string> = {
  scene: 'Сцена',
  body: 'Тело',
  figure: 'Фигура',
  revolute: 'Шарнир',
  weld: 'Склейка',
  distance: 'Пружина',
  prismatic: 'Муфта линейная',
  wheel: 'Колесо',
  coupling: 'Муфта',
  belt: 'Ремень',
  emitter: 'Генератор',
};

export function emptyCatalog(): ScriptCatalogUi {
  return { nextScriptId: 1, scripts: [], bindings: [], globals: [] };
}

export function jointKindName(kind: number): ScriptOwnerKindName {
  if (kind === 1) {
    return 'weld';
  }
  if (kind === 2) {
    return 'distance';
  }
  if (kind === 3) {
    return 'prismatic';
  }
  if (kind === 4) {
    return 'wheel';
  }
  if (kind === 5) {
    return 'coupling';
  }
  if (kind === 6) {
    return 'belt';
  }
  return 'revolute';
}
