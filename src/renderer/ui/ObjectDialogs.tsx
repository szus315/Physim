import type { StaticBody } from '../protocol';
import { Checkbox } from './Checkbox';
import { ColorPicker } from './ColorPicker';
import { PropertyField } from './PropertyField';
import { bodyArea, hexToRgb, materialMass, rgbToHex } from './bodyArea';
import { MATERIAL_PRESETS } from './materials';

export type ObjectDialogKind = 'appearance' | 'text' | 'material';

export function objectDialogTitle(kind: ObjectDialogKind, body: StaticBody): string {
  const shape = body.shape === 1 ? 'прямоугольник' : body.shape === 2 ? 'полигон' : 'круг';
  const prefix = kind === 'material' ? 'Материал' : kind === 'text' ? 'Текст' : 'Внешний вид';
  return `${prefix} · ${shape} ${body.id}`;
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
  return (
    <>
      <ColorPicker value={rgbToHex(body.color)} onChange={(hex) => onColor(hexToRgb(hex))} />
      <Checkbox checked={body.showBorder} onChange={onBorder}>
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
  return (
    <textarea
      className="body-text"
      placeholder="Введите текст"
      value={body.text}
      onChange={(event) => onChange(event.target.value)}
    />
  );
}

export function MaterialDialogBody({
  body,
  onMaterial,
  onAppearance,
}: {
  body: StaticBody;
  onMaterial: (density: number, friction: number, restitution: number) => void;
  onAppearance: (color: { r: number; g: number; b: number }) => void;
}) {
  const area = Math.max(1e-8, bodyArea(body));
  const mass = materialMass(body);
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
              onAppearance(hexToRgb(preset.color));
              onMaterial(preset.density, preset.friction, preset.restitution);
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
        value={body.density}
        min={0.001}
        sliderMin={0}
        step={0.01}
        sliderMax={25}
        onChange={(density) => onMaterial(Math.max(0.001, density), body.friction, body.restitution)}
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
        onChange={(nextMass) => onMaterial(Math.max(0.001, nextMass / area), body.friction, body.restitution)}
      />
      <PropertyField
        field="friction"
        label="Трение"
        value={body.friction}
        min={0}
        sliderMax={2}
        onChange={(friction) => onMaterial(body.density, friction, body.restitution)}
      />
      <PropertyField
        field="restitution"
        label="Упругость"
        value={body.restitution}
        min={0}
        max={1}
        sliderMax={1}
        onChange={(restitution) => onMaterial(body.density, body.friction, Math.min(1, restitution))}
      />
      <p className="muted">
        Масса = плотность × площадь.
        {body.kind === 1 ? ' Для статического тела показана масса материала; физическая масса Box2D равна 0.' : ''}
      </p>
    </>
  );
}
