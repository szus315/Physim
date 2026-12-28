import { useEffect, useRef, useState } from 'react';

export function ColorPicker({
  value,
  onChange,
  label = 'Цвет',
}: {
  value: string;
  onChange: (value: string) => void;
  label?: string;
}) {
  const [local, setLocal] = useState(value);
  const [editing, setEditing] = useState(false);
  const pending = useRef<string | null>(null);

  useEffect(() => {
    if (pending.current !== null && value !== pending.current) {
      return;
    }
    pending.current = null;
    if (!editing) {
      setLocal(value);
    }
  }, [editing, value]);

  return (
    <label className="line color-picker">
      <span>{label}</span>
      <input
        type="color"
        value={local}
        onPointerDown={() => setEditing(true)}
        onPointerUp={() => setEditing(false)}
        onInput={(event) => {
          const next = event.currentTarget.value;
          pending.current = next;
          setLocal(next);
          if (next !== value) {
            onChange(next);
          }
        }}
      />
    </label>
  );
}
