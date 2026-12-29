export function formatUiNumber(value: number, integer = false): string {
  if (!Number.isFinite(value)) {
    return '0';
  }
  if (integer) {
    return String(Math.round(value));
  }
  const rounded = Math.round(value * 10) / 10;
  if (Object.is(rounded, -0) || rounded === 0) {
    return '0';
  }
  return Number.isInteger(rounded) ? String(rounded) : rounded.toFixed(1);
}

export function formatUiReadonly(value: number, integer = false): string {
  if (!Number.isFinite(value)) {
    return '—';
  }
  if (!integer && value !== 0 && Math.abs(value) < 0.05) {
    return value < 0 ? '-< 0.1' : '< 0.1';
  }
  return formatUiNumber(value, integer);
}
