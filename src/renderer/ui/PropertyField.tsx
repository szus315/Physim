import { useEffect, useRef, useState } from 'react';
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
  const [local, setLocal] = useState(value);
  const [dragging, setDragging] = useState(false);
  const frozenMax = useRef(Math.max(sliderMax, value));
  const lastSent = useRef(value);

  useEffect(() => {
    if (!dragging) {
      setLocal(value);
      lastSent.current = value;
      frozenMax.current = Math.max(sliderMax, value);
    }
  }, [dragging, sliderMax, value]);

  const emit = (next: number): void => {
    setLocal(next);
    if (next === lastSent.current) {
      return;
    }
    lastSent.current = next;
    onChange(next);
  };

  return (
    <div className="property-field" data-field={field}>
      <div className="line">
        <label>{label}</label>
        <NumericInput value={local} min={min} max={max} step={step} onChange={emit} />
        <span className="unit">{unit ?? ''}</span>
      </div>
      <Slider
        value={local}
        min={sliderMin ?? min ?? 0}
        max={dragging ? frozenMax.current : Math.max(sliderMax, local)}
        step={step}
        onDragStart={() => {
          frozenMax.current = Math.max(sliderMax, local);
          setDragging(true);
        }}
        onDragEnd={() => {
          setDragging(false);
          if (local !== lastSent.current) {
            lastSent.current = local;
            onChange(local);
          }
        }}
        onChange={emit}
      />
    </div>
  );
}
