import type { Snapshot, StaticBody, StaticEmitter, StaticJoint } from '../protocol';
import type { BodyPropertyUpdate, EmitterRuntimeView, FigureEventView, LifetimeRuntimeView, SensorRuntimeView } from '../gateway/PhysicsGateway';

function rgbCss(color: { r: number; g: number; b: number }): string {
  return `rgb(${color.r}, ${color.g}, ${color.b})`;
}

// Read-only view of the latest consistent physics snapshot. The renderer and
// tools observe this model; they never write back into the physics world.
export class SceneModel {
  staticBodies: StaticBody[] = [];
  staticJoints: StaticJoint[] = [];
  staticEmitters: StaticEmitter[] = [];
  staticGeneration = -1;
  propertyRevision = 0;
  snapshot: Snapshot | null = null;
  sceneEpoch = 0;
  eventSequence = 0;
  eventOverflow = false;
  events: FigureEventView[] = [];
  sensors: SensorRuntimeView[] = [];
  lifetimes: LifetimeRuntimeView[] = [];
  emitters: EmitterRuntimeView[] = [];

  replaceStaticScene(generation: number, bodies: StaticBody[], joints: StaticJoint[] = [], emitters: StaticEmitter[] = []): void {
    this.staticGeneration = generation;
    this.staticBodies = bodies;
    this.staticJoints = joints;
    this.staticEmitters = emitters;
  }

  applyPropertyUpdates(updates: BodyPropertyUpdate[]): boolean {
    if (updates.length === 0) {
      return false;
    }
    let changed = false;
    for (const update of updates) {
      const body = this.staticBodies.find((item) => item.id === update.id);
      if (!body) {
        continue;
      }
      if (update.density !== undefined) {
        body.density = update.density;
      }
      if (update.friction !== undefined) {
        body.friction = update.friction;
      }
      if (update.restitution !== undefined) {
        body.restitution = update.restitution;
      }
      if (update.color) {
        body.color = rgbCss(update.color);
      }
      if (update.showBorder !== undefined) {
        body.showBorder = update.showBorder;
      }
      if (update.text !== undefined) {
        body.text = update.text;
      }
      if (update.radius !== undefined) {
        body.radius = update.radius;
      }
      if (update.limitRotation !== undefined) {
        body.limitRotation = update.limitRotation;
      }
      if (update.collisionLayers !== undefined) {
        body.collisionLayers = update.collisionLayers;
      }
      changed = true;
    }
    return changed;
  }

  applyJointUpdates(updates: StaticJoint[]): boolean {
    if (updates.length === 0) {
      return false;
    }
    let changed = false;
    for (const update of updates) {
      const index = this.staticJoints.findIndex((joint) => joint.id === update.id);
      if (index < 0) {
        continue;
      }
      this.staticJoints[index] = update;
      changed = true;
    }
    return changed;
  }

  applyFrame(
    snapshot: Snapshot | null,
    staticScene: { generation: number; bodies: StaticBody[]; joints?: StaticJoint[]; emitters?: StaticEmitter[] } | null,
    sceneEpoch: number,
    propertyRevision = 0,
    propertyUpdates: BodyPropertyUpdate[] = [],
    jointUpdates: StaticJoint[] = [],
    eventSequence = 0,
    eventOverflow = false,
    events: FigureEventView[] = [],
    sensors: SensorRuntimeView[] = [],
    lifetimes: LifetimeRuntimeView[] = [],
    emitters: EmitterRuntimeView[] = [],
  ): boolean {
    const current = snapshot ?? this.snapshot;
    if (!current) {
      return false;
    }
    const nextGeneration = staticScene ? staticScene.generation : this.staticGeneration;
    if (current.header.staticGeneration !== nextGeneration) {
      return false;
    }
    if (staticScene) {
      this.replaceStaticScene(staticScene.generation, staticScene.bodies, staticScene.joints ?? [], staticScene.emitters ?? []);
    }
    this.applyPropertyUpdates(propertyUpdates);
    this.applyJointUpdates(jointUpdates);
    this.propertyRevision = propertyRevision;
    this.sceneEpoch = sceneEpoch;
    this.snapshot = current;
    this.eventSequence = eventSequence;
    this.eventOverflow = eventOverflow;
    this.events = events;
    this.sensors = sensors;
    this.lifetimes = lifetimes;
    this.emitters = emitters;
    return true;
  }

  lifetimeOf(bodyId: number): LifetimeRuntimeView | undefined {
    return this.lifetimes.find((item) => item.bodyId === bodyId);
  }

  emitterRuntime(emitterId: number): EmitterRuntimeView | undefined {
    return this.emitters.find((item) => item.emitterId === emitterId);
  }

  sensorVisitorCount(figureId: number): number {
    return this.sensors.find((item) => item.figureId === figureId)?.visitorCount ?? 0;
  }

  lastEventText(figureId?: number): string {
    const event = [...this.events].reverse().find((item) => figureId === undefined || item.figureA === figureId || item.figureB === figureId);
    if (!event) {
      return this.eventOverflow ? 'Буфер событий переполнен' : '';
    }
    const names = ['вход', 'выход', 'контакт', 'конец контакта'];
    const prefix = this.eventOverflow ? 'переполнение · ' : '';
    return `${prefix}${names[event.kind] ?? 'событие'} · фигуры ${event.figureA} и ${event.figureB}`;
  }
}
