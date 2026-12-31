export function Slider({
  value,
  min,
  max,
  step = 0.01,
  disabled = false,
  onChange,
  onDragStart,
  onDragEnd,
}: {
  value: number;
  min: number;
  max: number;
  step?: number;
  disabled?: boolean;
  onChange: (value: number) => void;
  onDragStart?: () => void;
  onDragEnd?: () => void;
}) {
  return (
    <input
      type="range"
      min={min}
      max={max}
      step={step}
      disabled={disabled}
      value={Math.min(max, Math.max(min, value))}
      onPointerDown={() => onDragStart?.()}
      onPointerUp={() => onDragEnd?.()}
      onPointerCancel={() => onDragEnd?.()}
      onInput={(event) => onChange(Number(event.currentTarget.value))}
    />
  );
}
