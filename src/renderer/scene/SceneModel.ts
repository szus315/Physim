import type { Snapshot, StaticBody } from '../protocol';
import type { BodyPropertyUpdate } from '../gateway/PhysicsGateway';

function rgbCss(color: { r: number; g: number; b: number }): string {
  return `rgb(${color.r}, ${color.g}, ${color.b})`;
}

// Read-only view of the latest consistent physics snapshot. The renderer and
// tools observe this model; they never write back into the physics world.
export class SceneModel {
  staticBodies: StaticBody[] = [];
  staticGeneration = -1;
  propertyRevision = 0;
  snapshot: Snapshot | null = null;
  sceneEpoch = 0;

  replaceStaticScene(generation: number, bodies: StaticBody[]): void {
    this.staticGeneration = generation;
    this.staticBodies = bodies;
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
      changed = true;
    }
    return changed;
  }

  applyFrame(
    snapshot: Snapshot | null,
    staticScene: { generation: number; bodies: StaticBody[] } | null,
    sceneEpoch: number,
    propertyRevision = 0,
    propertyUpdates: BodyPropertyUpdate[] = [],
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
      this.replaceStaticScene(staticScene.generation, staticScene.bodies);
    }
    this.applyPropertyUpdates(propertyUpdates);
    this.propertyRevision = propertyRevision;
    this.sceneEpoch = sceneEpoch;
    this.snapshot = current;
    return true;
  }
}
