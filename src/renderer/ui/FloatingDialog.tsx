import { useEffect, useRef, type PointerEvent, type ReactNode } from 'react';

export interface FloatingDialogProps {
  id: string;
  title: string;
  open: boolean;
  collapsed: boolean;
  x: number;
  y: number;
  zIndex: number;
  onClose: () => void;
  onToggleCollapse: () => void;
  onFocus: () => void;
  onMove: (x: number, y: number) => void;
  children: ReactNode;
}

function clamp(value: number, min: number, max: number): number {
  return Math.max(min, Math.min(value, max));
}

export function FloatingDialog({
  title,
  open,
  collapsed,
  x,
  y,
  zIndex,
  onClose,
  onToggleCollapse,
  onFocus,
  onMove,
  children,
}: FloatingDialogProps) {
  const rootRef = useRef<HTMLDivElement | null>(null);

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
      onMove(clamp(x, 3, maxX), clamp(y, 3, maxY));
    };
    window.addEventListener('resize', onResize);
    return () => window.removeEventListener('resize', onResize);
  }, [open, onMove, x, y]);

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
    handle.setPointerCapture(event.pointerId);
    const move = (next: globalThis.PointerEvent): void => {
      const maxX = Math.max(3, window.innerWidth - el.offsetWidth - 3);
      const maxY = Math.max(3, window.innerHeight - el.offsetHeight - 3);
      onMove(clamp(next.clientX - dx, 3, maxX), clamp(next.clientY - dy, 3, maxY));
    };
    const stop = (): void => {
      handle.removeEventListener('pointermove', move);
      handle.removeEventListener('pointerup', stop);
      handle.removeEventListener('pointercancel', stop);
    };
    handle.addEventListener('pointermove', move);
    handle.addEventListener('pointerup', stop);
    handle.addEventListener('pointercancel', stop);
  };

  return (
    <div
      ref={rootRef}
      className={`float-dialog${collapsed ? ' collapsed' : ''}`}
      style={{ left: x, top: y, zIndex }}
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
