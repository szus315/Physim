import { parseSnapshot, parseStaticScene, type Snapshot, type StaticBody } from '../protocol';

export interface BodyPropertyUpdate {
  id: number;
  density?: number;
  friction?: number;
  restitution?: number;
  color?: { r: number; g: number; b: number };
  showBorder?: boolean;
  text?: string;
}

export interface PhysicsFrame {
  snapshot: Snapshot;
  staticScene: { generation: number; bodies: StaticBody[] } | null;
  sceneEpoch: number;
  propertyRevision: number;
  propertyUpdates: BodyPropertyUpdate[];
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

  async loadFrame(knownGeneration: number, knownPropertyRevision = 0): Promise<PhysicsFrame> {
    const frame = await window.physim.getFrame(knownGeneration, knownPropertyRevision);
    return {
      snapshot: parseSnapshot(frame.snapshot),
      staticScene: frame.staticScene ? parseStaticScene(frame.staticScene) : null,
      sceneEpoch: frame.sceneEpoch,
      propertyRevision: frame.propertyRevision ?? 0,
      propertyUpdates: frame.propertyUpdates ?? [],
    };
  }
}
