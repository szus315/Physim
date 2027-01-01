import { javascript } from '@codemirror/lang-javascript';
import { HighlightStyle, syntaxHighlighting } from '@codemirror/language';
import { linter, lintGutter, type Diagnostic } from '@codemirror/lint';
import { scriptAssistExtensions } from '../scripts/scriptAssist';
import { handlersForOwner, membersForType, NATIVE_API_NAMES, type ApiTypeName } from '../scripts/apiCatalog';
import { EditorState, Prec } from '@codemirror/state';
import { EditorView, keymap } from '@codemirror/view';
import { tags } from '@lezer/highlight';
import { basicSetup } from 'codemirror';
import { forwardRef, useEffect, useImperativeHandle, useMemo, useRef, useState, type PointerEvent as ReactPointerEvent, type ReactNode } from 'react';
import { createPortal } from 'react-dom';
import {
  SCRIPT_KIND_LABELS,
  SCRIPT_OWNER_KINDS,
  emptyCatalog,
  type ScriptCatalogUi,
  type ScriptGlobalDeclUi,
  type ScriptOwnerKindName,
  type ScriptStateUi,
} from '../scripts/types';

interface DraftMap {
  [scriptId: number]: string;
}

export interface ScriptsPanelHandle {
  hasDrafts: () => boolean;
}

const MONO = 'Consolas, "Cascadia Mono", "Courier New", monospace';

const editorTheme = EditorView.theme(
  {
    '&': {
      height: '100%',
      backgroundColor: '#1c222b',
      color: '#d2dce8',
      fontSize: '13px',
    },
    '&.cm-focused': {
      outline: 'none',
    },
    '.cm-scroller': {
      fontFamily: MONO,
      lineHeight: '22px',
    },
    '.cm-content': {
      caretColor: '#e4ebf3',
      padding: '8px 0 24px',
    },
    '.cm-gutters': {
      backgroundColor: '#202733',
      color: '#6e8093',
      borderRight: '1px solid #2e3743',
    },
    '.cm-activeLine': {
      backgroundColor: '#222b36',
    },
    '.cm-activeLineGutter': {
      backgroundColor: '#222b36',
      color: '#c5d4e4',
    },
    '.cm-selectionBackground, &.cm-focused .cm-selectionBackground, ::selection': {
      backgroundColor: '#54749560',
    },
    '.cm-cursor, .cm-dropCursor': {
      borderLeftColor: '#e4ebf3',
    },
    '.cm-matchingBracket, .cm-nonmatchingBracket': {
      backgroundColor: '#354b61',
      outline: '1px solid #49617a',
    },
    '.cm-tooltip': {
      backgroundColor: '#2c3541',
      color: '#dce3eb',
      border: '1px solid #526173',
    },
    '.cm-tooltip-autocomplete ul li[aria-selected]': {
      backgroundColor: '#354b61',
      color: '#e0e9f1',
    },
    '.cm-tooltip.cm-tooltip-autocomplete > ul > li': {
      color: '#dce3eb',
    },
    '.cm-panels': {
      backgroundColor: '#242b35',
      color: '#dce3eb',
      borderColor: '#3a424e',
    },
    '.cm-panels input, .cm-panels button': {
      backgroundColor: '#1d242d',
      color: '#dce3eb',
      border: '1px solid #414c5b',
    },
    '.cm-searchMatch': {
      backgroundColor: '#3c5a7588',
    },
    '.cm-searchMatch.cm-searchMatch-selected': {
      backgroundColor: '#4b6d8b',
    },
    '.cm-diagnostic': {
      padding: '3px 6px 3px 8px',
    },
    '.cm-diagnostic-error': {
      borderLeft: '3px solid #d7a8a0',
    },
    '.cm-diagnostic-warning': {
      borderLeft: '3px solid #e3c88a',
    },
    '.cm-lintRange-error': {
      backgroundImage: 'none',
      textDecoration: 'underline wavy #d7a8a0',
    },
    '.cm-foldPlaceholder': {
      backgroundColor: '#354b61',
      border: 'none',
      color: '#dce3eb',
    },
  },
  { dark: true },
);

const editorHighlight = HighlightStyle.define([
  { tag: tags.comment, color: '#849e83' },
  { tag: tags.keyword, color: '#c6a5e3' },
  { tag: tags.operator, color: '#d2dce8' },
  { tag: tags.number, color: '#a4c8ad' },
  { tag: tags.string, color: '#c8b589' },
  { tag: tags.bool, color: '#c6a5e3' },
  { tag: tags.null, color: '#c6a5e3' },
  { tag: tags.function(tags.variableName), color: '#e6c58e' },
  { tag: tags.function(tags.propertyName), color: '#e6c58e' },
  { tag: tags.definition(tags.variableName), color: '#e6c58e' },
  { tag: tags.variableName, color: '#d2dce8' },
  { tag: tags.propertyName, color: '#90c0d8' },
  { tag: tags.punctuation, color: '#c5d0dc' },
  { tag: tags.bracket, color: '#c5d0dc' },
]);

function uniqueName(catalog: ScriptCatalogUi, base: string): string {
  let name = base;
  let index = 2;
  while (catalog.scripts.some((script) => script.name === name)) {
    name = `${base} ${index}`;
    index += 1;
  }
  return name;
}

function defaultSource(kind: ScriptOwnerKindName): string {
  const owner =
    kind === 'figure' ? 'figure' : kind === 'scene' ? 'scene' : kind === 'emitter' ? 'emitter' : kind === 'body' ? 'body' : 'joint';
  return `function onStart(${owner}, state) {\n}\n\nfunction onStep(${owner}, state) {\n}\n`;
}

function bindingWord(count: number): string {
  const mod10 = count % 10;
  const mod100 = count % 100;
  if (mod10 === 1 && mod100 !== 11) {
    return `${count} привязка`;
  }
  if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14)) {
    return `${count} привязки`;
  }
  return `${count} привязок`;
}

function scriptWord(count: number): string {
  const mod10 = count % 10;
  const mod100 = count % 100;
  if (mod10 === 1 && mod100 !== 11) {
    return `${count} скрипт`;
  }
  if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14)) {
    return `${count} скрипта`;
  }
  return `${count} скриптов`;
}

export const ScriptsPanel = forwardRef<
  ScriptsPanelHandle,
  {
    openScriptId: number | null;
    onOpenScript: (scriptId: number | null) => void;
    titleHost: HTMLElement | null;
  }
>(function ScriptsPanel({ openScriptId, onOpenScript, titleHost }, ref) {
  const hostRef = useRef<HTMLDivElement | null>(null);
  const viewRef = useRef<EditorView | null>(null);
  const statesRef = useRef(new Map<number, EditorState>());
  const applyDraftRef = useRef<() => Promise<void>>(async () => {});
  const problemsRef = useRef<ScriptStateUi['problems']>([]);
  const pendingJump = useRef<{ scriptId: number; line: number } | null>(null);
  const epochRef = useRef(0);
  const draftsRef = useRef<DraftMap>({});
  const [state, setState] = useState<ScriptStateUi | null>(null);
  const [query, setQuery] = useState('');
  const [filter, setFilter] = useState<'all' | ScriptOwnerKindName>('all');
  const [tabs, setTabs] = useState<number[]>([]);
  const [activeId, setActiveId] = useState<number | null>(null);
  const [drafts, setDrafts] = useState<DraftMap>({});
  const [bottom, setBottom] = useState<'console' | 'problems' | 'global'>('console');
  const [error, setError] = useState('');
  const [applyError, setApplyError] = useState('');
  const [side, setSide] = useState(216);
  const [dock, setDock] = useState(144);
  const [dockCollapsed, setDockCollapsed] = useState(false);
  const [cursor, setCursor] = useState({ line: 1, col: 1 });
  const [reloadToken, setReloadToken] = useState(0);
  const [form, setForm] = useState<null | { mode: 'create' | 'rename'; scriptId?: number; name: string; kind: ScriptOwnerKindName; error: string }>(
    null,
  );
  const [menu, setMenu] = useState<null | { scriptId: number; x: number; y: number }>(null);
  const [globalEdits, setGlobalEdits] = useState<Record<string, string>>({});
  const [helpOpen, setHelpOpen] = useState(false);
  const [helpQuery, setHelpQuery] = useState('');
  const [globalForm, setGlobalForm] = useState<{ name: string; type: ScriptGlobalDeclUi['type']; value: string; error: string } | null>(null);
  const catalog = state?.catalog ? { ...emptyCatalog(), ...state.catalog, globals: state.catalog.globals ?? [] } : emptyCatalog();
  const active = catalog.scripts.find((script) => script.id === activeId) ?? null;
  const draft = active ? (drafts[active.id] ?? active.source) : '';
  const assistRef = useRef({
    ownerKind: 'body' as ScriptOwnerKindName,
    source: '',
    catalogSources: [] as string[],
    declaredGlobals: [] as ScriptGlobalDeclUi[],
    runtimeGlobals: [] as string[],
  });
  assistRef.current = {
    ownerKind: active?.ownerKind ?? 'body',
    source: draft,
    catalogSources: catalog.scripts.map((script) => (script.id === active?.id ? draft : (drafts[script.id] ?? script.source))),
    declaredGlobals: catalog.globals,
    runtimeGlobals: (state?.globals ?? []).filter((field) => !field.builtin).map((field) => field.name),
  };
  const dirty = Boolean(active && draft !== active.source);
  problemsRef.current = state?.problems ?? [];
  draftsRef.current = drafts;

  const refresh = async (): Promise<ScriptStateUi> => {
    const next = await window.physim.getScriptState();
    setState(next);
    return next;
  };

  useImperativeHandle(ref, () => ({
    hasDrafts: () => {
      const current = draftsRef.current;
      const scripts = state?.catalog.scripts ?? [];
      return scripts.some((script) => current[script.id] !== undefined && current[script.id] !== script.source);
    },
  }));

  useEffect(() => {
    void refresh();
    const timer = window.setInterval(() => {
      void refresh();
    }, 250);
    return () => window.clearInterval(timer);
  }, []);

  useEffect(() => {
    const epoch = state?.sceneEpoch ?? 0;
    if (!epoch) {
      return;
    }
    if (epochRef.current && epochRef.current !== epoch) {
      const currentDrafts = draftsRef.current;
      const dirtyNow = Object.keys(currentDrafts).length > 0;
      if (dirtyNow && !window.confirm('Сцена изменилась. Неприменённые черновики скриптов будут сброшены.')) {
        epochRef.current = epoch;
        return;
      }
      setDrafts({});
      statesRef.current.clear();
      setTabs([]);
      setActiveId(null);
      onOpenScript(null);
      setError('');
      setApplyError('');
    }
    epochRef.current = epoch;
  }, [state?.sceneEpoch, onOpenScript]);

  useEffect(() => {
    if (openScriptId && catalog.scripts.some((script) => script.id === openScriptId)) {
      setTabs((current) => (current.includes(openScriptId) ? current : [...current, openScriptId]));
      setActiveId(openScriptId);
    }
  }, [openScriptId, catalog.scripts]);

  useEffect(() => {
    setTabs((current) => current.filter((id) => catalog.scripts.some((script) => script.id === id)));
    if (activeId && !catalog.scripts.some((script) => script.id === activeId)) {
      setActiveId(null);
    }
  }, [catalog.scripts, activeId]);

  const applyCatalog = async (next: ScriptCatalogUi): Promise<{ ok: boolean; error: string }> => {
    const epoch = state?.sceneEpoch ?? 0;
    const result = await window.physim.applyScriptCatalog(next, epoch);
    if (!result.ok) {
      const message = result.error || 'Не удалось применить каталог.';
      setError(message);
      return { ok: false, error: message };
    }
    setError('');
    await refresh();
    return { ok: true, error: '' };
  };

  const applyDraft = async (): Promise<void> => {
    if (!active) {
      return;
    }
    const next: ScriptCatalogUi = {
      ...catalog,
      scripts: catalog.scripts.map((script) => (script.id === active.id ? { ...script, source: draft } : script)),
    };
    const result = await applyCatalog(next);
    if (result.ok) {
      setDrafts((current) => {
        const copy = { ...current };
        delete copy[active.id];
        return copy;
      });
      statesRef.current.delete(active.id);
      setApplyError('');
      setReloadToken((value) => value + 1);
    } else {
      setApplyError(result.error || 'Не удалось применить код.');
    }
  };
  applyDraftRef.current = applyDraft;

  const discardDraft = (): void => {
    if (!active) {
      return;
    }
    setDrafts((current) => {
      const copy = { ...current };
      delete copy[active.id];
      return copy;
    });
    statesRef.current.delete(active.id);
    setApplyError('');
    setReloadToken((value) => value + 1);
  };

  useEffect(() => {
    if (!active) {
      viewRef.current?.destroy();
      viewRef.current = null;
      return;
    }
    if (!hostRef.current) {
      return;
    }
    if (!viewRef.current) {
      viewRef.current = new EditorView({
        parent: hostRef.current,
        state: EditorState.create({ doc: '', extensions: [basicSetup, javascript(), lintGutter()] }),
      });
    }
    const view = viewRef.current;
    const stored = statesRef.current.get(active.id);
    const doc = stored ? stored.doc.toString() : (drafts[active.id] ?? active.source);
    const nextState =
      stored && stored.doc.toString() === doc
        ? stored
        : EditorState.create({
            doc,
            extensions: [
              basicSetup,
              javascript(),
              lintGutter(),
              Prec.highest(editorTheme),
              Prec.highest(syntaxHighlighting(editorHighlight)),
              EditorState.tabSize.of(4),
              ...scriptAssistExtensions(() => assistRef.current),
              linter(() =>
                problemsRef.current
                  .filter((problem) => problem.scriptId === active.id && problem.line > 0)
                  .map((problem) => {
                    const line = view.state.doc.line(Math.min(problem.line, view.state.doc.lines));
                    const diagnostic: Diagnostic = {
                      from: line.from,
                      to: line.to,
                      severity: problem.warning ? 'warning' : 'error',
                      message: problem.message,
                    };
                    return diagnostic;
                  }),
              ),
              keymap.of([
                {
                  key: 'Mod-s',
                  run: () => {
                    void applyDraftRef.current();
                    return true;
                  },
                },
              ]),
              EditorView.updateListener.of((update) => {
                if (update.docChanged) {
                  const text = update.state.doc.toString();
                  setDrafts((current) => ({ ...current, [active.id]: text }));
                  statesRef.current.set(active.id, update.state);
                } else if (update.selectionSet || update.focusChanged) {
                  statesRef.current.set(active.id, update.state);
                }
                if (update.selectionSet || update.docChanged) {
                  const head = update.state.selection.main.head;
                  const line = update.state.doc.lineAt(head);
                  setCursor({ line: line.number, col: head - line.from + 1 });
                }
              }),
            ],
          });
    statesRef.current.set(active.id, nextState);
    view.setState(nextState);
    const head = nextState.selection.main.head;
    const line = nextState.doc.lineAt(head);
    setCursor({ line: line.number, col: head - line.from + 1 });
    const jump = pendingJump.current;
    if (jump && jump.scriptId === active.id && jump.line > 0) {
      const target = view.state.doc.line(Math.min(jump.line, view.state.doc.lines));
      view.dispatch({ selection: { anchor: target.from }, scrollIntoView: true });
      view.focus();
      pendingJump.current = null;
    }
  }, [active?.id, active?.source, Boolean(active), reloadToken]);

  useEffect(() => {
    return () => {
      viewRef.current?.destroy();
      viewRef.current = null;
    };
  }, []);

  const visible = useMemo(() => {
    return catalog.scripts.filter((script) => {
      if (filter !== 'all' && script.ownerKind !== filter) {
        return false;
      }
      return script.name.toLowerCase().includes(query.trim().toLowerCase());
    });
  }, [catalog.scripts, filter, query]);

  useEffect(() => {
    viewRef.current?.dispatch({});
  }, [state?.problems]);

  const bindingCount = (scriptId: number): number => catalog.bindings.filter((binding) => binding.scriptId === scriptId).length;

  const isDirty = (scriptId: number): boolean => {
    const script = catalog.scripts.find((item) => item.id === scriptId);
    return Boolean(script && (drafts[scriptId] ?? script.source) !== script.source);
  };

  const openTab = (scriptId: number): void => {
    setTabs((current) => (current.includes(scriptId) ? current : [...current, scriptId]));
    setActiveId(scriptId);
    onOpenScript(scriptId);
    setApplyError('');
  };

  const closeTab = (scriptId: number): void => {
    if (isDirty(scriptId) && !window.confirm('Есть неприменённый черновик. Закрыть вкладку?')) {
      return;
    }
    setDrafts((current) => {
      const copy = { ...current };
      delete copy[scriptId];
      return copy;
    });
    statesRef.current.delete(scriptId);
    setTabs((current) => {
      const next = current.filter((id) => id !== scriptId);
      if (activeId === scriptId) {
        const fallback = next.at(-1) ?? null;
        setActiveId(fallback);
        onOpenScript(fallback);
      }
      return next;
    });
  };

  const openCreate = (): void => {
    const id = catalog.nextScriptId || 1;
    setForm({ mode: 'create', name: uniqueName(catalog, `Скрипт ${id}`), kind: 'body', error: '' });
  };

  const submitForm = (): void => {
    if (!form) {
      return;
    }
    const name = form.name.trim();
    if (!name) {
      setForm({ ...form, error: 'Введите имя скрипта.' });
      return;
    }
    if (catalog.scripts.some((script) => script.name === name && script.id !== form.scriptId)) {
      setForm({ ...form, error: 'Имя уже используется.' });
      return;
    }
    if (form.mode === 'rename' && form.scriptId) {
      void applyCatalog({
        ...catalog,
        scripts: catalog.scripts.map((script) => (script.id === form.scriptId ? { ...script, name } : script)),
      }).then((result) => {
        if (result.ok) {
          setForm(null);
        } else {
          setForm((current) => (current ? { ...current, error: result.error || 'Не удалось переименовать.' } : current));
        }
      });
      return;
    }
    const id = catalog.nextScriptId || 1;
    const script = {
      id,
      name,
      ownerKind: form.kind,
      source: defaultSource(form.kind),
    };
    void applyCatalog({
      ...catalog,
      nextScriptId: id + 1,
      scripts: [...catalog.scripts, script],
      bindings: catalog.bindings,
    }).then((result) => {
      if (result.ok) {
        setForm(null);
        setQuery('');
        setFilter('all');
        openTab(id);
      } else {
        setForm((current) => (current ? { ...current, error: result.error || 'Не удалось создать скрипт.' } : current));
      }
    });
  };

  const deleteScript = (scriptId: number): void => {
    const script = catalog.scripts.find((item) => item.id === scriptId);
    if (!script) {
      return;
    }
    const count = bindingCount(scriptId);
    if (!window.confirm(`Удалить скрипт «${script.name}»? Будет снято привязок: ${count}.`)) {
      return;
    }
    void applyCatalog({
      ...catalog,
      nextScriptId: catalog.nextScriptId,
      scripts: catalog.scripts.filter((item) => item.id !== scriptId),
      bindings: catalog.bindings.filter((binding) => binding.scriptId !== scriptId),
    }).then((result) => {
      if (result.ok) {
        setTabs((current) => current.filter((id) => id !== scriptId));
        setDrafts((current) => {
          const copy = { ...current };
          delete copy[scriptId];
          return copy;
        });
        statesRef.current.delete(scriptId);
        if (activeId === scriptId) {
          setActiveId(null);
          onOpenScript(null);
        }
      }
    });
  };

  const toggleEnabled = (enabled: boolean): void => {
    void window.physim.setScriptsEnabled(enabled, state?.sceneEpoch ?? 0).then(() => refresh());
  };

  const startSideSplit = (event: ReactPointerEvent<HTMLDivElement>): void => {
    event.preventDefault();
    const startX = event.clientX;
    const start = side;
    const move = (next: PointerEvent): void => {
      setSide(Math.max(145, Math.min(340, start + next.clientX - startX)));
    };
    const stop = (): void => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', stop);
    };
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', stop);
  };

  const startDockSplit = (event: ReactPointerEvent<HTMLDivElement>): void => {
    event.preventDefault();
    setDockCollapsed(false);
    const startY = event.clientY;
    const start = dockCollapsed ? 32 : dock;
    const panel = event.currentTarget.parentElement;
    const max = panel ? Math.max(90, panel.clientHeight * 0.55) : 280;
    const move = (next: PointerEvent): void => {
      setDock(Math.max(75, Math.min(max, start + startY - next.clientY)));
    };
    const stop = (): void => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', stop);
    };
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', stop);
  };

  useEffect(() => {
    if (!menu) {
      return;
    }
    const close = (): void => setMenu(null);
    window.addEventListener('pointerdown', close);
    window.addEventListener('keydown', close);
    return () => {
      window.removeEventListener('pointerdown', close);
      window.removeEventListener('keydown', close);
    };
  }, [menu]);

  const titleToggle: ReactNode = (
    <label className="scripts-exec" title="Разрешить выполнение скриптов в этой сцене. Без разрешения сцена загружается, код не запускается.">
      <input type="checkbox" checked={Boolean(state?.permitted)} onChange={(event) => toggleEnabled(event.target.checked)} />
      Выполнение скриптов
    </label>
  );

  const problems = state?.problems ?? [];
  const logs = state?.logs ?? [];

  return (
    <div className="scripts-panel">
      {titleHost ? createPortal(titleToggle, titleHost) : null}
      <div className="scripts-workspace" style={{ gridTemplateColumns: `${side}px 4px minmax(0, 1fr)` }}>
        <aside className="scripts-catalog">
          <div className="scripts-sidehead">
            <strong>Каталог</strong>
            <button type="button" className="scripts-icon" title="Создать скрипт" onClick={openCreate}>
              ＋
            </button>
          </div>
          <div className="scripts-sidetools">
            <label className="scripts-search">
              <input value={query} onChange={(event) => setQuery(event.target.value)} placeholder="Поиск скриптов" aria-label="Поиск скриптов" />
            </label>
            <select
              className="scripts-select"
              value={filter}
              aria-label="Фильтр по типу"
              onChange={(event) => setFilter(event.target.value as 'all' | ScriptOwnerKindName)}
            >
              <option value="all">Все типы</option>
              {SCRIPT_OWNER_KINDS.map((kind) => (
                <option key={kind} value={kind}>
                  {SCRIPT_KIND_LABELS[kind]}
                </option>
              ))}
            </select>
          </div>
          <div className="scripts-list">
            {visible.map((script) => (
              <button
                key={script.id}
                type="button"
                className={`scripts-file${script.id === activeId ? ' selected' : ''}`}
                title={script.name}
                onClick={() => openTab(script.id)}
                onContextMenu={(event) => {
                  event.preventDefault();
                  event.stopPropagation();
                  setMenu({ scriptId: script.id, x: event.clientX, y: event.clientY });
                }}
              >
                <span className="scripts-js">JS</span>
                <span className="scripts-filetext">
                  <span className="scripts-filename">
                    {script.name}
                    {isDirty(script.id) ? ' •' : ''}
                  </span>
                  <span className="scripts-filemeta">{SCRIPT_KIND_LABELS[script.ownerKind]}</span>
                </span>
              </button>
            ))}
            {visible.length === 0 ? <div className="scripts-emptylog">Нет скриптов</div> : null}
          </div>
          <div className="scripts-sidefoot">{scriptWord(catalog.scripts.length)}</div>
        </aside>
        <div className="scripts-splitter" role="separator" aria-label="Ширина каталога" onPointerDown={startSideSplit} />
        <section className={`scripts-main${active ? '' : ' empty-mode'}`}>
          {active ? (
            <>
              <div className="scripts-tabs" role="tablist" aria-label="Открытые скрипты">
                {tabs.map((id) => {
                  const script = catalog.scripts.find((item) => item.id === id);
                  if (!script) {
                    return null;
                  }
                  const tabDirty = isDirty(id);
                  return (
                    <div key={id} className={`scripts-tab${id === activeId ? ' active' : ''}`}>
                      <button type="button" role="tab" aria-selected={id === activeId} onClick={() => openTab(id)}>
                        <span className="scripts-js">JS</span>
                        {script.name}
                      </button>
                      <button
                        type="button"
                        className={`scripts-tab-close${tabDirty ? ' dirty' : ''}`}
                        title="Закрыть вкладку"
                        onClick={() => closeTab(id)}
                      >
                        {tabDirty ? '●' : '×'}
                      </button>
                    </div>
                  );
                })}
              </div>
              <div className="scripts-subbar">
                <span className="scripts-crumb">
                  {SCRIPT_KIND_LABELS[active.ownerKind]} · {bindingWord(bindingCount(active.id))}
                </span>
                <span className="scripts-spacer" />
                <button type="button" className="scripts-minor" disabled={!dirty} onClick={discardDraft} title="Отменить непримененные изменения">
                  Отменить
                </button>
                <button type="button" className="scripts-apply" disabled={!dirty} onClick={() => void applyDraft()} title="Применить (Ctrl+S)">
                  Применить
                </button>
                <button type="button" className="scripts-icon" title="Справка по API" onClick={() => setHelpOpen((value) => !value)}>
                  ?
                </button>
              </div>
              <div ref={hostRef} className="scripts-code" />
              {helpOpen ? (
                <div className="scripts-help">
                  <input value={helpQuery} onChange={(event) => setHelpQuery(event.target.value)} placeholder="Поиск по API" />
                  <div className="scripts-helpbody">
                    {handlersForOwner(active.ownerKind)
                      .filter((handler) => `${handler.name} ${handler.detail}`.toLowerCase().includes(helpQuery.toLowerCase()))
                      .map((handler) => (
                        <p key={handler.name}>
                          <strong>{handler.name}</strong> — {handler.detail}
                        </p>
                      ))}
                    {(['body', 'figure', 'joint', 'emitter', 'scene', 'event', 'draft', 'console', 'global'] as ApiTypeName[])
                      .flatMap((type) => membersForType(type).map((member) => ({ type, member })))
                      .filter((item) => `${item.type}.${item.member.name} ${item.member.detail}`.toLowerCase().includes(helpQuery.toLowerCase()))
                      .map((item) => (
                        <p key={`${item.type}.${item.member.name}`}>
                          <strong>
                            {item.type}.{item.member.name}
                          </strong>{' '}
                          · {item.member.access} {item.member.type} — {item.member.detail}
                        </p>
                      ))}
                    <p className="scripts-helpmeta">Native: body {NATIVE_API_NAMES.body.join(', ')}</p>
                  </div>
                </div>
              ) : null}
              <div className="scripts-status">
                <span>JavaScript</span>
                <span className="scripts-spacer" />
                {dirty ? <span className="scripts-draft">Черновик</span> : null}
                {applyError ? <span className="scripts-apply-error">{applyError}</span> : null}
                <span>
                  Стр. {cursor.line}, стлб. {cursor.col}
                </span>
              </div>
            </>
          ) : (
            <div className="scripts-empty">
              <strong>Выберите скрипт</strong>
              <p>Откройте скрипт из каталога или создайте новый.</p>
              <button type="button" className="scripts-apply" onClick={openCreate}>
                ＋ Создать скрипт
              </button>
            </div>
          )}
          {error ? <p className="scripts-error">{error}</p> : null}
        </section>
      </div>
      <div className="scripts-bottomsplit" role="separator" aria-label="Высота консоли" onPointerDown={startDockSplit} />
      <section className={`scripts-bottom${dockCollapsed ? ' collapsed' : ''}`} style={{ height: dockCollapsed ? 32 : dock }}>
        <div className="scripts-bottomhead">
          {(
            [
              ['console', 'Консоль'],
              ['problems', 'Проблемы'],
              ['global', 'Global'],
            ] as const
          ).map(([id, label]) => (
            <button
              key={id}
              type="button"
              role="tab"
              aria-selected={bottom === id}
              className={`scripts-paneltab${bottom === id ? ' active' : ''}`}
              onClick={() => {
                setBottom(id);
                setDockCollapsed(false);
              }}
            >
              {label}
              {id === 'problems' ? <span className="scripts-badge">{problems.length}</span> : null}
            </button>
          ))}
          <span className="scripts-spacer" />
          <div className="scripts-bottomtools">
            {bottom === 'console' ? (
              <button type="button" className="scripts-minor" onClick={() => void window.physim.clearScriptLogs().then(() => refresh())}>
                Очистить
              </button>
            ) : null}
            <button
              type="button"
              className="scripts-icon"
              title={dockCollapsed ? 'Развернуть панель' : 'Свернуть панель'}
              onClick={() => setDockCollapsed((value) => !value)}
            >
              {dockCollapsed ? '⌃' : '⌄'}
            </button>
          </div>
        </div>
        {dockCollapsed ? null : bottom === 'console' ? (
          <div className="scripts-log">
            {logs.length === 0 ? <div className="scripts-emptylog">Консоль пуста</div> : null}
            {logs.map((entry, index) => (
              <button
                key={`${entry.tick}-${index}`}
                type="button"
                className={`scripts-logrow log-${entry.level}`}
                onClick={() => {
                  if (entry.scriptId) {
                    openTab(entry.scriptId);
                  }
                }}
              >
                <span className="scripts-logtime">[{entry.time.toFixed(3)}]</span>
                <span className="scripts-logsource">{entry.scriptName || 'Система'}</span>
                <span className="scripts-logmsg">{entry.message}</span>
              </button>
            ))}
          </div>
        ) : bottom === 'problems' ? (
          <div className="scripts-log">
            {problems.length === 0 ? <div className="scripts-emptylog">Нет диагностических сообщений</div> : null}
            {problems.map((problem, index) => (
              <button
                key={`${problem.scriptId}-${index}`}
                type="button"
                className={`scripts-problem${problem.warning ? ' warn' : ''}`}
                onClick={() => {
                  pendingJump.current = { scriptId: problem.scriptId, line: problem.line };
                  openTab(problem.scriptId);
                }}
              >
                {problem.scriptName}
                {problem.line > 0 ? `:${problem.line}` : ''}: {problem.message}
              </button>
            ))}
          </div>
        ) : (
          <div className="scripts-global">
            <div className="scripts-globaltools">
              <button type="button" className="scripts-minor" onClick={() => setGlobalForm({ name: '', type: 'number', value: '0', error: '' })}>
                Добавить
              </button>
            </div>
            {globalForm ? (
              <form
                className="scripts-globalform"
                onSubmit={(event) => {
                  event.preventDefault();
                  const name = globalForm.name.trim();
                  if (
                    !/^[A-Za-z_$][A-Za-z0-9_$]*$/.test(name) ||
                    ['tick', 'dt', 'time', 'hz', 'timeScale', 'constructor', 'prototype', '__proto__', 'eval', 'arguments', 'undefined', 'NaN', 'Infinity'].includes(name)
                  ) {
                    setGlobalForm({ ...globalForm, error: 'Имя недопустимо.' });
                    return;
                  }
                  if (catalog.globals.some((item) => item.name === name)) {
                    setGlobalForm({ ...globalForm, error: 'Имя уже объявлено.' });
                    return;
                  }
                  const nextGlobals = [...catalog.globals, { name, type: globalForm.type, value: globalForm.type === 'null' ? 'null' : globalForm.value }];
                  void applyCatalog({ ...catalog, globals: nextGlobals }).then((result) => {
                    if (result.ok) {
                      setGlobalForm(null);
                    } else {
                      setGlobalForm((current) => (current ? { ...current, error: result.error } : current));
                    }
                  });
                }}
              >
                <input value={globalForm.name} onChange={(event) => setGlobalForm({ ...globalForm, name: event.target.value })} placeholder="имя" />
                <select
                  value={globalForm.type}
                  onChange={(event) => setGlobalForm({ ...globalForm, type: event.target.value as ScriptGlobalDeclUi['type'] })}
                >
                  <option value="number">number</option>
                  <option value="boolean">boolean</option>
                  <option value="string">string</option>
                  <option value="null">null</option>
                </select>
                {globalForm.type === 'null' ? null : (
                  <input value={globalForm.value} onChange={(event) => setGlobalForm({ ...globalForm, value: event.target.value })} placeholder="начальное" />
                )}
                <button type="submit" className="scripts-apply">
                  OK
                </button>
                <button type="button" className="scripts-minor" onClick={() => setGlobalForm(null)}>
                  Отмена
                </button>
                {globalForm.error ? <span className="scripts-error">{globalForm.error}</span> : null}
              </form>
            ) : null}
            <table className="scripts-vars">
              <thead>
                <tr>
                  <td>Имя</td>
                  <td>Начальное</td>
                  <td>Текущее</td>
                  <td />
                </tr>
              </thead>
              <tbody>
                {(state?.globals ?? []).map((field) => (
                  <tr key={field.name}>
                    <td>global.{field.name}</td>
                    <td>
                      {field.builtin ? (
                        '—'
                      ) : field.declared ? (
                        <input
                          defaultValue={field.initial ?? ''}
                          onBlur={(event) => {
                            const value = event.target.value;
                            const decl = catalog.globals.find((item) => item.name === field.name);
                            if (!decl || decl.value === value) {
                              return;
                            }
                            void applyCatalog({
                              ...catalog,
                              globals: catalog.globals.map((item) => (item.name === field.name ? { ...item, value } : item)),
                            });
                          }}
                        />
                      ) : (
                        '—'
                      )}
                    </td>
                    <td>
                      {field.builtin ? (
                        field.value
                      ) : (
                        <input
                          value={globalEdits[field.name] ?? field.value}
                          onFocus={() => {
                            setGlobalEdits((current) => ({ ...current, [field.name]: current[field.name] ?? field.value }));
                          }}
                          onChange={(event) => {
                            const value = event.target.value;
                            setGlobalEdits((current) => ({ ...current, [field.name]: value }));
                          }}
                          onBlur={(event) => {
                            const value = event.target.value;
                            void window.physim.setScriptGlobal(field.name, value).then(() => {
                              setGlobalEdits((current) => {
                                const copy = { ...current };
                                delete copy[field.name];
                                return copy;
                              });
                              return refresh();
                            });
                          }}
                        />
                      )}
                    </td>
                    <td>
                      {field.builtin ? (
                        'Только чтение'
                      ) : field.declared ? (
                        <>
                          <button
                            type="button"
                            className="scripts-minor"
                            onClick={() => {
                              const decl = catalog.globals.find((item) => item.name === field.name);
                              if (decl) {
                                void window.physim.setScriptGlobal(field.name, decl.value).then(() => refresh());
                              }
                            }}
                          >
                            К текущему
                          </button>
                          <button
                            type="button"
                            className="scripts-minor"
                            onClick={() => {
                              if (!window.confirm(`Удалить объявление global.${field.name}? Текущее значение runtime останется.`)) {
                                return;
                              }
                              void applyCatalog({ ...catalog, globals: catalog.globals.filter((item) => item.name !== field.name) });
                            }}
                          >
                            Удалить
                          </button>
                        </>
                      ) : (
                        'Runtime'
                      )}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </section>
      {form ? (
        <div className="scripts-form-backdrop" onPointerDown={() => setForm(null)}>
          <form
            className="scripts-form"
            onPointerDown={(event) => event.stopPropagation()}
            onSubmit={(event) => {
              event.preventDefault();
              submitForm();
            }}
          >
            <h3>{form.mode === 'rename' ? 'Переименовать скрипт' : 'Новый скрипт'}</h3>
            <label>
              Имя
              <input
                autoFocus
                value={form.name}
                onChange={(event) => setForm({ ...form, name: event.target.value, error: '' })}
              />
            </label>
            {form.mode === 'create' ? (
              <label>
                Тип
                <select
                  className="scripts-select"
                  value={form.kind}
                  onChange={(event) => setForm({ ...form, kind: event.target.value as ScriptOwnerKindName })}
                >
                  {SCRIPT_OWNER_KINDS.map((kind) => (
                    <option key={kind} value={kind}>
                      {SCRIPT_KIND_LABELS[kind]}
                    </option>
                  ))}
                </select>
              </label>
            ) : null}
            {form.error ? <p className="scripts-error">{form.error}</p> : null}
            <div className="scripts-form-actions">
              <button type="button" className="scripts-minor" onClick={() => setForm(null)}>
                Отмена
              </button>
              <button type="submit" className="scripts-apply">
                {form.mode === 'rename' ? 'Сохранить' : 'Создать'}
              </button>
            </div>
          </form>
        </div>
      ) : null}
      {menu
        ? createPortal(
            <div
              className="scripts-menu"
              style={{ left: Math.min(menu.x, window.innerWidth - 170), top: Math.min(menu.y, window.innerHeight - 90) }}
              onPointerDown={(event) => event.stopPropagation()}
            >
              <button
                type="button"
                onClick={() => {
                  const script = catalog.scripts.find((item) => item.id === menu.scriptId);
                  setMenu(null);
                  if (script) {
                    setForm({ mode: 'rename', scriptId: script.id, name: script.name, kind: script.ownerKind, error: '' });
                  }
                }}
              >
                Переименовать
              </button>
              <button
                type="button"
                className="danger"
                onClick={() => {
                  const id = menu.scriptId;
                  setMenu(null);
                  deleteScript(id);
                }}
              >
                Удалить
              </button>
            </div>,
            document.body,
          )
        : null}
    </div>
  );
});
