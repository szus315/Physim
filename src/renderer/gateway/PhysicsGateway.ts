import { parseSnapshot, parseStaticScene, type Snapshot, type StaticBody } from '../protocol';

export interface PhysicsFrame {
  snapshot: Snapshot;
  staticScene: { generation: number; bodies: StaticBody[] } | null;
  sceneEpoch: number;
}

export class NativePhysicsGateway {
  async loadStaticScene(): Promise<{ generation: number; bodies: StaticBody[] }> {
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

  async loadFrame(knownGeneration: number): Promise<PhysicsFrame> {
    const frame = await window.physim.getFrame(knownGeneration);
    return {
      snapshot: parseSnapshot(frame.snapshot),
      staticScene: frame.staticScene ? parseStaticScene(frame.staticScene) : null,
      sceneEpoch: frame.sceneEpoch,
    };
  }
}
