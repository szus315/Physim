import { parseSnapshot, parseStaticScene, type Snapshot, type StaticBody, type StaticEmitter, type StaticJoint } from '../protocol';

export interface BodyPropertyUpdate {
  id: number;
  density?: number;
  friction?: number;
  restitution?: number;
  color?: { r: number; g: number; b: number };
  showBorder?: boolean;
  text?: string;
  radius?: number;
  limitRotation?: boolean;
  collisionLayers?: number;
}

export interface FigureEventView {
  kind: number;
  figureA: number;
  figureB: number;
  bodyA: number;
  bodyB: number;
  stepIndex: number;
  sequence: number;
}

export interface SensorRuntimeView {
  figureId: number;
  visitorCount: number;
}

export interface LifetimeRuntimeView {
  bodyId: number;
  remaining: number;
  duration: number;
}

export interface EmitterRuntimeView {
  emitterId: number;
  liveCount: number;
  atLimit: boolean;
  enabled: boolean;
}

export interface PhysicsFrame {
  snapshot: Snapshot | null;
  staticScene: { generation: number; bodies: StaticBody[]; joints: StaticJoint[]; emitters: StaticEmitter[] } | null;
  sceneEpoch: number;
  propertyRevision: number;
  snapshotSequence: number;
  propertyUpdates: BodyPropertyUpdate[];
  jointUpdates: StaticJoint[];
  eventSequence: number;
  eventOverflow: boolean;
  events: FigureEventView[];
  sensors: SensorRuntimeView[];
  lifetimes: LifetimeRuntimeView[];
  emitters: EmitterRuntimeView[];
}

export class NativePhysicsGateway {
  async loadStaticScene(): Promise<{ generation: number; bodies: StaticBody[]; joints: StaticJoint[]; emitters: StaticEmitter[] }> {
    const buffer = await window.physim.getStaticScene();
    return parseStaticScene(buffer);
  }

  async loadSnapshot(): Promise<Snapshot> {
    const buffer = await window.physim.getSnapshot();
    return parseSnapshot(buffer);
  }

  async staticGeneration(): Promise<number> {
    return window.physim.getStaticGeneration();
  }

  async loadFrame(knownGeneration: number, knownPropertyRevision = 0, knownSequence = 0): Promise<PhysicsFrame> {
    const frame = await window.physim.getFrame(knownGeneration, knownPropertyRevision, knownSequence);
    return {
      snapshot: frame.snapshot ? parseSnapshot(frame.snapshot) : null,
      staticScene: frame.staticScene ? parseStaticScene(frame.staticScene) : null,
      sceneEpoch: frame.sceneEpoch,
      propertyRevision: frame.propertyRevision ?? 0,
      snapshotSequence: frame.snapshotSequence ?? 0,
      propertyUpdates: frame.propertyUpdates ?? [],
      jointUpdates: (frame.jointUpdates ?? []).map((joint) => ({
        id: joint.id,
        kind: joint.kind as StaticJoint['kind'],
        bodyA: joint.bodyA,
        bodyB: joint.bodyB,
        collideConnected: joint.collideConnected,
        localAnchorA: { x: joint.localAnchorAx, y: joint.localAnchorAy },
        localAnchorB: { x: joint.localAnchorBx, y: joint.localAnchorBy },
        localAngleA: joint.localAngleA,
        localAngleB: joint.localAngleB,
        enableLimit: joint.enableLimit,
        enableMotor: joint.enableMotor,
        enableSpring: joint.enableSpring,
        restLength: joint.restLength,
        lowerLimit: joint.lowerLimit,
        upperLimit: joint.upperLimit,
        motorSpeed: joint.motorSpeed,
        maxMotorForce: joint.maxMotorForce,
        hertz: joint.hertz,
        dampingRatio: joint.dampingRatio,
        linearHertz: joint.linearHertz,
        linearDampingRatio: joint.linearDampingRatio,
        angularHertz: joint.angularHertz,
        angularDampingRatio: joint.angularDampingRatio,
        target: joint.target,
        brake: Boolean(joint.brake),
        rigidSync: Boolean(joint.rigidSync),
        lowerSpringForce: joint.lowerSpringForce ?? -1e30,
        upperSpringForce: joint.upperSpringForce ?? 1e30,
        color: `rgb(${joint.colorR ?? 215}, ${joint.colorG ?? 231}, ${joint.colorB ?? 247})`,
        displayWidth: joint.displayWidth ?? 1.6,
      })),
      eventSequence: frame.eventSequence ?? 0,
      eventOverflow: Boolean(frame.eventOverflow),
      events: frame.events ?? [],
      sensors: frame.sensors ?? [],
      lifetimes: frame.lifetimes ?? [],
      emitters: frame.emitters ?? [],
    };
  }
}
