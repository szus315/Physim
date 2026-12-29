import { useEffect, useState } from 'react';
import { formatUiNumber } from './formatNumber';

export function NumericInput({
  value,
  min,
  max,
  step = 0.1,
  integer = false,
  onChange,
}: {
  value: number;
  min?: number;
  max?: number;
  step?: number;
  integer?: boolean;
  onChange: (value: number) => void;
}) {
  const [draft, setDraft] = useState(String(value));
  const [focused, setFocused] = useState(false);
  const [edited, setEdited] = useState(false);
  const shown = formatUiNumber(value, integer || step >= 1);

  useEffect(() => {
    if (!focused) {
      setDraft(shown);
      setEdited(false);
    }
  }, [focused, shown]);

  return (
    <input
      type="number"
      min={min}
      max={max}
      step={step}
      value={focused ? draft : shown}
      onFocus={() => {
        setFocused(true);
        setEdited(false);
        setDraft(shown);
      }}
      onBlur={() => {
        setFocused(false);
        if (edited) {
          commit(draft, min, max, onChange);
        }
        setEdited(false);
      }}
      onChange={(event) => {
        setEdited(true);
        setDraft(event.target.value);
        const next = Number(event.target.value);
        if (Number.isFinite(next)) {
          onChange(clamp(next, min, max));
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
