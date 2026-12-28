import type { Snapshot, StaticBody } from '../protocol';

// Read-only view of the latest consistent physics snapshot. The renderer and
// tools observe this model; they never write back into the physics world.
export class SceneModel {
  staticBodies: StaticBody[] = [];
  staticGeneration = -1;
  snapshot: Snapshot | null = null;

  replaceStaticScene(generation: number, bodies: StaticBody[]): void {
    this.staticGeneration = generation;
    this.staticBodies = bodies;
  }

  replaceSnapshot(snapshot: Snapshot): void {
    this.snapshot = snapshot;
  }
}
