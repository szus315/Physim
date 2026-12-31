let layer = 40;

export function raiseLayer(): number {
  layer += 1;
  return layer;
}

export function currentLayer(): number {
  return layer;
}
