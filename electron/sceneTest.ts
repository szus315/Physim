import fs from 'node:fs';
import path from 'node:path';
import { captureFromDocument, documentFromCapture, loadSceneText, serializeScene, type NativeSceneCapture, type SceneDocument } from './sceneDocument';
import type { SceneSession } from './sceneSession';

interface NativeLike {
  captureScene: () => {
    bodies: Array<{
      id: number;
      x: number;
      y: number;
      vx: number;
      vy: number;
      kind: number;
      density: number;
      friction: number;
      restitution: number;
      showBorder?: boolean;
      text?: string;
      color: { r: number; g: number; b: number };
    }>;
    simulation: { gravity: number; physicsHz: number };
  };
  loadScene: (capture: NativeSceneCapture) => boolean;
  newEmptyScene: () => void;
  setPaused: (paused: boolean) => void;
  setBodyMaterial: (
    id: number,
    patch: { density?: number; friction?: number; restitution?: number },
    sceneEpoch?: number,
  ) => boolean;
  setBodyAppearance: (
    id: number,
    patch: { color?: { r: number; g: number; b: number }; showBorder?: boolean; text?: string },
    sceneEpoch?: number,
  ) => boolean;
  getFrame: (
    knownGeneration: number,
    knownPropertyRevision?: number,
    knownSequence?: number,
  ) => { snapshot: Buffer | null; staticScene: Buffer | null; sceneEpoch: number; snapshotSequence?: number };
  getSceneEpoch: () => number;
  getStaticGeneration: () => number;
  isPaused: () => boolean;
  spawnBody: (desc: Record<string, unknown>) => number;
  destroyBody: (id: number) => boolean;
  setBodyKind: (id: number, kind: number) => boolean;
  getSnapshot: () => Buffer;
  createJoint: (desc: Record<string, unknown>) => number;
  destroyJoint: (id: number) => boolean;
  setJointProperties: (id: number, patch: Record<string, unknown>) => boolean;
  setBodyCircle: (id: number, patch: { radius?: number; limitRotation?: boolean }) => boolean;
  editorOp: (op: Record<string, unknown>) => { ok: boolean; createdIds: number[] };
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function cloneDocument(document: SceneDocument): SceneDocument {
  return JSON.parse(serializeScene(document)) as SceneDocument;
}

export async function runSceneTest(session: SceneSession, native: NativeLike, userData: string): Promise<void> {
  const result: Record<string, unknown> = { ok: false };
  try {
    native.setPaused(false);
    await sleep(250);
    const before = native.captureScene();
    const moving = before.bodies.find((body) => body.kind === 0);
    if (!moving) {
      throw new Error('no dynamic body');
    }
    const savePath = path.join(userData, 'live-save.physcene');
    await session.saveManual(savePath, { x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    const saved = loadSceneText(fs.readFileSync(savePath, 'utf8'));
    if (!saved.ok) {
      throw new Error(saved.error);
    }
    await sleep(250);
    const opened = await session.openFile(savePath);
    if (!opened.ok) {
      throw new Error(opened.error);
    }
    const after = native.captureScene();
    const restored = after.bodies.find((body) => body.id === moving.id);
    if (!restored) {
      throw new Error('restored body missing');
    }
    const savedBody = saved.document.bodies.find((body) => body.id === moving.id);
    if (!savedBody) {
      throw new Error('saved body missing');
    }
    if (Math.hypot(restored.x - savedBody.x, restored.y - savedBody.y) > 1e-3) {
      throw new Error('save during simulation did not restore coordinates');
    }
    if (Math.hypot(restored.vx - savedBody.vx, restored.vy - savedBody.vy) > 1e-3) {
      throw new Error('save during simulation did not restore velocities');
    }
    if (saved.document.camera.pixelsPerMeter !== 36 || saved.document.simulation.physicsHz !== before.simulation.physicsHz) {
      throw new Error('camera or simulation settings mismatch');
    }
    if (savedBody.showBorder !== true && savedBody.showBorder !== false) {
      throw new Error('saved body is missing border flag');
    }
    if (typeof savedBody.text !== 'string' || typeof savedBody.density !== 'number') {
      throw new Error('saved body is missing appearance or material');
    }

    const badPath = path.join(userData, 'broken.physcene');
    fs.writeFileSync(badPath, '{');
    const currentX = restored.x;
    const failed = await session.openFile(badPath);
    if (failed.ok) {
      throw new Error('corrupt file loaded');
    }
    const unchanged = native.captureScene().bodies.find((body) => body.id === moving.id);
    if (!unchanged || Math.abs(unchanged.x - currentX) > 1e-4) {
      throw new Error('corrupt load mutated the scene');
    }
    const oldVersionPath = path.join(userData, 'old-version.physcene');
    const currentDoc = documentFromCapture(native.captureScene() as unknown as NativeSceneCapture, {
      id: 'current',
      name: 'Current',
      camera: { x: 0, y: 6, pixelsPerMeter: 42 },
    });
    const oldVersion = { ...currentDoc, formatVersion: 1 };
    fs.writeFileSync(oldVersionPath, serializeScene(oldVersion as SceneDocument));
    const rejectedOld = await session.openFile(oldVersionPath);
    if (rejectedOld.ok) {
      throw new Error('old scene format was accepted');
    }
    const stillThere = native.captureScene().bodies.find((body) => body.id === moving.id);
    if (!stillThere || Math.abs(stillThere.x - currentX) > 1e-4) {
      throw new Error('rejected old format mutated the scene');
    }

    native.setPaused(true);
    await sleep(40);
    const beforeProps = native.captureScene();
    const target = beforeProps.bodies.find((body) => body.id === moving.id);
    if (!target) {
      throw new Error('paused body missing');
    }
    await session.autosave({ x: 1.25, y: 2.5, pixelsPerMeter: 36 }, true);
    if (!native.setBodyMaterial(target.id, { density: 3.1, friction: 0.77, restitution: 0.22 })) {
      throw new Error('paused material edit failed');
    }
    const densitySave = await session.autosave({ x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    if (!densitySave.wrote) {
      throw new Error('paused density change was not autosaved');
    }
    const densityDoc = loadSceneText(fs.readFileSync(session.autosavePath(), 'utf8'));
    const densityBody = densityDoc.ok ? densityDoc.document.bodies.find((body) => body.id === target.id) : null;
    if (!densityBody || Math.abs(densityBody.density - 3.1) > 1e-4) {
      throw new Error('autosave missing paused density');
    }

    if (!native.setBodyMaterial(target.id, { density: 3.1, friction: 0.18, restitution: 0.41 })) {
      throw new Error('friction/restitution edit failed');
    }
    if (!native.setBodyAppearance(target.id, { color: { r: 9, g: 8, b: 7 }, showBorder: false, text: 'mark' })) {
      throw new Error('appearance edit failed');
    }
    if (!native.setBodyKind(target.id, 1)) {
      throw new Error('kind edit failed');
    }
    const propsSave = await session.autosave({ x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    if (!propsSave.wrote) {
      throw new Error('property-only edits were not autosaved');
    }
    const propsDoc = loadSceneText(fs.readFileSync(session.autosavePath(), 'utf8'));
    const propsBody = propsDoc.ok ? propsDoc.document.bodies.find((body) => body.id === target.id) : null;
    if (
      !propsBody ||
      Math.abs(propsBody.friction - 0.18) > 1e-4 ||
      Math.abs(propsBody.restitution - 0.41) > 1e-4 ||
      propsBody.showBorder !== false ||
      propsBody.text !== 'mark' ||
      propsBody.kind !== 'static' ||
      propsBody.color.r !== 9
    ) {
      throw new Error('autosave missing property edits');
    }
    const unchangedSave = await session.autosave({ x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    if (unchangedSave.wrote) {
      throw new Error('unchanged scene was autosaved again');
    }

    const beforeManual = fs.readFileSync(session.autosavePath(), 'utf8');
    await session.saveManual(path.join(userData, 'manual-after-auto.physcene'), { x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    if (!native.setBodyMaterial(target.id, { density: 1.7 })) {
      throw new Error('post-manual density edit failed');
    }
    const afterManual = await session.autosave({ x: 1.25, y: 2.5, pixelsPerMeter: 36 });
    if (!afterManual.wrote) {
      throw new Error('manual save blocked later autosave');
    }
    const afterManualDoc = loadSceneText(fs.readFileSync(session.autosavePath(), 'utf8'));
    const afterManualBody = afterManualDoc.ok ? afterManualDoc.document.bodies.find((body) => body.id === target.id) : null;
    if (!afterManualBody || Math.abs(afterManualBody.density - 1.7) > 1e-4) {
      throw new Error('autosave after manual save missed density');
    }
    if (beforeManual === fs.readFileSync(session.autosavePath(), 'utf8')) {
      throw new Error('autosave file was not updated after manual save');
    }

    const liveBeforeInvalid = native.captureScene();
    const invalidDoc = cloneDocument(saved.document);
    const invalidBody = invalidDoc.bodies[0];
    if (!invalidBody) {
      throw new Error('saved document has no bodies');
    }

    const rejectLoad = async (mutate: (document: SceneDocument) => void, label: string): Promise<void> => {
      const document = cloneDocument(saved.document);
      mutate(document);
      const filePath = path.join(userData, `${label}.physcene`);
      fs.writeFileSync(filePath, serializeScene(document));
      const stateBefore = session.currentState();
      const rejected = await session.openFile(filePath);
      if (rejected.ok) {
        throw new Error(`${label} loaded`);
      }
      const now = native.captureScene();
      if (now.bodies.length !== liveBeforeInvalid.bodies.length) {
        throw new Error(`${label} changed body count`);
      }
      const same = now.bodies.find((body) => body.id === liveBeforeInvalid.bodies[0]?.id);
      const prev = liveBeforeInvalid.bodies[0];
      if (!same || !prev || Math.abs(same.x - prev.x) > 1e-4 || Math.abs(same.density - prev.density) > 1e-4) {
        throw new Error(`${label} mutated live bodies`);
      }
      const stateAfter = session.currentState();
      if (stateAfter.sceneId !== stateBefore.sceneId || stateAfter.filePath !== stateBefore.filePath) {
        throw new Error(`${label} mutated session metadata`);
      }
    };

    await rejectLoad((document) => {
      document.bodies[0].id = 4294967296;
    }, 'overflow-id');
    await rejectLoad((document) => {
      document.bodies[0].density = -1;
      if (document.bodies[0].figures?.[0]) {
        document.bodies[0].figures[0].density = -1;
      }
    }, 'negative-density');
    await rejectLoad((document) => {
      document.bodies[0].friction = -0.2;
      document.bodies[0].restitution = -0.1;
      document.bodies[0].linearDamping = -1;
      if (document.bodies[0].figures?.[0]) {
        document.bodies[0].figures[0].friction = -0.2;
        document.bodies[0].figures[0].restitution = -0.1;
      }
    }, 'bad-material');
    await rejectLoad((document) => {
      document.bodies[0].shape = 'polygon';
      document.bodies[0].vertices = [
        { x: 0, y: 0 },
        { x: 1, y: 0 },
        { x: 2, y: 0 },
      ];
      if (document.bodies[0].figures?.[0]) {
        document.bodies[0].figures[0].shape = 'polygon';
        document.bodies[0].figures[0].vertices = document.bodies[0].vertices;
      }
    }, 'degenerate-polygon');
    await rejectLoad((document) => {
      document.bodies[0].x = 1e40;
    }, 'float-overflow');

    const nativeRejected = native.loadScene(
      captureFromDocument({
        ...saved.document,
        bodies: saved.document.bodies.map((body, index) =>
          index === 0
            ? {
                ...body,
                density: -2,
                figures: body.figures?.map((figure, figureIndex) => (figureIndex === 0 ? { ...figure, density: -2 } : figure)),
              }
            : body,
        ),
      }),
    );
    if (nativeRejected) {
      throw new Error('native accepted negative density');
    }
    if (native.captureScene().bodies.length !== liveBeforeInvalid.bodies.length) {
      throw new Error('native invalid load changed body count');
    }

    const frame = native.getFrame(0);
    if (!frame.staticScene) {
      throw new Error('frame missing static scene');
    }
    if (!frame.snapshot || frame.snapshot.readUInt32LE(20) !== frame.staticScene.readUInt32LE(8)) {
      throw new Error('frame static/snapshot generation mismatch');
    }
    native.setPaused(true);
    await sleep(50);
    const known = native.getStaticGeneration();
    const sameFrame = native.getFrame(known);
    if (sameFrame.staticScene) {
      throw new Error('unchanged generation resent static scene');
    }
    if (!sameFrame.snapshot) {
      throw new Error('frame without sequence omitted snapshot');
    }
    const knownSequence = sameFrame.snapshot.readBigUInt64LE(8);
    const repeated = native.getFrame(known, undefined, Number(knownSequence));
    if (repeated.snapshot) {
      throw new Error('unchanged snapshot was resent');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const emptyCapture = native.captureScene() as unknown as NativeSceneCapture;
    if (
      Math.abs(emptyCapture.bounds.minX + 50) > 1e-3 ||
      Math.abs(emptyCapture.bounds.maxX - 50) > 1e-3 ||
      Math.abs(emptyCapture.bounds.minY) > 1e-3 ||
      Math.abs(emptyCapture.bounds.maxY - 60) > 1e-3 ||
      !emptyCapture.bounds.walls?.bottom ||
      emptyCapture.bodies.length !== 0
    ) {
      throw new Error('empty world size or walls');
    }
    const firstId = native.spawnBody({ shape: 0, kind: 0, x: 0, y: 2, radius: 0.3 });
    if (firstId <= 0 || !native.destroyBody(firstId)) {
      throw new Error('id reuse setup failed');
    }
    const secondId = native.spawnBody({ shape: 0, kind: 0, x: 0.4, y: 2, radius: 0.3 });
    if (secondId <= firstId) {
      throw new Error('destroyed body id was reused');
    }
    const afterSpawn = native.getFrame(known);
    if (!afterSpawn.snapshot || !afterSpawn.staticScene || afterSpawn.snapshot.readUInt32LE(20) !== afterSpawn.staticScene.readUInt32LE(8)) {
      throw new Error('spawn frame generation mismatch');
    }
    for (let i = 0; i < 12; i += 1) {
      const rapidId = native.spawnBody({ shape: 0, kind: 0, x: 0.2 * i, y: 3, radius: 0.2 });
      const rapidFrame = native.getFrame(0);
      if (
        rapidId <= 0 ||
        !rapidFrame.snapshot ||
        !rapidFrame.staticScene ||
        rapidFrame.snapshot.readUInt32LE(20) !== rapidFrame.staticScene.readUInt32LE(8)
      ) {
        throw new Error('rapid generation frame mismatch');
      }
      if (!native.destroyBody(rapidId)) {
        throw new Error('rapid generation destroy failed');
      }
    }

    const loaded = native.captureScene() as unknown as NativeSceneCapture;
    const maxId = Math.max(...loaded.bodies.map((body) => body.id));
    if (!native.loadScene(loaded)) {
      throw new Error('reload for next id failed');
    }
    const afterLoadId = native.spawnBody({ shape: 0, kind: 0, x: 1, y: 2, radius: 0.25 });
    if (afterLoadId !== maxId + 1) {
      throw new Error('next id after load is wrong');
    }

    const staleEpoch = native.getSceneEpoch();
    const replacement = native.captureScene() as unknown as NativeSceneCapture;
    if (!native.loadScene(replacement)) {
      throw new Error('replacement load failed');
    }
    const targetId = replacement.bodies[0]?.id;
    if (!targetId) {
      throw new Error('replacement body missing');
    }
    if (native.setBodyMaterial(targetId, { density: 8.5 }, staleEpoch)) {
      throw new Error('stale epoch command applied');
    }
    const afterStale = native.captureScene().bodies.find((body) => body.id === targetId);
    if (!afterStale || Math.abs(afterStale.density - 8.5) < 1e-4) {
      throw new Error('stale epoch mutated new scene');
    }

    if (
      !native.setBodyMaterial(targetId, { density: 2.2 }) ||
      !native.setBodyMaterial(targetId, { friction: 0.55 }) ||
      !native.setBodyMaterial(targetId, { restitution: 0.33 })
    ) {
      throw new Error('partial material patch failed');
    }
    const patched = native.captureScene().bodies.find((body) => body.id === targetId);
    if (
      !patched ||
      Math.abs(patched.density - 2.2) > 1e-4 ||
      Math.abs(patched.friction - 0.55) > 1e-4 ||
      Math.abs(patched.restitution - 0.33) > 1e-4
    ) {
      throw new Error('partial material lost neighboring fields');
    }
    if (
      !native.setBodyAppearance(targetId, { color: { r: 1, g: 2, b: 3 } }) ||
      !native.setBodyAppearance(targetId, { showBorder: false }) ||
      !native.setBodyAppearance(targetId, { text: 'patch' })
    ) {
      throw new Error('partial appearance patch failed');
    }
    const appeared = native.captureScene().bodies.find((body) => body.id === targetId);
    if (!appeared || appeared.color.r !== 1 || appeared.showBorder !== false || appeared.text !== 'patch') {
      throw new Error('partial appearance lost neighboring fields');
    }
    const generationBeforeNoop = native.getStaticGeneration();
    if (!native.setBodyMaterial(targetId, { density: 2.2 }) || native.getStaticGeneration() !== generationBeforeNoop) {
      throw new Error('noop material published static scene');
    }
    if (!native.setBodyMaterial(targetId, { density: 3.1 })) {
      throw new Error('live material patch failed');
    }
    const afterLiveMaterial = native.captureScene().bodies.find((body) => body.id === targetId);
    if (!afterLiveMaterial || Math.abs(afterLiveMaterial.density - 3.1) > 1e-4 || native.getStaticGeneration() !== generationBeforeNoop) {
      throw new Error('material change published static scene');
    }
    for (let i = 0; i < 20; i += 1) {
      native.setBodyMaterial(targetId, { density: 1.2 + i * 0.03 });
    }
    const afterBurst = native.captureScene().bodies.find((body) => body.id === targetId);
    if (!afterBurst || Math.abs(afterBurst.density - (1.2 + 19 * 0.03)) > 1e-4) {
      throw new Error('burst lost final density');
    }

    native.setPaused(false);
    await sleep(40);
    await session.saveManual(path.join(userData, 'running-save.physcene'), { x: 1.5, y: 2.5, pixelsPerMeter: 40 });
    if (native.isPaused()) {
      throw new Error('save paused a running simulation');
    }
    native.setPaused(true);
    await sleep(40);
    await session.saveManual(path.join(userData, 'paused-save.physcene'), { x: 1.5, y: 2.5, pixelsPerMeter: 40 });
    if (!native.isPaused()) {
      throw new Error('save resumed a paused simulation');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const jointA = native.spawnBody({ shape: 1, kind: 1, x: 0, y: 4, halfWidth: 0.3, halfHeight: 0.3 });
    const jointB = native.spawnBody({ shape: 0, kind: 0, x: 1.2, y: 4, radius: 0.3 });
    const hingeId = native.createJoint({
      kind: 'revolute',
      bodyA: jointA,
      bodyB: jointB,
      anchorAx: 0,
      anchorAy: 4,
      anchorBx: 0,
      anchorBy: 4,
    });
    if (hingeId <= 0) {
      throw new Error('revolute joint was not created');
    }
    if (!native.setJointProperties(hingeId, { enableMotor: true, motorSpeed: 2, maxMotorForce: 40 })) {
      throw new Error('joint property patch failed');
    }
    const capturedJoints = native.captureScene() as unknown as NativeSceneCapture;
    if (!capturedJoints.joints || capturedJoints.joints.length !== 1 || !capturedJoints.joints[0]?.enableMotor) {
      throw new Error('capture missed joint properties');
    }
    const jointDoc = documentFromCapture(capturedJoints, { id: 'joints', name: 'Joints', camera: { x: 0, y: 6, pixelsPerMeter: 42 } });
    const jointPath = path.join(userData, 'joints.physcene');
    fs.writeFileSync(jointPath, serializeScene(jointDoc));
    const openedJoints = await session.openFile(jointPath);
    if (!openedJoints.ok) {
      throw new Error(openedJoints.error || 'joint scene failed to open');
    }
    const restoredJoints = native.captureScene() as unknown as NativeSceneCapture;
    if (!restoredJoints.joints || restoredJoints.joints.length !== 1 || restoredJoints.joints[0]?.kind !== 0) {
      throw new Error('joint scene restore failed');
    }
    if (Math.abs((restoredJoints.joints[0]?.motorSpeed ?? 0) - 2) > 1e-5) {
      throw new Error('saved motor speed changed on restore');
    }
    if (!native.setJointProperties(restoredJoints.joints[0].id, { brake: true, maxMotorForce: 55, displayWidth: 2.2, color: { r: 10, g: 20, b: 30 } })) {
      throw new Error('m1.1 joint patch failed');
    }
    const patchedJoint = (native.captureScene() as unknown as NativeSceneCapture).joints?.[0];
    if (!patchedJoint?.brake || Math.abs((patchedJoint.maxMotorForce ?? 0) - 55) > 1e-4 || Math.abs((patchedJoint.motorSpeed ?? 0) - 2) > 1e-5) {
      throw new Error('brake patch lost neighboring motor fields');
    }
    const m11Doc = documentFromCapture(native.captureScene() as unknown as NativeSceneCapture, { id: 'joints-m11', name: 'Joints M11', camera: { x: 0, y: 6, pixelsPerMeter: 42 } });
    const m11Path = path.join(userData, 'joints-m11.physcene');
    fs.writeFileSync(m11Path, serializeScene(m11Doc));
    const openedM11 = await session.openFile(m11Path);
    if (!openedM11.ok) {
      throw new Error(openedM11.error || 'm1.1 joint scene failed to open');
    }
    const restoredM11 = (native.captureScene() as unknown as NativeSceneCapture).joints?.[0];
    if (!restoredM11?.brake || restoredM11.colorR !== 10 || Math.abs((restoredM11.displayWidth ?? 0) - 2.2) > 1e-4) {
      throw new Error('m1.1 joint fields were not restored');
    }
    const legacyJoint = cloneDocument(jointDoc);
    const legacyJointRecord = legacyJoint.joints[0] as unknown as Record<string, unknown>;
    delete legacyJointRecord.brake;
    delete legacyJointRecord.lowerSpringForce;
    delete legacyJointRecord.upperSpringForce;
    delete legacyJointRecord.color;
    delete legacyJointRecord.displayWidth;
    const legacyJointPath = path.join(userData, 'legacy-joint-fields.physcene');
    fs.writeFileSync(legacyJointPath, serializeScene(legacyJoint));
    const openedLegacyJoint = await session.openFile(legacyJointPath);
    if (!openedLegacyJoint.ok) {
      throw new Error(openedLegacyJoint.error || 'legacy joint fields failed');
    }
    const restoredLegacyJoint = (native.captureScene() as unknown as NativeSceneCapture).joints?.[0];
    if (!restoredLegacyJoint || restoredLegacyJoint.brake || Math.abs((restoredLegacyJoint.motorSpeed ?? 0) - 2) > 1e-5) {
      throw new Error('legacy joint defaults changed saved motor');
    }
    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const typeA = native.spawnBody({ shape: 1, kind: 1, x: -2, y: 3, halfWidth: 0.3, halfHeight: 0.3 });
    const typeB = native.spawnBody({ shape: 0, kind: 0, x: -0.6, y: 3, radius: 0.28 });
    const typeC = native.spawnBody({ shape: 1, kind: 0, x: 1.2, y: 3, halfWidth: 0.3, halfHeight: 0.25 });
    const createdKinds = [
      native.createJoint({ kind: 'revolute', bodyA: typeA, bodyB: typeB, anchorAx: -2, anchorAy: 3, anchorBx: -2, anchorBy: 3 }),
      native.createJoint({ kind: 'weld', bodyA: typeB, bodyB: typeC, anchorAx: -0.6, anchorAy: 3, anchorBx: -0.6, anchorBy: 3 }),
      native.createJoint({ kind: 'distance', bodyA: typeA, bodyB: typeC, anchorAx: -2, anchorAy: 3, anchorBx: 1.2, anchorBy: 3 }),
      native.createJoint({ kind: 'prismatic', bodyA: typeA, bodyB: typeC, anchorAx: -2, anchorAy: 3, anchorBx: 1.2, anchorBy: 3, axisX: 1, axisY: 0 }),
      native.createJoint({ kind: 'wheel', bodyA: typeA, bodyB: typeB, anchorAx: -2, anchorAy: 3, anchorBx: -0.6, anchorBy: 3, axisX: 0, axisY: 1 }),
      native.createJoint({ kind: 'revolute', bodyA: 0, bodyB: typeC, anchorAx: 1.2, anchorAy: 4.2, anchorBx: 1.2, anchorBy: 4.2 }),
    ];
    if (createdKinds.some((id) => id <= 0)) {
      throw new Error('failed to create all joint types');
    }
    const allTypesCapture = native.captureScene() as unknown as NativeSceneCapture;
    const allTypesDoc = documentFromCapture(allTypesCapture, { id: 'all-joints', name: 'All joints', camera: { x: 0, y: 6, pixelsPerMeter: 42 } });
    const allTypesPath = path.join(userData, 'all-joints.physcene');
    fs.writeFileSync(allTypesPath, serializeScene(allTypesDoc));
    const openedAll = await session.openFile(allTypesPath);
    if (!openedAll.ok) {
      throw new Error(openedAll.error || 'all joint types failed to open');
    }
    const restoredAll = native.captureScene() as unknown as NativeSceneCapture;
    const restoredKinds = new Set((restoredAll.joints ?? []).map((joint) => joint.kind));
    if ((restoredAll.joints?.length ?? 0) !== 6 || ![0, 1, 2, 3, 4].every((kind) => restoredKinds.has(kind))) {
      throw new Error('save/restore lost a joint type');
    }
    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const coupleA = native.spawnBody({ shape: 0, kind: 0, x: -1.5, y: 3, radius: 0.35 });
    const coupleB = native.spawnBody({ shape: 1, kind: 0, x: 1.5, y: 3, halfWidth: 0.3, halfHeight: 0.3 });
    const beltA = native.spawnBody({ shape: 0, kind: 0, x: -1.5, y: 6, radius: 0.4 });
    const beltB = native.spawnBody({ shape: 0, kind: 0, x: 1.5, y: 6, radius: 0.8 });
    const couplingId = native.createJoint({ kind: 'coupling', bodyA: coupleA, bodyB: coupleB, anchorAx: -1.5, anchorAy: 3, anchorBx: 1.5, anchorBy: 3 });
    const beltId = native.createJoint({ kind: 'belt', bodyA: beltA, bodyB: beltB, anchorAx: -1.5, anchorAy: 6, anchorBx: 1.5, anchorBy: 6 });
    if (couplingId <= 0 || beltId <= 0) {
      throw new Error('transmission create failed');
    }
    if (!native.setJointProperties(beltId, { enableMotor: false, maxMotorForce: 40, displayWidth: 2.4 })) {
      throw new Error('belt patch failed');
    }
    if (!native.setJointProperties(couplingId, { rigidSync: true, maxMotorForce: 40 })) {
      throw new Error('rigid coupling patch failed');
    }
    const transmissionDoc = documentFromCapture(native.captureScene() as unknown as NativeSceneCapture, {
      id: 'transmissions',
      name: 'Transmissions',
      camera: { x: 0, y: 6, pixelsPerMeter: 42 },
    });
    const transmissionPath = path.join(userData, 'transmissions.physcene');
    fs.writeFileSync(transmissionPath, serializeScene(transmissionDoc));
    const openedTransmission = await session.openFile(transmissionPath);
    if (!openedTransmission.ok) {
      throw new Error(openedTransmission.error || 'transmission scene failed to open');
    }
    const restoredTransmission = native.captureScene() as unknown as NativeSceneCapture;
    const restoredCoupling = (restoredTransmission.joints ?? []).find((joint) => joint.kind === 5);
    const restoredBelt = (restoredTransmission.joints ?? []).find((joint) => joint.kind === 6);
    if (
      !restoredCoupling?.enableMotor ||
      restoredCoupling.rigidSync !== true ||
      restoredBelt?.enableMotor ||
      restoredBelt?.rigidSync === true ||
      Math.abs((restoredBelt?.maxMotorForce ?? 0) - 40) > 1e-4 ||
      Math.abs((restoredCoupling.maxMotorForce ?? 0) - 40) > 1e-4
    ) {
      throw new Error('transmission save/restore lost parameters');
    }
    const badBelt = cloneDocument(transmissionDoc);
    badBelt.joints[1] = { ...badBelt.joints[1], type: 'belt', bodyB: coupleB };
    const badBeltPath = path.join(userData, 'bad-belt.physcene');
    fs.writeFileSync(badBeltPath, serializeScene(badBelt));
    const rejectedBelt = await session.openFile(badBeltPath);
    if (rejectedBelt.ok) {
      throw new Error('belt on a box loaded');
    }
    if (((native.captureScene() as unknown as NativeSceneCapture).joints ?? []).length !== 2) {
      throw new Error('invalid belt load mutated the live scene');
    }
    if (!(restoredAll.joints ?? []).some((joint) => joint.bodyA === 0 || joint.bodyB === 0)) {
      throw new Error('world-attached joint was not restored');
    }
    const legacy = cloneDocument(jointDoc);
    (legacy as { joints?: unknown }).joints = [];
    const legacyPath = path.join(userData, 'legacy-empty-joints.physcene');
    fs.writeFileSync(legacyPath, serializeScene(legacy));
    const openedLegacy = await session.openFile(legacyPath);
    if (!openedLegacy.ok) {
      throw new Error(openedLegacy.error || 'legacy empty joints failed');
    }
    const invalidJointDoc = cloneDocument(jointDoc);
    invalidJointDoc.joints[0] = { ...invalidJointDoc.joints[0], bodyB: 999 };
    const invalidJointPath = path.join(userData, 'invalid-joint.physcene');
    fs.writeFileSync(invalidJointPath, serializeScene(invalidJointDoc));
    const rejectedJoint = await session.openFile(invalidJointPath);
    if (rejectedJoint.ok) {
      throw new Error('invalid joint scene loaded');
    }
    if ((native.captureScene() as unknown as NativeSceneCapture).bodies.length !== 2) {
      throw new Error('invalid joint load mutated the live scene');
    }
    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const bodyKeep = native.spawnBody({ shape: 1, kind: 0, x: 0, y: 2, halfWidth: 0.4, halfHeight: 0.3 });
    const bodyDrop = native.spawnBody({ shape: 0, kind: 0, x: 1, y: 2, radius: 0.3 });
    const keepJoint = native.createJoint({
      kind: 'weld',
      bodyA: bodyKeep,
      bodyB: bodyDrop,
      anchorAx: 0.5,
      anchorAy: 2,
      anchorBx: 0.5,
      anchorBy: 2,
    });
    if (keepJoint <= 0 || !native.destroyBody(bodyDrop)) {
      throw new Error('body delete with joint failed');
    }
    const afterBodyDelete = native.captureScene() as unknown as NativeSceneCapture;
    if (afterBodyDelete.bodies.length !== 1 || (afterBodyDelete.joints?.length ?? 0) !== 0) {
      throw new Error('deleting a body left its joints');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const cloneA = native.spawnBody({ shape: 1, kind: 0, x: -1, y: 2, halfWidth: 0.3, halfHeight: 0.3 });
    const cloneB = native.spawnBody({ shape: 1, kind: 0, x: 1, y: 2, halfWidth: 0.3, halfHeight: 0.3 });
    const cloneJoint = native.createJoint({ kind: 'weld', bodyA: cloneA, bodyB: cloneB, anchorAx: 0, anchorAy: 2, anchorBx: 0, anchorBy: 2 });
    if (cloneA <= 0 || cloneB <= 0 || cloneJoint <= 0) {
      throw new Error('clone fixture failed');
    }
    const cloned = native.editorOp({ kind: 'clone', bodyIds: [cloneA, cloneB], dx: 0.4, dy: 0.3 });
    if (!cloned.ok || cloned.createdIds.length !== 2) {
      throw new Error('editor clone failed');
    }
    const afterClone = native.captureScene() as unknown as NativeSceneCapture;
    const cloneJoints = (afterClone.joints ?? []).filter((joint) => cloned.createdIds.includes(joint.bodyA) && cloned.createdIds.includes(joint.bodyB));
    if (cloneJoints.length !== 1) {
      throw new Error('clone did not copy the internal joint');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const circleId = native.spawnBody({ shape: 0, kind: 0, x: 0, y: 3, radius: 0.45 });
    if (circleId <= 0 || !native.setBodyCircle(circleId, { limitRotation: false })) {
      throw new Error('circle limit setup failed');
    }
    const circleDoc = documentFromCapture(native.captureScene() as unknown as NativeSceneCapture, {
      id: 'circle-limit',
      name: 'Circle limit',
      camera: { x: 0, y: 6, pixelsPerMeter: 42 },
    });
    if (circleDoc.bodies[0]?.limitRotation !== false) {
      throw new Error('circle limit was not saved');
    }
    const circlePath = path.join(userData, 'circle-limit.physcene');
    fs.writeFileSync(circlePath, serializeScene(circleDoc));
    const openedCircle = await session.openFile(circlePath);
    if (!openedCircle.ok) {
      throw new Error(openedCircle.error || 'circle limit scene failed to open');
    }
    const restoredCircle = (native.captureScene() as unknown as NativeSceneCapture).bodies.find((body) => body.id === circleId);
    if (!restoredCircle || restoredCircle.limitRotation !== false) {
      throw new Error('circle limit was not restored');
    }
    const legacyCircle = cloneDocument(circleDoc);
    delete legacyCircle.bodies[0].limitRotation;
    if (legacyCircle.bodies[0].figures?.[0]) {
      delete (legacyCircle.bodies[0].figures[0] as { limitRotation?: boolean }).limitRotation;
    }
    const legacyCirclePath = path.join(userData, 'circle-limit-default.physcene');
    fs.writeFileSync(legacyCirclePath, serializeScene(legacyCircle));
    const openedLegacyCircle = await session.openFile(legacyCirclePath);
    if (!openedLegacyCircle.ok) {
      throw new Error(openedLegacyCircle.error || 'legacy circle scene failed to open');
    }
    const defaultCircle = (native.captureScene() as unknown as NativeSceneCapture).bodies[0];
    if (!defaultCircle || defaultCircle.limitRotation === false) {
      throw new Error('missing circle limit did not default to enabled');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const layerId = native.spawnBody({ shape: 1, kind: 0, x: 0, y: 3, halfWidth: 0.3, halfHeight: 0.3 });
    const layerOp = native.editorOp({ kind: 'collisionLayers', bodyIds: [layerId], collision: { mask: 0 } });
    if (layerId <= 0 || !layerOp.ok) {
      throw new Error('collision layer setup failed');
    }
    const layerDoc = documentFromCapture(native.captureScene() as unknown as NativeSceneCapture, {
      id: 'collision-layers',
      name: 'Collision layers',
      camera: { x: 0, y: 6, pixelsPerMeter: 42 },
    });
    if (layerDoc.bodies[0]?.collisionLayers !== 0) {
      throw new Error('empty collision layers were not saved');
    }
    const layerPath = path.join(userData, 'collision-layers.physcene');
    fs.writeFileSync(layerPath, serializeScene(layerDoc));
    const openedLayers = await session.openFile(layerPath);
    if (!openedLayers.ok) {
      throw new Error(openedLayers.error || 'collision layer scene failed to open');
    }
    const restoredLayers = (native.captureScene() as unknown as NativeSceneCapture).bodies.find((body) => body.id === layerId);
    if (!restoredLayers || restoredLayers.collisionLayers !== 0) {
      throw new Error('empty collision layers were not restored');
    }
    const legacyLayers = JSON.parse(serializeScene(layerDoc)) as SceneDocument;
    delete legacyLayers.bodies[0].collisionLayers;
    if (legacyLayers.bodies[0].figures?.[0]) {
      delete legacyLayers.bodies[0].figures[0].collisionLayers;
    }
    const legacyLayerPath = path.join(userData, 'collision-layers-default.physcene');
    fs.writeFileSync(legacyLayerPath, serializeScene(legacyLayers));
    const openedLegacyLayers = await session.openFile(legacyLayerPath);
    if (!openedLegacyLayers.ok) {
      throw new Error(openedLegacyLayers.error || 'legacy collision layer scene failed to open');
    }
    const defaultLayers = (native.captureScene() as unknown as NativeSceneCapture).bodies[0];
    if (!defaultLayers || defaultLayers.collisionLayers !== 1) {
      throw new Error('missing collision layers did not default to layer 1');
    }

    const legacyPolygon = JSON.parse(serializeScene(saved.document)) as SceneDocument;
    const legacyBody = legacyPolygon.bodies[0];
    if (!legacyBody) {
      throw new Error('legacy polygon fixture missing');
    }
    legacyBody.shape = 'polygon';
    legacyBody.vertices = [
      { x: 0, y: 0 },
      { x: 1.4, y: 0 },
      { x: 1.4, y: 0.4 },
      { x: 0.3, y: 0.2 },
      { x: 0, y: 0.8 },
    ];
    delete legacyBody.contour;
    if (legacyBody.figures?.[0]) {
      legacyBody.figures[0].shape = 'polygon';
      legacyBody.figures[0].vertices = legacyBody.vertices;
      delete legacyBody.figures[0].contour;
    }
    const legacyPolygonPath = path.join(userData, 'legacy-polygon.physcene');
    fs.writeFileSync(legacyPolygonPath, serializeScene(legacyPolygon));
    const openedLegacyPolygon = await session.openFile(legacyPolygonPath);
    if (!openedLegacyPolygon.ok) {
      throw new Error(openedLegacyPolygon.error || 'polygon contour scene failed to open');
    }
    const restoredPolygon = (native.captureScene() as unknown as NativeSceneCapture).bodies.find((body) => body.id === legacyBody.id);
    if (!restoredPolygon || restoredPolygon.vertices.length !== legacyBody.vertices.length) {
      throw new Error('polygon contour was not restored');
    }

    const contourDoc = JSON.parse(serializeScene(saved.document)) as SceneDocument;
    const contourBody = contourDoc.bodies[0];
    if (!contourBody) {
      throw new Error('contour polygon fixture missing');
    }
    contourBody.shape = 'polygon';
    contourBody.contour = true;
    contourBody.vertices = [
      { x: 0, y: 0 },
      { x: 2, y: 0 },
      { x: 2, y: 1 },
      { x: 1, y: 1 },
      { x: 1, y: 2 },
      { x: 0, y: 2 },
    ];
    if (contourBody.figures?.[0]) {
      contourBody.figures[0].shape = 'polygon';
      contourBody.figures[0].contour = true;
      contourBody.figures[0].vertices = contourBody.vertices;
    }
    const contourPath = path.join(userData, 'contour-polygon.physcene');
    fs.writeFileSync(contourPath, serializeScene(contourDoc));
    const openedContour = await session.openFile(contourPath);
    if (!openedContour.ok) {
      throw new Error(openedContour.error || 'contour polygon scene failed to open');
    }
    const restoredContour = (native.captureScene() as unknown as NativeSceneCapture).bodies.find((body) => body.id === contourBody.id);
    if (!restoredContour || restoredContour.vertices.length !== 6) {
      throw new Error('contour polygon lost its outline');
    }
    const contourSave = path.join(userData, 'contour-polygon-roundtrip.physcene');
    await session.saveManual(contourSave, contourDoc.camera);
    const savedContour = loadSceneText(fs.readFileSync(contourSave, 'utf8'));
    if (!savedContour.ok || savedContour.document.bodies[0]?.contour !== true || savedContour.document.bodies[0].vertices.length !== 6) {
      throw new Error('saved contour polygon lost its discriminator or outline');
    }
    const reopenedContour = await session.openFile(contourSave);
    if (!reopenedContour.ok) {
      throw new Error(reopenedContour.error || 'contour polygon roundtrip failed');
    }
    const roundtripContour = (native.captureScene() as unknown as NativeSceneCapture).bodies.find((body) => body.id === contourBody.id);
    if (!roundtripContour || roundtripContour.vertices.length !== 6) {
      throw new Error('contour polygon roundtrip lost its outline');
    }

    const snap = native.getSnapshot();
    const bodyCount = snap.readUInt32LE(16);
    if (snap.readUInt32LE(4) !== 3 || snap.length !== 132 + bodyCount * 32) {
      throw new Error('snapshot velocity record size mismatch');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const sensorId = native.spawnBody({ shape: 1, kind: 1, x: 0, y: 3, halfWidth: 0.03125, halfHeight: 0.03125 });
    const sensorOp = native.editorOp({
      kind: 'sensor',
      bodyIds: [sensorId],
      sensor: { sensor: true },
    });
    if (sensorId <= 0 || !sensorOp.ok) {
      throw new Error('small sensor box setup failed');
    }
    const sensorDoc = documentFromCapture(native.captureScene() as unknown as NativeSceneCapture, {
      id: 'sensor-small',
      name: 'Sensor small',
      camera: { x: 0, y: 6, pixelsPerMeter: 42 },
    });
    if (sensorDoc.formatVersion !== 6 || sensorDoc.bodies[0]?.figures[0]?.sensor !== true || Math.abs((sensorDoc.bodies[0]?.halfWidth ?? 0) - 0.03125) > 1e-6) {
      throw new Error('sensor flag or small size was not saved');
    }
    const sensorPath = path.join(userData, 'sensor-small.physcene');
    fs.writeFileSync(sensorPath, serializeScene(sensorDoc));
    const openedSensor = await session.openFile(sensorPath);
    if (!openedSensor.ok) {
      throw new Error(openedSensor.error || 'sensor scene failed to open');
    }
    const restoredSensor = (native.captureScene() as unknown as NativeSceneCapture).bodies.find((body) => body.id === sensorId);
    if (!restoredSensor?.figures?.[0]?.sensor || Math.abs((restoredSensor.figures[0].halfWidth ?? 0) - 0.03125) > 1e-6) {
      throw new Error('sensor flag or small size was not restored');
    }
    const missingSensor = JSON.parse(serializeScene(sensorDoc)) as SceneDocument;
    delete (missingSensor.bodies[0].figures[0] as { sensor?: boolean }).sensor;
    const missingSensorPath = path.join(userData, 'sensor-missing.physcene');
    fs.writeFileSync(missingSensorPath, serializeScene(missingSensor));
    const rejectedMissing = await session.openFile(missingSensorPath);
    if (rejectedMissing.ok) {
      throw new Error('scene without sensor flag was accepted');
    }
    const stillSensor = (native.captureScene() as unknown as NativeSceneCapture).bodies.find((body) => body.id === sensorId);
    if (!stillSensor?.figures?.[0]?.sensor) {
      throw new Error('rejected sensor scene mutated the current scene');
    }

    native.newEmptyScene();
    native.setPaused(true);
    await sleep(40);
    const ttlId = native.spawnBody({ shape: 0, kind: 0, x: 0, y: 3, radius: 0.2 });
    const ttlOp = native.editorOp({
      kind: 'lifetime',
      bodyIds: [ttlId],
      lifetimeEnabled: true,
      lifetimeDuration: 2,
      lifetimeRestart: true,
    });
    const emitterOp = native.editorOp({
      kind: 'createEmitter',
      emitter: { x: 1, y: 4, angle: 0, enabled: true, rate: 2, burst: 1, speed: 0, omega: 0, ttlEnabled: false, ttlSeconds: 0, maxAlive: 8, emitIntervalRemaining: 0.4 },
    });
    if (ttlId <= 0 || !ttlOp.ok || !emitterOp.ok || emitterOp.createdIds.length !== 1) {
      throw new Error('ttl or emitter setup failed');
    }
    native.setPaused(false);
    await sleep(80);
    native.setPaused(true);
    await sleep(40);
    const liveCapture = native.captureScene() as unknown as NativeSceneCapture;
    const ttlBody = liveCapture.bodies.find((body) => body.id === ttlId);
    if (!ttlBody) {
      throw new Error('ttl body disappeared before capture');
    }
    if (!ttlBody.lifetimeEnabled || !(ttlBody.lifetimeRemaining !== undefined && ttlBody.lifetimeRemaining < 2)) {
      throw new Error('ttl remaining was not captured after stepping');
    }
    const ttlScenePath = path.join(userData, 'ttl-emitter.physcene');
    const ttlScene = documentFromCapture(liveCapture, {
      id: 'ttl-emitter',
      name: 'TTL emitter',
      camera: { x: 0, y: 6, pixelsPerMeter: 42 },
    });
    fs.writeFileSync(ttlScenePath, serializeScene(ttlScene));
    const openedTtl = await session.openFile(ttlScenePath);
    if (!openedTtl.ok) {
      throw new Error(openedTtl.error || 'ttl scene failed to open');
    }
    const restoredCapture = native.captureScene() as unknown as NativeSceneCapture;
    const restoredTtl = restoredCapture.bodies.find((body) => body.id === ttlId);
    if (!restoredTtl?.lifetimeEnabled || Math.abs((restoredTtl.lifetimeRemaining ?? 0) - (ttlBody.lifetimeRemaining ?? 0)) > 0.01) {
      throw new Error('ttl remaining was not restored from scene');
    }
    if ((restoredCapture.emitters ?? []).length !== 1 || restoredCapture.emitters?.[0]?.id !== emitterOp.createdIds[0]) {
      throw new Error('emitter was not restored from scene');
    }

    const live = documentFromCapture(native.captureScene() as unknown as NativeSceneCapture, {
      id: 'scripts',
      name: 'Scripts',
      camera: { x: 0, y: 6, pixelsPerMeter: 42 },
    });
    const scripted = cloneDocument(live);
    scripted.scripts = [{ id: 1, name: 'mover', ownerKind: 'body', source: 'function onStep(body, state) { body.vx = 0; }\n' }];
    scripted.scriptBindings = [{ ownerKind: 'body', ownerId: scripted.bodies[0]?.id ?? 1, scriptId: 1, enabled: true }];
    scripted.nextScriptId = 2;
    scripted.scriptGlobals = [
      { name: 'intakeOpen', type: 'boolean', value: 'false' },
      { name: 'fuelRate', type: 'number', value: '100' },
    ];
    const scriptedPath = path.join(userData, 'scripts.physcene');
    fs.writeFileSync(scriptedPath, serializeScene(scripted));
    const openedScripts = await session.openFile(scriptedPath);
    if (!openedScripts.ok) {
      throw new Error(openedScripts.error || 'script scene failed to open');
    }
    const restoredScripts = documentFromCapture(native.captureScene() as unknown as NativeSceneCapture, {
      id: 'scripts',
      name: 'Scripts',
      camera: { x: 0, y: 6, pixelsPerMeter: 42 },
    });
    if (restoredScripts.scripts[0]?.source.indexOf('onStep') < 0 || restoredScripts.scriptBindings[0]?.scriptId !== 1) {
      throw new Error('script source or binding was not restored');
    }
    if (restoredScripts.scriptGlobals.find((item) => item.name === 'intakeOpen')?.value !== 'false' || restoredScripts.scriptGlobals.find((item) => item.name === 'fuelRate')?.value !== '100') {
      throw new Error('script globals were not restored');
    }
    const nativeScripts = native as NativeLike & {
      getScriptState?: () => { permitted: boolean; stats: { dispatchCount: number } };
    };
    if (nativeScripts.getScriptState && nativeScripts.getScriptState().permitted) {
      throw new Error('scripts executed or were permitted immediately after load');
    }
    const v4Path = path.join(userData, 'old-v4.physcene');
    fs.writeFileSync(v4Path, serializeScene({ ...scripted, formatVersion: 4 }));
    const rejectedV4 = await session.openFile(v4Path);
    if (rejectedV4.ok) {
      throw new Error('format version 4 was accepted');
    }
    const v5Path = path.join(userData, 'old-v5.physcene');
    fs.writeFileSync(v5Path, serializeScene({ ...scripted, formatVersion: 5 }));
    const rejectedV5 = await session.openFile(v5Path);
    if (rejectedV5.ok) {
      throw new Error('format version 5 was accepted');
    }
    const brokenScripts = cloneDocument(scripted);
    brokenScripts.scriptBindings = [{ ownerKind: 'body', ownerId: 999999, scriptId: 1, enabled: true }];
    const brokenPath = path.join(userData, 'broken-scripts.physcene');
    fs.writeFileSync(brokenPath, serializeScene(brokenScripts));
    const rejectedBroken = await session.openFile(brokenPath);
    if (rejectedBroken.ok) {
      throw new Error('damaged script bindings were accepted');
    }

    result.ok = true;
    result.bodyCount = after.bodies.length;
    result.savedX = savedBody.x;
    result.restoredX = restored.x;
  } catch (error) {
    result.error = error instanceof Error ? error.message : String(error);
  }
  fs.writeFileSync(path.join(__dirname, '..', 'scene-test-result.json'), JSON.stringify(result, null, 2));
  if (!result.ok) {
    throw new Error(String(result.error ?? 'scene test failed'));
  }
}
