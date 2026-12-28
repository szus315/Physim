import { NumericInput } from './NumericInput';
import { Slider } from './Slider';

export function PropertyField({
  label,
  unit,
  value,
  min,
  max,
  sliderMin,
  sliderMax,
  step = 0.01,
  field,
  onChange,
}: {
  label: string;
  unit?: string;
  value: number;
  min?: number;
  max?: number;
  sliderMin?: number;
  sliderMax: number;
  step?: number;
  field?: string;
  onChange: (value: number) => void;
}) {
  return (
    <div className="property-field" data-field={field}>
      <div className="line">
        <label>{label}</label>
        <NumericInput value={value} min={min} max={max} step={step} onChange={onChange} />
        <span className="unit">{unit ?? ''}</span>
      </div>
      <Slider
        value={value}
        min={sliderMin ?? min ?? 0}
        max={Math.max(sliderMax, value)}
        step={step}
        onChange={onChange}
      />
    </div>
  );
}
