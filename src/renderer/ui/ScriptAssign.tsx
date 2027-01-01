import { useEffect, useState } from 'react';
import { Checkbox } from './Checkbox';
import { emptyCatalog, type ScriptCatalogUi, type ScriptOwnerKindName } from '../scripts/types';

interface OwnerRef {
  ownerKind: ScriptOwnerKindName;
  ownerId: number;
}

export function ScriptAssign({
  ownerKind,
  ownerIds,
  onOpenEditor,
}: {
  ownerKind: ScriptOwnerKindName;
  ownerIds: number[];
  onOpenEditor: (scriptId: number) => void;
}) {
  const [catalog, setCatalog] = useState<ScriptCatalogUi>(emptyCatalog());
  const [epoch, setEpoch] = useState(0);
  const owners: OwnerRef[] = ownerIds.map((ownerId) => ({ ownerKind, ownerId }));

  const refresh = async (): Promise<void> => {
    const state = await window.physim.getScriptState();
    setCatalog(state.catalog);
    setEpoch(state.sceneEpoch);
  };

  useEffect(() => {
    void refresh();
    const timer = window.setInterval(() => {
      void refresh();
    }, 400);
    return () => window.clearInterval(timer);
  }, [ownerKind, ownerIds.join(',')]);

  const bindings = owners.map((owner) => catalog.bindings.find((binding) => binding.ownerKind === owner.ownerKind && binding.ownerId === owner.ownerId) ?? null);
  const first = bindings[0] ?? null;
  const mixed = bindings.some((binding) => (binding?.scriptId ?? 0) !== (first?.scriptId ?? 0) || Boolean(binding?.enabled) !== Boolean(first?.enabled ?? true));
  const compatible = catalog.scripts.filter((script) => script.ownerKind === ownerKind);
  const currentId = mixed ? '' : String(first?.scriptId ?? 0);
  const enabled = mixed ? false : first ? first.enabled : true;

  const apply = async (scriptId: number, nextEnabled: boolean): Promise<void> => {
    const next: ScriptCatalogUi = {
      ...catalog,
      bindings: catalog.bindings.filter((binding) => !(binding.ownerKind === ownerKind && ownerIds.includes(binding.ownerId))),
    };
    if (scriptId !== 0) {
      for (const ownerId of ownerIds) {
        next.bindings.push({ ownerKind, ownerId, scriptId, enabled: nextEnabled });
      }
    }
    const result = await window.physim.applyScriptCatalog(next, epoch);
    if (result.ok) {
      setCatalog(next);
    }
    await refresh();
  };

  return (
    <div className="script-assign">
      <div className="field">
        <label>Скрипт</label>
        <select
          value={currentId}
          onChange={(event) => {
            void apply(Number(event.target.value), enabled || !first);
          }}
        >
          {mixed ? <option value="">разные значения</option> : null}
          <option value="0">Без скрипта</option>
          {compatible.map((script) => (
            <option key={script.id} value={String(script.id)}>
              {script.name}
            </option>
          ))}
        </select>
      </div>
      <Checkbox
        checked={enabled}
        disabled={mixed || !first}
        onChange={(next) => {
          if (first) {
            void apply(first.scriptId, next);
          }
        }}
      >
        Включён
      </Checkbox>
      <button
        type="button"
        disabled={!first || mixed}
        onClick={() => {
          if (first) {
            onOpenEditor(first.scriptId);
          }
        }}
      >
        Открыть в редакторе
      </button>
    </div>
  );
}
