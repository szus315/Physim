import { parseSnapshot, parseStaticScene, type Snapshot, type StaticBody } from '../protocol';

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
}
