export const RAD_TO_DEG = 180 / Math.PI;
export const DEG_TO_RAD = Math.PI / 180;

export function radToDeg(value: number): number {
  return value * RAD_TO_DEG;
}

export function degToRad(value: number): number {
  return value * DEG_TO_RAD;
}

export function radToRpm(value: number): number {
  return (value * 60) / (Math.PI * 2);
}

export function rpmToRad(value: number): number {
  return (value * Math.PI * 2) / 60;
}
