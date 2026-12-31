export function formatUiNumber(value: number, integer = false): string {
  if (!Number.isFinite(value)) {
    return '0';
  }
  if (integer) {
    return String(Math.round(value));
  }
  if (value === 0 || Object.is(value, -0)) {
    return '0';
  }
  const abs = Math.abs(value);
  if (abs > 0 && abs < 1e-4) {
    return trimDecimal(value.toExponential(3).replace(/\.?0+e/, 'e'));
  }
  let decimals = 3;
  if (abs < 1) {
    decimals = Math.min(8, Math.max(3, 2 - Math.floor(Math.log10(abs))));
  }
  return trimDecimal(value.toFixed(decimals));
}

export function formatUiGeometry(value: number): string {
  if (!Number.isFinite(value)) {
    return '0';
  }
  if (value === 0 || Object.is(value, -0)) {
    return '0';
  }
  const tenths = Math.round(value * 10) / 10;
  if (Math.abs(tenths - value) <= 1e-9) {
    return formatUiNumber(value);
  }
  const abs = Math.abs(value);
  let decimals = 1;
  while (decimals < 8 && Math.abs(Number(value.toFixed(decimals)) - value) > Math.max(1e-12, abs * 1e-8)) {
    decimals += 1;
  }
  return trimDecimal(value.toFixed(decimals));
}

function trimDecimal(text: string): string {
  if (!text.includes('.')) {
    return text;
  }
  return text.replace(/\.?0+$/, '');
}

export function formatUiReadonly(value: number, integer = false): string {
  if (!Number.isFinite(value)) {
    return '—';
  }
  return formatUiNumber(value, integer);
}
