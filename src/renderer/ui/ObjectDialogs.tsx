import { useEffect, useRef, useState } from 'react';
import type { StaticBody } from '../protocol';
import { Checkbox } from './Checkbox';
import { ColorPicker } from './ColorPicker';
import { PropertyField } from './PropertyField';
import { bodyArea, hexToRgb, rgbToHex } from './bodyArea';
import { formatTime, MIN_CIRCLE_RADIUS_M } from './formatNumber';
import type { StaticEmitter } from '../protocol';
import { MATERIAL_PRESETS } from './materials';

export type ObjectDialogKind = 'appearance' | 'text' | 'material' | 'circle' | 'velocity' | 'info' | 'layers' | 'sensor' | 'lifetime' | 'scripts';

export function objectDialogTitle(kind: ObjectDialogKind): string {
  if (kind === 'material') {
    return 'Материал';
  }
  if (kind === 'circle') {
    return 'Круг';
  }
  if (kind === 'text') {
    return 'Текст';
  }
  if (kind === 'velocity') {
    return 'Скорости';
  }
  if (kind === 'info') {
    return 'Информация';
  }
  if (kind === 'layers') {
    return 'Слои столкновений';
  }
  if (kind === 'sensor') {
    return 'Сенсор';
  }
  if (kind === 'lifetime') {
    return 'Время жизни';
  }
  if (kind === 'scripts') {
    return 'Скрипты';
  }
  return 'Внешний вид';
}

function mixedHint(mixed: boolean): string {
  return mixed ? ' · разные значения' : '';
}

export function AppearanceDialogBody({
  body,
  mixedColor = false,
  mixedBorder = false,
  onColor,
  onBorder,
}: {
  body: StaticBody;
  mixedColor?: boolean;
  mixedBorder?: boolean;
  onColor: (color: { r: number; g: number; b: number }) => void;
  onBorder: (showBorder: boolean) => void;
}) {
  const [border, setBorder] = useState(body.showBorder);
  const pendingBorder = useRef<boolean | null>(null);
  useEffect(() => {
    if (pendingBorder.current !== null && body.showBorder !== pendingBorder.current) {
      return;
    }
    pendingBorder.current = null;
    setBorder(body.showBorder);
  }, [body.showBorder]);

  return (
    <>
      {mixedColor ? <p className="hint">Цвет{mixedHint(true)}</p> : null}
      <ColorPicker value={rgbToHex(body.color)} onChange={(hex) => onColor(hexToRgb(hex))} />
      {mixedBorder ? <p className="hint">Границы{mixedHint(true)}</p> : null}
      <Checkbox
        checked={border}
        onChange={(showBorder) => {
          pendingBorder.current = showBorder;
          setBorder(showBorder);
          onBorder(showBorder);
        }}
      >
        Отображать границы
      </Checkbox>
    </>
  );
}

export function TextDialogBody({
  body,
  onChange,
}: {
  body: StaticBody;
  onChange: (text: string) => void;
}) {
  const [text, setText] = useState(body.text);
  const [editing, setEditing] = useState(false);
  const pendingText = useRef<string | null>(null);

  useEffect(() => {
    if (pendingText.current !== null && body.text !== pendingText.current) {
      return;
    }
    pendingText.current = null;
    if (!editing) {
      setText(body.text);
    }
  }, [body.text, editing]);

  return (
    <textarea
      className="body-text"
      placeholder="Введите текст"
      value={text}
      onFocus={() => setEditing(true)}
      onBlur={() => {
        setEditing(false);
        if (text !== body.text) {
          pendingText.current = text;
          onChange(text);
        }
      }}
      onChange={(event) => {
        const next = event.target.value;
        pendingText.current = next;
        setText(next);
        onChange(next);
      }}
    />
  );
}

export function MaterialDialogBody({
  body,
  mixedDensity = false,
  mixedFriction = false,
  mixedRestitution = false,
  group = false,
  totalMass,
  onMaterial,
  onAppearance,
}: {
  body: StaticBody;
  mixedDensity?: boolean;
  mixedFriction?: boolean;
  mixedRestitution?: boolean;
  group?: boolean;
  totalMass?: number;
  onMaterial: (patch: { density?: number; friction?: number; restitution?: number }) => void;
  onAppearance: (color: { r: number; g: number; b: number }) => void;
}) {
  const area = Math.max(1e-8, bodyArea(body));
  const [density, setDensity] = useState(body.density);
  const [friction, setFriction] = useState(body.friction);
  const [restitution, setRestitution] = useState(body.restitution);
  const pendingDensity = useRef<number | null>(null);
  const pendingFriction = useRef<number | null>(null);
  const pendingRestitution = useRef<number | null>(null);
  const mass = totalMass ?? density * area;

  useEffect(() => {
    if (pendingDensity.current !== null && Math.abs(body.density - pendingDensity.current) > 1e-5) {
      return;
    }
    pendingDensity.current = null;
    setDensity(body.density);
  }, [body.density]);
  useEffect(() => {
    if (pendingFriction.current !== null && Math.abs(body.friction - pendingFriction.current) > 1e-5) {
      return;
    }
    pendingFriction.current = null;
    setFriction(body.friction);
  }, [body.friction]);
  useEffect(() => {
    if (pendingRestitution.current !== null && Math.abs(body.restitution - pendingRestitution.current) > 1e-5) {
      return;
    }
    pendingRestitution.current = null;
    setRestitution(body.restitution);
  }, [body.restitution]);

  return (
    <>
      <div className="presets">
        {MATERIAL_PRESETS.map((preset) => (
          <button
            key={preset.id}
            type="button"
            className="preset"
            data-preset={preset.id}
            onClick={() => {
              pendingDensity.current = preset.density;
              pendingFriction.current = preset.friction;
              pendingRestitution.current = preset.restitution;
              setDensity(preset.density);
              setFriction(preset.friction);
              setRestitution(preset.restitution);
              onAppearance(hexToRgb(preset.color));
              onMaterial({ density: preset.density, friction: preset.friction, restitution: preset.restitution });
            }}
          >
            <span className="swatch" style={{ background: preset.color }} />
            {preset.name}
          </button>
        ))}
      </div>
      {mixedDensity ? <p className="hint">Плотность{mixedHint(true)}</p> : null}
      <PropertyField
        field="density"
        label="Плотность"
        unit="кг/м²"
        value={density}
        min={0.001}
        sliderMin={0}
        step={0.01}
        sliderMax={25}
        onChange={(next) => {
          const densityValue = Math.max(0.001, next);
          pendingDensity.current = densityValue;
          setDensity(densityValue);
          onMaterial({ density: densityValue });
        }}
      />
      {group ? (
      <p className="hint">Суммарная масса {mass.toFixed(3)} кг</p>
      ) : (
      <PropertyField
        field="mass"
        label="Масса"
        unit="кг"
        value={mass}
        min={0.001}
        sliderMin={0}
        step={0.01}
        sliderMax={Math.max(50, mass * 1.25)}
        onChange={(nextMass) => {
          const densityValue = Math.max(0.001, nextMass / area);
          pendingDensity.current = densityValue;
          setDensity(densityValue);
          onMaterial({ density: densityValue });
        }}
      />
      )}
      {mixedFriction ? <p className="hint">Трение{mixedHint(true)}</p> : null}
      <PropertyField
        field="friction"
        label="Трение"
        value={friction}
        min={0}
        step={0.01}
        sliderMax={2}
        onChange={(next) => {
          pendingFriction.current = next;
          setFriction(next);
          onMaterial({ friction: next });
        }}
      />
      {mixedRestitution ? <p className="hint">Упругость{mixedHint(true)}</p> : null}
      <PropertyField
        field="restitution"
        label="Упругость"
        value={restitution}
        min={0}
        max={1}
        step={0.01}
        sliderMax={1}
        onChange={(next) => {
          const value = Math.min(1, next);
          pendingRestitution.current = value;
          setRestitution(value);
          onMaterial({ restitution: value });
        }}
      />
      <p className="muted">
        Масса = плотность × площадь.
        {body.kind === 1 ? ' Для статического тела показана масса материала; физическая масса Box2D равна 0.' : ''}
      </p>
    </>
  );
}

export function CircleDialogBody({
  body,
  group = false,
  mixedRadius = false,
  mixedLimit = false,
  allowLimit = true,
  physicsHz,
  onPatch,
}: {
  body: StaticBody;
  group?: boolean;
  mixedRadius?: boolean;
  mixedLimit?: boolean;
  allowLimit?: boolean;
  physicsHz: number;
  onPatch: (patch: { radius?: number; limitRotation?: boolean }) => void;
}) {
  const [radius, setRadius] = useState(body.radius);
  const [limitRotation, setLimitRotation] = useState(body.limitRotation !== false);
  const pendingRadius = useRef(body.radius);

  useEffect(() => {
    setRadius(body.radius);
    setLimitRotation(body.limitRotation !== false);
    pendingRadius.current = body.radius;
  }, [body.id, body.radius, body.limitRotation]);

  const limitRpm = Math.round(7.5 * physicsHz);
  return (
    <>
      {group ? <p className="hint">Группа кругов</p> : null}
      {mixedRadius ? <p className="hint">Радиус{mixedHint(true)}</p> : null}
      <PropertyField
        field="radius"
        label="Радиус"
        value={radius}
        min={MIN_CIRCLE_RADIUS_M}
        sliderMin={MIN_CIRCLE_RADIUS_M}
        sliderMax={Math.max(4, radius * 1.5)}
        length
        onChange={(next) => {
          const radiusValue = Math.max(MIN_CIRCLE_RADIUS_M, next);
          pendingRadius.current = radiusValue;
          setRadius(radiusValue);
          onPatch({ radius: radiusValue });
        }}
      />
      {allowLimit ? (
        <>
          {mixedLimit ? <p className="hint">Ограничение вращения{mixedHint(true)}</p> : null}
          <Checkbox
            checked={limitRotation}
            onChange={(next) => {
              setLimitRotation(next);
              onPatch({ limitRotation: next });
            }}
          >
            Ограничивать скорость вращения
          </Checkbox>
          <p className="muted">{limitRotation ? `Предел ${limitRpm} об/мин` : 'Без ограничения'}</p>
        </>
      ) : (
        <p className="muted">У составного тела ограничение вращения остаётся включённым.</p>
      )}
    </>
  );
}

export function VelocityDialogBody({
  vx,
  vy,
  omega,
  mixedVx = false,
  mixedVy = false,
  mixedOmega = false,
  onPatch,
  onStop,
}: {
  vx: number;
  vy: number;
  omega: number;
  mixedVx?: boolean;
  mixedVy?: boolean;
  mixedOmega?: boolean;
  onPatch: (patch: { vx?: number; vy?: number; omega?: number; speed?: number; heading?: number }) => void;
  onStop: () => void;
}) {
  const magnitude = Math.hypot(vx, vy);
  const direction = (Math.atan2(vy, vx) * 180) / Math.PI;
  return (
    <>
      {mixedVx ? <p className="hint">Vx{mixedHint(true)}</p> : null}
      <PropertyField label="Скорость X" unit="м/с" value={vx} sliderMin={-20} sliderMax={20} field="vx" onChange={(next) => onPatch({ vx: next })} />
      {mixedVy ? <p className="hint">Vy{mixedHint(true)}</p> : null}
      <PropertyField label="Скорость Y" unit="м/с" value={vy} sliderMin={-20} sliderMax={20} field="vy" onChange={(next) => onPatch({ vy: next })} />
      <PropertyField
        label="Модуль"
        unit="м/с"
        value={magnitude}
        min={0}
        sliderMax={20}
        field="speed"
        onChange={(next) => onPatch({ speed: Math.max(0, next) })}
      />
      <PropertyField
        label="Направление"
        unit="°"
        value={direction}
        sliderMin={-180}
        sliderMax={180}
        field="heading"
        onChange={(next) => onPatch({ heading: (next * Math.PI) / 180 })}
      />
      {mixedOmega ? <p className="hint">ω{mixedHint(true)}</p> : null}
      <PropertyField label="Угловая скорость" unit="рад/с" value={omega} sliderMin={-20} sliderMax={20} field="omega" onChange={(next) => onPatch({ omega: next })} />
      <button type="button" onClick={onStop}>
        Остановить
      </button>
    </>
  );
}

export function CollisionLayersDialogBody({
  bodies,
  onMask,
  onLayer,
}: {
  bodies: StaticBody[];
  onMask: (mask: number) => void;
  onLayer: (layer: number, enabled: boolean) => void;
}) {
  const masks = bodies.map((body) => body.collisionLayers ?? 1);
  const stateOf = (layer: number): 'on' | 'off' | 'mixed' => {
    const bit = 1 << (layer - 1);
    const on = masks.filter((mask) => (mask & bit) !== 0).length;
    if (on === 0) {
      return 'off';
    }
    if (on === masks.length) {
      return 'on';
    }
    return 'mixed';
  };
  return (
    <>
      <div className="layer-grid">
        {Array.from({ length: 16 }, (_, index) => {
          const layer = index + 1;
          const state = stateOf(layer);
          return (
            <button
              key={layer}
              type="button"
              className={`layer-btn ${state}`}
              data-layer={layer}
              aria-pressed={state === 'on'}
              onClick={() => onLayer(layer, state !== 'on')}
            >
              {layer}
            </button>
          );
        })}
      </div>
      <div className="dialog-actions">
        <button type="button" data-layers-all="" onClick={() => onMask(0xffff)}>
          Все
        </button>
        <button type="button" data-layers-none="" onClick={() => onMask(0)}>
          Ни одного
        </button>
      </div>
    </>
  );
}

export function SensorDialogBody({
  bodies,
  mixedSensor = false,
  mixedContact = false,
  compoundHint = false,
  visitorCount,
  lastEvent,
  onSensor,
  onContactEvents,
}: {
  bodies: StaticBody[];
  mixedSensor?: boolean;
  mixedContact?: boolean;
  compoundHint?: boolean;
  visitorCount?: number;
  lastEvent?: string;
  onSensor: (sensor: boolean) => void;
  onContactEvents: (contactEvents: boolean) => void;
}) {
  const body = bodies[0];
  const [sensor, setSensor] = useState(body?.sensor === true);
  const [contactEvents, setContactEvents] = useState(body?.contactEvents === true);
  useEffect(() => {
    setSensor(body?.sensor === true);
    setContactEvents(body?.contactEvents === true);
  }, [body?.id, body?.sensor, body?.contactEvents]);

  if (compoundHint) {
    return <p className="hint">Выберите конкретную фигуру в меню «Фигуры», чтобы изменить сенсор составного тела.</p>;
  }
  if (!body) {
    return null;
  }
  return (
    <>
      {mixedSensor ? <p className="hint">Сенсор{mixedHint(true)}</p> : null}
      <Checkbox
        checked={sensor}
        onChange={(next) => {
          setSensor(next);
          if (next) {
            setContactEvents(false);
          }
          onSensor(next);
        }}
      >
        Сенсор
      </Checkbox>
      {mixedContact ? <p className="hint">События столкновений{mixedHint(true)}</p> : null}
      <Checkbox
        checked={contactEvents && !sensor}
        disabled={sensor}
        onChange={(next) => {
          setContactEvents(next);
          onContactEvents(next);
        }}
      >
        События столкновений
      </Checkbox>
      {sensor ? (
        <p className="muted">
          {visitorCount && visitorCount > 0 ? `Пересекается · посетителей: ${visitorCount}` : 'Нет пересечений'}
        </p>
      ) : null}
      {lastEvent ? <p className="hint">{lastEvent}</p> : null}
    </>
  );
}

export function LifetimeDialogBody({
  enabled,
  duration,
  remaining,
  mixed = false,
  onEnabled,
  onDuration,
  onRestart,
}: {
  enabled: boolean;
  duration: number;
  remaining: number | null;
  mixed?: boolean;
  onEnabled: (enabled: boolean) => void;
  onDuration: (duration: number) => void;
  onRestart: () => void;
}) {
  const [localEnabled, setLocalEnabled] = useState(enabled);
  const [localDuration, setLocalDuration] = useState(duration > 0 ? duration : 1);
  useEffect(() => {
    setLocalEnabled(enabled);
  }, [enabled]);
  useEffect(() => {
    if (duration > 0) {
      setLocalDuration(duration);
    }
  }, [duration]);
  return (
    <>
      {mixed ? <p className="hint">Время жизни · разные значения</p> : null}
      <Checkbox
        checked={localEnabled}
        onChange={(next) => {
          setLocalEnabled(next);
          onEnabled(next);
        }}
      >
        Ограничивать время жизни
      </Checkbox>
      <PropertyField
        label="Время жизни"
        unit="с"
        value={localDuration}
        min={0.000001}
        max={1000000}
        sliderMin={0.005}
        sliderMax={30}
        step={0.001}
        disabled={!localEnabled}
        onChange={(next) => {
          setLocalDuration(next);
          onDuration(next);
        }}
      />
      <p className="muted">Осталось: {remaining === null ? '—' : formatTime(remaining)}</p>
      <button type="button" disabled={!localEnabled} onClick={onRestart}>
        Перезапустить таймер
      </button>
    </>
  );
}

export function EmitterDialogBody({
  emitter,
  liveCount,
  atLimit,
  onPatch,
  onFire,
  onTemplate,
  onPickTemplate,
  pickingTemplate = false,
  scriptOverride = false,
}: {
  emitter: StaticEmitter;
  liveCount: number;
  atLimit: boolean;
  onPatch: (patch: Record<string, unknown>) => void;
  onFire: () => void;
  onTemplate: (template: StaticEmitter['template']) => void;
  onPickTemplate: () => void;
  pickingTemplate?: boolean;
  scriptOverride?: boolean;
}) {
  const [editing, setEditing] = useState(false);
  const [overrideHint, setOverrideHint] = useState(scriptOverride);
  useEffect(() => {
    void window.physim.getScriptState().then((scriptState) => {
      const binding = scriptState.catalog.bindings.find((item) => item.ownerKind === 'emitter' && item.ownerId === emitter.id);
      const script = binding ? scriptState.catalog.scripts.find((item) => item.id === binding.scriptId) : null;
      setOverrideHint(Boolean(binding?.enabled && script?.source.includes('onEmit')));
    });
  }, [emitter.id, scriptOverride]);
  const templ = emitter.template;
  const patchTemplate = (patch: Partial<StaticEmitter['template']>): void => {
    onTemplate({ ...templ, ...patch, contactEvents: (patch.sensor ?? templ.sensor) ? false : (patch.contactEvents ?? templ.contactEvents) });
  };
  return (
    <>
      <Checkbox checked={emitter.enabled} onChange={(enabled) => onPatch({ enabled })}>
        Включён
      </Checkbox>
      <PropertyField label="Частота" unit="об/с" value={emitter.rate} min={0.001} max={1000} sliderMin={0.1} sliderMax={20} step={0.1} onChange={(rate) => onPatch({ rate })} />
      <PropertyField label="За срабатывание" value={emitter.burst} min={1} max={32} sliderMin={1} sliderMax={8} step={1} integer onChange={(burst) => onPatch({ burst })} />
      <PropertyField label="Начальная скорость" unit="м/с" value={emitter.speed} min={-100} max={100} sliderMin={0} sliderMax={10} step={0.1} onChange={(speed) => onPatch({ speed })} />
      <PropertyField label="Угловая скорость" unit="рад/с" value={emitter.omega} min={-100} max={100} sliderMin={-10} sliderMax={10} step={0.1} onChange={(omega) => onPatch({ omega })} />
      <Checkbox checked={emitter.ttlEnabled} onChange={(ttlEnabled) => onPatch({ ttlEnabled, ttlSeconds: emitter.ttlSeconds > 0 ? emitter.ttlSeconds : 1 })}>
        Время жизни экземпляров
      </Checkbox>
      <PropertyField
        label="TTL"
        unit="с"
        value={emitter.ttlSeconds > 0 ? emitter.ttlSeconds : 1}
        min={0.000001}
        max={1000000}
        sliderMin={0.005}
        sliderMax={30}
        step={0.001}
        disabled={!emitter.ttlEnabled}
        onChange={(ttlSeconds) => onPatch({ ttlSeconds, ttlEnabled: true })}
      />
      <PropertyField label="Максимум живых" value={emitter.maxAlive} min={1} max={10000} sliderMin={1} sliderMax={1000} step={1} integer onChange={(maxAlive) => onPatch({ maxAlive })} />
      <p className="hint">Лимит живых экземпляров этого генератора. После удаления или истечения TTL выпуск возобновляется. За шаг все генераторы вместе создают не больше 128 тел.</p>
      <div className="emitter-template">
        <div className="emitter-template-preview" style={{ background: templ.color }} />
        <div>
          <strong>Шаблон</strong>
          <p className="muted">
            {templ.shape === 0
              ? `круг · r ${templ.radius}`
              : templ.shape === 1
                ? `прямоугольник · ${templ.halfWidth * 2} × ${templ.halfHeight * 2}`
                : 'полигон'}
            {templ.bodyScriptId ? ` · body script ${templ.bodyScriptId}` : ''}
            {templ.figureScriptId ? ` · figure script ${templ.figureScriptId}` : ''}
          </p>
        </div>
      </div>
      {overrideHint ? <p className="muted">Шаблон может быть переопределён скриптом</p> : null}
      <button type="button" onClick={() => setEditing((value) => !value)}>
        {editing ? 'Скрыть шаблон' : 'Редактировать шаблон'}
      </button>
      <button type="button" onClick={onPickTemplate}>
        {pickingTemplate ? 'Кликните одиночный объект · Esc — отмена' : 'Взять шаблон из объекта сцены'}
      </button>
      {editing ? (
        <>
          {templ.shape === 0 ? (
            <PropertyField label="Радиус" unit="м" value={templ.radius} min={MIN_CIRCLE_RADIUS_M} sliderMin={MIN_CIRCLE_RADIUS_M} sliderMax={2} step={0.01} onChange={(radius) => patchTemplate({ radius })} />
          ) : null}
          {templ.shape === 1 ? (
            <>
              <PropertyField label="Ширина" unit="м" value={templ.halfWidth * 2} min={MIN_CIRCLE_RADIUS_M * 2} sliderMin={0.05} sliderMax={4} step={0.01} onChange={(width) => patchTemplate({ halfWidth: width / 2 })} />
              <PropertyField label="Высота" unit="м" value={templ.halfHeight * 2} min={MIN_CIRCLE_RADIUS_M * 2} sliderMin={0.05} sliderMax={4} step={0.01} onChange={(height) => patchTemplate({ halfHeight: height / 2 })} />
            </>
          ) : null}
          {templ.shape === 2 ? <p className="muted">Вершины полигона в этом окне не редактируются.</p> : null}
          <PropertyField label="Плотность" value={templ.density} min={0.001} sliderMin={0.1} sliderMax={8} step={0.1} onChange={(density) => patchTemplate({ density })} />
          <PropertyField label="Трение" value={templ.friction} min={0} sliderMin={0} sliderMax={1} step={0.05} onChange={(friction) => patchTemplate({ friction })} />
          <PropertyField label="Восстановление" value={templ.restitution} min={0} sliderMin={0} sliderMax={1} step={0.05} onChange={(restitution) => patchTemplate({ restitution })} />
          <PropertyField label="Слои" value={templ.collisionLayers} min={0} max={65535} sliderMin={0} sliderMax={16} step={1} integer onChange={(collisionLayers) => patchTemplate({ collisionLayers })} />
          <Checkbox checked={templ.limitRotation} onChange={(limitRotation) => patchTemplate({ limitRotation })}>
            Ограничивать вращение круга
          </Checkbox>
          <Checkbox checked={templ.showBorder ?? true} onChange={(showBorder) => patchTemplate({ showBorder })}>
            Обводка
          </Checkbox>
          <Checkbox checked={templ.sensor} onChange={(sensor) => patchTemplate({ sensor, contactEvents: sensor ? false : templ.contactEvents })}>
            Сенсор
          </Checkbox>
          <Checkbox checked={templ.contactEvents} onChange={(contactEvents) => patchTemplate({ contactEvents })}>
            События столкновений
          </Checkbox>
          <label className="field">
            Текст
            <input value={templ.text ?? ''} onChange={(event) => patchTemplate({ text: event.target.value })} />
          </label>
          <PropertyField label="Скрипт тела" value={templ.bodyScriptId ?? 0} min={0} sliderMin={0} sliderMax={20} step={1} integer onChange={(bodyScriptId) => patchTemplate({ bodyScriptId })} />
          <PropertyField label="Скрипт фигуры" value={templ.figureScriptId ?? 0} min={0} sliderMin={0} sliderMax={20} step={1} integer onChange={(figureScriptId) => patchTemplate({ figureScriptId })} />
        </>
      ) : null}
      <p className="muted">Живых экземпляров: {liveCount}{atLimit ? ' · лимит достигнут' : ''}</p>
      <button type="button" onClick={onFire}>
        Создать один раз
      </button>
    </>
  );
}

export function InfoDialogBody({ lines }: { lines: Array<{ label: string; value: string }> }) {
  return (
    <dl className="stats">
      {lines.map((line) => (
        <div key={line.label}>
          <dt>{line.label}</dt>
          <dd>{line.value}</dd>
        </div>
      ))}
    </dl>
  );
}
