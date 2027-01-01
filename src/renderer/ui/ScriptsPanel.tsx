import { javascript } from '@codemirror/lang-javascript';
import { linter, lintGutter, type Diagnostic } from '@codemirror/lint';
import { EditorState } from '@codemirror/state';
import { EditorView, keymap } from '@codemirror/view';
import { basicSetup } from 'codemirror';
import { useEffect, useMemo, useRef, useState } from 'react';
import {
  SCRIPT_KIND_LABELS,
  SCRIPT_OWNER_KINDS,
  emptyCatalog,
  type ScriptCatalogUi,
  type ScriptOwnerKindName,
  type ScriptStateUi,
} from '../scripts/types';

interface DraftMap {
  [scriptId: number]: string;
}

function uniqueName(catalog: ScriptCatalogUi, base: string): string {
  let name = base;
  let index = 2;
  while (catalog.scripts.some((script) => script.name === name)) {
    name = `${base} ${index}`;
    index += 1;
  }
  return name;
}

export function ScriptsPanel({
  openScriptId,
  onOpenScript,
}: {
  openScriptId: number | null;
  onOpenScript: (scriptId: number | null) => void;
}) {
  const hostRef = useRef<HTMLDivElement | null>(null);
  const viewRef = useRef<EditorView | null>(null);
  const statesRef = useRef(new Map<number, EditorState>());
  const applyDraftRef = useRef<() => Promise<void>>(async () => {});
  const problemsRef = useRef<ScriptStateUi['problems']>([]);
  const [state, setState] = useState<ScriptStateUi | null>(null);
  const [query, setQuery] = useState('');
  const [filter, setFilter] = useState<'all' | ScriptOwnerKindName>('all');
  const [tabs, setTabs] = useState<number[]>([]);
  const [activeId, setActiveId] = useState<number | null>(null);
  const [drafts, setDrafts] = useState<DraftMap>({});
  const [createKind, setCreateKind] = useState<ScriptOwnerKindName>('body');
  const [bottom, setBottom] = useState<'console' | 'problems' | 'global'>('console');
  const [rename, setRename] = useState('');
  const [error, setError] = useState('');
  const catalog = state?.catalog ?? emptyCatalog();
  const active = catalog.scripts.find((script) => script.id === activeId) ?? null;
  const draft = active ? (drafts[active.id] ?? active.source) : '';
  const dirty = Boolean(active && draft !== active.source);
  problemsRef.current = state?.problems ?? [];

  const refresh = async (): Promise<ScriptStateUi> => {
    const next = await window.physim.getScriptState();
    setState(next);
    return next;
  };

  useEffect(() => {
    void refresh();
    const timer = window.setInterval(() => {
      void refresh();
    }, 250);
    return () => window.clearInterval(timer);
  }, []);

  useEffect(() => {
    if (openScriptId && catalog.scripts.some((script) => script.id === openScriptId)) {
      setTabs((current) => (current.includes(openScriptId) ? current : [...current, openScriptId]));
      setActiveId(openScriptId);
    }
  }, [openScriptId, catalog.scripts]);

  const applyCatalog = async (next: ScriptCatalogUi): Promise<boolean> => {
    const epoch = state?.sceneEpoch ?? 0;
    const result = await window.physim.applyScriptCatalog(next, epoch);
    if (!result.ok) {
      setError(result.error || 'Не удалось применить каталог.');
      return false;
    }
    setError('');
    await refresh();
    return true;
  };

  const applyDraft = async (): Promise<void> => {
    if (!active) {
      return;
    }
    const next: ScriptCatalogUi = {
      ...catalog,
      scripts: catalog.scripts.map((script) => (script.id === active.id ? { ...script, source: draft } : script)),
    };
    if (await applyCatalog(next)) {
      setDrafts((current) => {
        const copy = { ...current };
        delete copy[active.id];
        return copy;
      });
      statesRef.current.delete(active.id);
    }
  };
  applyDraftRef.current = applyDraft;

  useEffect(() => {
    if (!hostRef.current) {
      return;
    }
    if (!viewRef.current) {
      viewRef.current = new EditorView({
        parent: hostRef.current,
        state: EditorState.create({ doc: '', extensions: [basicSetup, javascript(), lintGutter()] }),
      });
    }
    return () => {
      viewRef.current?.destroy();
      viewRef.current = null;
    };
  }, []);

  useEffect(() => {
    const view = viewRef.current;
    if (!view || !active) {
      return;
    }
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
                if (!update.docChanged) {
                  return;
                }
                const text = update.state.doc.toString();
                setDrafts((current) => ({ ...current, [active.id]: text }));
                statesRef.current.set(active.id, update.state);
              }),
            ],
          });
    statesRef.current.set(active.id, nextState);
    view.setState(nextState);
  }, [active?.id, active?.source]);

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

  const openTab = (scriptId: number): void => {
    setTabs((current) => (current.includes(scriptId) ? current : [...current, scriptId]));
    setActiveId(scriptId);
    onOpenScript(scriptId);
    const script = catalog.scripts.find((item) => item.id === scriptId);
    setRename(script?.name ?? '');
  };

  return (
    <div className="scripts-panel">
      <div className="scripts-toolbar">
        <label className="check">
          <input
            type="checkbox"
            checked={Boolean(state?.permitted)}
            onChange={(event) => {
              void window.physim.setScriptsEnabled(event.target.checked, state?.sceneEpoch ?? 0).then(() => refresh());
            }}
          />
          Разрешить выполнение скриптов
        </label>
        <span className="muted">Без разрешения сцена загружается, код не запускается.</span>
      </div>
      <div className="scripts-main">
        <aside className="scripts-catalog">
          <input value={query} onChange={(event) => setQuery(event.target.value)} placeholder="Поиск" />
          <select value={filter} onChange={(event) => setFilter(event.target.value as 'all' | ScriptOwnerKindName)}>
            <option value="all">Все типы</option>
            {SCRIPT_OWNER_KINDS.map((kind) => (
              <option key={kind} value={kind}>
                {SCRIPT_KIND_LABELS[kind]}
              </option>
            ))}
          </select>
          <div className="scripts-create">
            <select value={createKind} onChange={(event) => setCreateKind(event.target.value as ScriptOwnerKindName)}>
              {SCRIPT_OWNER_KINDS.map((kind) => (
                <option key={kind} value={kind}>
                  {SCRIPT_KIND_LABELS[kind]}
                </option>
              ))}
            </select>
            <button
              type="button"
              onClick={() => {
                const id = catalog.nextScriptId || 1;
                const script = {
                  id,
                  name: uniqueName(catalog, `Скрипт ${id}`),
                  ownerKind: createKind,
                  source:
                    createKind === 'figure'
                      ? 'function onStart(figure, state) {\n}\n\nfunction onStep(figure, state) {\n}\n'
                      : createKind === 'scene'
                        ? 'function onStart(scene, state) {\n}\n\nfunction onStep(scene, state) {\n}\n'
                        : createKind === 'emitter'
                          ? 'function onStart(emitter, state) {\n}\n\nfunction onStep(emitter, state) {\n}\n'
                          : createKind === 'body'
                            ? 'function onStart(body, state) {\n}\n\nfunction onStep(body, state) {\n}\n'
                            : 'function onStart(joint, state) {\n}\n\nfunction onStep(joint, state) {\n}\n',
                };
                void applyCatalog({
                  nextScriptId: id + 1,
                  scripts: [...catalog.scripts, script],
                  bindings: catalog.bindings,
                }).then((ok) => {
                  if (ok) {
                    openTab(id);
                  }
                });
              }}
            >
              Создать
            </button>
          </div>
          <ul className="scripts-list">
            {visible.map((script) => (
              <li key={script.id}>
                <button type="button" className={script.id === activeId ? 'active' : ''} onClick={() => openTab(script.id)}>
                  <span>{script.name}</span>
                  <small>
                    {SCRIPT_KIND_LABELS[script.ownerKind]} · {bindingCount(script.id)}
                  </small>
                </button>
              </li>
            ))}
          </ul>
        </aside>
        <section className="scripts-editor">
          <div className="scripts-tabs" role="tablist" aria-label="Открытые скрипты">
            {tabs.map((id) => {
              const script = catalog.scripts.find((item) => item.id === id);
              if (!script) {
                return null;
              }
              const tabDirty = (drafts[id] ?? script.source) !== script.source;
              return (
                <button
                  key={id}
                  type="button"
                  role="tab"
                  aria-selected={id === activeId}
                  className={id === activeId ? 'active' : ''}
                  onClick={() => openTab(id)}
                >
                  {script.name}
                  {tabDirty ? ' *' : ''}
                </button>
              );
            })}
          </div>
          {active ? (
            <div className="scripts-editbar">
              <input value={rename} onChange={(event) => setRename(event.target.value)} />
              <button
                type="button"
                onClick={() => {
                  void applyCatalog({
                    ...catalog,
                    scripts: catalog.scripts.map((script) => (script.id === active.id ? { ...script, name: rename.trim() } : script)),
                  });
                }}
              >
                Переименовать
              </button>
              <button type="button" disabled={!dirty} onClick={() => void applyDraft()}>
                Применить
              </button>
              <button
                type="button"
                disabled={!dirty}
                onClick={() => {
                  setDrafts((current) => {
                    const copy = { ...current };
                    delete copy[active.id];
                    return copy;
                  });
                  statesRef.current.delete(active.id);
                  setActiveId(active.id);
                }}
              >
                Отменить
              </button>
              <button
                type="button"
                onClick={() => {
                  const count = bindingCount(active.id);
                  if (!window.confirm(`Удалить скрипт «${active.name}»? Будет снято привязок: ${count}.`)) {
                    return;
                  }
                  void applyCatalog({
                    nextScriptId: catalog.nextScriptId,
                    scripts: catalog.scripts.filter((script) => script.id !== active.id),
                    bindings: catalog.bindings.filter((binding) => binding.scriptId !== active.id),
                  }).then((ok) => {
                    if (ok) {
                      setTabs((current) => current.filter((id) => id !== active.id));
                      setActiveId(null);
                      onOpenScript(null);
                    }
                  });
                }}
              >
                Удалить
              </button>
              {dirty ? <span className="muted">Черновик не применён</span> : null}
            </div>
          ) : (
            <p className="muted">Выберите или создайте скрипт.</p>
          )}
          <div ref={hostRef} className="scripts-code" />
          {error ? <p className="error">{error}</p> : null}
        </section>
      </div>
      <div className="scripts-bottom">
        <div className="scripts-tabs" role="tablist" aria-label="Диагностика скриптов">
          {(
            [
              ['console', 'Консоль'],
              ['problems', 'Проблемы'],
              ['global', 'Global'],
            ] as const
          ).map(([id, label]) => (
            <button key={id} type="button" role="tab" aria-selected={bottom === id} className={bottom === id ? 'active' : ''} onClick={() => setBottom(id)}>
              {label}
            </button>
          ))}
          {bottom === 'console' ? (
            <button type="button" onClick={() => void window.physim.clearScriptLogs().then(() => refresh())}>
              Очистить
            </button>
          ) : null}
        </div>
        {bottom === 'console' ? (
          <div className="scripts-log">
            {(state?.logs ?? []).map((entry, index) => (
              <button
                key={`${entry.tick}-${index}`}
                type="button"
                className={`log-${entry.level}`}
                onClick={() => {
                  openTab(entry.scriptId);
                }}
              >
                t={entry.tick} · {entry.time.toFixed(3)} с · {entry.scriptName} · {entry.ownerKind} {entry.ownerId}: {entry.message}
              </button>
            ))}
          </div>
        ) : null}
        {bottom === 'problems' ? (
          <div className="scripts-log">
            {(state?.problems ?? []).map((problem, index) => (
              <button
                key={`${problem.scriptId}-${index}`}
                type="button"
                onClick={() => {
                  openTab(problem.scriptId);
                  const view = viewRef.current;
                  if (view && problem.line > 0) {
                    const line = view.state.doc.line(Math.min(problem.line, view.state.doc.lines));
                    view.dispatch({ selection: { anchor: line.from }, scrollIntoView: true });
                    view.focus();
                  }
                }}
              >
                {problem.scriptName}
                {problem.line > 0 ? `:${problem.line}` : ''}: {problem.message}
              </button>
            ))}
          </div>
        ) : null}
        {bottom === 'global' ? (
          <div className="scripts-global">
            {(state?.globals ?? []).map((field) => (
              <div key={field.name} className="field">
                <label>{field.name}</label>
                {field.builtin ? (
                  <span>{field.value}</span>
                ) : (
                  <input
                    defaultValue={field.value}
                    onBlur={(event) => {
                      void window.physim.setScriptGlobal(field.name, event.target.value).then(() => refresh());
                    }}
                  />
                )}
              </div>
            ))}
          </div>
        ) : null}
      </div>
    </div>
  );
}
