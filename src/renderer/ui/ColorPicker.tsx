export function ColorPicker({
  value,
  onChange,
  label = 'Цвет',
}: {
  value: string;
  onChange: (value: string) => void;
  label?: string;
}) {
  return (
    <label className="line color-picker">
      <span>{label}</span>
      <input
        type="color"
        value={value}
        onInput={(event) => onChange(event.currentTarget.value)}
        onChange={(event) => onChange(event.currentTarget.value)}
      />
    </label>
  );
}
