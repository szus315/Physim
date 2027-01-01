import { Buffer, BufferUsage, Container, Geometry, Mesh, Shader, Text } from 'pixi.js';
import { figureWorldPose } from '../coords';
import { FlagSleeping, type Snapshot, type StaticBody } from '../protocol';
import { triangulatePolygon } from './polygonMesh';

export function parseRgb(color: string): number {
  const match = /rgba?\((\d+),\s*(\d+),\s*(\d+)/.exec(color);
  if (!match) {
    return 0xffffff;
  }
  return (Number(match[1]) << 16) | (Number(match[2]) << 8) | Number(match[3]);
}

function rgbBytes(color: string): [number, number, number] {
  const packed = parseRgb(color);
  return [(packed >> 16) & 255, (packed >> 8) & 255, packed & 255];
}

const VERTEX_SDF = `
precision highp float;
in vec2 aCorner;
in vec4 aPose;
in vec2 aSize;
in vec4 aColor;
in vec2 aMeta;

out vec2 vLocal;
out vec4 vColor;
out float vAlpha;
out vec2 vSize;
out float vBorder;

uniform mat3 uProjectionMatrix;
uniform mat3 uWorldTransformMatrix;
uniform mat3 uTransformMatrix;
uniform vec4 uWorldColorAlpha;
uniform highp float uWorldPerPixel;

void main() {
  float pad = 2.5 * uWorldPerPixel;
  vec2 local = aCorner * (aSize + vec2(pad));
  float c = cos(aPose.z);
  float s = sin(aPose.z);
  vec2 world = aPose.xy + vec2(c * local.x - s * local.y, s * local.x + c * local.y);
  mat3 mvp = uProjectionMatrix * uWorldTransformMatrix * uTransformMatrix;
  gl_Position = vec4((mvp * vec3(world, 1.0)).xy, 0.0, 1.0);
  vLocal = local;
  vColor = aColor;
  vAlpha = aPose.w;
  vSize = aSize;
  vBorder = aMeta.x;
}
`;

const FRAGMENT_CIRCLE = `
precision highp float;
in vec2 vLocal;
in vec4 vColor;
in float vAlpha;
in vec2 vSize;
in float vBorder;

uniform vec4 uWorldColorAlpha;
uniform highp float uWorldPerPixel;

void main() {
  float dist = length(vLocal) - vSize.x;
  float aa = max(uWorldPerPixel * 0.85, 0.0008);
  float fill = 1.0 - smoothstep(-aa, aa, dist);
  if (fill <= 0.001) discard;
  vec3 rgb = vColor.rgb;
  if (vBorder > 0.5) {
    float stroke = 1.35 * uWorldPerPixel;
    float edge = 1.0 - smoothstep(stroke - aa, stroke + aa, abs(dist));
    rgb = mix(rgb, rgb * 0.38, edge);
  }
  if (vLocal.x > vSize.x * 0.22 && abs(vLocal.y) < max(vSize.x * 0.07, uWorldPerPixel)) {
    rgb *= 0.62;
  }
  float alpha = fill * vAlpha * vColor.a * uWorldColorAlpha.a;
  gl_FragColor = vec4(rgb * uWorldColorAlpha.rgb, alpha);
}
`;

const FRAGMENT_BOX = `
precision highp float;
in vec2 vLocal;
in vec4 vColor;
in float vAlpha;
in vec2 vSize;
in float vBorder;

uniform vec4 uWorldColorAlpha;
uniform highp float uWorldPerPixel;

void main() {
  vec2 d = abs(vLocal) - vSize;
  float dist = length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);
  float aa = max(uWorldPerPixel * 0.85, 0.0008);
  float fill = 1.0 - smoothstep(-aa, aa, dist);
  if (fill <= 0.001) discard;
  vec3 rgb = vColor.rgb;
  if (vBorder > 0.5) {
    float stroke = 1.35 * uWorldPerPixel;
    float edge = 1.0 - smoothstep(stroke - aa, stroke + aa, abs(dist));
    rgb = mix(rgb, rgb * 0.38, edge);
  }
  float alpha = fill * vAlpha * vColor.a * uWorldColorAlpha.a;
  gl_FragColor = vec4(rgb * uWorldColorAlpha.rgb, alpha);
}
`;

const VERTEX_POLY = `
precision highp float;
in vec2 aPosition;
in vec4 aColor;
out vec4 vColor;
uniform mat3 uProjectionMatrix;
uniform mat3 uWorldTransformMatrix;
uniform mat3 uTransformMatrix;
uniform vec4 uWorldColorAlpha;
void main() {
  mat3 mvp = uProjectionMatrix * uWorldTransformMatrix * uTransformMatrix;
  gl_Position = vec4((mvp * vec3(aPosition, 1.0)).xy, 0.0, 1.0);
  vColor = aColor * uWorldColorAlpha;
}
`;

const FRAGMENT_POLY = `
precision highp float;
in vec4 vColor;
void main() {
  gl_FragColor = vColor;
}
`;

function makeSdfShader(fragment: string): Shader {
  return Shader.from({
    gl: { vertex: VERTEX_SDF, fragment, name: 'physim-sdf' },
    resources: {
      sdfUniforms: {
        uWorldPerPixel: { value: 0.02, type: 'f32' },
      },
    },
  });
}

function vertexBuffer(data: Float32Array | Uint8Array): Buffer {
  return new Buffer({ data, usage: BufferUsage.VERTEX | BufferUsage.COPY_DST });
}

function indexBuffer(data: Uint32Array): Buffer {
  return new Buffer({ data, usage: BufferUsage.INDEX | BufferUsage.COPY_DST });
}

interface InstancedLayer {
  mesh: Mesh<Geometry, Shader>;
  geometry: Geometry;
  pose: Float32Array;
  size: Float32Array;
  color: Uint8Array;
  meta: Float32Array;
  poseBuffer: Buffer;
  sizeBuffer: Buffer;
  colorBuffer: Buffer;
  metaBuffer: Buffer;
  ids: number[];
  figures: StaticBody[];
  capacity: number;
}

interface PolygonLayer {
  fill: Mesh<Geometry, Shader>;
  border: Mesh<Geometry, Shader>;
  fillGeometry: Geometry;
  borderGeometry: Geometry;
  fillPositions: Float32Array;
  fillColors: Float32Array;
  fillIndices: Uint32Array;
  borderPositions: Float32Array;
  borderColors: Float32Array;
  fillPosBuffer: Buffer;
  fillColorBuffer: Buffer;
  fillIndexBuffer: Buffer;
  borderPosBuffer: Buffer;
  borderColorBuffer: Buffer;
  bodies: Array<{
    id: number;
    figure: StaticBody;
    vertices: Array<{ x: number; y: number }>;
    fillOffset: number;
    fillCount: number;
    borderOffset: number;
    borderCount: number;
    color: [number, number, number];
    showBorder: boolean;
  }>;
}

export class ShapeBatch {
  readonly root = new Container();
  private readonly textLayer = new Container();
  private readonly labels = new Map<number, Text>();
  private readonly labelFigures = new Map<number, StaticBody>();
  private circles: InstancedLayer | null = null;
  private boxes: InstancedLayer | null = null;
  private polygons: PolygonLayer | null = null;
  private circleShader: Shader | null = null;
  private boxShader: Shader | null = null;
  private polyShader: Shader | null = null;
  private polyBorderShader: Shader | null = null;

  constructor() {
    this.root.addChild(this.textLayer);
  }

  setPixelsPerMeter(pixelsPerMeter: number): void {
    const worldPerPixel = 1 / Math.max(1e-3, pixelsPerMeter);
    for (const shader of [this.circleShader, this.boxShader]) {
      if (shader) {
        (shader.resources.sdfUniforms.uniforms as { uWorldPerPixel: number }).uWorldPerPixel = worldPerPixel;
      }
    }
  }

  structureKey(staticBodies: StaticBody[]): string {
    return staticBodies
      .map((body) => {
        const vertices = body.vertices.map((vertex) => `${vertex.x}:${vertex.y}`).join(',');
        return `${body.id}:${body.shape}:${body.halfWidth}:${body.halfHeight}:${vertices}`;
      })
      .join('|');
  }

  appearanceKey(staticBodies: StaticBody[]): string {
    return staticBodies.map((body) => `${body.id}:${body.color}:${body.showBorder ? 1 : 0}:${body.text}:${body.sensor ? 1 : 0}`).join('|');
  }

  applyCircleRadii(staticBodies: StaticBody[]): boolean {
    if (!this.circles) {
      return staticBodies.every((body) => body.shape !== 0);
    }
    const circles = staticBodies.filter((body) => body.shape === 0);
    if (circles.length !== this.circles.ids.length) {
      return false;
    }
    const byId = new Map(circles.map((body) => [body.id, body]));
    for (let index = 0; index < this.circles.ids.length; index += 1) {
      const body = byId.get(this.circles.ids[index]);
      if (!body) {
        return false;
      }
      this.circles.size[index * 2] = body.radius;
      this.circles.size[index * 2 + 1] = body.radius;
    }
    this.circles.sizeBuffer.update();
    return true;
  }

  applyAppearance(staticBodies: StaticBody[]): void {
    const byId = new Map(staticBodies.map((body) => [body.id, body]));
    this.applyInstancedAppearance(this.circles, byId);
    this.applyInstancedAppearance(this.boxes, byId);
    const polygons = staticBodies.filter((body) => body.shape === 2);
    if (this.polygons) {
      const borderChanged = this.polygons.bodies.some((body) => byId.get(body.id)?.showBorder !== body.showBorder);
      if (borderChanged && this.polyShader && this.polyBorderShader) {
        this.root.removeChild(this.polygons.fill);
        this.root.removeChild(this.polygons.border);
        this.polygons.fill.destroy();
        this.polygons.border.destroy();
        this.polygons.fillGeometry.destroy(true);
        this.polygons.borderGeometry.destroy(true);
        this.polygons = polygons.length > 0 ? this.createPolygons(polygons) : null;
        if (this.polygons) {
          this.root.addChild(this.polygons.fill);
          this.root.addChild(this.polygons.border);
        }
      } else {
        for (const packed of this.polygons.bodies) {
          const body = byId.get(packed.id);
          if (!body) {
            continue;
          }
          packed.figure = body;
          packed.color = rgbBytes(body.color);
          const alpha = body.sensor ? 0.42 : 1;
          for (let i = 0; i < packed.fillCount; i += 1) {
            const v = packed.fillOffset + i;
            this.polygons.fillColors[v * 4] = packed.color[0] / 255;
            this.polygons.fillColors[v * 4 + 1] = packed.color[1] / 255;
            this.polygons.fillColors[v * 4 + 2] = packed.color[2] / 255;
            this.polygons.fillColors[v * 4 + 3] = alpha;
          }
          if (packed.showBorder) {
            for (let i = 0; i < packed.borderCount; i += 1) {
              const v = packed.borderOffset + i;
              this.polygons.borderColors[v * 4] = (packed.color[0] / 255) * 0.38;
              this.polygons.borderColors[v * 4 + 1] = (packed.color[1] / 255) * 0.38;
              this.polygons.borderColors[v * 4 + 2] = (packed.color[2] / 255) * 0.38;
              this.polygons.borderColors[v * 4 + 3] = alpha;
              this.polygons.borderColors[v * 4 + 7] = alpha;
            }
          }
        }
        this.polygons.fillColorBuffer.update();
        this.polygons.borderColorBuffer.update();
      }
    }
    this.syncLabelContent(staticBodies);
  }

  rebuild(staticBodies: StaticBody[]): void {
    this.ensureShaders();
    const circles = staticBodies.filter((body) => body.shape === 0);
    const boxes = staticBodies.filter((body) => body.shape === 1);
    const polygons = staticBodies.filter((body) => body.shape === 2);
    this.circles = this.syncInstancedLayer(this.circles, circles, this.circleShader, 0);
    this.boxes = this.syncInstancedLayer(this.boxes, boxes, this.boxShader, this.circles ? 1 : 0);
    const polygonKey = polygons
      .map((body) => `${body.id}:${body.vertices.map((vertex) => `${vertex.x}:${vertex.y}`).join(',')}:${body.showBorder ? 1 : 0}`)
      .join('|');
    const currentPolygonKey = this.polygons
      ? this.polygons.bodies
          .map((body) => `${body.id}:${body.vertices.map((vertex) => `${vertex.x}:${vertex.y}`).join(',')}:${body.showBorder ? 1 : 0}`)
          .join('|')
      : '';
    if (polygonKey !== currentPolygonKey) {
      this.destroyPolygons();
      if (polygons.length > 0 && this.polyShader && this.polyBorderShader) {
        this.polygons = this.createPolygons(polygons);
        this.root.addChild(this.polygons.fill);
        this.root.addChild(this.polygons.border);
      }
    }
    this.root.addChild(this.textLayer);
    this.rebuildLabels(staticBodies);
  }

  sync(snapshot: Snapshot): void {
    const poses = new Map(snapshot.bodies.map((body) => [body.id, body]));
    this.syncInstanced(this.circles, poses);
    this.syncInstanced(this.boxes, poses);
    this.syncPolygons(poses);
    this.syncLabels(poses);
  }

  destroy(): void {
    this.clear();
    this.circleShader?.destroy(true);
    this.boxShader?.destroy(true);
    this.polyShader?.destroy(true);
    this.polyBorderShader?.destroy(true);
    this.circleShader = null;
    this.boxShader = null;
    this.polyShader = null;
    this.polyBorderShader = null;
  }

  private ensureShaders(): void {
    this.circleShader ??= makeSdfShader(FRAGMENT_CIRCLE);
    this.boxShader ??= makeSdfShader(FRAGMENT_BOX);
    this.polyShader ??= Shader.from({
      gl: { vertex: VERTEX_POLY, fragment: FRAGMENT_POLY, name: 'physim-poly' },
    });
    this.polyBorderShader ??= Shader.from({
      gl: { vertex: VERTEX_POLY, fragment: FRAGMENT_POLY, name: 'physim-poly-border' },
    });
  }

  private createInstanced(bodies: StaticBody[], shader: Shader): InstancedLayer {
    const count = bodies.length;
    const pose = new Float32Array(count * 4);
    const size = new Float32Array(count * 2);
    const color = new Uint8Array(count * 4);
    const meta = new Float32Array(count * 2);
    const ids: number[] = [];
    bodies.forEach((body, index) => {
      ids.push(body.id);
      if (body.shape === 0) {
        size[index * 2] = body.radius;
        size[index * 2 + 1] = body.radius;
      } else {
        size[index * 2] = body.halfWidth;
        size[index * 2 + 1] = body.halfHeight;
      }
      const [r, g, b] = rgbBytes(body.color);
      color[index * 4] = r;
      color[index * 4 + 1] = g;
      color[index * 4 + 2] = b;
      color[index * 4 + 3] = 255;
      meta[index * 2] = body.showBorder ? 1 : 0;
      meta[index * 2 + 1] = body.heavy ? 1 : 0;
      pose[index * 4 + 3] = 1;
    });
    const poseBuffer = vertexBuffer(pose);
    const sizeBuffer = vertexBuffer(size);
    const colorBuffer = vertexBuffer(color);
    const metaBuffer = vertexBuffer(meta);
    const geometry = new Geometry({
      attributes: {
        aCorner: { buffer: new Float32Array([-1, -1, 1, -1, 1, 1, -1, 1]), format: 'float32x2' },
        aPose: { buffer: poseBuffer, format: 'float32x4', instance: true },
        aSize: { buffer: sizeBuffer, format: 'float32x2', instance: true },
        aColor: { buffer: colorBuffer, format: 'unorm8x4', instance: true },
        aMeta: { buffer: metaBuffer, format: 'float32x2', instance: true },
      },
      indexBuffer: new Uint32Array([0, 1, 2, 0, 2, 3]),
      instanceCount: count,
    });
    const mesh = new Mesh({ geometry, shader });
    return { mesh, geometry, pose, size, color, meta, poseBuffer, sizeBuffer, colorBuffer, metaBuffer, ids, figures: bodies, capacity: count };
  }

  private fillInstanced(layer: InstancedLayer, bodies: StaticBody[]): void {
    layer.ids = [];
    layer.figures = bodies;
    bodies.forEach((body, index) => {
      layer.ids.push(body.id);
      if (body.shape === 0) {
        layer.size[index * 2] = body.radius;
        layer.size[index * 2 + 1] = body.radius;
      } else {
        layer.size[index * 2] = body.halfWidth;
        layer.size[index * 2 + 1] = body.halfHeight;
      }
      const [r, g, b] = rgbBytes(body.color);
      layer.color[index * 4] = r;
      layer.color[index * 4 + 1] = g;
      layer.color[index * 4 + 2] = b;
      layer.color[index * 4 + 3] = 255;
      layer.meta[index * 2] = body.showBorder ? 1 : 0;
      layer.meta[index * 2 + 1] = body.heavy ? 1 : 0;
      layer.pose[index * 4 + 3] = 1;
    });
    layer.geometry.instanceCount = bodies.length;
    layer.sizeBuffer.update();
    layer.colorBuffer.update();
    layer.metaBuffer.update();
    layer.poseBuffer.update();
  }

  private destroyInstanced(layer: InstancedLayer | null): void {
    if (!layer) {
      return;
    }
    this.root.removeChild(layer.mesh);
    layer.mesh.destroy();
    layer.geometry.destroy(true);
  }

  private destroyPolygons(): void {
    if (!this.polygons) {
      return;
    }
    this.root.removeChild(this.polygons.fill);
    this.root.removeChild(this.polygons.border);
    this.polygons.fill.destroy();
    this.polygons.border.destroy();
    this.polygons.fillGeometry.destroy(true);
    this.polygons.borderGeometry.destroy(true);
    this.polygons = null;
  }

  private syncInstancedLayer(
    layer: InstancedLayer | null,
    bodies: StaticBody[],
    shader: Shader | null,
    childIndex: number,
  ): InstancedLayer | null {
    if (bodies.length === 0 || !shader) {
      this.destroyInstanced(layer);
      return null;
    }
    if (layer && layer.capacity >= bodies.length) {
      this.fillInstanced(layer, bodies);
      return layer;
    }
    this.destroyInstanced(layer);
    const capacity = Math.max(bodies.length, layer ? layer.capacity * 2 : bodies.length);
    const padded = bodies.slice();
    while (padded.length < capacity) {
      padded.push(bodies[0]);
    }
    const created = this.createInstanced(padded, shader);
    this.fillInstanced(created, bodies);
    this.root.addChildAt(created.mesh, Math.min(childIndex, this.root.children.length));
    return created;
  }

  private createPolygons(bodies: StaticBody[]): PolygonLayer {
    let fillVerts = 0;
    let fillIdx = 0;
    let borderVerts = 0;
    for (const body of bodies) {
      const count = Math.max(3, body.vertices.length);
      fillVerts += count;
      fillIdx += Math.max(0, triangulatePolygon(body.vertices).length);
      if (body.showBorder) {
        borderVerts += count * 2;
      }
    }
    const fillPositions = new Float32Array(Math.max(6, fillVerts * 2));
    const fillColors = new Float32Array(Math.max(12, fillVerts * 4));
    const fillIndices = new Uint32Array(Math.max(3, fillIdx));
    const borderPositions = new Float32Array(Math.max(4, borderVerts * 2));
    const borderColors = new Float32Array(Math.max(8, borderVerts * 4));
    const packed: PolygonLayer['bodies'] = [];
    let fillOffset = 0;
    let indexOffset = 0;
    let borderOffset = 0;
    for (const body of bodies) {
      const vertices = body.vertices.length >= 3 ? body.vertices : [];
      const count = vertices.length;
      const color = rgbBytes(body.color);
      for (let i = 0; i < count; i += 1) {
        const v = fillOffset + i;
        fillColors[v * 4] = color[0] / 255;
        fillColors[v * 4 + 1] = color[1] / 255;
        fillColors[v * 4 + 2] = color[2] / 255;
        fillColors[v * 4 + 3] = 1;
      }
      const triangles = triangulatePolygon(vertices);
      for (let i = 0; i + 2 < triangles.length; i += 3) {
        fillIndices[indexOffset] = fillOffset + triangles[i];
        fillIndices[indexOffset + 1] = fillOffset + triangles[i + 1];
        fillIndices[indexOffset + 2] = fillOffset + triangles[i + 2];
        indexOffset += 3;
      }
      const borderCount = body.showBorder ? count * 2 : 0;
      if (body.showBorder) {
        for (let i = 0; i < borderCount; i += 1) {
          const v = borderOffset + i;
          borderColors[v * 4] = (color[0] / 255) * 0.38;
          borderColors[v * 4 + 1] = (color[1] / 255) * 0.38;
          borderColors[v * 4 + 2] = (color[2] / 255) * 0.38;
          borderColors[v * 4 + 3] = 1;
        }
      }
      packed.push({
        id: body.id,
        figure: body,
        vertices,
        fillOffset,
        fillCount: count,
        borderOffset,
        borderCount,
        color,
        showBorder: body.showBorder,
      });
      fillOffset += count;
      borderOffset += borderCount;
    }
    const fillPosBuffer = vertexBuffer(fillPositions);
    const fillColorBuffer = vertexBuffer(fillColors);
    const fillIndexBuffer = indexBuffer(fillIndices);
    const fillGeometry = new Geometry({
      attributes: {
        aPosition: { buffer: fillPosBuffer, format: 'float32x2' },
        aColor: { buffer: fillColorBuffer, format: 'float32x4' },
      },
      indexBuffer: fillIndexBuffer,
    });
    const borderPosBuffer = vertexBuffer(borderPositions);
    const borderColorBuffer = vertexBuffer(borderColors);
    const borderGeometry = new Geometry({
      attributes: {
        aPosition: { buffer: borderPosBuffer, format: 'float32x2' },
        aColor: { buffer: borderColorBuffer, format: 'float32x4' },
      },
      topology: 'line-list',
    });
    return {
      fill: new Mesh({ geometry: fillGeometry, shader: this.polyShader! }),
      border: new Mesh({ geometry: borderGeometry, shader: this.polyBorderShader! }),
      fillGeometry,
      borderGeometry,
      fillPositions,
      fillColors,
      fillIndices,
      borderPositions,
      borderColors,
      fillPosBuffer,
      fillColorBuffer,
      fillIndexBuffer,
      borderPosBuffer,
      borderColorBuffer,
      bodies: packed,
    };
  }

  private syncInstanced(
    layer: InstancedLayer | null,
    poses: Map<number, { id: number; x: number; y: number; angle: number; flags: number }>,
  ): void {
    if (!layer) {
      return;
    }
    for (let i = 0; i < layer.ids.length; i += 1) {
      const figure = layer.figures[i];
      const pose = poses.get(figure.bodyId ?? figure.id);
      if (!pose) {
        continue;
      }
      const world = figureWorldPose(pose.x, pose.y, pose.angle, figure.localX ?? 0, figure.localY ?? 0, figure.localAngle ?? 0);
      layer.pose[i * 4] = world.x;
      layer.pose[i * 4 + 1] = world.y;
      layer.pose[i * 4 + 2] = world.angle;
      const sleepAlpha = (pose.flags & FlagSleeping) !== 0 ? 0.72 : 1;
      layer.pose[i * 4 + 3] = figure.sensor ? sleepAlpha * 0.42 : sleepAlpha;
    }
    layer.poseBuffer.update();
  }

  private syncPolygons(
    poses: Map<number, { id: number; x: number; y: number; angle: number; flags: number }>,
  ): void {
    const layer = this.polygons;
    if (!layer) {
      return;
    }
    for (const body of layer.bodies) {
      const pose = poses.get(body.figure.bodyId ?? body.figure.id);
      if (!pose) {
        continue;
      }
      const world = figureWorldPose(
        pose.x,
        pose.y,
        pose.angle,
        body.figure.localX ?? 0,
        body.figure.localY ?? 0,
        body.figure.localAngle ?? 0,
      );
      const sleepAlpha = (pose.flags & FlagSleeping) !== 0 ? 0.72 : 1;
      const alpha = body.figure.sensor ? sleepAlpha * 0.42 : sleepAlpha;
      const c = Math.cos(world.angle);
      const s = Math.sin(world.angle);
      for (let i = 0; i < body.fillCount; i += 1) {
        const local = body.vertices[i];
        const worldX = world.x + c * local.x - s * local.y;
        const worldY = world.y + s * local.x + c * local.y;
        const v = body.fillOffset + i;
        layer.fillPositions[v * 2] = worldX;
        layer.fillPositions[v * 2 + 1] = worldY;
        layer.fillColors[v * 4 + 3] = alpha;
        if (body.showBorder) {
          const next = body.vertices[(i + 1) % body.fillCount];
          const nextX = world.x + c * next.x - s * next.y;
          const nextY = world.y + s * next.x + c * next.y;
          const edge = body.borderOffset + i * 2;
          layer.borderPositions[edge * 2] = worldX;
          layer.borderPositions[edge * 2 + 1] = worldY;
          layer.borderPositions[edge * 2 + 2] = nextX;
          layer.borderPositions[edge * 2 + 3] = nextY;
          layer.borderColors[edge * 4 + 3] = alpha;
          layer.borderColors[edge * 4 + 7] = alpha;
        }
      }
    }
    layer.fillPosBuffer.update();
    layer.fillColorBuffer.update();
    layer.borderPosBuffer.update();
    layer.borderColorBuffer.update();
  }

  private applyInstancedAppearance(layer: InstancedLayer | null, byId: Map<number, StaticBody>): void {
    if (!layer) {
      return;
    }
    for (let i = 0; i < layer.ids.length; i += 1) {
      const body = byId.get(layer.ids[i]);
      if (!body) {
        continue;
      }
      layer.figures[i] = body;
      const [r, g, b] = rgbBytes(body.color);
      layer.color[i * 4] = r;
      layer.color[i * 4 + 1] = g;
      layer.color[i * 4 + 2] = b;
      layer.meta[i * 2] = body.showBorder ? 1 : 0;
    }
    layer.colorBuffer.update();
    layer.metaBuffer.update();
  }

  private syncLabelContent(staticBodies: StaticBody[]): void {
    const needed = new Set<number>();
    for (const body of staticBodies) {
      if (body.shape !== 1 || !body.text) {
        continue;
      }
      needed.add(body.id);
      const existing = this.labels.get(body.id);
      if (existing) {
        this.labelFigures.set(body.id, body);
        existing.alpha = body.sensor ? 0.55 : 1;
        if (existing.text !== body.text) {
          existing.text = body.text;
        }
        continue;
      }
      this.addLabel(body);
    }
    for (const [id, label] of this.labels) {
      if (!needed.has(id)) {
        this.textLayer.removeChild(label);
        label.destroy();
        this.labels.delete(id);
        this.labelFigures.delete(id);
      }
    }
  }

  private addLabel(body: StaticBody): void {
    const label = new Text({
      text: body.text,
      style: {
        fontFamily: 'Segoe UI, sans-serif',
        fontSize: 24,
        fill: 0x142332,
        align: 'center',
        wordWrap: true,
        wordWrapWidth: 180,
      },
    });
    label.anchor.set(0.5);
    const worldHeight = Math.min(body.halfHeight * 1.35, 0.42);
    const scale = worldHeight / 24;
    label.scale.set(scale, -scale);
    label.style.wordWrapWidth = Math.max(24, (body.halfWidth * 1.7) / scale);
    this.textLayer.addChild(label);
    this.labels.set(body.id, label);
    this.labelFigures.set(body.id, body);
  }

  private rebuildLabels(staticBodies: StaticBody[]): void {
    const keep = new Set<number>();
    for (const body of staticBodies) {
      if (body.shape !== 1 || !body.text) {
        continue;
      }
      keep.add(body.id);
      const existing = this.labels.get(body.id);
      const previous = this.labelFigures.get(body.id);
      if (existing && previous && previous.text === body.text && previous.halfWidth === body.halfWidth && previous.halfHeight === body.halfHeight) {
        this.labelFigures.set(body.id, body);
        continue;
      }
      if (existing) {
        this.textLayer.removeChild(existing);
        existing.destroy();
        this.labels.delete(body.id);
      }
      this.addLabel(body);
    }
    for (const [id, label] of this.labels) {
      if (keep.has(id)) {
        continue;
      }
      this.textLayer.removeChild(label);
      label.destroy();
      this.labels.delete(id);
      this.labelFigures.delete(id);
    }
  }

  private syncLabels(
    poses: Map<number, { id: number; x: number; y: number; angle: number; flags: number }>,
  ): void {
    for (const [id, label] of this.labels) {
      const figure = this.labelFigures.get(id);
      const pose = figure ? poses.get(figure.bodyId ?? figure.id) : undefined;
      if (!pose || !figure) {
        label.visible = false;
        continue;
      }
      const world = figureWorldPose(pose.x, pose.y, pose.angle, figure.localX ?? 0, figure.localY ?? 0, figure.localAngle ?? 0);
      label.visible = true;
      label.position.set(world.x, world.y);
      label.rotation = world.angle;
      const sleepAlpha = (pose.flags & FlagSleeping) !== 0 ? 0.72 : 1;
      label.alpha = figure.sensor ? sleepAlpha * 0.55 : sleepAlpha;
    }
  }

  private clear(): void {
    this.destroyInstanced(this.circles);
    this.circles = null;
    this.destroyInstanced(this.boxes);
    this.boxes = null;
    this.destroyPolygons();
    for (const label of this.labels.values()) {
      this.textLayer.removeChild(label);
      label.destroy();
    }
    this.labels.clear();
    this.labelFigures.clear();
  }
}
