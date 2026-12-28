import { useEffect, useRef, useState } from 'react';
import type { StaticBody } from '../protocol';
import { Checkbox } from './Checkbox';
import { ColorPicker } from './ColorPicker';
import { PropertyField } from './PropertyField';
import { bodyArea, hexToRgb, rgbToHex } from './bodyArea';
import { MATERIAL_PRESETS } from './materials';

export type ObjectDialogKind = 'appearance' | 'text' | 'material';

export function objectDialogTitle(kind: ObjectDialogKind): string {
  if (kind === 'material') {
    return 'Материал';
  }
  if (kind === 'text') {
    return 'Текст';
  }
  return 'Внешний вид';
}

export function AppearanceDialogBody({
  body,
  onColor,
  onBorder,
}: {
  body: StaticBody;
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
      <ColorPicker value={rgbToHex(body.color)} onChange={(hex) => onColor(hexToRgb(hex))} />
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
  onMaterial,
  onAppearance,
}: {
  body: StaticBody;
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
  const mass = density * area;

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
      <PropertyField
        field="friction"
        label="Трение"
        value={friction}
        min={0}
        sliderMax={2}
        onChange={(next) => {
          pendingFriction.current = next;
          setFriction(next);
          onMaterial({ friction: next });
        }}
      />
      <PropertyField
        field="restitution"
        label="Упругость"
        value={restitution}
        min={0}
        max={1}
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
