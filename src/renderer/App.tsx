import { useCallback, useEffect, useRef, useState } from 'react';
import { type JointPatch, type SimulationUiParams } from './commands/SimulationCommands';
import { TOOL_HINTS, type BodyKindUi, type EditorTool } from './editor/types';
import { availableActions, canCreateBelt, canCreateCoupling, selectionTitle, type SelectionContext } from './editor/contextActions';
import { findBody } from './editor/hitTest';
import { buildBodyPoseIndex } from './editor/jointPose';
import { radToRpm } from './editor/jointUnits';
import { bodyArea, materialMass } from './ui/bodyArea';
import type { DynamicBody, SnapshotHeader, StaticBody, StaticEmitter, StaticJoint } from './protocol';
import { SandboxRuntime, type SandboxHudState } from './runtime/SandboxRuntime';
import { SessionController, type SessionView } from './session/SessionController';
import { Checkbox } from './ui/Checkbox';
import { FloatingDialog } from './ui/FloatingDialog';
import { IconButton } from './ui/IconButton';
import { Icons } from './ui/icons';
import { raiseLayer } from './ui/layerOrder';
import { Menu, MenuItem, MenuSeparator, Submenu } from './ui/Menu';
import { NumericInput } from './ui/NumericInput';
import { formatLength, formatUiNumber, formatUiReadonly } from './ui/formatNumber';
import { visibleGridStep } from './editor/gridSnap';
import {
  AppearanceDialogBody,
  InfoDialogBody,
  CircleDialogBody,
  MaterialDialogBody,
  CollisionLayersDialogBody,
  SensorDialogBody,
  LifetimeDialogBody,
  EmitterDialogBody,
  objectDialogTitle,
  TextDialogBody,
  VelocityDialogBody,
  type ObjectDialogKind,
} from './ui/ObjectDialogs';
import { JointDialogBody, jointDialogTitle } from './ui/JointDialog';
import { ScriptAssign } from './ui/ScriptAssign';
import { ScriptsPanel, type ScriptsPanelHandle } from './ui/ScriptsPanel';
import { jointKindName } from './scripts/types';

function nativeEmitterTemplate(template: StaticEmitter['template']): Record<string, unknown> {
  const match = /^rgb\((\d+),\s*(\d+),\s*(\d+)\)$/.exec(template.color);
  return {
    ...template,
    color: match ? { r: Number(match[1]), g: Number(match[2]), b: Number(match[3]) } : { r: 200, g: 200, b: 200 },
  };
}

const defaultParams: SimulationUiParams = {
  physicsHz: 320,
  timeScale: 1,
  substeps: 4,
  gravity: 9.81,
  ccd: true,
  workerAuto: true,
  workerCount: 8,
};

interface SystemDialogState {
  open: boolean;
  collapsed: boolean;
  x: number;
  y: number;
  z: number;
  width?: number;
  height?: number;
  maximized?: boolean;
  restore?: { x: number; y: number; width: number; height: number };
}

interface ObjectWindow {
  windowId: string;
  kind: ObjectDialogKind;
  bodyId: number;
  bodyIds: number[];
  jointIds: number[];
  sceneEpoch: number;
  attached: boolean;
  collapsed: boolean;
  x: number;
  y: number;
  z: number;
}

const defaultSystemDialogs: Record<'settings' | 'profiler' | 'scripts', SystemDialogState> = {
  settings: { open: false, collapsed: false, x: 0, y: 88, z: 10 },
  profiler: { open: false, collapsed: false, x: 0, y: 128, z: 11 },
  scripts: { open: false, collapsed: false, x: 24, y: 72, z: 12, width: 900, height: 500, maximized: false },
};

const defaultNewScene = {
  width: 100,
  height: 60,
  left: true,
  right: true,
  bottom: true,
  top: true,
};

function paramsFromSession(session: SessionView): SimulationUiParams {
  if (!session.simulation) {
    return defaultParams;
  }
  return {
    physicsHz: session.simulation.physicsHz,
    timeScale: session.simulation.timeScale,
    substeps: session.simulation.substeps,
    gravity: session.simulation.gravity,
    ccd: session.simulation.ccd,
    workerAuto: session.simulation.workerAuto,
    workerCount: session.simulation.workerCount,
  };
}

function placeBesideMenu(menuX: number, menuY: number, width: number, height: number): { x: number; y: number } {
  const menu = document.querySelector('.menu:not(.submenu)');
  const rect = menu?.getBoundingClientRect();
  const right = rect ? rect.right + 8 : menuX + 228;
  const left = rect ? rect.left - width - 8 : menuX - width - 8;
  const x = right + width + 6 <= window.innerWidth ? right : Math.max(4, left);
  const y = Math.max(4, Math.min(menuY, window.innerHeight - height - 6));
  return { x, y };
}

export function App() {
  const hostRef = useRef<HTMLElement | null>(null);
  const runtimeRef = useRef<SandboxRuntime | null>(null);
  const sessionRef = useRef<SessionController | null>(null);
  const persistTimer = useRef<number | null>(null);
  const windowSerial = useRef(0);
  const [params, setParams] = useState<SimulationUiParams>(defaultParams);
  const [session, setSession] = useState<SessionView | null>(null);
  const [tool, setTool] = useState<EditorTool>('drag');
  const [createKind, setCreateKind] = useState<BodyKindUi>(0);
  const [menu, setMenu] = useState<{ id: string; x: number; y: number; z: number } | null>(null);
  const [snapGrid, setSnapGrid] = useState(false);
  const [contextId, setContextId] = useState<number | null>(null);
  const [contextJointId, setContextJointId] = useState<number | null>(null);
  const [contextEpoch, setContextEpoch] = useState(0);
  const [jointWindow, setJointWindow] = useState<{
    ids: number[];
    epoch: number;
    x: number;
    y: number;
    z: number;
    collapsed: boolean;
    currentLength?: number;
    stiffnessNm?: number | null;
    beltInfo?: {
      radiusA: number;
      radiusB: number;
      ratio: number;
      omegaA: number;
      omegaB: number;
      slip: number;
      speedError?: number;
      phaseErrorDeg?: number;
    } | null;
  } | null>(null);
  const [showJoints, setShowJoints] = useState(true);
  const [systemDialogs, setSystemDialogs] = useState(defaultSystemDialogs);
  const [openScriptId, setOpenScriptId] = useState<number | null>(null);
  const [scriptsTitleHost, setScriptsTitleHost] = useState<HTMLElement | null>(null);
  const scriptsPanelRef = useRef<ScriptsPanelHandle | null>(null);
  const [windows, setWindows] = useState<ObjectWindow[]>([]);
  const [emitterWindow, setEmitterWindow] = useState<{ id: number; x: number; y: number; z: number; collapsed: boolean } | null>(null);
  const [newSceneOpen, setNewSceneOpen] = useState(false);
  const [newSceneZ, setNewSceneZ] = useState(30);
  const [newSceneDraft, setNewSceneDraft] = useState(defaultNewScene);
  const [hud, setHud] = useState<SandboxHudState>({
    fps: 0,
    frameMs: 0,
    header: null,
    error: '',
    notice: '',
    paused: false,
    selected: null,
    pixelsPerMeter: 42,
    selectionKey: '',
  });
  const paused = hud.paused;

  const persistDialogs = (next: Record<'settings' | 'profiler' | 'scripts', SystemDialogState>): void => {
    if (persistTimer.current !== null) {
      window.clearTimeout(persistTimer.current);
    }
    persistTimer.current = window.setTimeout(() => {
      const payload = {
        dialogs: Object.fromEntries(
          Object.entries(next).map(([id, dialog]) => [
            id,
            { x: dialog.x, y: dialog.y, open: dialog.open, collapsed: dialog.collapsed },
          ]),
        ),
        snapGrid,
      };
      void window.physim.setUiSettings(payload);
    }, 200);
  };

  const updateSystemDialogs = (
    updater: (
      current: Record<'settings' | 'profiler' | 'scripts', SystemDialogState>,
    ) => Record<'settings' | 'profiler' | 'scripts', SystemDialogState>,
  ): void => {
    setSystemDialogs((current) => {
      const next = updater(current);
      persistDialogs(next);
      return next;
    });
  };

  const closeContext = useCallback((): void => {
    setMenu(null);
    setContextJointId(null);
    setWindows((current) => current.filter((item) => !item.attached));
  }, []);

  const applySession = (view: SessionView): void => {
    setSession(view);
    setParams(paramsFromSession(view));
    if (view.firstLaunch) {
      runtimeRef.current?.requestFit();
    } else {
      runtimeRef.current?.applyCamera(view.camera);
    }
    runtimeRef.current?.setPaused(view.paused);
  };

  const openMenu = (id: string, x: number, y: number): void => {
    setMenu({ id, x, y, z: raiseLayer() });
  };

  const openNewSceneDialog = (): void => {
    setNewSceneDraft({ ...defaultNewScene });
    setNewSceneOpen(true);
    setNewSceneZ(raiseLayer());
    setMenu(null);
  };

  const confirmNewScene = (): void => {
    const width = newSceneDraft.width;
    const height = newSceneDraft.height;
    if (!(width > 0) || !(height > 0) || width > 10000 || height > 10000) {
      return;
    }
    setNewSceneOpen(false);
    void sessionRef.current?.newScene((view) => {
      applySession(view);
      runtimeRef.current?.requestFit();
    }, newSceneDraft);
  };

  const applySaveSession = (view: SessionView): void => {
    setSession(view);
  };

  useEffect(() => {
    const host = hostRef.current;
    if (!host) {
      return;
    }
    const runtime = new SandboxRuntime();
    const sessionController = new SessionController();
    runtimeRef.current = runtime;
    sessionRef.current = sessionController;
    sessionController.setCameraProvider(() => runtime.cameraState());
    window.physim.onQueryCamera(() => runtime.cameraState());

    void runtime
      .start(host, setHud, {
        onNewScene: () => {
          openNewSceneDialog();
        },
        onOpenScene: () => {
          void sessionController.openScene(applySession);
        },
        onSaveScene: () => {
          void sessionController.save(applySaveSession, false);
        },
        onSaveSceneAs: () => {
          void sessionController.save(applySaveSession, true);
        },
        onSceneReplace: () => {
          setMenu(null);
          setContextId(null);
          setContextJointId(null);
          setJointWindow(null);
          setWindows([]);
        },
        onContextMenu: (clientX, clientY, worldX, worldY) => {
          if (clientX < 0) {
            closeContext();
            return;
          }
          runtime.editor.pixelsPerMeter = runtime.camera.pixelsPerMeter;
          runtime.editor.ensureContextTarget(worldX, worldY);
          const bodies = runtime.editor.selectedBodies;
          const joints = runtime.editor.selectedJoints;
          const emitters = runtime.editor.selectedEmitters;
          if (bodies.length === 0 && joints.length === 0 && emitters.length === 0) {
            closeContext();
            return;
          }
          setContextId(bodies[0] ?? null);
          setContextJointId(joints[0] ?? null);
          setContextEpoch(runtime.scene.sceneEpoch);
          setWindows((current) => current.filter((item) => !item.attached));
          if (emitters.length > 0 && bodies.length === 0 && joints.length === 0) {
            openMenu('emitter-context', clientX, clientY);
            return;
          }
          openMenu(bodies.length > 0 && joints.length > 0 ? 'mixed-context' : joints.length > 0 ? 'joint-context' : 'context', clientX, clientY);
        },
      })
      .then(async () => {
        try {
          await sessionController.start(applySession);
        } catch {
          runtime.requestFit();
        }
        const stored = await window.physim.getUiSettings();
        const nextSnap = Boolean(stored.snapGrid);
        setSnapGrid(nextSnap);
        runtime.setSnapGrid(nextSnap);
        setSystemDialogs((current) => {
          const next = { ...current };
          for (const [id, value] of Object.entries(stored.dialogs)) {
            if (id === 'settings' || id === 'profiler' || id === 'scripts') {
              next[id] = { ...next[id], ...value };
            }
          }
          if (next.settings.x === 0) {
            next.settings.x = Math.max(12, window.innerWidth - 280);
          }
          if (next.profiler.x === 0) {
            next.profiler.x = Math.max(12, window.innerWidth - 280);
          }
          return next;
        });
      });

    return () => {
      sessionController.stop();
      runtime.stop();
      runtimeRef.current = null;
      sessionRef.current = null;
    };
  }, [closeContext]);

  useEffect(() => {
    const live = new Set(runtimeRef.current?.scene.staticBodies.map((body) => body.bodyId ?? body.id) ?? []);
    if (live.size === 0 && !hud.header) {
      return;
    }
    const epoch = runtimeRef.current?.scene.sceneEpoch ?? 0;
    setWindows((current) =>
      current.filter((item) => item.sceneEpoch === epoch && item.bodyIds.every((id) => live.has(id) || item.kind === 'info')),
    );
    if (contextId !== null && hud.header && !live.has(contextId) && hud.header.bodyCount === live.size) {
      closeContext();
    }
    if (contextJointId !== null && !runtimeRef.current?.scene.staticJoints.some((joint) => joint.id === contextJointId)) {
      closeContext();
    }
    if (jointWindow && (jointWindow.epoch !== epoch || jointWindow.ids.some((id) => !runtimeRef.current?.scene.staticJoints.some((joint) => joint.id === id)))) {
      setJointWindow(null);
    }
    if (emitterWindow && !runtimeRef.current?.scene.staticEmitters.some((emitter) => emitter.id === emitterWindow.id)) {
      setEmitterWindow(null);
    }
  }, [closeContext, contextId, contextJointId, hud, jointWindow]);

  const header: SnapshotHeader | null = hud.header;
  const speedPct = header ? header.achievedSpeed * 100 : 0;
  const sessionError = session?.error ?? '';
  const gridStep = visibleGridStep(hud.pixelsPerMeter);
  const scaleWidth = Math.max(24, Math.min(160, gridStep * hud.pixelsPerMeter));
  const poseIndex = runtimeRef.current?.scene.snapshot ? buildBodyPoseIndex(runtimeRef.current.scene.snapshot) : null;
  const poseOf = (id: number): DynamicBody | null => {
    if (!poseIndex) {
      return null;
    }
    if (id === 0) {
      return { id: 0, x: 0, y: 0, angle: 0, flags: 4, vx: 0, vy: 0, omega: 0 };
    }
    return poseIndex.get(id) ?? null;
  };
  const liveJoint = jointWindow ? runtimeRef.current?.scene.staticJoints.find((joint) => joint.id === jointWindow.ids[0]) : undefined;
  const liveJoints = jointWindow
    ? jointWindow.ids
        .map((id) => runtimeRef.current?.scene.staticJoints.find((joint) => joint.id === id))
        .filter((joint): joint is StaticJoint => Boolean(joint))
    : [];
  const jointCommonOnly = liveJoints.length > 1 && liveJoints.some((joint) => joint.kind !== liveJoints[0].kind);

  const chooseTool = (next: EditorTool): void => {
    setTool(next);
    runtimeRef.current?.setTool(next);
    closeContext();
  };

  const openSystemDialog = (id: 'settings' | 'profiler' | 'scripts'): void => {
    updateSystemDialogs((current) => {
      return {
        ...current,
        [id]: {
          ...current[id],
          open: true,
          collapsed: false,
          z: raiseLayer(),
          x: current[id].x || (id === 'scripts' ? 24 : Math.max(12, window.innerWidth - 280)),
        },
      };
    });
    setMenu(null);
  };

  const focusSystemDialog = (id: 'settings' | 'profiler' | 'scripts'): void => {
    setSystemDialogs((current) => {
      return { ...current, [id]: { ...current[id], z: raiseLayer() } };
    });
  };

  const nextZ = (): number => raiseLayer();

  const sameIds = (left: number[], right: number[]): boolean =>
    left.length === right.length && left.every((id, index) => id === right[index]);

  const openObjectWindow = (kind: ObjectDialogKind, bodyId: number, attached: boolean, x: number, y: number): string => {
    const editor = runtimeRef.current?.editor;
    const bodyIds = editor && editor.selectedBodies.length > 0 ? [...editor.selectedBodies] : [bodyId];
    const jointIds = editor ? [...editor.selectedJoints] : [];
    const sceneEpoch = runtimeRef.current?.scene.sceneEpoch ?? 0;
    const existing = windows.find(
      (item) =>
        item.kind === kind &&
        item.sceneEpoch === sceneEpoch &&
        sameIds(item.bodyIds, bodyIds) &&
        sameIds(item.jointIds, jointIds),
    );
    if (existing) {
      const z = nextZ();
      setWindows((current) => current.map((item) => (item.windowId === existing.windowId ? { ...item, z, collapsed: false } : item)));
      return existing.windowId;
    }
    const windowId = `win-${(windowSerial.current += 1)}`;
    setWindows((current) => {
      const kept = attached ? current.filter((item) => !item.attached) : current;
      const offset = (kept.length % 5) * 18;
      return [
        ...kept,
        {
          windowId,
          kind,
          bodyId,
          bodyIds,
          jointIds,
          sceneEpoch,
          attached,
          collapsed: false,
          x: x + (attached ? 0 : offset),
          y: y + (attached ? 0 : offset),
          z: nextZ(),
        },
      ];
    });
    return windowId;
  };

  const attachCategory = (kind: ObjectDialogKind, item: HTMLElement): void => {
    if (contextId === null || !menu) {
      return;
    }
    const existing = windows.find((itemWindow) => itemWindow.attached && itemWindow.kind === kind && itemWindow.bodyId === contextId);
    if (existing) {
      const z = raiseLayer();
      setWindows((current) => current.map((itemWindow) => (itemWindow.windowId === existing.windowId ? { ...itemWindow, z } : itemWindow)));
      return;
    }
    const pos = placeBesideMenu(menu.x, item.getBoundingClientRect().top, 278, 280);
    openObjectWindow(kind, contextId, true, pos.x, pos.y);
  };

  const closeAttachedDialogs = useCallback((): void => {
    setWindows((current) => current.filter((item) => !item.attached));
  }, []);

  const bodyOf = (id: number): StaticBody | undefined => runtimeRef.current?.staticBody(id);

  const applyAppearance = (
    bodyIds: number[],
    patch: { color?: { r: number; g: number; b: number }; showBorder?: boolean; text?: string },
  ): void => {
    const ids = bodyIds.filter((id) => id > 0);
    if (ids.length === 1) {
      void runtimeRef.current?.commands.setBodyAppearance(ids[0], patch);
      return;
    }
    void runtimeRef.current?.commands.editorOp({ kind: 'appearance', bodyIds: ids, appearance: patch });
  };

  const selectedBodies = runtimeRef.current?.editor.selectedBodies ?? [];
  const selectedJoints = runtimeRef.current?.editor.selectedJoints ?? [];
  const selectedBodyModels = selectedBodies
    .map((id) => runtimeRef.current?.staticBody(id))
    .filter((body): body is StaticBody => Boolean(body));
  const flipBlocked = selectedBodies.some((id) =>
    (runtimeRef.current?.scene.staticJoints ?? []).some((joint) => {
      const aSel = joint.bodyA !== 0 && selectedBodies.includes(joint.bodyA);
      const bSel = joint.bodyB !== 0 && selectedBodies.includes(joint.bodyB);
      return (joint.bodyA === id || joint.bodyB === id) && !((aSel || joint.bodyA === 0) && (bSel || joint.bodyB === 0));
    }),
  );
  const selectedFigures = (runtimeRef.current?.scene.staticBodies ?? []).filter((figure) =>
    selectedBodies.includes(figure.bodyId ?? figure.id),
  );
  const convertBlocked = selectedFigures.some((body) => body.shape === 2) || selectedBodies.some((id) =>
    selectedFigures.filter((figure) => (figure.bodyId ?? figure.id) === id).length !== 1 ||
    (runtimeRef.current?.scene.staticJoints ?? []).some((joint) => joint.bodyA === id || joint.bodyB === id),
  );
  const selectedFigureId = runtimeRef.current?.editor.selectedFigureId ?? null;
  const pulleyFigures = (bodyId: number): StaticBody[] =>
    selectedFigures.filter((figure) =>
      (figure.bodyId ?? figure.id) === bodyId && figure.shape === 0 && Math.hypot(figure.localX ?? 0, figure.localY ?? 0) <= 1e-3,
    );
  const beltPulleyReady = selectedBodies.length === 2 && selectedBodies.every((id) => {
    const pulleys = pulleyFigures(id);
    if (pulleys.length === 1) {
      return true;
    }
    const chosen = selectedFigureId ? pulleys.find((figure) => figure.id === selectedFigureId) : undefined;
    return Boolean(chosen);
  });
  const selectionContext: SelectionContext = {
    bodies: selectedFigures.length > 0 ? selectedFigures : selectedBodyModels,
    joints: selectedJoints
      .map((id) => runtimeRef.current?.scene.staticJoints.find((joint) => joint.id === id))
      .filter((joint): joint is StaticJoint => Boolean(joint)),
    bodyIds: selectedBodies,
    jointIds: selectedJoints,
    convertBlocked,
    flipBlocked,
    paused,
    compound: selectedBodies.length === 1 && selectedFigures.length > 1,
    selectedFigureId,
    beltReady: beltPulleyReady,
  };
  const couplingReady = canCreateCoupling(selectionContext);
  const beltReady = canCreateBelt(selectionContext);
  const createTransmission = async (kind: 'coupling' | 'belt'): Promise<void> => {
    if ((kind === 'coupling' && !couplingReady) || (kind === 'belt' && !beltReady)) {
      return;
    }
    const scene = runtimeRef.current?.scene;
    const poseA = scene ? findBody(scene, selectedBodies[0]) : null;
    const poseB = scene ? findBody(scene, selectedBodies[1]) : null;
    if (!poseA || !poseB) {
      return;
    }
    const pulleyId = (bodyId: number): number | undefined => {
      const pulleys = (scene?.staticBodies ?? []).filter((figure) =>
        (figure.bodyId ?? figure.id) === bodyId && figure.shape === 0 && Math.hypot(figure.localX ?? 0, figure.localY ?? 0) <= 1e-3,
      );
      if (pulleys.length === 1) {
        return pulleys[0]?.id;
      }
      return selectedFigureId ? pulleys.find((figure) => figure.id === selectedFigureId)?.id : undefined;
    };
    const created = await runEditor({
      kind: 'createJoints',
      joints: [
        {
          kind,
          bodyA: selectedBodies[0],
          bodyB: selectedBodies[1],
          ...(kind === 'belt' && pulleyId(selectedBodies[0]) ? { figureA: pulleyId(selectedBodies[0]) } : {}),
          ...(kind === 'belt' && pulleyId(selectedBodies[1]) ? { figureB: pulleyId(selectedBodies[1]) } : {}),
          anchorAx: poseA.pose.x,
          anchorAy: poseA.pose.y,
          anchorBx: poseB.pose.x,
          anchorBy: poseB.pose.y,
          collideConnected: true,
        },
      ],
    });
    if (created[0]) {
      runtimeRef.current?.editor.setSelection([], [created[0]]);
    }
  };

  const contextAlive = (): boolean => (runtimeRef.current?.scene.sceneEpoch ?? 0) === contextEpoch;

  const weldSelected = (): void => {
    const scene = runtimeRef.current?.scene;
    if (!scene || !contextAlive()) {
      return;
    }
    const joints = [];
    for (let i = 0; i < selectedBodies.length - 1; i += 1) {
      const a = selectedBodies[i];
      const b = selectedBodies[i + 1];
      const exists = scene.staticJoints.some(
        (joint) => joint.kind === 1 && ((joint.bodyA === a && joint.bodyB === b) || (joint.bodyA === b && joint.bodyB === a)),
      );
      if (exists) {
        continue;
      }
      const poseA = findBody(scene, a);
      const poseB = findBody(scene, b);
      if (!poseA || !poseB) {
        continue;
      }
      joints.push({
        kind: 'weld' as const,
        bodyA: a,
        bodyB: b,
        anchorAx: (poseA.pose.x + poseB.pose.x) * 0.5,
        anchorAy: (poseA.pose.y + poseB.pose.y) * 0.5,
        anchorBx: (poseA.pose.x + poseB.pose.x) * 0.5,
        anchorBy: (poseA.pose.y + poseB.pose.y) * 0.5,
      });
    }
    if (joints.length > 0) {
      void runEditor({ kind: 'createJoints', joints });
    }
  };

  const addCenterHinges = (): void => {
    const scene = runtimeRef.current?.scene;
    if (!scene || !contextAlive()) {
      return;
    }
    const joints = [];
    for (const id of selectedBodies) {
      const found = findBody(scene, id);
      if (!found) {
        continue;
      }
      const exists = scene.staticJoints.some((joint) => {
        if (joint.kind !== 0) {
          return false;
        }
        if (joint.bodyA === 0 && joint.bodyB === id) {
          return Math.hypot(joint.localAnchorB.x, joint.localAnchorB.y) < 0.05;
        }
        if (joint.bodyB === 0 && joint.bodyA === id) {
          return Math.hypot(joint.localAnchorA.x, joint.localAnchorA.y) < 0.05;
        }
        return false;
      });
      if (exists) {
        continue;
      }
      joints.push({
        kind: 'revolute' as const,
        bodyA: 0,
        bodyB: id,
        anchorAx: found.pose.x,
        anchorAy: found.pose.y,
        anchorBx: found.pose.x,
        anchorBy: found.pose.y,
      });
    }
    if (joints.length > 0) {
      void runEditor({ kind: 'createJoints', joints });
    }
  };

  const runContextAction = (key: string): void => {
    if (!menu || !contextAlive()) {
      return;
    }
    if (key === 'delete') {
      void runtimeRef.current?.editor.deleteSelected();
      return;
    }
    if (key === 'make-emitter') {
      const bodyId = selectedBodies[0];
      if (bodyId) {
        runtimeRef.current!.editor.pendingEmitterTemplateBody = bodyId;
        runtimeRef.current?.editor.setTool('generator');
        setTool('generator');
      }
      return;
    }
    if (key === 'clone') {
      void runEditor({ kind: 'clone', bodyIds: selectedBodies, dx: 0.35, dy: 0.35 }).then((created) => {
        runtimeRef.current?.editor.setSelection(created, []);
      });
      return;
    }
    if (key === 'merge') {
      void runtimeRef.current?.commands.editorOp({
        kind: 'merge',
        bodyIds: selectedBodies,
        primaryId: selectedBodies[0],
      }).then((result) => {
        if (result.error) {
          runtimeRef.current?.editor.setNotice(result.error);
        }
        if (result.ok && result.createdIds[0]) {
          runtimeRef.current?.editor.setSelection(result.createdIds, []);
        }
      });
      return;
    }
    if (key === 'split') {
      void runtimeRef.current?.commands.editorOp({ kind: 'split', bodyIds: selectedBodies }).then((result) => {
        if (result.error) {
          runtimeRef.current?.editor.setNotice(result.error);
        }
        if (result.ok) {
          runtimeRef.current?.editor.setSelection(result.createdIds, []);
        }
      });
      return;
    }
    if (key === 'select-all') {
      runtimeRef.current?.editor.selectAll();
      return;
    }
    if (key === 'select-none') {
      runtimeRef.current?.editor.clearSelection();
      return;
    }
    if (key === 'select-invert') {
      runtimeRef.current?.editor.invertSelection();
      return;
    }
    if (key === 'velocity') {
      openObjectWindow('velocity', selectedBodies[0] ?? 0, false, menu.x + 12, menu.y + 12);
      return;
    }
    if (key === 'info') {
      openObjectWindow('info', selectedBodies[0] ?? 0, false, menu.x + 12, menu.y + 12);
      return;
    }
    if (key === 'scripts') {
      openObjectWindow('scripts', selectedBodies[0] ?? 0, false, menu.x + 12, menu.y + 12);
      return;
    }
    if (key === 'coupling') {
      void createTransmission('coupling');
      return;
    }
    if (key === 'belt') {
      void createTransmission('belt');
      return;
    }
    if (key === 'joint-props' || key === 'joint-appearance') {
      openJointProps(selectedJoints, Math.max(12, menu.x + 12), Math.max(12, menu.y + 12));
      return;
    }
    if (key === 'pin' || key === 'unpin') {
      void runEditor({ kind: 'bodyKind', bodyIds: selectedBodies, bodyKind: key === 'unpin' ? 0 : 1 });
      return;
    }
    if (key === 'weld-group') {
      weldSelected();
      return;
    }
    if (key === 'center-hinge') {
      addCenterHinges();
      return;
    }
    if (key === 'to-circle') {
      void runEditor({ kind: 'convert', bodyIds: selectedBodies, shape: 0 });
      return;
    }
    if (key === 'to-box') {
      void runEditor({ kind: 'convert', bodyIds: selectedBodies, shape: 1 });
      return;
    }
    if (key === 'flip-h') {
      void runEditor({ kind: 'flip', bodyIds: selectedBodies, horizontal: true });
      return;
    }
    if (key === 'flip-v') {
      void runEditor({ kind: 'flip', bodyIds: selectedBodies, horizontal: false });
    }
  };

  const runEditor = async (op: Parameters<NonNullable<typeof runtimeRef.current>['commands']['editorOp']>[0]): Promise<number[]> => {
    const result = await runtimeRef.current?.commands.editorOp(op);
    runtimeRef.current?.editor.syncMissingSelection();
    if (result && !result.ok) {
      runtimeRef.current?.editor.setNotice(result.error || 'Операция отклонена: геометрия меньше допустимого минимума.');
    }
    return result?.createdIds ?? [];
  };

  const openJointProps = (ids: number[], x: number, y: number): void => {
    const first = runtimeRef.current?.scene.staticJoints.find((joint) => joint.id === ids[0]);
    const epoch = runtimeRef.current?.scene.sceneEpoch ?? 0;
    if (jointWindow && jointWindow.epoch === epoch && sameIds(jointWindow.ids, ids)) {
      setJointWindow((current) => (current ? { ...current, z: raiseLayer(), collapsed: false } : current));
      return;
    }
    setJointWindow({
      ids,
      epoch,
      x,
      y,
      z: raiseLayer(),
      collapsed: false,
    });
    if (first && first.kind === 2 && ids.length === 1) {
      void window.physim.getJointProperties(first.id).then((value) => {
        const props = value as { currentLength?: number; stiffnessNm?: number } | null;
        setJointWindow((current) =>
          current
            ? {
                ...current,
                currentLength: props?.currentLength,
                stiffnessNm: props && props.stiffnessNm && props.stiffnessNm > 0 ? props.stiffnessNm : null,
              }
            : current,
        );
      });
    }
    if (first && (first.kind === 5 || first.kind === 6) && ids.length === 1) {
      void window.physim.getJointProperties(first.id).then((value) => {
        const props = value as {
          radiusA?: number;
          radiusB?: number;
          ratio?: number;
          omegaA?: number;
          omegaB?: number;
          slip?: number;
          speedError?: number;
          phaseErrorDeg?: number;
        } | null;
        setJointWindow((current) =>
          current
            ? {
                ...current,
                beltInfo: props
                  ? {
                      radiusA: props.radiusA ?? 0,
                      radiusB: props.radiusB ?? 0,
                      ratio: props.ratio ?? 0,
                      omegaA: props.omegaA ?? 0,
                      omegaB: props.omegaB ?? 0,
                      slip: props.slip ?? 0,
                      speedError: props.speedError ?? 0,
                      phaseErrorDeg: props.phaseErrorDeg ?? 0,
                    }
                  : null,
              }
            : current,
        );
      });
    }
  };

  return (
    <div className="shell">
      <main className="viewport" ref={hostRef} />

      <div id="top" className="float-panel float-bar">
        <span className="brand">PHYSIM</span>
        <div className="sep" />
        <button
          type="button"
          onClick={(event) => {
            const rect = event.currentTarget.getBoundingClientRect();
            openMenu('file', rect.left, rect.bottom + 5);
          }}
        >
          Файл
        </button>
        <button
          type="button"
          onClick={(event) => {
            const rect = event.currentTarget.getBoundingClientRect();
            openMenu('edit', rect.left, rect.bottom + 5);
          }}
        >
          Правка
        </button>
        <button
          type="button"
          onClick={(event) => {
            const rect = event.currentTarget.getBoundingClientRect();
            openMenu('view', rect.left, rect.bottom + 5);
          }}
        >
          Вид
        </button>
        <div className="sep" />
        <IconButton title="Настройки симуляции" onClick={() => openSystemDialog('settings')}>
          {Icons.settings}
        </IconButton>
        <IconButton title="Профайлер" onClick={() => openSystemDialog('profiler')}>
          {Icons.info}
        </IconButton>
        <IconButton title="Скрипты" onClick={() => openSystemDialog('scripts')}>
          {Icons.file}
        </IconButton>
      </div>

      <div id="files" className="float-panel">
        <IconButton title="Новая сцена · Ctrl+N" onClick={() => openNewSceneDialog()}>
          {Icons.file}
        </IconButton>
        <IconButton title="Открыть · Ctrl+O" onClick={() => sessionRef.current && void sessionRef.current.openScene(applySession)}>
          {Icons.folder}
        </IconButton>
        <IconButton title="Сохранить · Ctrl+S" onClick={() => sessionRef.current && void sessionRef.current.save(applySaveSession, false)}>
          {Icons.save}
        </IconButton>
      </div>

      <div id="tools" className="float-panel">
        <IconButton title="Перетаскивание" active={tool === 'drag'} onClick={() => chooseTool('drag')}>
          {Icons.drag}
        </IconButton>
        <IconButton title="Перемещение" active={tool === 'move'} onClick={() => chooseTool('move')}>
          {Icons.move}
        </IconButton>
        <IconButton title="Вращение" active={tool === 'rotate'} onClick={() => chooseTool('rotate')}>
          {Icons.rotate}
        </IconButton>
        <div className="rule" />
        <IconButton title="Прямоугольник" active={tool === 'box'} onClick={() => chooseTool('box')}>
          {Icons.box}
        </IconButton>
        <IconButton title="Круг" active={tool === 'circle'} onClick={() => chooseTool('circle')}>
          {Icons.circle}
        </IconButton>
        <IconButton title="Полигон" active={tool === 'polygon'} onClick={() => chooseTool('polygon')}>
          {Icons.polygon}
        </IconButton>
        <IconButton title="Генератор" active={tool === 'generator'} onClick={() => chooseTool('generator')}>
          {Icons.generator}
        </IconButton>
        <div className="rule" />
        <IconButton title="Шарнир" active={tool === 'hinge'} onClick={() => chooseTool('hinge')}>
          {Icons.hinge}
        </IconButton>
        <IconButton title="Склейка" active={tool === 'weld'} onClick={() => chooseTool('weld')}>
          {Icons.weld}
        </IconButton>
        <IconButton title="Пружина" active={tool === 'spring'} onClick={() => chooseTool('spring')}>
          {Icons.spring}
        </IconButton>
        <IconButton title="Направляющая" active={tool === 'guide'} onClick={() => chooseTool('guide')}>
          {Icons.guide}
        </IconButton>
        <IconButton title="Подвеска" active={tool === 'suspension'} onClick={() => chooseTool('suspension')}>
          {Icons.suspension}
        </IconButton>
        <IconButton title="Муфта" disabled={!couplingReady} onClick={() => void createTransmission('coupling')}>
          {Icons.coupling}
        </IconButton>
        <IconButton title="Ременная передача" disabled={!beltReady} onClick={() => void createTransmission('belt')}>
          {Icons.belt}
        </IconButton>
        <div className="rule" />
        <IconButton
          title="Удалить"
          active={tool === 'delete'}
          onClick={() => {
            chooseTool('delete');
            void runtimeRef.current?.editor.deleteSelected();
          }}
        >
          {Icons.trash}
        </IconButton>
        <IconButton title="Вписать сцену" onClick={() => runtimeRef.current?.fitScene()}>
          {Icons.fit}
        </IconButton>
        <button
          className="kind-toggle"
          type="button"
          title="Тип создаваемого тела"
          onClick={() => {
            const next = createKind === 0 ? 1 : 0;
            setCreateKind(next);
            runtimeRef.current?.setCreateKind(next);
          }}
        >
          {createKind === 1 ? 'Static' : 'Dynamic'}
        </button>
      </div>

      <div id="transport" className="float-panel float-bar">
        <IconButton title="Вписать сцену" onClick={() => runtimeRef.current?.fitScene()}>
          {Icons.fit}
        </IconButton>
        <div className="sep" />
        <IconButton
          title="Привязка к сетке"
          active={snapGrid}
          onClick={() => {
            const next = !snapGrid;
            setSnapGrid(next);
            runtimeRef.current?.setSnapGrid(next);
            void window.physim.getUiSettings().then((stored) =>
              window.physim.setUiSettings({ dialogs: stored.dialogs, snapGrid: next }),
            );
          }}
        >
          {Icons.snap}
        </IconButton>
        <IconButton
          className="play"
          title="Пуск / пауза · Space"
          onClick={() => {
            runtimeRef.current?.setPaused(!paused);
          }}
        >
          {paused ? Icons.play : Icons.pause}
        </IconButton>
        <IconButton title="Один шаг" onClick={() => void runtimeRef.current?.commands.stepOnce()}>
          {Icons.step}
        </IconButton>
      </div>

      <div id="status">
        <span>{Math.round((hud.pixelsPerMeter / 42) * 100)}% · {formatLength(gridStep)}</span>
        <div id="scale" style={{ width: scaleWidth }} />
      </div>
      <div className="toolhint">{hud.notice || TOOL_HINTS[tool]}</div>

      {menu?.id === 'file' ? (
        <Menu x={menu.x} y={menu.y} zIndex={menu.z} onClose={() => setMenu(null)}>
          <MenuItem onSelect={() => openNewSceneDialog()} shortcut="Ctrl+N">
            Новая сцена
          </MenuItem>
          <MenuItem onSelect={() => void sessionRef.current?.openScene(applySession)} shortcut="Ctrl+O">
            Открыть
          </MenuItem>
          <MenuItem onSelect={() => void sessionRef.current?.save(applySaveSession, false)} shortcut="Ctrl+S">
            Сохранить
          </MenuItem>
          <MenuItem onSelect={() => void sessionRef.current?.save(applySaveSession, true)}>Сохранить как…</MenuItem>
          <MenuSeparator />
          <MenuItem
            onSelect={() =>
              void sessionRef.current?.openDemo((view) => {
                applySession(view);
                runtimeRef.current?.requestFit();
              })
            }
          >
            Демонстрационная сцена
          </MenuItem>
          <MenuItem onSelect={() => void runtimeRef.current?.commands.resetScene()} shortcut="R">
            Сбросить сцену
          </MenuItem>
        </Menu>
      ) : null}

      {menu?.id === 'edit' ? (
        <Menu x={menu.x} y={menu.y} zIndex={menu.z} onClose={() => setMenu(null)}>
          <MenuItem
            onSelect={() => {
              void runtimeRef.current?.editor.deleteSelected();
            }}
            shortcut="Del"
          >
            Удалить
          </MenuItem>
        </Menu>
      ) : null}

      {menu?.id === 'view' ? (
        <Menu x={menu.x} y={menu.y} zIndex={menu.z} onClose={() => setMenu(null)}>
          <MenuItem onSelect={() => runtimeRef.current?.fitScene()}>Вписать сцену</MenuItem>
          <MenuItem onSelect={() => openSystemDialog('settings')}>Симуляция</MenuItem>
          <MenuItem onSelect={() => openSystemDialog('profiler')}>Профайлер</MenuItem>
          <MenuItem onSelect={() => openSystemDialog('scripts')}>Скрипты</MenuItem>
          <MenuItem
            onSelect={() => {
              const next = !showJoints;
              setShowJoints(next);
              if (runtimeRef.current) {
                runtimeRef.current.editor.setShowJoints(next);
              }
            }}
          >
            {showJoints ? 'Скрыть соединения' : 'Показать соединения'}
          </MenuItem>
        </Menu>
      ) : null}

      {menu && menu.id === 'emitter-context' && (runtimeRef.current?.editor.selectedEmitters.length ?? 0) > 0 ? (
        <Menu x={menu.x} y={menu.y} zIndex={menu.z} onClose={closeContext}>
          <MenuItem disabled>Генератор</MenuItem>
          <MenuItem
            onSelect={() => {
              const id = runtimeRef.current?.editor.selectedEmitters[0];
              if (id) {
                setEmitterWindow({ id, x: Math.max(12, menu.x + 12), y: Math.max(12, menu.y + 12), z: raiseLayer(), collapsed: false });
              }
            }}
          >
            Генератор
          </MenuItem>
          <MenuItem
            onSelect={() => {
              void runtimeRef.current?.editor.deleteSelected();
            }}
          >
            Удалить
          </MenuItem>
        </Menu>
      ) : null}

      {menu && (menu.id === 'context' || menu.id === 'joint-context' || menu.id === 'mixed-context') && (selectedBodies.length > 0 || selectedJoints.length > 0) ? (
        <Menu
          x={menu.x}
          y={menu.y}
          zIndex={menu.z}
          onClose={closeContext}
          hoverCluster={selectedBodies.length > 0 && selectedJoints.length === 0}
          onHoverIdle={closeAttachedDialogs}
          onHoverPlain={closeAttachedDialogs}
          onHoverAttach={(attachId, item) => {
            if (attachId === 'appearance' || attachId === 'text' || attachId === 'material' || attachId === 'circle' || attachId === 'layers' || attachId === 'sensor' || attachId === 'lifetime' || attachId === 'scripts') {
              attachCategory(attachId, item);
            }
          }}
        >
          <MenuItem disabled>{selectionTitle(selectionContext)}</MenuItem>
          {availableActions(selectionContext, 'main').map((action) => (
            <MenuItem
              key={action.key}
              shortcut={action.shortcut}
              attachId={action.attachId}
              onSelect={action.attachId ? undefined : () => runContextAction(action.key)}
            >
              {action.label}
            </MenuItem>
          ))}
          {selectionContext.compound ? (
            <>
              <MenuSeparator />
              <Submenu label="Фигуры">
                <MenuItem onSelect={() => runtimeRef.current?.editor.selectFigure(null)}>Всё тело</MenuItem>
                {selectedFigures.map((figure, index) => (
                  <MenuItem key={figure.id} onSelect={() => runtimeRef.current?.editor.selectFigure(figure.id)}>
                    {`Фигура ${index + 1}`}
                  </MenuItem>
                ))}
              </Submenu>
            </>
          ) : null}
          <MenuSeparator />
          <Submenu label="Выделение">
            {availableActions(selectionContext, 'selection').map((action) => (
              <MenuItem key={action.key} onSelect={() => runContextAction(action.key)}>
                {action.label}
              </MenuItem>
            ))}
          </Submenu>
          {availableActions(selectionContext, 'geometry').length > 0 ? (
            <>
              <MenuSeparator />
              <Submenu icon="◇" label="Геометрия">
                {availableActions(selectionContext, 'geometry').map((action) => (
                  <MenuItem key={action.key} onSelect={() => runContextAction(action.key)}>
                    {action.label}
                  </MenuItem>
                ))}
              </Submenu>
            </>
          ) : null}
        </Menu>
      ) : null}

      <FloatingDialog
        windowId="new-scene"
        title="Новая сцена"
        open={newSceneOpen}
        collapsed={false}
        x={Math.max(12, Math.round(window.innerWidth * 0.5 - 140))}
        y={96}
        zIndex={newSceneZ}
        onClose={() => setNewSceneOpen(false)}
        onToggleCollapse={() => undefined}
        onFocus={() => undefined}
        onMove={() => undefined}
      >
        <div className="field">
          <label>Ширина мира</label>
          <NumericInput
            value={newSceneDraft.width}
            min={0.1}
            max={10000}
            step={1}
            length
            onChange={(width) => setNewSceneDraft((current) => ({ ...current, width }))}
          />
          <span className="unit">{newSceneDraft.width < 1 ? 'см' : 'м'}</span>
        </div>
        <div className="field">
          <label>Высота мира</label>
          <NumericInput
            value={newSceneDraft.height}
            min={0.1}
            max={10000}
            step={1}
            length
            onChange={(height) => setNewSceneDraft((current) => ({ ...current, height }))}
          />
          <span className="unit">{newSceneDraft.height < 1 ? 'см' : 'м'}</span>
        </div>
        <Checkbox checked={newSceneDraft.bottom} onChange={(bottom) => setNewSceneDraft((current) => ({ ...current, bottom }))}>
          Нижняя физическая граница
        </Checkbox>
        <Checkbox checked={newSceneDraft.top} onChange={(top) => setNewSceneDraft((current) => ({ ...current, top }))}>
          Верхняя физическая граница
        </Checkbox>
        <Checkbox checked={newSceneDraft.left} onChange={(left) => setNewSceneDraft((current) => ({ ...current, left }))}>
          Левая физическая граница
        </Checkbox>
        <Checkbox checked={newSceneDraft.right} onChange={(right) => setNewSceneDraft((current) => ({ ...current, right }))}>
          Правая физическая граница
        </Checkbox>
        <div className="dialog-actions">
          <button type="button" data-new-scene-confirm="" onClick={() => confirmNewScene()}>
            Создать
          </button>
          <button type="button" data-new-scene-cancel="" onClick={() => setNewSceneOpen(false)}>
            Отмена
          </button>
        </div>
      </FloatingDialog>

      <FloatingDialog
        windowId="settings"
        title="Симуляция"
        open={systemDialogs.settings.open}
        collapsed={systemDialogs.settings.collapsed}
        x={systemDialogs.settings.x}
        y={systemDialogs.settings.y}
        zIndex={systemDialogs.settings.z}
        onClose={() => updateSystemDialogs((current) => ({ ...current, settings: { ...current.settings, open: false } }))}
        onToggleCollapse={() =>
          updateSystemDialogs((current) => ({
            ...current,
            settings: { ...current.settings, collapsed: !current.settings.collapsed },
          }))
        }
        onFocus={() => focusSystemDialog('settings')}
        onMove={(x, y) => updateSystemDialogs((current) => ({ ...current, settings: { ...current.settings, x, y } }))}
      >
        <div className="field">
          <label>Частота</label>
          <NumericInput
            value={params.physicsHz}
            min={30}
            max={1000}
            step={10}
            integer
            onChange={(physicsHz) => setParams({ ...params, physicsHz })}
          />
          <span className="unit">Гц</span>
        </div>
        <div className="field">
          <label>Скорость</label>
          <NumericInput
            value={params.timeScale}
            min={0}
            max={4}
            step={0.1}
            onChange={(timeScale) => setParams({ ...params, timeScale })}
          />
          <span className="unit">×</span>
        </div>
        <div className="field">
          <label>Подшаги</label>
          <NumericInput value={params.substeps} min={1} max={16} step={1} integer onChange={(substeps) => setParams({ ...params, substeps })} />
        </div>
        <div className="field">
          <label>Гравитация</label>
          <NumericInput
            value={params.gravity}
            min={0}
            max={40}
            step={0.1}
            onChange={(gravity) => setParams({ ...params, gravity })}
          />
        </div>
        <div className="field">
          <label>Потоки</label>
          <select
            value={params.workerAuto ? 'auto' : String(params.workerCount)}
            onChange={(event) => {
              const value = event.target.value;
              if (value === 'auto') {
                setParams({ ...params, workerAuto: true });
              } else {
                setParams({ ...params, workerAuto: false, workerCount: Number(value) });
              }
            }}
          >
            <option value="1">1</option>
            <option value="2">2</option>
            <option value="4">4</option>
            <option value="8">8</option>
            <option value="auto">Auto</option>
          </select>
        </div>
        <Checkbox checked={params.ccd} onChange={(ccd) => setParams({ ...params, ccd })}>
          CCD
        </Checkbox>
        <div className="field">
          <label>Автосохранение</label>
          <NumericInput
            value={session?.autosaveIntervalSec ?? 30}
            min={5}
            max={600}
            step={5}
            integer
            onChange={(value) => {
              if (sessionRef.current) {
                void sessionRef.current.setAutosaveInterval(value, setSession);
              }
            }}
          />
          <span className="unit">с</span>
        </div>
        <button type="button" onClick={() => void runtimeRef.current?.commands.applyParams(params)}>
          Применить
        </button>
        {sessionError ? <p className="error">{sessionError}</p> : null}
        {hud.error ? <p className="error">{hud.error}</p> : null}
        <ScriptAssign
          ownerKind="scene"
          ownerIds={[0]}
          onOpenEditor={(scriptId) => {
            setOpenScriptId(scriptId);
            openSystemDialog('scripts');
          }}
        />
      </FloatingDialog>

      <FloatingDialog
        windowId="profiler"
        title="Профайлер"
        open={systemDialogs.profiler.open}
        collapsed={systemDialogs.profiler.collapsed}
        x={systemDialogs.profiler.x}
        y={systemDialogs.profiler.y}
        zIndex={systemDialogs.profiler.z}
        onClose={() => updateSystemDialogs((current) => ({ ...current, profiler: { ...current.profiler, open: false } }))}
        onToggleCollapse={() =>
          updateSystemDialogs((current) => ({
            ...current,
            profiler: { ...current.profiler, collapsed: !current.profiler.collapsed },
          }))
        }
        onFocus={() => focusSystemDialog('profiler')}
        onMove={(x, y) => updateSystemDialogs((current) => ({ ...current, profiler: { ...current.profiler, x, y } }))}
      >
        <dl className="stats">
          <div>
            <dt>FPS</dt>
            <dd>{formatUiNumber(hud.fps, true)}</dd>
          </div>
          <div>
            <dt>Кадр</dt>
            <dd>{formatUiNumber(hud.frameMs)} мс</dd>
          </div>
          <div>
            <dt>Шаг физики</dt>
            <dd>{header ? `${formatUiNumber(header.stepMs)} мс` : '—'}</dd>
          </div>
          <div>
            <dt>Скорость</dt>
            <dd>{header ? `${formatUiNumber(speedPct, true)}%` : '—'}</dd>
          </div>
          <div>
            <dt>Частота</dt>
            <dd>{header ? `${formatUiNumber(header.achievedHz, true)} Гц` : '—'}</dd>
          </div>
          <div>
            <dt>Контакты</dt>
            <dd>{header ? header.contactCount : '—'}</dd>
          </div>
          <div>
            <dt>Тела</dt>
            <dd>{header ? header.bodyCount : '—'}</dd>
          </div>
          <div>
            <dt>Состояние</dt>
            <dd>{header?.paused ? 'пауза' : 'работа'}</dd>
          </div>
        </dl>
      </FloatingDialog>

      <FloatingDialog
        windowId="scripts"
        title="Скрипты"
        open={systemDialogs.scripts.open}
        collapsed={systemDialogs.scripts.collapsed}
        x={systemDialogs.scripts.x}
        y={systemDialogs.scripts.y}
        zIndex={systemDialogs.scripts.z}
        width={systemDialogs.scripts.width ?? 900}
        height={systemDialogs.scripts.height ?? 500}
        minWidth={640}
        minHeight={360}
        resizable
        maximizable
        maximized={Boolean(systemDialogs.scripts.maximized)}
        titleIcon={<span className="scripts-codeicon">{'</>'}</span>}
        titleSlotRef={setScriptsTitleHost}
        onClose={() => {
          if (scriptsPanelRef.current?.hasDrafts() && !window.confirm('Есть неприменённые черновики скриптов. Закрыть окно?')) {
            return;
          }
          updateSystemDialogs((current) => ({ ...current, scripts: { ...current.scripts, open: false } }));
        }}
        onToggleCollapse={() =>
          updateSystemDialogs((current) => ({
            ...current,
            scripts: { ...current.scripts, collapsed: !current.scripts.collapsed },
          }))
        }
        onToggleMaximize={() =>
          updateSystemDialogs((current) => {
            const scripts = current.scripts;
            if (scripts.maximized) {
              const restore = scripts.restore ?? { x: 24, y: 72, width: 900, height: 500 };
              return {
                ...current,
                scripts: { ...scripts, maximized: false, x: restore.x, y: restore.y, width: restore.width, height: restore.height },
              };
            }
            return {
              ...current,
              scripts: {
                ...scripts,
                maximized: true,
                restore: {
                  x: scripts.x,
                  y: scripts.y,
                  width: scripts.width ?? 900,
                  height: scripts.height ?? 500,
                },
              },
            };
          })
        }
        onFocus={() => focusSystemDialog('scripts')}
        onMove={(x, y) => updateSystemDialogs((current) => ({ ...current, scripts: { ...current.scripts, x, y } }))}
        onResize={(width, height) => updateSystemDialogs((current) => ({ ...current, scripts: { ...current.scripts, width, height } }))}
      >
        <ScriptsPanel
          ref={scriptsPanelRef}
          titleHost={scriptsTitleHost}
          openScriptId={openScriptId}
          onOpenScript={(scriptId) => {
            setOpenScriptId(scriptId);
          }}
        />
      </FloatingDialog>

      {jointWindow && liveJoint ? (
        <FloatingDialog
          windowId="joint-props"
          title={liveJoints.length > 1 ? 'Соединения' : jointDialogTitle(liveJoint)}
          open
          collapsed={jointWindow.collapsed}
          x={jointWindow.x}
          y={jointWindow.y}
          zIndex={jointWindow.z}
          onClose={() => setJointWindow(null)}
          onToggleCollapse={() => setJointWindow((current) => (current ? { ...current, collapsed: !current.collapsed } : current))}
          onFocus={() => setJointWindow((current) => (current ? { ...current, z: raiseLayer() } : current))}
          onMove={(x, y) => setJointWindow((current) => (current ? { ...current, x, y } : current))}
          onShowTarget={() => {
            if (!jointWindow) {
              return;
            }
            runtimeRef.current?.focusTargets([], jointWindow.ids, jointWindow.epoch);
            setJointWindow((current) => (current ? { ...current, z: raiseLayer() } : current));
          }}
        >
          <JointDialogBody
            joint={liveJoint}
            currentLength={jointWindow.currentLength}
            stiffnessNm={jointWindow.stiffnessNm}
            beltInfo={jointWindow.beltInfo}
            actualRpm={(() => {
              if (!liveJoint || (liveJoint.kind !== 0 && liveJoint.kind !== 4) || liveJoints.length !== 1) {
                return null;
              }
              const poseA = poseOf(liveJoint.bodyA);
              const poseB = poseOf(liveJoint.bodyB);
              if (!poseA || !poseB) {
                return null;
              }
              return radToRpm(poseB.omega - poseA.omega);
            })()}
            targetRpm={
              liveJoint && (liveJoint.kind === 0 || liveJoint.kind === 4) && liveJoints.length === 1
                ? liveJoint.brake
                  ? 0
                  : radToRpm(liveJoint.motorSpeed)
                : null
            }
            commonOnly={jointCommonOnly}
            groupCount={liveJoints.length}
            onPatch={(patch: JointPatch) => {
              if (liveJoints.length === 1) {
                void runtimeRef.current?.commands.setJointProperties(liveJoint.id, patch);
              } else {
                const ids = jointCommonOnly
                  ? liveJoints.map((joint) => joint.id)
                  : liveJoints.filter((joint) => joint.kind === liveJoint.kind).map((joint) => joint.id);
                void runtimeRef.current?.commands.editorOp({ kind: 'joints', jointPatchIds: ids, jointPatch: patch });
              }
              if (liveJoint.kind === 2 && liveJoints.length === 1) {
                void window.physim.getJointProperties(liveJoint.id).then((value) => {
                  const props = value as { currentLength?: number; stiffnessNm?: number } | null;
                  setJointWindow((current) =>
                    current
                      ? {
                          ...current,
                          currentLength: props?.currentLength,
                          stiffnessNm: props && props.stiffnessNm && props.stiffnessNm > 0 ? props.stiffnessNm : null,
                        }
                      : current,
                  );
                });
              }
              if (liveJoint.kind === 6 && liveJoints.length === 1) {
                void window.physim.getJointProperties(liveJoint.id).then((value) => {
                  const props = value as {
                    radiusA?: number;
                    radiusB?: number;
                    ratio?: number;
                    omegaA?: number;
                    omegaB?: number;
                    slip?: number;
                  } | null;
                  setJointWindow((current) =>
                    current
                      ? {
                          ...current,
                          beltInfo:
                            props && props.radiusA !== undefined && props.radiusB !== undefined
                              ? {
                                  radiusA: props.radiusA,
                                  radiusB: props.radiusB,
                                  ratio: props.ratio ?? 0,
                                  omegaA: props.omegaA ?? 0,
                                  omegaB: props.omegaB ?? 0,
                                  slip: props.slip ?? 0,
                                }
                              : null,
                        }
                      : current,
                  );
                });
              }
            }}
          />
          {liveJoints.every((joint) => joint.kind === liveJoint.kind) ? (
            <ScriptAssign
              ownerKind={jointKindName(liveJoint.kind)}
              ownerIds={liveJoints.map((joint) => joint.id)}
              onOpenEditor={(scriptId) => {
                setOpenScriptId(scriptId);
                openSystemDialog('scripts');
              }}
            />
          ) : (
            <p className="hint">Скрипт можно назначить только соединениям одного типа.</p>
          )}
        </FloatingDialog>
      ) : null}

      {windows.map((item) => {
        const selectedFigureId = runtimeRef.current?.editor.selectedFigureId ?? null;
        const selectedFigure = selectedFigureId ? runtimeRef.current?.staticFigure(selectedFigureId) : undefined;
        const bodies = selectedFigure
          ? [selectedFigure]
          : item.bodyIds.flatMap((id) => (runtimeRef.current?.scene.staticBodies ?? []).filter((figure) => (figure.bodyId ?? figure.id) === id));
        const body = selectedFigure ?? bodies[0] ?? bodyOf(item.bodyId);
        if (item.kind !== 'info' && item.kind !== 'lifetime' && item.kind !== 'scripts' && !body) {
          return null;
        }
        if (item.kind === 'text' && (!body || bodies.some((entry) => entry.shape !== 1))) {
          return null;
        }
        if (item.kind === 'circle' && (!body || bodies.some((entry) => entry.shape !== 0))) {
          return null;
        }
        return (
          <FloatingDialog
            key={item.windowId}
            windowId={item.windowId}
            bodyId={item.bodyId}
            title={objectDialogTitle(item.kind)}
            open
            attached={item.attached}
            collapsed={item.collapsed}
            x={item.x}
            y={item.y}
            zIndex={item.z}
            onClose={() => setWindows((current) => current.filter((entry) => entry.windowId !== item.windowId))}
            onToggleCollapse={() =>
              setWindows((current) =>
                current.map((entry) => (entry.windowId === item.windowId ? { ...entry, collapsed: !entry.collapsed } : entry)),
              )
            }
            onFocus={() =>
              setWindows((current) => {
                const z = nextZ();
                return current.map((entry) => (entry.windowId === item.windowId ? { ...entry, z } : entry));
              })
            }
            onMove={(x, y) =>
              setWindows((current) => current.map((entry) => (entry.windowId === item.windowId ? { ...entry, x, y } : entry)))
            }
            onShowTarget={() => {
              runtimeRef.current?.focusTargets(item.bodyIds, item.jointIds, item.sceneEpoch);
              setWindows((current) =>
                current.map((entry) => (entry.windowId === item.windowId ? { ...entry, z: nextZ() } : entry)),
              );
            }}
            onTitleDragStart={() => {
              if (!item.attached) {
                return;
              }
              setWindows((current) =>
                current.map((entry) => (entry.windowId === item.windowId ? { ...entry, attached: false } : entry)),
              );
              setMenu(null);
            }}
          >
            {item.kind === 'appearance' && body ? (
              <AppearanceDialogBody
                body={body}
                mixedColor={bodies.some((entry) => entry.color !== body.color)}
                mixedBorder={bodies.some((entry) => entry.showBorder !== body.showBorder)}
                onColor={(color) => selectedFigure
                  ? void runtimeRef.current?.commands.editorOp({ kind: 'appearance', figureIds: [selectedFigure.id], appearance: { color } })
                  : applyAppearance(item.bodyIds, { color })}
                onBorder={(showBorder) => selectedFigure
                  ? void runtimeRef.current?.commands.editorOp({ kind: 'appearance', figureIds: [selectedFigure.id], appearance: { showBorder } })
                  : applyAppearance(item.bodyIds, { showBorder })}
              />
            ) : null}
            {item.kind === 'text' && body ? (
              <TextDialogBody
                body={body}
                onChange={(text) => selectedFigure
                  ? void runtimeRef.current?.commands.editorOp({ kind: 'appearance', figureIds: [selectedFigure.id], appearance: { text } })
                  : void runtimeRef.current?.commands.editorOp({
                      kind: 'appearance',
                      figureIds: bodies.filter((entry) => entry.shape === 1).map((entry) => entry.id),
                      appearance: { text },
                    })}
              />
            ) : null}
            {item.kind === 'circle' && body ? (
              <CircleDialogBody
                body={body}
                group={bodies.length > 1}
                mixedRadius={bodies.some((entry) => Math.abs(entry.radius - body.radius) > 1e-5)}
                mixedLimit={bodies.some((entry) => entry.limitRotation !== body.limitRotation)}
                allowLimit={item.bodyIds.every((id) =>
                  (runtimeRef.current?.scene.staticBodies ?? []).filter((figure) => (figure.bodyId ?? figure.id) === id).length === 1,
                )}
                physicsHz={header?.physicsHz ?? params.physicsHz}
                onPatch={(patch) => {
                  if (selectedFigure) {
                    void runtimeRef.current?.commands.editorOp({ kind: 'circle', figureIds: [selectedFigure.id], circle: patch });
                    return;
                  }
                  if (item.bodyIds.length === 1) {
                    void runtimeRef.current?.commands.setBodyCircle(item.bodyIds[0], patch);
                    return;
                  }
                  void runtimeRef.current?.commands.editorOp({ kind: 'circle', bodyIds: item.bodyIds, circle: patch });
                }}
              />
            ) : null}
            {item.kind === 'sensor' && body ? (
              <SensorDialogBody
                bodies={bodies}
                mixedSensor={bodies.some((entry) => entry.sensor !== body.sensor)}
                mixedContact={bodies.some((entry) => entry.contactEvents !== body.contactEvents)}
                compoundHint={!selectedFigure && item.bodyIds.length === 1 && bodies.length > 1}
                visitorCount={runtimeRef.current?.scene.sensorVisitorCount(selectedFigure?.id ?? body.id)}
                lastEvent={runtimeRef.current?.scene.lastEventText(selectedFigure?.id ?? body.id)}
                onSensor={(sensor) => {
                  void runtimeRef.current?.commands.editorOp({
                    kind: 'sensor',
                    figureIds: bodies.map((entry) => entry.id),
                    sensor: { sensor },
                  });
                }}
                onContactEvents={(contactEvents) => {
                  void runtimeRef.current?.commands.editorOp({
                    kind: 'sensor',
                    figureIds: bodies.map((entry) => entry.id),
                    sensor: { contactEvents },
                  });
                }}
              />
            ) : null}
            {item.kind === 'lifetime' ? (
              <LifetimeDialogBody
                enabled={Boolean(runtimeRef.current?.scene.lifetimeOf(item.bodyIds[0]))}
                duration={runtimeRef.current?.scene.lifetimeOf(item.bodyIds[0])?.duration ?? 1}
                remaining={
                  item.bodyIds.length === 1
                    ? (runtimeRef.current?.scene.lifetimeOf(item.bodyIds[0])?.remaining ?? null)
                    : item.bodyIds.every((id) => {
                          const a = runtimeRef.current?.scene.lifetimeOf(id);
                          const b = runtimeRef.current?.scene.lifetimeOf(item.bodyIds[0]);
                          return (a?.remaining ?? null) === (b?.remaining ?? null);
                        })
                      ? (runtimeRef.current?.scene.lifetimeOf(item.bodyIds[0])?.remaining ?? null)
                      : null
                }
                mixed={item.bodyIds.some((id) => Boolean(runtimeRef.current?.scene.lifetimeOf(id)) !== Boolean(runtimeRef.current?.scene.lifetimeOf(item.bodyIds[0])))}
                onEnabled={(enabled) => {
                  void runtimeRef.current?.commands.editorOp({
                    kind: 'lifetime',
                    bodyIds: item.bodyIds,
                    lifetimeEnabled: enabled,
                    lifetimeDuration: runtimeRef.current?.scene.lifetimeOf(item.bodyIds[0])?.duration || 1,
                    lifetimeRestart: true,
                  });
                }}
                onDuration={(lifetimeDuration) => {
                  void runtimeRef.current?.commands.editorOp({
                    kind: 'lifetime',
                    bodyIds: item.bodyIds,
                    lifetimeEnabled: true,
                    lifetimeDuration,
                    lifetimeRestart: true,
                  });
                }}
                onRestart={() => {
                  void runtimeRef.current?.commands.editorOp({ kind: 'restartLifetime', bodyIds: item.bodyIds });
                }}
              />
            ) : null}
            {item.kind === 'layers' && body ? (
              <CollisionLayersDialogBody
                bodies={bodies}
                onMask={(mask) => {
                  void runtimeRef.current?.commands.editorOp({
                    kind: 'collisionLayers',
                    bodyIds: selectedFigure ? undefined : item.bodyIds,
                    figureIds: selectedFigure ? [selectedFigure.id] : undefined,
                    collision: { mask },
                  });
                }}
                onLayer={(layer, enabled) => {
                  void runtimeRef.current?.commands.editorOp({
                    kind: 'collisionLayers',
                    bodyIds: selectedFigure ? undefined : item.bodyIds,
                    figureIds: selectedFigure ? [selectedFigure.id] : undefined,
                    collision: { layer, enabled },
                  });
                }}
              />
            ) : null}
            {item.kind === 'material' && body ? (
              <MaterialDialogBody
                body={body}
                group={bodies.length > 1}
                totalMass={bodies.reduce((sum, entry) => sum + materialMass(entry), 0)}
                mixedDensity={bodies.some((entry) => Math.abs(entry.density - body.density) > 1e-5)}
                mixedFriction={bodies.some((entry) => Math.abs(entry.friction - body.friction) > 1e-5)}
                mixedRestitution={bodies.some((entry) => Math.abs(entry.restitution - body.restitution) > 1e-5)}
                onMaterial={(patch) => {
                  if (selectedFigure) {
                    void runtimeRef.current?.commands.editorOp({ kind: 'material', figureIds: [selectedFigure.id], material: patch });
                    return;
                  }
                  if (item.bodyIds.length === 1) {
                    void runtimeRef.current?.commands.setBodyMaterial(item.bodyIds[0], patch);
                    return;
                  }
                  void runtimeRef.current?.commands.editorOp({ kind: 'material', bodyIds: item.bodyIds, material: patch });
                }}
                onAppearance={(color) => applyAppearance(item.bodyIds, { color })}
              />
            ) : null}
            {item.kind === 'velocity' ? (() => {
              const poses = item.bodyIds.map((id) => poseOf(id));
              const primary = poses[0];
              if (!primary || poses.some((pose) => !pose)) {
                return null;
              }
              const mixed = (read: (pose: DynamicBody) => number): boolean =>
                poses.some((pose) => pose && Math.abs(read(pose) - read(primary)) > 1e-4);
              return (
              <VelocityDialogBody
                vx={primary.vx}
                vy={primary.vy}
                omega={primary.omega}
                mixedVx={mixed((pose) => pose.vx)}
                mixedVy={mixed((pose) => pose.vy)}
                mixedOmega={mixed((pose) => pose.omega)}
                onPatch={(patch) => {
                  void runtimeRef.current?.commands.editorOp({
                    kind: 'velocity',
                    velocities: item.bodyIds.map((id) => ({ id, ...patch })),
                  });
                }}
                onStop={() => {
                  void runtimeRef.current?.commands.editorOp({
                    kind: 'velocity',
                    velocities: item.bodyIds.map((id) => ({ id, vx: 0, vy: 0, omega: 0 })),
                  });
                }}
              />
              );
            })() : null}
            {item.kind === 'scripts' ? (
              <ScriptAssign
                ownerKind={selectedFigure ? 'figure' : item.jointIds.length > 0 && item.bodyIds.filter((id) => id > 0).length === 0 ? jointKindName(runtimeRef.current?.scene.staticJoints.find((joint) => joint.id === item.jointIds[0])?.kind ?? 0) : 'body'}
                ownerIds={
                  selectedFigure
                    ? [selectedFigure.id]
                    : item.jointIds.length > 0 && item.bodyIds.filter((id) => id > 0).length === 0
                      ? item.jointIds
                      : item.bodyIds
                }
                onOpenEditor={(scriptId) => {
                  setOpenScriptId(scriptId);
                  openSystemDialog('scripts');
                }}
              />
            ) : null}
            {item.kind === 'info' ? (
              <InfoDialogBody
                lines={(() => {
                  const joints = runtimeRef.current?.scene.staticJoints ?? [];
                  if (item.bodyIds.filter((id) => id > 0).length <= 1 && item.jointIds.length <= 1 && body) {
                    const owner = body.bodyId ?? body.id;
                    const pose = poseOf(owner);
                    const jointCount = joints.filter((joint) => joint.bodyA === owner || joint.bodyB === owner).length;
                    const figureMass = materialMass(body);
                    const totalMass = bodies.reduce((sum, entry) => sum + materialMass(entry), 0);
                    const lines = [
                      { label: selectedFigure ? 'Фигура' : bodies.length > 1 ? 'Составное тело' : 'Тело', value: String(selectedFigure ? body.id : owner) },
                      { label: 'Тип', value: body.kind === 1 ? 'static' : 'dynamic' },
                      { label: 'Форма', value: body.shape === 0 ? 'круг' : body.shape === 1 ? 'прямоугольник' : 'многоугольник' },
                      { label: 'Сенсор', value: body.sensor ? 'да' : 'нет' },
                      ...(body.shape === 0 ? [{ label: 'Радиус', value: formatLength(body.radius) }] : []),
                      ...(body.shape === 1 ? [{ label: 'Размер', value: `${formatLength(body.halfWidth * 2)} × ${formatLength(body.halfHeight * 2)}` }] : []),
                      { label: 'Площадь', value: `${formatUiReadonly(selectedFigure || bodies.length <= 1 ? bodyArea(body) : bodies.reduce((sum, entry) => sum + bodyArea(entry), 0))} м²` },
                      { label: 'Масса', value: `${formatUiReadonly(selectedFigure ? figureMass : totalMass)} кг` },
                    ];
                    if (selectedFigure && bodies.length > 1) {
                      lines.push({ label: 'Тело', value: String(owner) });
                    }
                    if (pose) {
                      lines.push(
                        { label: 'X', value: formatLength(pose.x) },
                        { label: 'Y', value: formatLength(pose.y) },
                        { label: 'Угол', value: `${formatUiReadonly((pose.angle * 180) / Math.PI)}°` },
                        { label: 'Vx', value: `${formatUiReadonly(pose.vx)} м/с` },
                        { label: 'Vy', value: `${formatUiReadonly(pose.vy)} м/с` },
                        { label: 'ω', value: `${formatUiReadonly(pose.omega)} рад/с` },
                      );
                    }
                    lines.push({ label: 'Соединения', value: String(jointCount) });
                    return lines;
                  }
                  if (item.jointIds.length > 0 && item.bodyIds.filter((id) => id > 0).length === 0) {
                    const joint = runtimeRef.current?.scene.staticJoints.find((entry) => entry.id === item.jointIds[0]);
                    if (!joint) {
                      return [{ label: 'Соединения', value: String(item.jointIds.length) }];
                    }
                    return [
                      { label: 'Тип', value: String(joint.kind) },
                      { label: 'Id', value: String(joint.id) },
                      { label: 'Тело A', value: joint.bodyA === 0 ? 'мир' : String(joint.bodyA) },
                      { label: 'Тело B', value: joint.bodyB === 0 ? 'мир' : String(joint.bodyB) },
                      { label: 'Группа', value: String(item.jointIds.length) },
                    ];
                  }
                  const mass = bodies.reduce((sum, entry) => sum + materialMass(entry), 0);
                  const area = bodies.reduce((sum, entry) => sum + bodyArea(entry), 0);
                  return [
                    { label: 'Тела', value: String(bodies.length) },
                    { label: 'Соединения', value: String(item.jointIds.length) },
                    { label: 'Площадь', value: `${formatUiReadonly(area)} м²` },
                    { label: 'Масса', value: `${formatUiReadonly(mass)} кг` },
                  ];
                })()}
              />
            ) : null}
          </FloatingDialog>
        );
      })}

      {emitterWindow && runtimeRef.current?.scene.staticEmitters.find((emitter) => emitter.id === emitterWindow.id) ? (
        <FloatingDialog
          windowId="emitter-props"
          title="Генератор"
          open
          collapsed={emitterWindow.collapsed}
          x={emitterWindow.x}
          y={emitterWindow.y}
          zIndex={emitterWindow.z}
          onClose={() => setEmitterWindow(null)}
          onToggleCollapse={() => setEmitterWindow((current) => (current ? { ...current, collapsed: !current.collapsed } : current))}
          onFocus={() => setEmitterWindow((current) => (current ? { ...current, z: raiseLayer() } : current))}
          onMove={(x, y) => setEmitterWindow((current) => (current ? { ...current, x, y } : current))}
        >
          <EmitterDialogBody
            emitter={runtimeRef.current.scene.staticEmitters.find((emitter) => emitter.id === emitterWindow.id)!}
            liveCount={runtimeRef.current.scene.emitterRuntime(emitterWindow.id)?.liveCount ?? 0}
            atLimit={runtimeRef.current.scene.emitterRuntime(emitterWindow.id)?.atLimit ?? false}
            onPatch={(patch) => {
              const emitter = runtimeRef.current?.scene.staticEmitters.find((item) => item.id === emitterWindow.id);
              if (!emitter) {
                return;
              }
              void runtimeRef.current?.commands.editorOp({
                kind: 'emitterProps',
                emitterIds: [emitter.id],
                emitter: { ...emitter, ...patch, template: emitter.template },
              });
            }}
            onFire={() => {
              void runtimeRef.current?.commands.editorOp({ kind: 'fireEmitter', emitterIds: [emitterWindow.id] });
            }}
            onTemplate={(template) => {
              const emitter = runtimeRef.current?.scene.staticEmitters.find((item) => item.id === emitterWindow.id);
              if (!emitter) {
                return;
              }
              void runtimeRef.current?.commands.editorOp({
                kind: 'emitterTemplate',
                emitterIds: [emitter.id],
                emitter: { ...emitter, template: nativeEmitterTemplate(template) },
              });
            }}
            onPickTemplate={() => {
              if (runtimeRef.current) {
                runtimeRef.current.editor.pendingEmitterTemplateTarget = emitterWindow.id;
              }
            }}
            pickingTemplate={runtimeRef.current?.editor.pendingEmitterTemplateTarget === emitterWindow.id}
          />
          <ScriptAssign
            ownerKind="emitter"
            ownerIds={[emitterWindow.id]}
            onOpenEditor={(scriptId) => {
              setOpenScriptId(scriptId);
              openSystemDialog('scripts');
            }}
          />
        </FloatingDialog>
      ) : null}
    </div>
  );
}
