export function triangulatePolygon(vertices: Array<{ x: number; y: number }>): number[] {
  if (vertices.length < 3) {
    return [];
  }
  let area = 0;
  for (let i = 0; i < vertices.length; i += 1) {
    const a = vertices[i];
    const b = vertices[(i + 1) % vertices.length];
    area += a.x * b.y - b.x * a.y;
  }
  const index = vertices.map((_, i) => i);
  if (area < 0) {
    index.reverse();
  }
  const triangles: number[] = [];
  let guard = 0;
  while (index.length > 3 && guard < 4096) {
    guard += 1;
    let clipped = false;
    for (let i = 0; i < index.length; i += 1) {
      const i0 = index[(i + index.length - 1) % index.length];
      const i1 = index[i];
      const i2 = index[(i + 1) % index.length];
      const a = vertices[i0];
      const b = vertices[i1];
      const c = vertices[i2];
      const cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
      if (!(cross > 1e-8)) {
        continue;
      }
      let blocked = false;
      for (const other of index) {
        if (other === i0 || other === i1 || other === i2) {
          continue;
        }
        if (pointInTriangle(vertices[other], a, b, c)) {
          blocked = true;
          break;
        }
      }
      if (blocked) {
        continue;
      }
      triangles.push(i0, i1, i2);
      index.splice(i, 1);
      clipped = true;
      break;
    }
    if (!clipped) {
      break;
    }
  }
  if (index.length === 3) {
    triangles.push(index[0], index[1], index[2]);
  }
  return triangles;
}

function pointInTriangle(
  p: { x: number; y: number },
  a: { x: number; y: number },
  b: { x: number; y: number },
  c: { x: number; y: number },
): boolean {
  const c1 = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
  const c2 = (c.x - b.x) * (p.y - b.y) - (c.y - b.y) * (p.x - b.x);
  const c3 = (a.x - c.x) * (p.y - c.y) - (a.y - c.y) * (p.x - c.x);
  const hasNeg = c1 < -1e-8 || c2 < -1e-8 || c3 < -1e-8;
  const hasPos = c1 > 1e-8 || c2 > 1e-8 || c3 > 1e-8;
  return !(hasNeg && hasPos);
}
