import { useEffect, useState } from 'react';

export function NumericInput({
  value,
  min,
  max,
  step = 0.01,
  onChange,
}: {
  value: number;
  min?: number;
  max?: number;
  step?: number;
  onChange: (value: number) => void;
}) {
  const [draft, setDraft] = useState(String(value));
  const [focused, setFocused] = useState(false);

  useEffect(() => {
    if (!focused) {
      setDraft(formatNumber(value));
    }
  }, [focused, value]);

  return (
    <input
      type="number"
      min={min}
      max={max}
      step={step}
      value={focused ? draft : formatNumber(value)}
      onFocus={() => {
        setFocused(true);
        setDraft(formatNumber(value));
      }}
      onBlur={() => {
        setFocused(false);
        commit(draft, min, max, onChange);
      }}
      onChange={(event) => {
        setDraft(event.target.value);
        const next = Number(event.target.value);
        if (Number.isFinite(next)) {
          onChange(clamp(next, min, max));
        }
      }}
    />
  );
}

function formatNumber(value: number): string {
  return Number.isFinite(value) ? String(Number(value.toFixed(5))) : '0';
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
