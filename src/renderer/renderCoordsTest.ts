import { Camera } from './camera';
import {
  figureWorldPose,
  physicsLocalToWorld,
  screenToWorld,
  visualLocalToWorld,
  worldPointToScreenViaContainer,
  worldToBodyLocal,
  worldToScreen,
} from './coords';
import { nearestMoveSnapLocal, snapWorld, snappedMoveTranslation, visibleGridStep } from './editor/gridSnap';
import { formatLength, formatLengthSize, formatLengthValue, formatUiGeometry, formatUiNumber, lengthValueToMeters, metersToLengthValue } from './ui/formatNumber';
import { pickBody } from './editor/hitTest';
import { beltContour, springCoilCount } from './editor/jointPose';
import type { DynamicBody, Snapshot, SnapshotHeader, StaticBody } from './protocol';
import { PixiWebglRenderer } from './render/PixiWebglRenderer';

interface TestState {
  done: boolean;
  ok?: boolean;
  error?: string;
  details?: unknown;
}

declare global {
  interface Window {
    __PHYSIM_RENDER_COORDS_TEST__?: TestState;
  }
}

const BODY_COLOR = { r: 64, g: 196, b: 96 };
const DEG = Math.PI / 180;
const RECT_ANGLES = [0, 30 * DEG, -30 * DEG, 90 * DEG];
const ASYMMETRIC_POLYGON = [
  { x: -0.95, y: -0.42 },
  { x: 1.05, y: -0.28 },
  { x: 0.18, y: 0.92 },
];

function fail(message: string): never {
  throw new Error(message);
}

function almostEqual(a: number, b: number, eps = 1e-6): boolean {
  return Math.abs(a - b) <= eps;
}

function makeHeader(partial: Partial<SnapshotHeader> = {}): SnapshotHeader {
  return {
    sequence: 1,
    bodyCount: 1,
    staticGeneration: 1,
    paused: true,
    simTime: 0,
    achievedSpeed: 1,
    achievedHz: 320,
    stepMs: 0,
    lagMs: 0,
    droppedSteps: 0,
    contactCount: 0,
    awakeCount: 1,
    physicsHz: 320,
    timeScale: 1,
    substeps: 4,
    workerCount: 1,
    dragActive: false,
    dragBodyId: 0,
    grabX: 0,
    grabY: 0,
    cursorX: 0,
    cursorY: 0,
    boundsMinX: -80,
    boundsMinY: -80,
    boundsMaxX: 80,
    boundsMaxY: 80,
    wallLeft: false,
    wallRight: false,
    wallBottom: false,
    wallTop: false,
    droppedStepsInterval: 0,
    backlogSteps: 0,
    ...partial,
  };
}

function rectBody(id: number, kind: number, halfWidth: number, halfHeight: number): StaticBody {
  return {
    id,
    shape: 1,
    kind,
    heavy: false,
    color: `rgb(${BODY_COLOR.r}, ${BODY_COLOR.g}, ${BODY_COLOR.b})`,
    radius: 0,
    halfWidth,
    halfHeight,
    vertices: [
      { x: -halfWidth, y: -halfHeight },
      { x: halfWidth, y: -halfHeight },
      { x: halfWidth, y: halfHeight },
      { x: -halfWidth, y: halfHeight },
    ],
    showBorder: true,
    text: '',
    density: 1,
    friction: 0.4,
    restitution: 0.1,
    limitRotation: true,
    collisionLayers: 1,
    sensor: false,
    contactEvents: false,
  };
}

function circleBody(id: number, kind: number, radius: number): StaticBody {
  return {
    id,
    shape: 0,
    kind,
    heavy: false,
    color: `rgb(${BODY_COLOR.r}, ${BODY_COLOR.g}, ${BODY_COLOR.b})`,
    radius,
    halfWidth: 0,
    halfHeight: 0,
    vertices: [],
    showBorder: true,
    text: '',
    density: 1,
    friction: 0.4,
    restitution: 0.1,
    limitRotation: true,
    collisionLayers: 1,
    sensor: false,
    contactEvents: false,
  };
}

function polygonBody(id: number, kind: number): StaticBody {
  return {
    id,
    shape: 2,
    kind,
    heavy: false,
    color: `rgb(${BODY_COLOR.r}, ${BODY_COLOR.g}, ${BODY_COLOR.b})`,
    radius: 0,
    halfWidth: 1.05,
    halfHeight: 0.92,
    vertices: ASYMMETRIC_POLYGON.map((vertex) => ({ ...vertex })),
    showBorder: true,
    text: '',
    density: 1,
    friction: 0.4,
    restitution: 0.1,
    limitRotation: true,
    collisionLayers: 1,
    sensor: false,
    contactEvents: false,
  };
}

function snapshotFor(body: DynamicBody, header: Partial<SnapshotHeader> = {}): Snapshot {
  return {
    header: makeHeader({ bodyCount: 1, ...header }),
    bodies: [body],
  };
}

function pointInPolygon(x: number, y: number, vertices: Array<{ x: number; y: number }>): boolean {
  let inside = false;
  for (let i = 0, j = vertices.length - 1; i < vertices.length; j = i, i += 1) {
    const xi = vertices[i].x;
    const yi = vertices[i].y;
    const xj = vertices[j].x;
    const yj = vertices[j].y;
    const intersects = yi > y !== yj > y && x < ((xj - xi) * (y - yi)) / (yj - yi + 0) + xi;
    if (intersects) {
      inside = !inside;
    }
  }
  return inside;
}

function distanceToSegment(px: number, py: number, ax: number, ay: number, bx: number, by: number): number {
  const dx = bx - ax;
  const dy = by - ay;
  const lengthSq = dx * dx + dy * dy;
  const t = lengthSq > 0 ? Math.max(0, Math.min(1, ((px - ax) * dx + (py - ay) * dy) / lengthSq)) : 0;
  return Math.hypot(px - (ax + dx * t), py - (ay + dy * t));
}

function distanceToPolygon(x: number, y: number, vertices: Array<{ x: number; y: number }>): number {
  let min = Number.POSITIVE_INFINITY;
  for (let i = 0; i < vertices.length; i += 1) {
    const a = vertices[i];
    const b = vertices[(i + 1) % vertices.length];
    min = Math.min(min, distanceToSegment(x, y, a.x, a.y, b.x, b.y));
  }
  return min;
}

function isBodyPixel(r: number, g: number, b: number): boolean {
  return g > 120 && g > r + 40 && g > b + 20;
}

function isGrabPixel(r: number, g: number, b: number): boolean {
  return r > 200 && g > 170 && b < 180;
}

function almost(a: number, b: number, eps = 1e-4): boolean {
  return Math.abs(a - b) <= eps;
}

function checkCameraLimits(): void {
  const camera = new Camera();
  camera.fitBounds(-50, 0, 50, 60, 1280, 720);
  if (!almost(camera.pixelsPerMeter, camera.minPixelsPerMeter())) {
    fail('fit scale is not the max zoom-out');
  }
  if (!almost(camera.x, 0) || !almost(camera.y, 30)) {
    fail('fit did not center the world');
  }

  camera.pixelsPerMeter = 42;
  camera.setViewport(1280, 720);
  camera.setWorldBounds(-50, 0, 50, 60);
  camera.x = 1000;
  camera.y = 1000;
  camera.constrain();
  const viewW = 1280 / 42;
  const viewH = 720 / 42;
  const maxX = 50 - viewW * 0.5 + viewW * 0.15;
  const maxY = 60 - viewH * 0.5 + viewH * 0.15;
  if (camera.x > maxX + 1e-4 || camera.y > maxY + 1e-4) {
    fail('camera pan limits');
  }

  camera.x = 0;
  camera.y = 30;
  const before = camera.screenToWorld(900, 200, 1280, 720);
  camera.zoomAt(900, 200, 1280, 720, 1.12);
  const after = camera.screenToWorld(900, 200, 1280, 720);
  if (Math.hypot(before.x - after.x, before.y - after.y) > 0.05) {
    fail('cursor zoom lost the pointer when bounds allow');
  }

  camera.pixelsPerMeter = 4;
  camera.setViewport(800, 600);
  camera.setWorldBounds(-10, 0, 10, 8);
  if (!almost(camera.x, 0) || !almost(camera.y, 4)) {
    fail('oversized viewport did not center the world');
  }

  camera.fitBounds(-50, 0, 50, 60, 1280, 720);
  camera.setViewport(640, 360);
  if (camera.pixelsPerMeter + 1e-4 < camera.minPixelsPerMeter()) {
    fail('resize did not keep zoom-out limit');
  }

  camera.fitBounds(-50, 0, 50, 60, 1280, 720);
  const worldMin = camera.minPixelsPerMeter();
  camera.focusExtents(4, 8, 4, 8, 1280, 720);
  if (camera.pixelsPerMeter > 2560 + 1e-4 || camera.pixelsPerMeter + 1e-4 < worldMin) {
    fail('point focus zoom left camera limits');
  }
  camera.focusExtents(-2, 3, 2, 7, 1280, 720);
  if (Math.abs(camera.x) > 1e-4 || Math.abs(camera.y - 5) > 1e-4) {
    fail('focus did not center the target extents');
  }
  camera.x = 1000;
  camera.constrain();
  if (camera.x > 50) {
    fail('focus changed world camera limits');
  }
}

function checkGridSnap(): void {
  const samples = [8.4, 12, 20, 40, 42, 80, 139.8, 220, 320, 2560, 3000];
  let previous = visibleGridStep(samples[0]);
  for (const ppm of samples) {
    const step = visibleGridStep(ppm);
    const screen = step * ppm;
    if (!(step > 0) || Math.abs(Math.log2(step) - Math.round(Math.log2(step))) > 1e-9) {
      fail(`grid step is not a power of two at ${ppm} px/m`);
    }
    if (screen < 40 - 1e-6 || screen > 80 + 1e-6) {
      fail(`grid screen spacing ${screen} px is outside 40-80 at ${ppm} px/m`);
    }
    if (ppm > samples[0] && step > previous + 1e-12) {
      fail('grid step increased while zooming in');
    }
    previous = step;
  }
  if (visibleGridStep(42) !== 1 || visibleGridStep(20) !== 2 || visibleGridStep(80) !== 0.5 || visibleGridStep(3000) !== 0.015625) {
    fail('adaptive grid step levels');
  }
  if (visibleGridStep(220) !== 0.25 || visibleGridStep(320) !== 0.125 || visibleGridStep(2560) !== 0.015625) {
    fail('max zoom grid step');
  }
  if (!almost(snapWorld(-1.4, 1), -1) || !almost(snapWorld(1.6, 1), 2) || !almost(snapWorld(-3.2, 2), -4)) {
    fail('grid snap rounding');
  }
  const fine = 0.015625;
  if (!almost(snapWorld(-0.02, fine), -0.015625) || !almost(snapWorld(0.03, fine), 0.03125) || !almost(snapWorld(-0.007, fine), -0.0)) {
    fail('fine grid snap rounding');
  }
  if (formatUiNumber(1500) !== '1500' || formatUiNumber(12.5) !== '12.5' || formatUiNumber(0.75) !== '0.75') {
    fail('adaptive formatting changed ordinary values');
  }
  if (formatUiNumber(0.025) !== '0.025' || formatUiNumber(0.00365) !== '0.00365' || formatUiNumber(0.015625) !== '0.0156') {
    fail('adaptive formatting lost a small physical value');
  }
  if (formatUiGeometry(0.015625) !== '0.015625' || formatUiGeometry(0.25) !== '0.25') {
    fail('geometry formatting lost a fine size');
  }
  if (formatUiGeometry(1) !== '1' || formatUiGeometry(1.5) !== '1.5') {
    fail('geometry formatting changed ordinary sizes');
  }
  if (formatLength(0.0625) !== '6.25 см' || formatLength(0.25) !== '25 см' || formatLength(0.8) !== '80 см') {
    fail('length formatter missed centimetre values');
  }
  if (formatLength(1) !== '1 м' || formatLength(2.5) !== '2.5 м' || formatLength(0) !== '0 см') {
    fail('length formatter missed metre boundary or zero');
  }
  if (formatLengthSize(0.0625, 0.0625) !== '6.25 см × 6.25 см' || formatLengthSize(1.2, 0.25) !== '1.2 м × 25 см') {
    fail('length formatter mixed units');
  }
  if (formatLength(-0.25) !== '-25 см' || formatLength(0.015625) !== '1.56 см') {
    fail('length formatter lost a signed or fine grid value');
  }
  if (formatLengthValue(0.0625) !== '6.25' || Math.abs(lengthValueToMeters(6.25, 'см') - 0.0625) > 1e-12) {
    fail('length editor conversion lost precision');
  }
  if (Math.abs(metersToLengthValue(0.0625, 'см') - 6.25) > 1e-12) {
    fail('length display conversion changed metres');
  }

  const box = {
    shape: 1,
    halfWidth: 0.5,
    halfHeight: 1,
    vertices: [
      { x: -0.5, y: -1 },
      { x: 0.5, y: -1 },
      { x: 0.5, y: 1 },
      { x: -0.5, y: 1 },
    ],
  };
  const boxPose = { x: 0.2, y: 0.3, angle: 0 };
  const boxLocal = nearestMoveSnapLocal(box, boxPose, -0.15, -0.62);
  if (!almost(boxLocal.x, -0.5) || !almost(boxLocal.y, -1)) {
    fail('rectangle snap anchor is not the nearest corner');
  }
  const boxStart = physicsLocalToWorld(boxPose.x, boxPose.y, boxPose.angle, boxLocal.x, boxLocal.y);
  const boxDelta = snappedMoveTranslation(boxStart.x, boxStart.y, 0.42, 0.41, 1, true);
  const boxX = boxPose.x + boxDelta.x;
  const boxY = boxPose.y + boxDelta.y;
  if (!almost(boxX - 0.5, Math.round(boxX - 0.5)) || !almost(boxY - 1, Math.round(boxY - 1))) {
    fail('1x2 rectangle did not land on cell boundaries');
  }

  const odd = {
    shape: 1,
    halfWidth: 0.35,
    halfHeight: 0.65,
    vertices: [],
  };
  const oddPose = { x: -2.2, y: -1.4, angle: 0 };
  const oddLocal = nearestMoveSnapLocal(odd, oddPose, -2.5, -2.0);
  const oddStart = physicsLocalToWorld(oddPose.x, oddPose.y, oddPose.angle, oddLocal.x, oddLocal.y);
  const oddDelta = snappedMoveTranslation(oddStart.x, oddStart.y, 0.37, 0.28, 1, true);
  const oddAnchorX = oddStart.x + oddDelta.x;
  const oddAnchorY = oddStart.y + oddDelta.y;
  if (!almost(oddAnchorX, Math.round(oddAnchorX)) || !almost(oddAnchorY, Math.round(oddAnchorY))) {
    fail('non-multiple rectangle corner did not snap to the grid');
  }
  if (!almost(odd.halfWidth, 0.35) || !almost(odd.halfHeight, 0.65)) {
    fail('non-multiple rectangle size changed');
  }

  const rotatedPose = { x: 1.2, y: -0.8, angle: 30 * DEG };
  const rotatedLocal = nearestMoveSnapLocal(box, rotatedPose, 1.7, -1.6);
  const rotatedStart = physicsLocalToWorld(rotatedPose.x, rotatedPose.y, rotatedPose.angle, rotatedLocal.x, rotatedLocal.y);
  const rotatedDelta = snappedMoveTranslation(rotatedStart.x, rotatedStart.y, -0.33, 0.27, 1, true);
  const rotatedAnchor = physicsLocalToWorld(
    rotatedPose.x + rotatedDelta.x,
    rotatedPose.y + rotatedDelta.y,
    rotatedPose.angle,
    rotatedLocal.x,
    rotatedLocal.y,
  );
  if (!almost(rotatedAnchor.x, Math.round(rotatedAnchor.x)) || !almost(rotatedAnchor.y, Math.round(rotatedAnchor.y))) {
    fail('rotated rectangle corner did not snap to the grid');
  }

  const polygon = {
    shape: 2,
    halfWidth: 1.05,
    halfHeight: 0.92,
    vertices: [
      { x: -0.95, y: -0.42 },
      { x: 1.05, y: -0.28 },
      { x: 0.18, y: 0.92 },
    ],
  };
  const polygonPose = { x: -1.1, y: 2.4, angle: -0.3 };
  const polygonLocal = nearestMoveSnapLocal(polygon, polygonPose, -0.2, 3.1);
  if (!almost(polygonLocal.x, 0.18) || !almost(polygonLocal.y, 0.92)) {
    fail('polygon snap anchor is not the nearest vertex');
  }

  const circle = { shape: 0, halfWidth: 0, halfHeight: 0, vertices: [] };
  const circleLocal = nearestMoveSnapLocal(circle, { x: -3.2, y: 4.6, angle: 0.4 }, -2.9, 4.8);
  if (!almost(circleLocal.x, 0) || !almost(circleLocal.y, 0)) {
    fail('circle snap anchor is not the center');
  }
  const circleDelta = snappedMoveTranslation(-3.2, 4.6, 0.31, -0.22, 1, true);
  if (!almost(-3.2 + circleDelta.x, -3) || !almost(4.6 + circleDelta.y, 4)) {
    fail('circle center did not snap to the grid');
  }

  const fineLocal = nearestMoveSnapLocal(box, { x: -0.02, y: 0.03, angle: 0 }, -0.5, -0.9);
  const fineStart = physicsLocalToWorld(-0.02, 0.03, 0, fineLocal.x, fineLocal.y);
  const fineDelta = snappedMoveTranslation(fineStart.x, fineStart.y, 0.01, -0.012, fine, true);
  const fineX = -0.02 + fineDelta.x;
  const fineY = 0.03 + fineDelta.y;
  if (!almost((fineX - 0.5) / fine, Math.round((fineX - 0.5) / fine)) || !almost((fineY - 1) / fine, Math.round((fineY - 1) / fine))) {
    fail('fine rectangle snap did not keep cell boundaries');
  }

  const unsnapped = snappedMoveTranslation(boxStart.x, boxStart.y, 0.42, 0.41, 1, false);
  if (!almost(unsnapped.x, 0.42) || !almost(unsnapped.y, 0.41)) {
    fail('disabled snap changed the raw move delta');
  }
}

function checkMathTransforms(camera: Camera, width: number, height: number): void {
  const samples = [
    { x: 0, y: 0 },
    { x: 1.4, y: 2.2 },
    { x: -2.1, y: 0.7 },
  ];
  for (const point of samples) {
    const cameraScreen = worldToScreen(point.x, point.y, camera, width, height);
    const containerScreen = worldPointToScreenViaContainer(point.x, point.y, camera, width, height);
    if (!almostEqual(cameraScreen.x, containerScreen.x) || !almostEqual(cameraScreen.y, containerScreen.y)) {
      fail(`camera/container mismatch at (${point.x}, ${point.y})`);
    }
    const back = screenToWorld(cameraScreen.x, cameraScreen.y, camera, width, height);
    if (!almostEqual(back.x, point.x) || !almostEqual(back.y, point.y)) {
      fail(`screen inverse mismatch at (${point.x}, ${point.y})`);
    }
  }

  for (const angle of RECT_ANGLES) {
    const local = { x: 1.1, y: 0.25 };
    const physics = physicsLocalToWorld(0.4, 1.3, angle, local.x, local.y);
    const visual = visualLocalToWorld(0.4, 1.3, angle, local.x, local.y);
    if (!almostEqual(physics.x, visual.x) || !almostEqual(physics.y, visual.y)) {
      fail(`visual transform diverged from physics at angle ${angle}`);
    }
  }
}

function compareRenderedShape(
  renderer: PixiWebglRenderer,
  camera: Camera,
  body: StaticBody,
  pose: DynamicBody,
  label: string,
  overlay?: { grabX: number; grabY: number; cursorX: number; cursorY: number },
): void {
  const extracted = renderer.extractPixels();
  const width = renderer.size.width;
  const height = renderer.size.height;
  if (extracted.width < 1 || extracted.height < 1) {
    fail(`${label}: extracted frame is empty`);
  }
  const scaleX = extracted.width / width;
  const scaleY = extracted.height / height;

  const margin = 6 / camera.pixelsPerMeter;
  let checkedInside = 0;
  let mismatches = 0;
  const step = 2;

  for (let sy = 0; sy < height; sy += step) {
    for (let sx = 0; sx < width; sx += step) {
      const world = camera.screenToWorld(sx + 0.5, sy + 0.5, width, height);
      const local = worldToBodyLocal(pose.x, pose.y, pose.angle, world.x, world.y);
      const distance = distanceToPolygon(local.x, local.y, body.vertices);
      if (distance < margin) {
        continue;
      }
      if (overlay) {
        const overlayDistance = distanceToSegment(
          world.x,
          world.y,
          overlay.grabX,
          overlay.grabY,
          overlay.cursorX,
          overlay.cursorY,
        );
        const grabDistance = Math.hypot(world.x - overlay.grabX, world.y - overlay.grabY);
        if (overlayDistance < margin || grabDistance < margin) {
          continue;
        }
      }
      const inside = pointInPolygon(local.x, local.y, body.vertices);
      const px = Math.min(extracted.width - 1, Math.round(sx * scaleX));
      const py = Math.min(extracted.height - 1, Math.round(sy * scaleY));
      const index = (py * extracted.width + px) * 4;
      const r = extracted.pixels[index];
      const g = extracted.pixels[index + 1];
      const b = extracted.pixels[index + 2];
      if (inside) {
        checkedInside += 1;
        if (!isBodyPixel(r, g, b)) {
          mismatches += 1;
        }
      } else if (isBodyPixel(r, g, b)) {
        mismatches += 1;
      }
    }
  }

  if (checkedInside < 40) {
    fail(`${label}: too few interior samples (${checkedInside})`);
  }
  if (mismatches > 0) {
    fail(`${label}: ${mismatches} pixels disagree with physics geometry`);
  }

  for (const vertex of body.vertices) {
    const world = physicsLocalToWorld(pose.x, pose.y, pose.angle, vertex.x, vertex.y);
    const visual = visualLocalToWorld(pose.x, pose.y, pose.angle, vertex.x, vertex.y);
    if (!almostEqual(world.x, visual.x) || !almostEqual(world.y, visual.y)) {
      fail(`${label}: vertex visual/physics mismatch`);
    }
    const screen = camera.worldToScreen(world.x, world.y, width, height);
    const container = worldPointToScreenViaContainer(world.x, world.y, camera, width, height);
    if (!almostEqual(screen.x, container.x, 1e-4) || !almostEqual(screen.y, container.y, 1e-4)) {
      fail(`${label}: vertex screen mapping mismatch`);
    }
  }

  const mirrored = { ...pose, angle: -pose.angle };
  if (Math.abs(pose.angle) > 1e-6) {
    const probeLocal = body.vertices[1];
    const correct = physicsLocalToWorld(pose.x, pose.y, pose.angle, probeLocal.x * 0.72, probeLocal.y * 0.72);
    const wrong = physicsLocalToWorld(mirrored.x, mirrored.y, mirrored.angle, probeLocal.x * 0.72, probeLocal.y * 0.72);
    if (Math.hypot(correct.x - wrong.x, correct.y - wrong.y) > 0.15) {
      const screen = camera.worldToScreen(correct.x, correct.y, width, height);
      const sx = Math.round(screen.x * scaleX);
      const sy = Math.round(screen.y * scaleY);
      if (sx >= 0 && sy >= 0 && sx < extracted.width && sy < extracted.height) {
        const index = (sy * extracted.width + sx) * 4;
        if (!isBodyPixel(extracted.pixels[index], extracted.pixels[index + 1], extracted.pixels[index + 2])) {
          fail(`${label}: physics interior point is empty, visual angle is likely mirrored`);
        }
      }
    }
  }
}

function compareRenderedCircle(
  renderer: PixiWebglRenderer,
  camera: Camera,
  body: StaticBody,
  pose: DynamicBody,
  label: string,
): void {
  const extracted = renderer.extractPixels();
  const width = renderer.size.width;
  const height = renderer.size.height;
  const scaleX = extracted.width / width;
  const scaleY = extracted.height / height;
  const margin = 6 / camera.pixelsPerMeter;
  let checkedInside = 0;
  let mismatches = 0;
  for (let sy = 0; sy < height; sy += 2) {
    for (let sx = 0; sx < width; sx += 2) {
      const world = camera.screenToWorld(sx + 0.5, sy + 0.5, width, height);
      const dist = Math.hypot(world.x - pose.x, world.y - pose.y);
      if (Math.abs(dist - body.radius) < margin) {
        continue;
      }
      const px = Math.min(extracted.width - 1, Math.round(sx * scaleX));
      const py = Math.min(extracted.height - 1, Math.round(sy * scaleY));
      const index = (py * extracted.width + px) * 4;
      const inside = dist <= body.radius;
      const bodyPixel = isBodyPixel(extracted.pixels[index], extracted.pixels[index + 1], extracted.pixels[index + 2]);
      if (inside) {
        checkedInside += 1;
        if (!bodyPixel) {
          mismatches += 1;
        }
      } else if (bodyPixel) {
        mismatches += 1;
      }
    }
  }
  if (checkedInside < 40) {
    fail(`${label}: too few interior samples (${checkedInside})`);
  }
  if (mismatches > 0) {
    fail(`${label}: ${mismatches} pixels disagree with physics geometry`);
  }
}

function measureEdgeSharpness(renderer: PixiWebglRenderer, camera: Camera, pose: DynamicBody, radius: number, label: string): void {
  const extracted = renderer.extractPixels();
  const width = renderer.size.width;
  const height = renderer.size.height;
  const scaleX = extracted.width / width;
  const scaleY = extracted.height / height;
  const center = camera.worldToScreen(pose.x, pose.y, width, height);
  const y = Math.round(center.y * scaleY);
  let transitions = 0;
  let prev: boolean | null = null;
  for (let sx = Math.round((center.x - radius * camera.pixelsPerMeter - 8) * scaleX); sx <= Math.round((center.x + 4) * scaleX); sx += 1) {
    if (sx < 0 || sx >= extracted.width || y < 0 || y >= extracted.height) {
      continue;
    }
    const index = (y * extracted.width + sx) * 4;
    const bodyPixel = isBodyPixel(extracted.pixels[index], extracted.pixels[index + 1], extracted.pixels[index + 2]);
    if (prev !== null && bodyPixel !== prev) {
      transitions += 1;
    }
    prev = bodyPixel;
  }
  if (transitions < 1) {
    fail(`${label}: circle edge was not found`);
  }
  const edge = camera.worldToScreen(pose.x - radius, pose.y, width, height);
  let soft = 0;
  const ey = Math.round(edge.y * scaleY);
  const start = Math.round((edge.x - 10) * scaleX);
  const end = Math.round((edge.x + 10) * scaleX);
  for (let sx = start; sx <= end; sx += 1) {
    if (sx < 0 || sx >= extracted.width || ey < 0 || ey >= extracted.height) {
      continue;
    }
    const index = (ey * extracted.width + sx) * 4;
    const r = extracted.pixels[index];
    const g = extracted.pixels[index + 1];
    const b = extracted.pixels[index + 2];
    const bodyPixel = isBodyPixel(r, g, b);
    const background = r < 40 && g < 50 && b < 60;
    if (!bodyPixel && !background) {
      soft += 1;
    }
  }
  if (soft > 6) {
    fail(`${label}: circle edge is blurry (${soft} intermediate pixels)`);
  }
}

async function renderCase(
  renderer: PixiWebglRenderer,
  camera: Camera,
  body: StaticBody,
  pose: DynamicBody,
  generation: number,
  header: Partial<SnapshotHeader> = {},
): Promise<void> {
  camera.x = pose.x;
  camera.y = pose.y;
  if (camera.pixelsPerMeter <= 0) {
    camera.pixelsPerMeter = 72;
  }
  renderer.draw(camera, [body], snapshotFor(pose, { sequence: generation, staticGeneration: generation, ...header }));
}

async function main(): Promise<void> {
  window.__PHYSIM_RENDER_COORDS_TEST__ = { done: false };
  if (springCoilCount(0.1) !== 5 || springCoilCount(1.6) !== 10 || springCoilCount(8) !== 22) {
    fail('spring coil count is not derived from rest length');
  }
  if (springCoilCount(1.6) !== springCoilCount(1.6)) {
    fail('spring coil count changed without rest length');
  }
  const equalBelt = beltContour(0, 0, 1, 4, 0, 1);
  if (!equalBelt || Math.abs(equalBelt.t1a.y - 1) > 1e-5 || Math.abs(equalBelt.t1b.y - 1) > 1e-5) {
    fail('equal belt tangents missed the circles');
  }
  const ratioBelt = beltContour(0, 0, 2, 5, 0, 1);
  if (!ratioBelt) {
    fail('unequal belt contour missing');
  }
  const r1 = Math.hypot(ratioBelt.t1a.x, ratioBelt.t1a.y);
  const r2 = Math.hypot(ratioBelt.t1b.x - 5, ratioBelt.t1b.y);
  if (Math.abs(r1 - 2) > 1e-4 || Math.abs(r2 - 1) > 1e-4) {
    fail('unequal belt tangents are not on the circles');
  }
  if (beltContour(0, 0, 1, 0, 0, 1) !== null) {
    fail('coincident belt centers produced a contour');
  }
  const host = document.getElementById('host');
  if (!host) {
    fail('host is missing');
  }
  const renderer = new PixiWebglRenderer();
  await renderer.mount(host);
  renderer.resize();
  const camera = new Camera();
  camera.pixelsPerMeter = 72;
  checkMathTransforms(camera, renderer.size.width, renderer.size.height);
  checkCameraLimits();
  checkGridSnap();

  let generation = 1;
  const cases: Array<{ label: string; body: StaticBody; pose: DynamicBody }> = [];

  for (const kind of [0, 1]) {
    const kindName = kind === 1 ? 'static' : 'dynamic';
    for (const angle of RECT_ANGLES) {
      const id = 10 + cases.length;
      cases.push({
        label: `${kindName} rectangle ${Math.round(angle / DEG)}deg`,
        body: rectBody(id, kind, 1.35, 0.32),
        pose: { id, x: 0.4, y: 1.1, angle, flags: kind === 1 ? 4 : 0, vx: 0, vy: 0, omega: 0 },
      });
    }
    const polygonId = 40 + kind;
    cases.push({
      label: `${kindName} asymmetric polygon`,
      body: polygonBody(polygonId, kind),
      pose: { id: polygonId, x: -0.2, y: 0.8, angle: 18 * DEG, flags: kind === 1 ? 4 : 0, vx: 0, vy: 0, omega: 0 },
    });
    const concaveId = 60 + kind;
    cases.push({
      label: `${kindName} concave polygon`,
      body: {
        ...polygonBody(concaveId, kind),
        vertices: [
          { x: -0.9, y: -0.7 },
          { x: 0.9, y: -0.7 },
          { x: 0.9, y: 0.7 },
          { x: 0.25, y: 0.7 },
          { x: 0.25, y: -0.15 },
          { x: -0.25, y: -0.15 },
          { x: -0.25, y: 0.7 },
          { x: -0.9, y: 0.7 },
        ],
      },
      pose: { id: concaveId, x: 0.15, y: 1.05, angle: -22 * DEG, flags: kind === 1 ? 4 : 0, vx: 0, vy: 0, omega: 0 },
    });
  }

  for (const testCase of cases) {
    generation += 1;
    await renderCase(renderer, camera, testCase.body, testCase.pose, generation);
    compareRenderedShape(renderer, camera, testCase.body, testCase.pose, testCase.label);
  }

  const scaleBody = rectBody(80, 0, 1.1, 0.28);
  const scalePose: DynamicBody = { id: 80, x: 0.2, y: 0.9, angle: 30 * DEG, flags: 0, vx: 0, vy: 0, omega: 0 };
  for (const ppm of [36, 108]) {
    generation += 1;
    camera.pixelsPerMeter = ppm;
    await renderCase(renderer, camera, scaleBody, scalePose, generation);
    compareRenderedShape(renderer, camera, scaleBody, scalePose, `dynamic rectangle 30deg at ${ppm} px/m`);
  }
  camera.pixelsPerMeter = 72;

  const circle = circleBody(70, 0, 0.72);
  const circlePose: DynamicBody = { id: 70, x: 0.1, y: 1.0, angle: 25 * DEG, flags: 0, vx: 0, vy: 0, omega: 0 };
  for (const ppm of [36, 72, 180]) {
    generation += 1;
    camera.pixelsPerMeter = ppm;
    await renderCase(renderer, camera, circle, circlePose, generation);
    compareRenderedCircle(renderer, camera, circle, circlePose, `dynamic circle at ${ppm} px/m`);
    measureEdgeSharpness(renderer, camera, circlePose, circle.radius, `circle sharpness at ${ppm} px/m`);
  }
  camera.pixelsPerMeter = 72;

  const pickBodyDesc = rectBody(81, 0, 1.1, 0.28);
  const pickPose: DynamicBody = { id: 81, x: 0.2, y: 0.9, angle: 30 * DEG, flags: 0, vx: 0, vy: 0, omega: 0 };
  const pickScene = { staticBodies: [pickBodyDesc], snapshot: snapshotFor(pickPose) };
  if (pickBody(pickScene, pickPose.x, pickPose.y) !== pickBodyDesc.id) {
    fail('select missed the physics body center');
  }
  if (pickBody(pickScene, pickPose.x + 3, pickPose.y + 3) !== null) {
    fail('select hit empty space');
  }
  const compoundCircle: StaticBody = {
    ...circleBody(201, 0, 0.35),
    bodyId: 200,
    localX: 0,
    localY: 0,
    localAngle: 0,
    color: 'rgb(64, 196, 96)',
  };
  const compoundBox: StaticBody = {
    ...rectBody(202, 0, 0.4, 0.18),
    bodyId: 200,
    localX: 0.9,
    localY: 0.15,
    localAngle: 30 * DEG,
    color: `rgb(${BODY_COLOR.r}, ${BODY_COLOR.g}, ${BODY_COLOR.b})`,
  };
  const compoundPose: DynamicBody = { id: 200, x: 0.1, y: 1.0, angle: 20 * DEG, flags: 0, vx: 0, vy: 0, omega: 0 };
  const boxWorld = figureWorldPose(compoundPose.x, compoundPose.y, compoundPose.angle, compoundBox.localX ?? 0, compoundBox.localY ?? 0, compoundBox.localAngle ?? 0);
  generation += 1;
  camera.x = compoundPose.x;
  camera.y = compoundPose.y;
  renderer.draw(camera, [compoundCircle, compoundBox], {
    header: makeHeader({ bodyCount: 1, sequence: generation, staticGeneration: generation }),
    bodies: [compoundPose],
  });
  const compoundPixels = renderer.extractPixels();
  const sampleBody = (wx: number, wy: number): boolean => {
    const screen = camera.worldToScreen(wx, wy, renderer.size.width, renderer.size.height);
    const sx = Math.round(screen.x * (compoundPixels.width / renderer.size.width));
    const sy = Math.round(screen.y * (compoundPixels.height / renderer.size.height));
    if (sx < 0 || sy < 0 || sx >= compoundPixels.width || sy >= compoundPixels.height) {
      return false;
    }
    const index = (sy * compoundPixels.width + sx) * 4;
    return isBodyPixel(compoundPixels.pixels[index], compoundPixels.pixels[index + 1], compoundPixels.pixels[index + 2]);
  };
  if (!sampleBody(compoundPose.x, compoundPose.y) || !sampleBody(boxWorld.x, boxWorld.y)) {
    fail('compound figures were not drawn at body × local pose');
  }
  const compoundScene = { staticBodies: [compoundCircle, compoundBox], snapshot: snapshotFor(compoundPose) };
  if (pickBody(compoundScene, compoundPose.x, compoundPose.y) !== 200) {
    fail('compound pick missed the circle');
  }
  if (pickBody(compoundScene, boxWorld.x, boxWorld.y) !== 200) {
    fail('compound pick missed the offset box');
  }
  const gap = figureWorldPose(compoundPose.x, compoundPose.y, compoundPose.angle, 0.45, 0.08, 0);
  if (pickBody(compoundScene, gap.x, gap.y) !== null) {
    fail('compound pick filled the gap between figures');
  }
  const corner = physicsLocalToWorld(pickPose.x, pickPose.y, pickPose.angle, 0.82, 0.16);
  if (pickBody(pickScene, corner.x, corner.y) !== pickBodyDesc.id) {
    fail('select missed a rotated interior point');
  }
  for (const ppm of [36, 108]) {
    camera.pixelsPerMeter = ppm;
    camera.x = pickPose.x;
    camera.y = pickPose.y;
    const screen = camera.worldToScreen(corner.x, corner.y, renderer.size.width, renderer.size.height);
    const world = camera.screenToWorld(screen.x, screen.y, renderer.size.width, renderer.size.height);
    if (pickBody(pickScene, world.x, world.y) !== pickBodyDesc.id) {
      fail(`select missed the body at ${ppm} px/m`);
    }
  }
  camera.pixelsPerMeter = 72;

  const dragBody = rectBody(90, 0, 1.2, 0.35);
  const dragPose: DynamicBody = { id: 90, x: 0.15, y: 1.05, angle: 30 * DEG, flags: 8, vx: 0, vy: 0, omega: 0 };
  const grabLocal = { x: 0.7, y: 0.18 };
  const grabWorld = physicsLocalToWorld(dragPose.x, dragPose.y, dragPose.angle, grabLocal.x, grabLocal.y);
  const cursorWorld = { x: grabWorld.x + 0.55, y: grabWorld.y + 0.4 };
  generation += 1;
  await renderCase(renderer, camera, dragBody, dragPose, generation, {
    dragActive: true,
    dragBodyId: dragBody.id,
    grabX: grabWorld.x,
    grabY: grabWorld.y,
    cursorX: cursorWorld.x,
    cursorY: cursorWorld.y,
  });
  compareRenderedShape(renderer, camera, dragBody, dragPose, 'dragged dynamic rectangle 30deg', {
    grabX: grabWorld.x,
    grabY: grabWorld.y,
    cursorX: cursorWorld.x,
    cursorY: cursorWorld.y,
  });

  const extracted = renderer.extractPixels();
  const grabScaleX = extracted.width / renderer.size.width;
  const grabScaleY = extracted.height / renderer.size.height;
  const grabScreen = camera.worldToScreen(grabWorld.x, grabWorld.y, renderer.size.width, renderer.size.height);
  const containerGrab = worldPointToScreenViaContainer(
    grabWorld.x,
    grabWorld.y,
    camera,
    renderer.size.width,
    renderer.size.height,
  );
  if (!almostEqual(grabScreen.x, containerGrab.x, 1e-4) || !almostEqual(grabScreen.y, containerGrab.y, 1e-4)) {
    fail('drag grab screen mapping mismatch');
  }
  const grabLocalCheck = worldToBodyLocal(dragPose.x, dragPose.y, dragPose.angle, grabWorld.x, grabWorld.y);
  if (!almostEqual(grabLocalCheck.x, grabLocal.x) || !almostEqual(grabLocalCheck.y, grabLocal.y)) {
    fail('drag grab local reconstruction mismatch');
  }
  if (!pointInPolygon(grabLocalCheck.x, grabLocalCheck.y, dragBody.vertices)) {
    fail('drag grab point left the physics body');
  }

  let grabHits = 0;
  const gx = Math.round(grabScreen.x * grabScaleX);
  const gy = Math.round(grabScreen.y * grabScaleY);
  for (let oy = -3; oy <= 3; oy += 1) {
    for (let ox = -3; ox <= 3; ox += 1) {
      const sx = gx + ox;
      const sy = gy + oy;
      if (sx < 0 || sy < 0 || sx >= extracted.width || sy >= extracted.height) {
        continue;
      }
      const index = (sy * extracted.width + sx) * 4;
      if (isGrabPixel(extracted.pixels[index], extracted.pixels[index + 1], extracted.pixels[index + 2])) {
        grabHits += 1;
      }
    }
  }
  if (grabHits < 3) {
    fail('drag grab overlay is not at the physics grab point');
  }

  renderer.destroy();
  window.__PHYSIM_RENDER_COORDS_TEST__ = {
    done: true,
    ok: true,
    details: { cases: cases.length + 1, grabHits },
  };
}

void main().catch((error: unknown) => {
  window.__PHYSIM_RENDER_COORDS_TEST__ = {
    done: true,
    ok: false,
    error: error instanceof Error ? error.message : String(error),
  };
});
