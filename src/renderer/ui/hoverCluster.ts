export const HOVER_CLUSTER_DELAY_MS = 180;

let timer: number | null = null;
let idleHandler: (() => void) | null = null;
let holdCount = 0;

export function setHoverClusterIdleHandler(handler: (() => void) | null): void {
  idleHandler = handler;
  if (!handler) {
    hoverClusterKeep();
    holdCount = 0;
  }
}

export function hoverClusterKeep(): void {
  if (timer !== null) {
    window.clearTimeout(timer);
    timer = null;
  }
}

export function hoverClusterHold(): void {
  holdCount += 1;
  hoverClusterKeep();
}

export function hoverClusterRelease(): void {
  holdCount = Math.max(0, holdCount - 1);
}

export function hoverClusterLeave(): void {
  if (holdCount > 0) {
    hoverClusterKeep();
    return;
  }
  hoverClusterKeep();
  timer = window.setTimeout(() => {
    timer = null;
    if (holdCount === 0) {
      idleHandler?.();
    }
  }, HOVER_CLUSTER_DELAY_MS);
}
