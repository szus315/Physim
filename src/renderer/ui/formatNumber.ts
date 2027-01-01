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

export const MIN_CIRCLE_RADIUS_M = 0.0078125;
export const MIN_BOX_HALF_M = 0.0078125;

export type LengthUnit = 'м' | 'см';

export function lengthDisplayUnit(meters: number): LengthUnit {
  return Math.abs(meters) < 1 ? 'см' : 'м';
}

export function metersToLengthValue(meters: number, unit: LengthUnit): number {
  return unit === 'см' ? meters * 100 : meters;
}

export function lengthValueToMeters(value: number, unit: LengthUnit): number {
  return unit === 'см' ? value / 100 : value;
}

function formatLengthMagnitude(value: number): string {
  if (!Number.isFinite(value) || value === 0 || Object.is(value, -0)) {
    return '0';
  }
  const abs = Math.abs(value);
  let decimals = 2;
  if (abs < 0.01) {
    decimals = 4;
  } else if (abs < 1) {
    decimals = 3;
  }
  const rounded = Number(value.toFixed(decimals));
  if (rounded === 0) {
    return trimDecimal(value.toPrecision(3));
  }
  return trimDecimal(rounded.toFixed(decimals));
}

export function formatLengthValue(meters: number, unit: LengthUnit = lengthDisplayUnit(meters)): string {
  if (!Number.isFinite(meters)) {
    return '0';
  }
  return formatLengthMagnitude(metersToLengthValue(meters, unit));
}

export function formatTime(seconds: number): string {
  if (!Number.isFinite(seconds) || seconds < 0) {
    return '—';
  }
  if (seconds === 0) {
    return '0 с';
  }
  if (seconds < 1) {
    const ms = seconds * 1000;
    if (ms < 1) {
      return `${formatUiNumber(ms * 1000)} мкс`;
    }
    return `${formatUiNumber(ms)} мс`;
  }
  return `${formatUiNumber(seconds)} с`;
}

export function formatLength(meters: number): string {
  if (!Number.isFinite(meters)) {
    return '—';
  }
  const unit = lengthDisplayUnit(meters);
  return `${formatLengthValue(meters, unit)} ${unit}`;
}

export function formatLengthSize(width: number, height: number): string {
  return `${formatLength(width)} × ${formatLength(height)}`;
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
