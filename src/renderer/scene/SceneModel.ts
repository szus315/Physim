import type { Snapshot, StaticBody } from '../protocol';

// Read-only view of the latest consistent physics snapshot. The renderer and
// tools observe this model; they never write back into the physics world.
export class SceneModel {
  staticBodies: StaticBody[] = [];
  staticGeneration = -1;
  snapshot: Snapshot | null = null;
  sceneEpoch = 0;

  replaceStaticScene(generation: number, bodies: StaticBody[]): void {
    this.staticGeneration = generation;
    this.staticBodies = bodies;
  }

  applyFrame(
    snapshot: Snapshot,
    staticScene: { generation: number; bodies: StaticBody[] } | null,
    sceneEpoch: number,
  ): boolean {
    const nextGeneration = staticScene ? staticScene.generation : this.staticGeneration;
    if (snapshot.header.staticGeneration !== nextGeneration) {
      return false;
    }
    if (staticScene) {
      this.replaceStaticScene(staticScene.generation, staticScene.bodies);
    }
    this.sceneEpoch = sceneEpoch;
    this.snapshot = snapshot;
    return true;
  }
}
