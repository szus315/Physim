export function Slider({
  value,
  min,
  max,
  step = 0.01,
  onChange,
}: {
  value: number;
  min: number;
  max: number;
  step?: number;
  onChange: (value: number) => void;
}) {
  return (
    <input
      type="range"
      min={min}
      max={max}
      step={step}
      value={Math.min(max, Math.max(min, value))}
      onInput={(event) => onChange(Number(event.currentTarget.value))}
      onChange={(event) => onChange(Number(event.currentTarget.value))}
    />
  );
}
