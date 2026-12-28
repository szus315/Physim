import { useEffect, useRef, type PointerEvent, type ReactNode } from 'react';

export interface FloatingDialogProps {
  windowId: string;
  title: string;
  open: boolean;
  collapsed: boolean;
  x: number;
  y: number;
  zIndex: number;
  attached?: boolean;
  bodyId?: number;
  onClose: () => void;
  onToggleCollapse: () => void;
  onFocus: () => void;
  onMove: (x: number, y: number) => void;
  onTitleDragStart?: () => void;
  onPointerEnter?: () => void;
  onPointerLeave?: () => void;
  children: ReactNode;
}

function clamp(value: number, min: number, max: number): number {
  return Math.max(min, Math.min(value, max));
}

export function FloatingDialog({
  windowId,
  title,
  open,
  collapsed,
  x,
  y,
  zIndex,
  attached = false,
  bodyId,
  onClose,
  onToggleCollapse,
  onFocus,
  onMove,
  onTitleDragStart,
  onPointerEnter,
  onPointerLeave,
  children,
}: FloatingDialogProps) {
  const rootRef = useRef<HTMLDivElement | null>(null);
  const posRef = useRef({ x, y });
  posRef.current = { x, y };

  useEffect(() => {
    if (!open) {
      return;
    }
    const onResize = (): void => {
      const el = rootRef.current;
      if (!el) {
        return;
      }
      const maxX = Math.max(3, window.innerWidth - el.offsetWidth - 3);
      const maxY = Math.max(3, window.innerHeight - el.offsetHeight - 3);
      onMove(clamp(posRef.current.x, 3, maxX), clamp(posRef.current.y, 3, maxY));
    };
    window.addEventListener('resize', onResize);
    return () => window.removeEventListener('resize', onResize);
  }, [open, onMove]);

  if (!open) {
    return null;
  }

  const startDrag = (event: PointerEvent<HTMLDivElement>): void => {
    if ((event.target as HTMLElement).closest('button')) {
      return;
    }
    const el = rootRef.current;
    if (!el) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    onFocus();
    const rect = el.getBoundingClientRect();
    const dx = event.clientX - rect.left;
    const dy = event.clientY - rect.top;
    const handle = event.currentTarget;
    try {
      handle.setPointerCapture(event.pointerId);
    } catch {
      // Synthetic test events may not own an active pointer.
    }
    let detached = false;
    const move = (next: globalThis.PointerEvent): void => {
      if (!detached && (Math.abs(next.clientX - event.clientX) > 2 || Math.abs(next.clientY - event.clientY) > 2)) {
        detached = true;
        onTitleDragStart?.();
      }
      const maxX = Math.max(3, window.innerWidth - el.offsetWidth - 3);
      const maxY = Math.max(3, window.innerHeight - el.offsetHeight - 3);
      onMove(clamp(next.clientX - dx, 3, maxX), clamp(next.clientY - dy, 3, maxY));
    };
    const stop = (): void => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', stop);
      window.removeEventListener('pointercancel', stop);
    };
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', stop);
    window.addEventListener('pointercancel', stop);
  };

  return (
    <div
      ref={rootRef}
      className={`float-dialog${collapsed ? ' collapsed' : ''}${attached ? ' attached' : ''}`}
      data-window-id={windowId}
      data-body-id={bodyId ?? ''}
      data-attached={attached ? '1' : '0'}
      style={{ left: x, top: y, zIndex }}
      onPointerEnter={onPointerEnter}
      onPointerLeave={onPointerLeave}
      onPointerDown={(event) => {
        event.stopPropagation();
        onFocus();
      }}
    >
      <div className="float-titlebar" onPointerDown={startDrag}>
        <strong>{title}</strong>
        <button type="button" title="Свернуть" onClick={onToggleCollapse}>
          −
        </button>
        <button type="button" title="Закрыть" onClick={onClose}>
          ×
        </button>
      </div>
      <div className="float-body">{children}</div>
    </div>
  );
}
