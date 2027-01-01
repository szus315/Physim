import { useEffect, useRef, useState } from 'react';
import { lengthDisplayUnit, type LengthUnit } from './formatNumber';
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
  step = 0.1,
  integer = false,
  geometry = false,
  length = false,
  field,
  disabled = false,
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
  integer?: boolean;
  geometry?: boolean;
  length?: boolean;
  field?: string;
  disabled?: boolean;
  onChange: (value: number) => void;
}) {
  const [local, setLocal] = useState(value);
  const [dragging, setDragging] = useState(false);
  const [focused, setFocused] = useState(false);
  const [frozenUnit, setFrozenUnit] = useState<LengthUnit | null>(null);
  const frozenMin = useRef(Math.min(sliderMin ?? min ?? 0, value));
  const frozenMax = useRef(Math.max(sliderMax, value));
  const lastSent = useRef(value);
  const editing = dragging || focused;

  useEffect(() => {
    if (!editing) {
      setLocal(value);
      lastSent.current = value;
      frozenMin.current = Math.min(sliderMin ?? min ?? 0, value);
      frozenMax.current = Math.max(sliderMax, value);
      setFrozenUnit(null);
    }
  }, [editing, min, sliderMax, sliderMin, value]);

  const emit = (next: number): void => {
    if (disabled) {
      return;
    }
    setLocal(next);
    if (next === lastSent.current) {
      return;
    }
    lastSent.current = next;
    onChange(next);
  };

  const rangeMin = sliderMin ?? min ?? 0;
  const shownMin = dragging ? frozenMin.current : Math.min(rangeMin, local);
  const shownMax = dragging ? frozenMax.current : Math.max(sliderMax, local);

  return (
    <div
      className="property-field"
      data-field={field}
      onFocus={() => {
        setFocused(true);
        if (length && frozenUnit === null) {
          setFrozenUnit(lengthDisplayUnit(local));
        }
      }}
      onBlur={(event) => {
        if (!event.currentTarget.contains(event.relatedTarget as Node | null)) {
          setFocused(false);
        }
      }}
    >
      <div className="line">
        <label>{label}</label>
        <NumericInput
          value={local}
          min={min}
          max={max}
          step={integer ? step : 'any'}
          integer={integer}
          geometry={geometry}
          length={length}
          disabled={disabled}
          onChange={emit}
        />
        <span className="unit">{length ? (frozenUnit ?? lengthDisplayUnit(local)) : (unit ?? '')}</span>
      </div>
      <Slider
        value={local}
        min={shownMin}
        max={shownMax}
        step={step}
        disabled={disabled}
        onDragStart={() => {
          frozenMin.current = Math.min(rangeMin, local);
          frozenMax.current = Math.max(sliderMax, local);
          if (length) {
            setFrozenUnit(lengthDisplayUnit(local));
          }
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
