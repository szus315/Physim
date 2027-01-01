import { useEffect, useState } from 'react';
import {
  formatLengthValue,
  formatUiGeometry,
  formatUiNumber,
  lengthDisplayUnit,
  lengthValueToMeters,
  metersToLengthValue,
  type LengthUnit,
} from './formatNumber';

export function NumericInput({
  value,
  min,
  max,
  step = 0.1,
  integer = false,
  geometry = false,
  length = false,
  disabled = false,
  onChange,
}: {
  value: number;
  min?: number;
  max?: number;
  step?: number | 'any';
  integer?: boolean;
  geometry?: boolean;
  length?: boolean;
  disabled?: boolean;
  onChange: (value: number) => void;
}) {
  const [draft, setDraft] = useState(String(value));
  const [focused, setFocused] = useState(false);
  const [edited, setEdited] = useState(false);
  const [frozenUnit, setFrozenUnit] = useState<LengthUnit | null>(null);
  const unit = frozenUnit ?? lengthDisplayUnit(value);
  const shown = length
    ? formatLengthValue(value, unit)
    : geometry
      ? formatUiGeometry(value)
      : formatUiNumber(value, integer || (typeof step === 'number' && step >= 1));
  const shownMin = min === undefined ? undefined : length ? metersToLengthValue(min, unit) : min;
  const shownMax = max === undefined ? undefined : length ? metersToLengthValue(max, unit) : max;

  useEffect(() => {
    if (!focused) {
      setDraft(shown);
      setEdited(false);
      setFrozenUnit(null);
    }
  }, [focused, shown]);

  const emitDisplay = (display: number): void => {
    onChange(length ? lengthValueToMeters(display, unit) : display);
  };

  return (
    <input
      type="number"
      min={shownMin}
      max={shownMax}
      step={integer && !length ? step : 'any'}
      disabled={disabled}
      value={focused ? draft : shown}
      onFocus={() => {
        const nextUnit = length ? lengthDisplayUnit(value) : unit;
        setFocused(true);
        setEdited(false);
        if (length) {
          setFrozenUnit(nextUnit);
          setDraft(formatLengthValue(value, nextUnit));
          return;
        }
        setDraft(shown);
      }}
      onBlur={() => {
        setFocused(false);
        if (edited) {
          commit(draft, shownMin, shownMax, emitDisplay);
        }
        setEdited(false);
        setFrozenUnit(null);
      }}
      onChange={(event) => {
        setEdited(true);
        setDraft(event.target.value);
        const next = Number(event.target.value);
        if (Number.isFinite(next)) {
          emitDisplay(clamp(next, shownMin, shownMax));
        }
      }}
    />
  );
}

function clamp(value: number, min?: number, max?: number): number {
  let next = value;
  if (min !== undefined) {
    next = Math.max(min, next);
  }
  if (max !== undefined) {
    next = Math.min(max, next);
  }
  return next;
}

function commit(draft: string, min: number | undefined, max: number | undefined, onChange: (value: number) => void): void {
  const next = Number(draft);
  if (Number.isFinite(next)) {
    onChange(clamp(next, min, max));
  }
}
